// Checks fullscreen::InFront() on the real desktop, and again behind a fake full-monitor window, which is
// what a borderless fullscreen game looks like to the check.
#include <windows.h>
#include <shellapi.h>

#include <cstdio>

#include "../src/fullscreen.h"

namespace {

LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) { return DefWindowProcW(hwnd, msg, wParam, lParam); }

}  // namespace

int wmain() {
    SetConsoleOutputCP(CP_UTF8);
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    HRESULT hr = SHQueryUserNotificationState(&state);
    printf("SHQueryUserNotificationState -> hr=0x%08lX state=%d\n", (unsigned long)hr, (int)state);
    printf("InFront() on the desktop: %d (expect 0)\n", (int)fullscreen::InFront());

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = Proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"FakeFullscreen";
    RegisterClassExW(&wc);

    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &info);
    HWND hwnd = CreateWindowExW(WS_EX_TOPMOST, L"FakeFullscreen", L"fake game", WS_POPUP,
                                info.rcMonitor.left, info.rcMonitor.top,
                                info.rcMonitor.right - info.rcMonitor.left,
                                info.rcMonitor.bottom - info.rcMonitor.top, nullptr, nullptr, wc.hInstance,
                                nullptr);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    Sleep(300);
    printf("InFront() with a full-monitor window in front: %d (expect 1)\n", (int)fullscreen::InFront());

    // A maximized window (work area, taskbar not covered) must not count.
    ShowWindow(hwnd, SW_HIDE);
    SetWindowPos(hwnd, HWND_TOP, info.rcWork.left, info.rcWork.top, info.rcWork.right - info.rcWork.left,
                 info.rcWork.bottom - info.rcWork.top, SWP_SHOWWINDOW);
    SetForegroundWindow(hwnd);
    Sleep(300);
    printf("InFront() with a work-area window in front: %d (expect 0)\n", (int)fullscreen::InFront());

    DestroyWindow(hwnd);
    return 0;
}
