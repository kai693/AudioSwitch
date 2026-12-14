#pragma once
// "Is something fullscreen in front right now?" — asked before every on-screen card, so a game in exclusive
// fullscreen never gets a notification drawn over it (and never pays for one appearing).
#include <windows.h>

namespace fullscreen {

// True when the foreground window covers a whole monitor, or when the shell says a fullscreen app or a
// presentation is running (SHQueryUserNotificationState, the call Windows provides for exactly this).
bool InFront();

}  // namespace fullscreen
