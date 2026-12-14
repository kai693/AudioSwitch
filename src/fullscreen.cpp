#include "fullscreen.h"

#include <shellapi.h>

namespace fullscreen {

bool InFront() {
    // The documented answer first: this is what Windows itself consults before showing a toast. QUNS_BUSY
    // is deliberately left out — it also comes back for presentation settings and is too fuzzy to trust on
    // its own, while the window test below is precise.
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&state))) {
        if (state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_PRESENTATION_MODE) return true;
    }

    // Fallback for borderless fullscreen games, which the state above reports as a normal app: the
    // foreground window covers the monitor's *full* rectangle, taskbar included. A maximized window only
    // covers the work area, so it does not count.
    HWND foreground = GetForegroundWindow();
    if (!foreground) return false;
    wchar_t cls[64]{};
    GetClassNameW(foreground, cls, ARRAYSIZE(cls));
    if (lstrcmpiW(cls, L"Progman") == 0 || lstrcmpiW(cls, L"WorkerW") == 0 ||
        lstrcmpiW(cls, L"Shell_TrayWnd") == 0 || lstrcmpiW(cls, L"Shell_SecondaryTrayWnd") == 0)
        return false;

    RECT window{};
    if (!GetWindowRect(foreground, &window)) return false;

    HMONITOR monitor = MonitorFromWindow(foreground, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return false;
    const RECT& area = info.rcMonitor;
    return window.left <= area.left && window.top <= area.top && window.right >= area.right &&
           window.bottom >= area.bottom;
}

}  // namespace fullscreen
