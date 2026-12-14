// Prints what AudioSwitch would say about a few taken combinations, so the wording can be checked without
// the GUI. Writes UTF-8 to build\conflict-report.txt (a console would garble the Chinese).
#include <windows.h>

#include <cstdio>
#include <string>

#include "../src/conflicts.h"

namespace {

void WriteUtf8(HANDLE file, const std::wstring& text) {
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string utf8((size_t)(bytes > 0 ? bytes : 0), '\0');
    if (bytes > 0) WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &utf8[0], bytes, nullptr, nullptr);
    DWORD written = 0;
    WriteFile(file, utf8.data(), (DWORD)utf8.size(), &written, nullptr);
}

}  // namespace

int wmain() {
    HANDLE file = CreateFileW(L"build\\conflict-report.txt", GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return 1;

    const wchar_t* combos[] = {L"Win+L", L"Win+Shift+S", L"Alt+Z", L"Win+Alt+R", L"Ctrl+Alt+Q"};
    for (const wchar_t* text : combos) {
        hotkeys::Combo combo;
        if (!hotkeys::ParseCombo(text, combo)) continue;
        WriteUtf8(file, std::wstring(L"--- ") + text + L" ---\r\n");
        for (const auto& line : conflicts::Explain(combo))
            WriteUtf8(file, L"  · " + line + L"\r\n");
    }
    CloseHandle(file);
    return 0;
}
