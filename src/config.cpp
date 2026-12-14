#include "config.h"

#include <windows.h>
#include <shlobj.h>

#include <cstdlib>

namespace cfg {
namespace {

std::wstring Trim(const std::wstring& s) {
    size_t first = s.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return L"";
    size_t last = s.find_last_not_of(L" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

// Cuts a trailing "# comment" (the writer puts one after device lines that are not plugged in).
std::wstring StripComment(const std::wstring& line) {
    for (size_t i = 1; i < line.size(); i++) {
        if (line[i] == L'#' && (line[i - 1] == L' ' || line[i - 1] == L'\t')) return Trim(line.substr(0, i));
    }
    return line;
}

std::wstring ReadAll(const std::wstring& path, bool& ok) {
    ok = false;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return L"";
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart > 4 * 1024 * 1024) {
        CloseHandle(file);
        return L"";
    }
    std::string bytes((size_t)size.QuadPart, '\0');
    DWORD read = 0;
    if (!bytes.empty()) ReadFile(file, &bytes[0], (DWORD)bytes.size(), &read, nullptr);
    CloseHandle(file);
    bytes.resize(read);

    size_t start = 0;
    if (bytes.size() >= 3 && (unsigned char)bytes[0] == 0xEF && (unsigned char)bytes[1] == 0xBB &&
        (unsigned char)bytes[2] == 0xBF)
        start = 3;
    if (bytes.size() <= start) {
        ok = true;
        return L"";
    }
    int chars = MultiByteToWideChar(CP_UTF8, 0, bytes.data() + start, (int)(bytes.size() - start), nullptr, 0);
    std::wstring text((size_t)(chars > 0 ? chars : 0), L'\0');
    if (chars > 0) MultiByteToWideChar(CP_UTF8, 0, bytes.data() + start, (int)(bytes.size() - start), &text[0], chars);
    ok = true;
    return text;
}

int g_lastWriteError = 0;

bool WriteAll(const std::wstring& path, const std::wstring& text) {
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string utf8((size_t)(bytes > 0 ? bytes : 0), '\0');
    if (bytes > 0) WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &utf8[0], bytes, nullptr, nullptr);
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        g_lastWriteError = (int)GetLastError();
        return false;
    }
    const unsigned char bom[3] = {0xEF, 0xBB, 0xBF};
    DWORD written = 0;
    WriteFile(file, bom, 3, &written, nullptr);
    if (!utf8.empty()) WriteFile(file, utf8.data(), (DWORD)utf8.size(), &written, nullptr);
    CloseHandle(file);
    return true;
}

Kind ParseKind(const std::wstring& rhs, bool& isKind) {
    std::wstring key = Lower(rhs);
    isKind = true;
    if (key == L"麦克风静音" || key == L"mute mic" || key == L"mute microphone") return Kind::MicMute;
    if (key == L"扬声器静音" || key == L"静音扬声器" || key == L"mute speaker" || key == L"deafen")
        return Kind::SpeakerMute;
    if (key == L"循环输出" || key == L"切换输出" || key == L"cycle output") return Kind::CycleOutput;
    if (key == L"循环录音" || key == L"循环输入" || key == L"切换录音" || key == L"cycle input")
        return Kind::CycleInput;
    isKind = false;
    return Kind::Device;
}

// [cycle-output], [cycle output], [循环输出], [循环录音] ...
bool ParseSection(const std::wstring& name, bool& capture, bool& ok) {
    std::wstring key = Lower(Trim(name));
    for (auto& c : key)
        if (c == L'-' || c == L'_') c = L' ';
    ok = true;
    if (key == L"cycle output" || key == L"循环输出" || key == L"录制" || key == L"输出") {
        capture = false;
        return true;
    }
    if (key == L"cycle input" || key == L"循环录音" || key == L"循环输入" || key == L"录音" || key == L"输入") {
        capture = true;
        return true;
    }
    ok = false;
    return false;
}

std::wstring ExeDirectory() {
    wchar_t path[MAX_PATH * 2]{};
    DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    std::wstring exe(path, length);
    size_t slash = exe.find_last_of(L'\\');
    return slash == std::wstring::npos ? L"." : exe.substr(0, slash);
}

// Portable install: a "portable.txt" next to the exe keeps bindings.txt there too, for a USB stick.
bool PortableMode() {
    static int cached = -1;
    if (cached < 0) {
        std::wstring marker = ExeDirectory() + L"\\portable.txt";
        cached = GetFileAttributesW(marker.c_str()) != INVALID_FILE_ATTRIBUTES;
    }
    return cached == 1;
}

std::wstring EnvText(const wchar_t* name) {
    wchar_t buffer[MAX_PATH * 2]{};
    DWORD length = GetEnvironmentVariableW(name, buffer, ARRAYSIZE(buffer));
    return (length > 0 && length < ARRAYSIZE(buffer)) ? std::wstring(buffer) : std::wstring();
}

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    std::wstring result;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)) && path) result = path;
    if (path) CoTaskMemFree(path);
    return result;
}

bool Exists(const std::wstring& file) {
    return GetFileAttributesW(file.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool WritableDirectory(const std::wstring& dir) {
    if (dir.empty()) return false;
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    std::wstring probe = dir + L"\\.audio-switch-probe";
    HANDLE file =
        CreateFileW(probe.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    CloseHandle(file);
    DeleteFileW(probe.c_str());
    return true;
}

// Where the config may live, best first: the profile, then the same thing on the local profile, then next to
// the exe, then the temp folder. A locked-down (low integrity, sandboxed) launch can write none of the first
// two, and would otherwise lose every setting on exit.
std::vector<std::wstring> Candidates() {
    std::vector<std::wstring> dirs;
    std::wstring override = EnvText(L"AUDIOSWITCH_CONFIG_DIR");
    if (!override.empty()) return {override};
    if (PortableMode()) return {ExeDirectory()};

    auto add = [&](const std::wstring& dir) {
        if (dir.empty()) return;
        for (const auto& existing : dirs)
            if (existing.size() == dir.size() && _wcsicmp(existing.c_str(), dir.c_str()) == 0) return;
        dirs.push_back(dir);
    };
    add(KnownFolder(FOLDERID_RoamingAppData) + L"\\AudioSwitch");
    add(KnownFolder(FOLDERID_LocalAppData) + L"\\AudioSwitch");
    add(ExeDirectory());
    add(EnvText(L"TEMP") + L"\\AudioSwitch");
    return dirs;
}

std::wstring ResolveDirectory() {
    std::vector<std::wstring> dirs = Candidates();
    // A writable place always wins over a leftover file: otherwise one run under a different permission
    // level would pin the config to the exe folder forever. Load() migrates whatever it finds there.
    for (const auto& dir : dirs)
        if (WritableDirectory(dir)) return dir;
    for (const auto& dir : dirs)
        if (Exists(dir + L"\\bindings.txt")) return dir;
    return dirs.empty() ? L"." : dirs.front();
}

// A config that lives somewhere else: left over from an earlier version, a portable copy, or a run at a
// different permission level. Read once, then written to the active location.
std::wstring OtherConfig(const std::wstring& active) {
    for (const auto& dir : Candidates()) {
        if (_wcsicmp(dir.c_str(), active.c_str()) == 0) continue;
        std::wstring file = dir + L"\\bindings.txt";
        if (Exists(file)) return file;
    }
    return L"";
}

}  // namespace

std::wstring Directory() {
    static const std::wstring cached = ResolveDirectory();
    return cached;
}

std::wstring FilePath() { return Directory() + L"\\bindings.txt"; }

std::vector<Location> Probe() {
    std::vector<Location> list;
    for (const auto& dir : Candidates()) {
        Location location;
        location.dir = dir;
        location.hasFile = Exists(dir + L"\\bindings.txt");
        location.writable = WritableDirectory(dir);
        location.active = _wcsicmp(dir.c_str(), Directory().c_str()) == 0;
        list.push_back(location);
    }
    return list;
}

bool Load(Config& out, bool& missing, std::vector<std::wstring>& errors) {
    out = Config();
    errors.clear();
    bool ok = false;
    bool migrated = false;
    std::wstring text = ReadAll(FilePath(), ok);
    missing = !ok;
    if (missing) {
        std::wstring other = OtherConfig(Directory());
        if (!other.empty()) {
            text = ReadAll(other, ok);
            missing = !ok;
            migrated = ok;
        }
    }
    if (missing) return true;

    bool inSection = false, sectionCapture = false;
    int lineNo = 0;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        std::wstring line = text.substr(start, end == std::wstring::npos ? std::wstring::npos : end - start);
        start = (end == std::wstring::npos) ? text.size() + 1 : end + 1;
        lineNo++;

        std::wstring trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == L'#') continue;

        if (trimmed[0] == L'[') {
            size_t close = trimmed.find(L']');
            if (close == std::wstring::npos) {
                errors.push_back(L"第 " + std::to_wstring(lineNo) + L" 行：方括号没有配对");
                continue;
            }
            bool good = false, capture = false;
            ParseSection(trimmed.substr(1, close - 1), capture, good);
            if (!good) {
                errors.push_back(L"第 " + std::to_wstring(lineNo) + L" 行：不认识的段 [" +
                                 trimmed.substr(1, close - 1) + L"]");
                inSection = false;
                continue;
            }
            inSection = true;
            sectionCapture = capture;
            continue;
        }

        std::wstring body = StripComment(trimmed);
        if (body.empty()) continue;

        if (inSection) {
            (sectionCapture ? out.cycleInput : out.cycleOutput).push_back(body);
            continue;
        }

        size_t eq = body.find(L'=');
        if (eq == std::wstring::npos) {
            errors.push_back(L"第 " + std::to_wstring(lineNo) + L" 行：缺少等号，写成 \"Ctrl+Alt+1 = 设备名\"");
            continue;
        }
        std::wstring lhs = Trim(body.substr(0, eq));
        std::wstring rhs = Trim(body.substr(eq + 1));
        if (rhs.empty()) {
            errors.push_back(L"第 " + std::to_wstring(lineNo) + L" 行：等号后面是空的");
            continue;
        }
        hotkeys::Combo combo;
        if (!hotkeys::ParseCombo(lhs, combo)) {
            errors.push_back(L"第 " + std::to_wstring(lineNo) + L" 行：不认识的按键 \"" + lhs + L"\"");
            continue;
        }
        bool duplicate = false;
        for (auto& b : out.bindings) {
            if (b.combo == combo) {
                errors.push_back(L"第 " + std::to_wstring(lineNo) + L" 行：" + hotkeys::ComboText(combo) +
                                 L" 已经在第 " + std::to_wstring(b.line) + L" 行用过");
                duplicate = true;
                break;
            }
        }
        if (duplicate) continue;

        bool isKind = false;
        Kind kind = ParseKind(rhs, isKind);
        Binding b;
        b.combo = combo;
        b.line = lineNo;
        if (isKind) {
            b.kind = kind;
        } else {
            b.kind = Kind::Device;
            b.device = rhs;
        }
        out.bindings.push_back(b);
    }
    if (migrated) Save(out);  // move the settings to the writable location, keeping the old copy for now
    return true;
}

std::wstring Text(const Config& config) {
    std::wstring out;
    auto line = [&](const std::wstring& s) { out += s + L"\r\n"; };
    line(L"# AudioSwitch 快捷键配置");
    line(L"#");
    line(L"# 格式：快捷键 = 目标");
    line(L"#   目标写设备名，就是「按一下切到这个设备」；也可以写下面四个关键字：");
    line(L"#     麦克风静音   扬声器静音   循环输出   循环录音");
    line(L"#   设备名不用写全，写括号里的部分也行，比如 Dawn Pro。");
    line(L"#");
    line(L"# 循环输出 / 循环录音 的按键会按 [循环输出] [循环录音] 两段里列的顺序走，");
    line(L"# 没插的设备自动跳过；列表里少于两个可用设备时会提示。");
    line(L"#");
    line(L"# 改完保存，在托盘图标菜单里点「重新加载配置」。");
    line(L"");
    for (const Binding& b : config.bindings) {
        std::wstring rhs;
        switch (b.kind) {
            case Kind::Device: rhs = b.device; break;
            case Kind::MicMute: rhs = L"麦克风静音"; break;
            case Kind::SpeakerMute: rhs = L"扬声器静音"; break;
            case Kind::CycleOutput: rhs = L"循环输出"; break;
            case Kind::CycleInput: rhs = L"循环录音"; break;
        }
        line(hotkeys::ComboText(b.combo) + L" = " + rhs);
    }
    line(L"");
    line(L"[循环输出]");
    for (const std::wstring& name : config.cycleOutput) line(name);
    line(L"");
    line(L"[循环录音]");
    for (const std::wstring& name : config.cycleInput) line(name);
    return out;
}

bool Save(const Config& config) {
    std::wstring dir = Directory();
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    g_lastWriteError = 0;
    return WriteAll(FilePath(), Text(config));
}

int LastWriteError() { return g_lastWriteError; }

}  // namespace cfg
