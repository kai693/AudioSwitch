#include "conflicts.h"

#include <tlhelp32.h>

#include <algorithm>

namespace conflicts {
namespace {

std::wstring Lower(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towlower(c);
    return s;
}

// Process image names of the tools the hotkey catalog knows about, keyed by the catalog's "where" text.
const std::vector<std::pair<const wchar_t*, std::vector<const wchar_t*>>>& ProcessMap() {
    static const std::vector<std::pair<const wchar_t*, std::vector<const wchar_t*>>> map = {
        {L"PowerToys", {L"powertoys.exe", L"powertoys.awake.exe", L"powertoys.run.exe", L"powertoys.fancyzones.exe"}},
        {L"NVIDIA overlay", {L"nvcontainer.exe", L"nvidia share.exe", L"nvsphelper64.exe", L"nvidia overlay.exe"}},
        {L"NVIDIA, AMD", {L"nvcontainer.exe", L"nvidia share.exe", L"radeonsoftware.exe", L"amdrsserv.exe"}},
        {L"AMD Software", {L"radeonsoftware.exe", L"amdrsserv.exe", L"amdow.exe"}},
        {L"Xbox Game Bar", {L"gamebar.exe", L"gamebarftserver.exe"}},
        {L"Discord", {L"discord.exe"}},
        {L"Steam", {L"steam.exe", L"steamwebhelper.exe"}},
        {L"Teams", {L"ms-teams.exe", L"teams.exe"}},
        {L"Zoom", {L"zoom.exe"}},
    };
    return map;
}

std::vector<std::wstring> RunningProcesses() {
    std::vector<std::wstring> names;
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return names;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            names.push_back(Lower(entry.szExeFile));
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return names;
}

bool AnyRunning(const std::vector<std::wstring>& running, const std::vector<const wchar_t*>& exes,
                std::wstring& which) {
    for (const wchar_t* exe : exes) {
        std::wstring wanted = Lower(exe);
        if (std::find(running.begin(), running.end(), wanted) != running.end()) {
            which = exe;
            return true;
        }
    }
    return false;
}

}  // namespace

std::vector<std::wstring> Explain(const hotkeys::Combo& combo) {
    std::vector<std::wstring> lines;
    std::vector<const hotkeys::KnownShortcut*> known = hotkeys::Lookup(combo);
    std::vector<std::wstring> running;  // filled on first use, the snapshot is not cheap
    bool haveRunning = false;

    for (const hotkeys::KnownShortcut* k : known) {
        if (!k->global) continue;  // only system-wide registrations can make RegisterHotKey fail
        if (k->where == L"Windows") {
            lines.push_back(L"这是 Windows 自带的快捷键：「" + k->what + L"」");
            return lines;
        }
        if (!haveRunning) {
            running = RunningProcesses();
            haveRunning = true;
        }
        for (const auto& entry : ProcessMap()) {
            if (k->where.find(entry.first) == std::wstring::npos) continue;
            std::wstring exe;
            if (AnyRunning(running, entry.second, exe)) {
                lines.push_back(L"很可能被「" + k->where + L"」占用（" + exe + L" 正在运行，「" + k->what +
                                L"」）");
            } else {
                lines.push_back(L"这类键常被「" + k->where + L"」占用（现在没检测到它，可能是别的程序）");
            }
        }
    }

    if (lines.empty()) {
        lines.push_back(L"被某个正在运行的程序占用了。Windows 只告诉我们「已被注册」，不提供查询占用者的"
                        L"接口，所以这里没法指名道姓。");
        lines.push_back(L"线索：刚刚装过/开着的托盘软件最可疑；关掉它再点「重新加载配置」试试。");
    }
    return lines;
}

std::wstring Suggest(HWND owner, const hotkeys::Combo& combo) {
    if (!owner) return L"";
    std::vector<unsigned> keys;
    for (unsigned c = '0'; c <= '9'; c++) keys.push_back(c);
    for (unsigned c = 'A'; c <= 'Z'; c++) keys.push_back(c);
    for (unsigned c = VK_F1; c <= VK_F12; c++) keys.push_back(c);

    for (unsigned key : keys) {
        if (key == combo.vk) continue;
        hotkeys::Combo candidate{combo.mods, key};
        if (RegisterHotKey(owner, 0x7FFE, candidate.mods | MOD_NOREPEAT, candidate.vk)) {
            UnregisterHotKey(owner, 0x7FFE);
            return hotkeys::ComboText(candidate);
        }
    }
    return L"";
}

std::wstring Describe(HWND owner, const hotkeys::Combo& combo) {
    std::wstring text = hotkeys::ComboText(combo) + L"\r\n";
    for (const auto& line : Explain(combo)) text += L"    · " + line + L"\r\n";
    std::wstring suggestion = Suggest(owner, combo);
    if (!suggestion.empty())
        text += L"    · 建议改用 " + suggestion + L"（刚试过，当前空闲；改配置里那一行就行）\r\n";
    else
        text += L"    · 换个组合吧，比如 " + hotkeys::ComboText(hotkeys::Combo{combo.mods, '7'}) +
                L" 之类没用到的键\r\n";
    return text;
}

}  // namespace conflicts
