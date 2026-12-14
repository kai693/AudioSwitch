// Does this machine let this process put an icon in the notification area, and what kind of token is it
// running with? Adds a tray icon, asks the shell for its rectangle (Shell_NotifyIconGetRect fails when the
// icon is not there), prints the token facts, then removes the icon again.
#include <windows.h>
#include <shellapi.h>
#include <sddl.h>

#include <cstdio>
#include <string>

namespace {
constexpr UINT kTrayId = 7;
constexpr UINT kTrayMessage = WM_APP + 11;
const wchar_t kClass[] = L"TrayProbeWindow";

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void PrintToken() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        wprintf(L"OpenProcessToken failed (%lu)\n", GetLastError());
        return;
    }
    DWORD size = 0;
    GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &size);
    if (size) {
        TOKEN_MANDATORY_LABEL* label = (TOKEN_MANDATORY_LABEL*)HeapAlloc(GetProcessHeap(), 0, size);
        if (GetTokenInformation(token, TokenIntegrityLevel, label, size, &size)) {
            DWORD* sub = GetSidSubAuthority((PSID)label->Label.Sid, (DWORD)(*GetSidSubAuthorityCount(label->Label.Sid) - 1));
            wprintf(L"integrity level: 0x%lX%s\n", sub ? *sub : 0,
                    sub && *sub >= 0x3000 ? L" (high)" : sub && *sub >= 0x2000 ? L" (medium)" : L" (low)");
        }
        HeapFree(GetProcessHeap(), 0, label);
    }
    wprintf(L"IsTokenRestricted: %d\n", (int)IsTokenRestricted(token));

    size = 0;
    GetTokenInformation(token, TokenRestrictedSids, nullptr, 0, &size);
    if (size) {
        TOKEN_GROUPS* groups = (TOKEN_GROUPS*)HeapAlloc(GetProcessHeap(), 0, size);
        if (GetTokenInformation(token, TokenRestrictedSids, groups, size, &size)) {
            wprintf(L"restricted SID groups: %lu\n", groups->GroupCount);
            for (DWORD i = 0; i < groups->GroupCount; i++) {
                LPWSTR text = nullptr;
                if (ConvertSidToStringSidW(groups->Groups[i].Sid, &text)) {
                    wprintf(L"  %s\n", text);
                    LocalFree(text);
                }
            }
        }
        HeapFree(GetProcessHeap(), 0, groups);
    }
    CloseHandle(token);
}
}  // namespace

int wmain() {
    SetConsoleOutputCP(CP_UTF8);
    PrintToken();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = Proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, kClass, L"probe", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = kTrayId;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = kTrayMessage;
    nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    lstrcpynW(nid.szTip, L"AudioSwitch tray probe", ARRAYSIZE(nid.szTip));
    BOOL added = Shell_NotifyIconW(NIM_ADD, &nid);
    wprintf(L"Shell_NotifyIcon(NIM_ADD) -> %d (GetLastError %lu)\n", added, GetLastError());

    NOTIFYICONIDENTIFIER id{};
    id.cbSize = sizeof(id);
    id.hWnd = hwnd;
    id.uID = kTrayId;
    RECT rect{};
    HRESULT hr = Shell_NotifyIconGetRect(&id, &rect);
    wprintf(L"Shell_NotifyIconGetRect -> 0x%08lX", (unsigned long)hr);
    if (SUCCEEDED(hr)) wprintf(L", rect (%ld,%ld)-(%ld,%ld)", rect.left, rect.top, rect.right, rect.bottom);
    wprintf(L"\n");

    std::wstring probeFile = L"D:\\AI\\Deepseek Harness\\AudioSwitch\\build\\write-probe.txt";
    HANDLE file = CreateFileW(probeFile.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    wprintf(L"CreateFileW(workspace) -> %s (%lu)\n", file == INVALID_HANDLE_VALUE ? L"FAILED" : L"ok", GetLastError());
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);

    std::wstring roam = L"C:\\Users\\songk\\AppData\\Roaming\\AudioSwitch\\write-probe.txt";
    file = CreateFileW(roam.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    wprintf(L"CreateFileW(roaming)   -> %s (%lu)\n", file == INVALID_HANDLE_VALUE ? L"FAILED" : L"ok", GetLastError());
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);

    Shell_NotifyIconW(NIM_DELETE, &nid);
    DestroyWindow(hwnd);
    return SUCCEEDED(hr) ? 0 : 1;
}
