#include "settings.h"

#include <windows.h>

namespace settings {
namespace {

constexpr wchar_t kKey[] = L"Software\\AudioSwitch";
constexpr wchar_t kSwitchValue[] = L"ShowSwitchOsd";
constexpr wchar_t kErrorValue[] = L"ShowErrorOsd";
constexpr wchar_t kFullscreenValue[] = L"ShowOsdInFullscreen";
constexpr wchar_t kCloseActionValue[] = L"CloseAction";

bool ReadBool(const wchar_t* name, bool fallback) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return fallback;
    DWORD value = 0, size = sizeof(value), type = 0;
    bool found = RegQueryValueExW(key, name, nullptr, &type, (BYTE*)&value, &size) == ERROR_SUCCESS &&
                 type == REG_DWORD;
    RegCloseKey(key);
    return found ? value != 0 : fallback;
}

void WriteBool(const wchar_t* name, bool value) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return;
    DWORD data = value ? 1 : 0;
    RegSetValueExW(key, name, 0, REG_DWORD, (const BYTE*)&data, sizeof(data));
    RegCloseKey(key);
}

int g_switch = -1;
int g_error = -1;
int g_fullscreen = -1;

int Cached(int& slot, const wchar_t* name, bool fallback) {
    if (slot < 0) slot = ReadBool(name, fallback) ? 1 : 0;
    return slot;
}

}  // namespace

bool ShowSwitchOsd() { return Cached(g_switch, kSwitchValue, true) == 1; }

void SetShowSwitchOsd(bool value) {
    g_switch = value ? 1 : 0;
    WriteBool(kSwitchValue, value);
}

bool ShowErrorOsd() { return Cached(g_error, kErrorValue, true) == 1; }

void SetShowErrorOsd(bool value) {
    g_error = value ? 1 : 0;
    WriteBool(kErrorValue, value);
}

bool ShowInFullscreen() { return Cached(g_fullscreen, kFullscreenValue, false) == 1; }

void SetShowInFullscreen(bool value) {
    g_fullscreen = value ? 1 : 0;
    WriteBool(kFullscreenValue, value);
}

CloseAction CloseWindowAction() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return CloseAction::Ask;
    DWORD value = 0, size = sizeof(value), type = 0;
    bool found = RegQueryValueExW(key, kCloseActionValue, nullptr, &type, (BYTE*)&value, &size) == ERROR_SUCCESS &&
                 type == REG_DWORD;
    RegCloseKey(key);
    if (!found || value > 2) return CloseAction::Ask;
    return (CloseAction)value;
}

void SetCloseWindowAction(CloseAction action) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) != ERROR_SUCCESS)
        return;
    DWORD data = (DWORD)action;
    RegSetValueExW(key, kCloseActionValue, 0, REG_DWORD, (const BYTE*)&data, sizeof(data));
    RegCloseKey(key);
}

}  // namespace settings
