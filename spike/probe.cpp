// Console probe for the config layer: which locations are writable on this machine, which one is used, and
// whether a config found elsewhere gets migrated there.
#include <windows.h>

#include <cstdio>
#include <string>

#include "../src/config.h"

int wmain() {
    SetConsoleOutputCP(CP_UTF8);
    wprintf(L"active file: %ls\n\n", cfg::FilePath().c_str());
    for (const auto& location : cfg::Probe()) {
        wprintf(L"%ls %-70ls writable=%d hasFile=%d\n", location.active ? L"->" : L"  ", location.dir.c_str(),
                (int)location.writable, (int)location.hasFile);
    }

    bool missing = true;
    std::vector<std::wstring> errors;
    cfg::Config config;
    cfg::Load(config, missing, errors);
    wprintf(L"\nLoad: missing=%d bindings=%zu errors=%zu\n", (int)missing, config.bindings.size(), errors.size());
    for (const auto& binding : config.bindings)
        wprintf(L"  %ls -> kind=%d\n", hotkeys::ComboText(binding.combo).c_str(), (int)binding.kind);
    for (const auto& error : errors) wprintf(L"  error: %ls\n", error.c_str());
    return 0;
}
