// AudioSwitch: global hotkeys that make any playback or recording device the Windows default.
//
// One hidden window owns the tray icon, the global hotkeys and the menu; the switches themselves go through
// the Core Audio layer in audio_mute.cpp, and every switch shows the OSD card so it is visible in games and
// meetings. The shortcuts live in bindings.txt (see config.cpp).
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <string>
#include <vector>

#include "audio_mute.h"
#include "config.h"
#include "conflicts.h"
#include "fullscreen.h"
#include "hotkey_model.h"
#include "osd.h"
#include "settings.h"
#include "settings_window.h"
namespace {

constexpr wchar_t kClass[] = L"AudioSwitchMain";
constexpr wchar_t kTitle[] = L"AudioSwitch";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValue[] = L"AudioSwitch";
constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kTrayId = 1;
constexpr UINT_PTR kTrayRetryTimer = 2;
constexpr int kHotkeyIdBase = 1;

enum : UINT {
    kCmdQuit = 100,
    kCmdReload,
    kCmdEditConfig,
    kCmdAutostart,
    kCmdProblems,
    kCmdSettings,
    kCmdCycleOutput = 110,
    kCmdCycleInput,
    kCmdMicMute,
    kCmdSpeakerMute,
    kCmdShowSwitchOsd,
    kCmdShowErrorOsd,
    kCmdShowInFullscreen,
    kCmdRenderBase = 1000,
    kCmdCaptureBase = 2000,
};

HINSTANCE g_instance = nullptr;
HWND g_hwnd = nullptr;
HICON g_icon = nullptr;
cfg::Config g_config;
std::vector<audio_mute::Device> g_devices;
std::vector<bool> g_registered;
std::vector<hotkeys::Combo> g_conflicts;
std::vector<std::wstring> g_errors;
std::wstring g_saveWarning;
bool g_configCreated = false;
int g_trayAttempts = 0;
bool g_trayWarned = false;
bool g_trayFailed = false;
int IntegrityLevel();  // defined further down, next to the low-integrity restart
constexpr int kMediumIntegrity = 0x2000;  // SECURITY_MEDIUM_RID, not always in MinGW's headers
UINT g_taskbarCreated = 0;
UINT g_showMenuBroadcast = 0;
UINT g_settingsBroadcast = 0;

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

std::wstring InsideParens(const std::wstring& name) {
    size_t open = name.rfind(L'(');
    size_t close = name.rfind(L')');
    if (open == std::wstring::npos || close == std::wstring::npos || close < open) return L"";
    return name.substr(open + 1, close - open - 1);
}

void RefreshDevices() { g_devices = audio_mute::ListDevices(); }

// Resolution order: endpoint id, exact name, the part in the parentheses ("Dawn Pro"), then a substring.
// The result is an index into g_devices, so it is only valid until the next RefreshDevices().
int FindDevice(const std::wstring& query) {
    std::wstring q = Lower(hotkeys::Trim(query));
    if (q.empty()) return -1;
    if (q.size() > 16 && q[0] == L'{') {
        for (size_t i = 0; i < g_devices.size(); i++)
            if (Lower(g_devices[i].id) == q) return (int)i;
    }
    for (size_t i = 0; i < g_devices.size(); i++)
        if (Lower(g_devices[i].name) == q) return (int)i;
    for (size_t i = 0; i < g_devices.size(); i++)
        if (Lower(InsideParens(g_devices[i].name)) == q) return (int)i;
    for (size_t i = 0; i < g_devices.size(); i++)
        if (Lower(g_devices[i].name).find(q) != std::wstring::npos) return (int)i;
    return -1;
}

std::wstring DefaultName(bool capture) {
    std::wstring id = audio_mute::DefaultId(capture ? audio_mute::Flow::Capture : audio_mute::Flow::Render);
    if (id.empty()) return L"（无）";
    for (const auto& d : g_devices)
        if (d.id == id) return d.name;
    return audio_mute::DeviceName(id);
}

std::wstring KeyForKind(cfg::Kind kind) {
    for (const auto& b : g_config.bindings)
        if (b.kind == kind) return hotkeys::ComboText(b.combo);
    return L"";
}

std::wstring KeyForDevice(const std::wstring& name) {
    for (const auto& b : g_config.bindings)
        if (b.kind == cfg::Kind::Device && b.device == name) return hotkeys::ComboText(b.combo);
    return L"";
}

std::wstring WithKey(const std::wstring& text, const std::wstring& key) {
    return key.empty() ? text : text + L"\t" + key;
}

// Opt-in trace: AUDIOSWITCH_DEBUG=1 appends every action to debug.log next to the config file. Used while
// testing a build; a normal run never opens it.
void Log(const std::wstring& line) {
    static int enabled = -1;
    if (enabled < 0) {
        wchar_t value[8]{};
        DWORD length = GetEnvironmentVariableW(L"AUDIOSWITCH_DEBUG", value, ARRAYSIZE(value));
        enabled = (length > 0 && value[0] == L'1') ? 1 : 0;
    }
    if (!enabled) return;
    std::wstring text = line + L"\r\n";
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string utf8((size_t)(bytes > 0 ? bytes : 0), '\0');
    if (bytes > 0) WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &utf8[0], bytes, nullptr, nullptr);
    std::wstring path = cfg::Directory() + L"\\debug.log";
    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    SetFilePointer(file, 0, nullptr, FILE_END);
    DWORD written = 0;
    WriteFile(file, utf8.data(), (DWORD)utf8.size(), &written, nullptr);
    CloseHandle(file);
}

// The OSD has three switches (tray menu -> 屏幕提示): the card after a switch, the cards for problems, and
// whether anything is drawn while a game is fullscreen. The last one is off by default: an exclusive
// fullscreen game does not composite our window anyway, and the attempt can cost the game a frame.
void ShowSwitch(const std::wstring& caption, const std::wstring& text) {
    if (!settings::ShowSwitchOsd()) return;
    if (!settings::ShowInFullscreen() && fullscreen::InFront()) return;
    osd::Show(caption, text);
}

void ShowError(const std::wstring& caption, const std::wstring& text) {
    if (!settings::ShowErrorOsd()) return;
    if (!settings::ShowInFullscreen() && fullscreen::InFront()) return;
    osd::Show(caption, text, true);
}

// ---- tray ---------------------------------------------------------------------------------------

std::wstring TipText() {
    std::wstring tip = kTitle;
    tip += L"\n输出：" + DefaultName(false);
    tip += L"\n录音：" + DefaultName(true);
    if (!g_conflicts.empty()) tip += L"\n" + std::to_wstring(g_conflicts.size()) + L" 个快捷键被占用";
    return tip;
}

void UpdateTip() {
    if (!g_hwnd || !g_icon) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hwnd;
    nid.uID = kTrayId;
    nid.uFlags = NIF_TIP;
    lstrcpynW(nid.szTip, TipText().c_str(), ARRAYSIZE(nid.szTip));
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

bool AddTrayIcon() {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hwnd;
    nid.uID = kTrayId;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = kTrayMessage;
    nid.hIcon = g_icon;
    lstrcpynW(nid.szTip, TipText().c_str(), ARRAYSIZE(nid.szTip));
    if (Shell_NotifyIconW(NIM_ADD, &nid)) return true;

    // The shell refuses the icon (ACCESS_DENIED happens when the process runs below the taskbar's integrity
    // level, e.g. started from a sandbox). Retry for a while in case the taskbar is still coming up, then
    // say so: a tray-only app without an icon looks like it did not start at all.
    g_trayAttempts++;
    if (g_trayAttempts < 6) {
        SetTimer(g_hwnd, kTrayRetryTimer, 1000, nullptr);
    } else if (!g_trayWarned) {
        // Never a modal box here: it would block the message loop, and with it every global hotkey. The
        // card and the menu entry say what happened; the hotkeys keep working while it is on screen.
        g_trayWarned = true;
        g_trayFailed = true;
        ShowError(L"托盘图标加不上", L"热键仍然可用；再运行一次本程序可打开菜单");
    }
    return false;
}

void RemoveTrayIcon() {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_hwnd;
    nid.uID = kTrayId;
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

// ---- autostart ----------------------------------------------------------------------------------

bool AutostartOn() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    DWORD type = 0, size = 0;
    bool on = RegQueryValueExW(key, kRunValue, nullptr, &type, nullptr, &size) == ERROR_SUCCESS;
    RegCloseKey(key);
    return on;
}

void SetAutostart(bool on) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS)
        return;
    if (on) {
        wchar_t path[MAX_PATH * 2]{};
        GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
        std::wstring value = L"\"" + std::wstring(path) + L"\"";
        RegSetValueExW(key, kRunValue, 0, REG_SZ, (const BYTE*)value.c_str(),
                       (DWORD)((value.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, kRunValue);
    }
    RegCloseKey(key);
}

// ---- actions ------------------------------------------------------------------------------------

void SwitchTo(int deviceIndex) {
    if (deviceIndex < 0 || (size_t)deviceIndex >= g_devices.size()) {
        Log(L"SwitchTo: bad index " + std::to_wstring(deviceIndex));
        return;
    }
    const audio_mute::Device& d = g_devices[deviceIndex];
    const wchar_t* caption = d.capture ? L"录音设备" : L"输出设备";
    bool ok = audio_mute::SetDefault(d.id);
    Log(std::wstring(L"SwitchTo: ") + (ok ? L"ok " : L"FAILED ") + d.name);
    if (ok) {
        ShowSwitch(caption, d.name);
        UpdateTip();
    } else {
        ShowError(caption, L"切换失败：" + d.name);
    }
}

void SwitchByBinding(const cfg::Binding& b) {
    int index = FindDevice(b.device);
    Log(L"Binding -> device index " + std::to_wstring(index) + L" for " + b.device);
    if (index < 0) {
        ShowError(L"未连接", b.device);
        return;
    }
    SwitchTo(index);
}

void Cycle(bool capture) {
    RefreshDevices();
    const std::vector<std::wstring>& names = capture ? g_config.cycleInput : g_config.cycleOutput;
    audio_mute::Flow flow = capture ? audio_mute::Flow::Capture : audio_mute::Flow::Render;

    std::vector<std::wstring> list;
    std::vector<std::wstring> available;
    for (const auto& d : g_devices)
        if (d.capture == capture) available.push_back(d.id);
    for (const auto& name : names) {
        int index = FindDevice(name);
        // A name that does not resolve gets a marker that can never match an endpoint id, so NextDevice
        // skips it exactly like an unplugged device.
        list.push_back(index >= 0 ? g_devices[index].id : L"missing:" + name);
    }

    int next = hotkeys::NextDevice(list, audio_mute::DefaultId(flow), available);
    if (next < 0) {
        ShowError(capture ? L"录音设备" : L"输出设备", L"循环列表里可用的设备不足两个");
        return;
    }
    SwitchTo(FindDevice(list[(size_t)next]));
}

void ToggleMute(bool capture) {
    int state = audio_mute::Toggle(capture ? audio_mute::Flow::Capture : audio_mute::Flow::Render);
    const wchar_t* caption = capture ? L"麦克风" : L"扬声器";
    if (state == 1) ShowSwitch(caption, L"已静音");
    else if (state == 0) ShowSwitch(caption, L"已开启");
    else ShowError(caption, L"没有可用的默认设备");
}

void RunBinding(size_t index) {
    if (index >= g_config.bindings.size()) return;
    const cfg::Binding& b = g_config.bindings[index];
    switch (b.kind) {
        case cfg::Kind::Device: SwitchByBinding(b); break;
        case cfg::Kind::CycleOutput: Cycle(false); break;
        case cfg::Kind::CycleInput: Cycle(true); break;
        case cfg::Kind::MicMute: ToggleMute(true); break;
        case cfg::Kind::SpeakerMute: ToggleMute(false); break;
    }
}

// ---- hotkeys ------------------------------------------------------------------------------------

void UnregisterHotkeys() {
    for (size_t i = 0; i < g_registered.size(); i++)
        if (g_registered[i]) UnregisterHotKey(g_hwnd, (int)i + kHotkeyIdBase);
    g_registered.clear();
}

void RegisterHotkeys() {
    UnregisterHotkeys();
    g_registered.assign(g_config.bindings.size(), false);
    g_conflicts.clear();
    for (size_t i = 0; i < g_config.bindings.size(); i++) {
        const cfg::Binding& b = g_config.bindings[i];
        if (!b.combo.vk) continue;
        if (RegisterHotKey(g_hwnd, (int)i + kHotkeyIdBase, b.combo.mods | MOD_NOREPEAT, b.combo.vk)) {
            g_registered[i] = true;
        } else {
            g_conflicts.push_back(b.combo);
        }
    }
}

// ---- configuration ------------------------------------------------------------------------------

cfg::Config DefaultConfig() {
    RefreshDevices();
    cfg::Config config;
    int slot = 0;
    for (const auto& d : g_devices) {
        if (d.capture || slot >= 9) continue;
        cfg::Binding b;
        b.kind = cfg::Kind::Device;
        b.device = d.name;
        b.combo = {hotkeys::kCtrl | hotkeys::kAlt, (unsigned)(L'1' + slot)};
        config.bindings.push_back(b);
        slot++;
    }
    slot = 0;
    for (const auto& d : g_devices) {
        if (!d.capture || slot >= 9) continue;
        cfg::Binding b;
        b.kind = cfg::Kind::Device;
        b.device = d.name;
        b.combo = {hotkeys::kCtrl | hotkeys::kAlt | hotkeys::kShift, (unsigned)(L'1' + slot)};
        config.bindings.push_back(b);
        slot++;
    }
    cfg::Binding cycleOutput;
    cycleOutput.kind = cfg::Kind::CycleOutput;
    cycleOutput.combo = {hotkeys::kCtrl | hotkeys::kAlt | hotkeys::kShift, 'O'};
    cfg::Binding cycleInput;
    cycleInput.kind = cfg::Kind::CycleInput;
    cycleInput.combo = {hotkeys::kCtrl | hotkeys::kAlt | hotkeys::kShift, 'I'};
    cfg::Binding mic;
    mic.kind = cfg::Kind::MicMute;
    mic.combo = {hotkeys::kCtrl | hotkeys::kAlt, 'M'};
    cfg::Binding deafen;
    deafen.kind = cfg::Kind::SpeakerMute;
    deafen.combo = {hotkeys::kCtrl | hotkeys::kAlt, 'D'};
    config.bindings.push_back(cycleOutput);
    config.bindings.push_back(cycleInput);
    config.bindings.push_back(mic);
    config.bindings.push_back(deafen);
    for (const auto& d : g_devices) (d.capture ? config.cycleInput : config.cycleOutput).push_back(d.name);
    return config;
}

void LoadConfig() {
    bool missing = false;
    std::vector<std::wstring> errors;
    cfg::Load(g_config, missing, errors);
    g_errors = errors;
    if (missing || g_config.bindings.empty()) {
        g_config = DefaultConfig();
        g_configCreated = true;
        if (cfg::Save(g_config)) {
            g_saveWarning.clear();
        } else {
            std::wstring reason = L"配置写不进去：" + cfg::FilePath();
            if (cfg::LastWriteError()) reason += L"（错误 " + std::to_wstring(cfg::LastWriteError()) + L"）";
            g_saveWarning = reason;
        }
    }
}

void ReloadConfig() {
    LoadConfig();
    RefreshDevices();
    RegisterHotkeys();
    UpdateTip();
    std::wstring summary = L"已加载 " + std::to_wstring(g_config.bindings.size()) + L" 个快捷键";
    if (!g_conflicts.empty()) summary += L"，其中 " + std::to_wstring(g_conflicts.size()) + L" 个被占用";
    if (!g_errors.empty()) summary += L"，配置里有 " + std::to_wstring(g_errors.size()) + L" 处错误";
    if (!g_conflicts.empty() || !g_errors.empty()) ShowError(L"AudioSwitch", summary);
    else ShowSwitch(L"AudioSwitch", summary);
}

void ShowProblems() {
    std::wstring text;
    if (!g_conflicts.empty()) {
        text += L"这些快捷键没能注册，已经被别的程序占用：\r\n\r\n";
        for (const auto& combo : g_conflicts) text += conflicts::Describe(g_hwnd, combo) + L"\r\n";
    }
    if (!g_errors.empty()) {
        if (!text.empty()) text += L"\r\n";
        text += L"配置文件里这几行没读懂（已跳过）：\r\n";
        for (const auto& e : g_errors) text += L"    " + e + L"\r\n";
    }
    if (!g_saveWarning.empty()) {
        if (!text.empty()) text += L"\r\n";
        text += g_saveWarning + L"\r\n";
        text += L"快捷键只在这次运行里有效，重启会回到默认。\r\n";
    }
    if (g_trayFailed) {
        if (!text.empty()) text += L"\r\n";
        text += L"托盘图标没能加进去（Windows 拒绝了 Shell_NotifyIcon 调用）。\r\n";
        text += L"全局热键仍然有效；想打开菜单，再运行一次本程序即可。\r\n";
        text += L"常见原因：程序被以低于任务栏的权限运行（例如从受限环境启动）。\r\n";
    }
    int level = IntegrityLevel();
    if (level && level < kMediumIntegrity) {
        if (!text.empty()) text += L"\r\n";
        text += L"运行权限：低（完整性级别 0x" + std::to_wstring(level) + L"）。\r\n";
        text += L"这种状态下 Windows 不允许添加托盘图标，也不允许写用户目录。\r\n";
        text += L"把 exe 放到 C:\\Users\\<你>\\AppData\\Local\\Programs\\AudioSwitch\\ 再双击，"
                L"或右键「以管理员身份运行」，就会恢复正常。\r\n";
    }
    if (text.empty()) text = L"没有发现问题。\r\n";
    text += L"\r\n配置文件：" + cfg::FilePath() + L"\r\n";
    text += L"\r\n可用的配置位置（→ 表示当前在用）：\r\n";
    for (const auto& location : cfg::Probe()) {
        text += std::wstring(location.active ? L"  → " : L"    ") + location.dir;
        text += location.writable ? L"（可写" : L"（不可写";
        if (location.hasFile) text += L"，已有配置";
        text += L"）\r\n";
    }
    MessageBoxW(g_hwnd, text.c_str(), kTitle, MB_OK | MB_ICONINFORMATION);
}

void EditConfig() {
    std::wstring path = cfg::FilePath();
    if ((INT_PTR)ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32)
        MessageBoxW(g_hwnd, (L"打不开配置文件：\r\n" + path).c_str(), kTitle, MB_OK | MB_ICONWARNING);
}

// ---- settings window ----------------------------------------------------------------------------

void ApplySettingsConfig(const cfg::Config& config) {
    g_config = config;
    if (cfg::Save(g_config)) {
        g_saveWarning.clear();
    } else {
        std::wstring reason = L"配置写不进去：" + cfg::FilePath();
        if (cfg::LastWriteError()) reason += L"（错误 " + std::to_wstring(cfg::LastWriteError()) + L"）";
        g_saveWarning = reason;
    }
    RegisterHotkeys();
    UpdateTip();
    std::wstring summary = L"已保存 " + std::to_wstring(g_config.bindings.size()) + L" 个快捷键";
    if (!g_conflicts.empty()) summary += L"，" + std::to_wstring(g_conflicts.size()) + L" 个被占用";
    if (g_conflicts.empty() && g_saveWarning.empty()) ShowSwitch(L"设置已保存", summary);
    else ShowError(L"设置已保存", summary);
}

void OpenSettings() {
    RefreshDevices();
    settingsui::Callbacks callbacks;
    callbacks.apply = ApplySettingsConfig;
    callbacks.quit = []() { PostMessageW(g_hwnd, WM_CLOSE, 0, 0); };
    callbacks.suspendHotkeys = [](bool suspend) {
        if (suspend) UnregisterHotkeys();
        else RegisterHotkeys();
    };
    settingsui::Open(g_hwnd, g_devices, g_config, audio_mute::DefaultId(audio_mute::Flow::Render),
                     audio_mute::DefaultId(audio_mute::Flow::Capture), callbacks);
}

// ---- menu ---------------------------------------------------------------------------------------

void ShowMenu() {
    RefreshDevices();
    UpdateTip();

    HMENU render = CreatePopupMenu();
    HMENU capture = CreatePopupMenu();
    HMENU menu = CreatePopupMenu();

    std::wstring renderDefault = DefaultName(false), captureDefault = DefaultName(true);
    AppendMenuW(render, MF_STRING | MF_DISABLED, 0, (L"当前：" + renderDefault).c_str());
    AppendMenuW(render, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(capture, MF_STRING | MF_DISABLED, 0, (L"当前：" + captureDefault).c_str());
    AppendMenuW(capture, MF_SEPARATOR, 0, nullptr);

    for (size_t i = 0; i < g_devices.size(); i++) {
        const audio_mute::Device& d = g_devices[i];
        bool isDefault = d.name == (d.capture ? captureDefault : renderDefault);
        UINT flags = MF_STRING | (isDefault ? MF_CHECKED : 0);
        std::wstring text = WithKey(d.name, KeyForDevice(d.name));
        if (d.capture) AppendMenuW(capture, flags, kCmdCaptureBase + i, text.c_str());
        else AppendMenuW(render, flags, kCmdRenderBase + i, text.c_str());
    }
    AppendMenuW(render, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(capture, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(render, MF_STRING, kCmdCycleOutput, WithKey(L"循环切换", KeyForKind(cfg::Kind::CycleOutput)).c_str());
    AppendMenuW(capture, MF_STRING, kCmdCycleInput, WithKey(L"循环切换", KeyForKind(cfg::Kind::CycleInput)).c_str());

    AppendMenuW(menu, MF_POPUP, (UINT_PTR)render, L"输出设备");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)capture, L"录音设备");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdMicMute, WithKey(L"麦克风静音", KeyForKind(cfg::Kind::MicMute)).c_str());
    AppendMenuW(menu, MF_STRING, kCmdSpeakerMute,
                WithKey(L"扬声器静音", KeyForKind(cfg::Kind::SpeakerMute)).c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    HMENU hints = CreatePopupMenu();
    AppendMenuW(hints, MF_STRING | (settings::ShowSwitchOsd() ? MF_CHECKED : 0), kCmdShowSwitchOsd,
                L"切换设备时");
    AppendMenuW(hints, MF_STRING | (settings::ShowErrorOsd() ? MF_CHECKED : 0), kCmdShowErrorOsd, L"出问题时");
    AppendMenuW(hints, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hints, MF_STRING | (settings::ShowInFullscreen() ? MF_CHECKED : 0), kCmdShowInFullscreen,
                L"游戏全屏时也显示");
    AppendMenuW(menu, MF_POPUP, (UINT_PTR)hints, L"屏幕提示");

    AppendMenuW(menu, MF_STRING, kCmdSettings, L"设置…");
    AppendMenuW(menu, MF_STRING, kCmdEditConfig, L"编辑快捷键配置…");
    AppendMenuW(menu, MF_STRING, kCmdReload, L"重新加载配置");
    UINT autostart = MF_STRING | (AutostartOn() ? MF_CHECKED : 0);
    AppendMenuW(menu, autostart, kCmdAutostart, L"开机自启");
    size_t problems = g_conflicts.size() + g_errors.size() + (g_saveWarning.empty() ? 0 : 1) +
                      (g_trayFailed ? 1 : 0);
    if (problems) {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, kCmdProblems,
                    (L"快捷键冲突 / 配置问题 (" + std::to_wstring(problems) + L")").c_str());
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdQuit, L"退出");

    POINT cursor{};
    GetCursorPos(&cursor);
    SetForegroundWindow(g_hwnd);
    UINT command = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, cursor.x, cursor.y, g_hwnd, nullptr);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (command == 0) return;
    if (command >= kCmdCaptureBase && command < kCmdCaptureBase + g_devices.size()) {
        SwitchTo((int)(command - kCmdCaptureBase));
    } else if (command >= kCmdRenderBase && command < kCmdRenderBase + g_devices.size()) {
        SwitchTo((int)(command - kCmdRenderBase));
    } else {
        switch (command) {
            case kCmdQuit: DestroyWindow(g_hwnd); break;
            case kCmdReload: ReloadConfig(); break;
            case kCmdSettings: OpenSettings(); break;
            case kCmdEditConfig: EditConfig(); break;
            case kCmdProblems: ShowProblems(); break;
            case kCmdAutostart: SetAutostart(!AutostartOn()); break;
            case kCmdCycleOutput: Cycle(false); break;
            case kCmdCycleInput: Cycle(true); break;
            case kCmdMicMute: ToggleMute(true); break;
            case kCmdSpeakerMute: ToggleMute(false); break;
            case kCmdShowSwitchOsd: settings::SetShowSwitchOsd(!settings::ShowSwitchOsd()); break;
            case kCmdShowErrorOsd: settings::SetShowErrorOsd(!settings::ShowErrorOsd()); break;
            case kCmdShowInFullscreen: settings::SetShowInFullscreen(!settings::ShowInFullscreen()); break;
            default: break;
        }
    }
}

// ---- window -------------------------------------------------------------------------------------

void EnableDpiAwareness() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (!user32) return;
    using SetContext = BOOL(WINAPI*)(HANDLE);
    auto setContext = (SetContext)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
    if (setContext && setContext((HANDLE)-4)) return;  // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    using SetAware = BOOL(WINAPI*)();
    auto setAware = (SetAware)GetProcAddress(user32, "SetProcessDPIAware");
    if (setAware) setAware();
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == kTrayMessage) {
        switch (LOWORD(lParam)) {
            case WM_LBUTTONUP:
                // Left click goes straight to the settings window; the menu is on the right button.
                OpenSettings();
                break;
            case WM_RBUTTONUP:
            case WM_CONTEXTMENU:
                ShowMenu();
                break;
            default:
                break;
        }
        return 0;
    }
    if (g_taskbarCreated && msg == g_taskbarCreated) {
        AddTrayIcon();
        UpdateTip();
        return 0;
    }
    if (g_showMenuBroadcast && msg == g_showMenuBroadcast) {
        ShowMenu();
        return 0;
    }
    if (g_settingsBroadcast && msg == g_settingsBroadcast) {
        OpenSettings();
        return 0;
    }
    switch (msg) {
        case WM_HOTKEY: {
            int index = (int)wParam - kHotkeyIdBase;
            Log(L"WM_HOTKEY id " + std::to_wstring((int)wParam) + L" -> binding " + std::to_wstring(index));
            if (index >= 0 && (size_t)index < g_config.bindings.size()) RunBinding((size_t)index);
            return 0;
        }
        case WM_TIMER:
            if (wParam == kTrayRetryTimer) {
                KillTimer(hwnd, kTrayRetryTimer);
                AddTrayIcon();
            }
            return 0;
        case WM_DEVICECHANGE:
            RefreshDevices();
            UpdateTip();
            return 0;
        case WM_DESTROY:
            UnregisterHotkeys();
            RemoveTrayIcon();
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ---- started below medium integrity --------------------------------------------------------------

// The tray icon and %APPDATA% both need the process to sit at Medium integrity or above. A process started
// from a sandboxed shell comes out as Low, and then Windows answers ACCESS_DENIED to Shell_NotifyIcon and to
// every write in the profile: no icon, and the settings end up next to the exe. Detect that instead of
// failing quietly, and offer the one restart that fixes it.
int IntegrityLevel() {
    int level = 0;
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return 0;
    DWORD size = 0;
    GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &size);
    if (size) {
        auto* label = (TOKEN_MANDATORY_LABEL*)malloc(size);
        if (label && GetTokenInformation(token, TokenIntegrityLevel, label, size, &size)) {
            DWORD* sub = GetSidSubAuthority(label->Label.Sid,
                                            (DWORD)(*GetSidSubAuthorityCount(label->Label.Sid) - 1));
            if (sub) level = (int)*sub;
        }
        free(label);
    }
    CloseHandle(token);
    return level;
}

bool RestartElevated() {
    wchar_t path[MAX_PATH * 2]{};
    GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS;
    info.lpVerb = L"runas";
    info.lpFile = path;
    info.lpParameters = L"--restarted";
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info)) return false;
    if (info.hProcess) CloseHandle(info.hProcess);
    return true;
}

// True when this process should hand over to an elevated copy and exit.
bool EscapeLowIntegrity() {
    if (IntegrityLevel() >= kMediumIntegrity) return false;
    if (wcsstr(GetCommandLineW(), L"--restarted")) return false;  // do not loop
    std::wstring text =
        L"AudioSwitch 检测到自己正以「低权限」运行。\r\n\r\n"
        L"这种状态下 Windows 不允许它添加托盘图标，也不允许把配置写进你的用户目录 —— "
        L"你会看到托盘里没有图标、设置落在 exe 旁边。\r\n\r\n"
        L"点「是」：请求一次 UAC，用正常权限重新启动（推荐）。\r\n"
        L"点「否」：就这样用，全局热键仍然有效。";
    if (MessageBoxW(nullptr, text.c_str(), kTitle, MB_YESNO | MB_ICONWARNING) != IDYES) return false;
    return RestartElevated();
}

bool AlreadyRunning() {
#ifdef AUDIOSWITCH_DEV
    // A development build gets its own instance slot, so it can run next to the installed copy.
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\AudioSwitchInstanceDev");
#else
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\AudioSwitchInstance");
#endif
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        // Ask the running copy for what this launch wanted: its settings window when the shortcut asked for
        // it, otherwise just the menu. A broadcast is used rather than FindWindow because it also works when
        // the window class is not visible to the new process.
        const bool wantsSettings = wcsstr(GetCommandLineW(), L"--settings") != nullptr;
        if (wantsSettings && g_settingsBroadcast) PostMessageW(HWND_BROADCAST, g_settingsBroadcast, 0, 0);
        else if (g_showMenuBroadcast) PostMessageW(HWND_BROADCAST, g_showMenuBroadcast, 0, 0);
        return true;
    }
    return false;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    g_instance = instance;
    if (EscapeLowIntegrity()) return 0;  // handed over to an elevated copy
    g_showMenuBroadcast = RegisterWindowMessageW(L"AudioSwitchShowMenu");
    g_settingsBroadcast = RegisterWindowMessageW(L"AudioSwitchShowSettings");
    g_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    if (AlreadyRunning()) return 0;
    EnableDpiAwareness();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);

    g_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, kClass, kTitle, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance,
                             nullptr);
    if (!g_hwnd) return 1;

    g_icon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    if (!g_icon) g_icon = LoadIconW(nullptr, IDI_APPLICATION);

    AddTrayIcon();

    RefreshDevices();
    LoadConfig();
    RegisterHotkeys();
    UpdateTip();

    if (wcsstr(GetCommandLineW(), L"--settings")) OpenSettings();

    if (!g_saveWarning.empty()) ShowError(L"AudioSwitch", g_saveWarning);
    else if (!g_conflicts.empty())
        ShowError(L"AudioSwitch",
                  g_conflicts.size() == 1 ? hotkeys::ComboText(g_conflicts[0]) + L" 已被占用"
                                         : std::to_wstring(g_conflicts.size()) + L" 个快捷键已被别的软件占用");
    else if (g_configCreated)
        ShowSwitch(L"AudioSwitch 已启动", L"托盘图标在右下角的 ^ 里，右键打开菜单");

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return 0;
}
