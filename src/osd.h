#pragma once
// The on-screen display: a rounded, dark card in the top middle of the monitor that fades in, holds for a
// moment and fades out. Shown after every device switch so the change is visible in full-screen games and
// meetings, where the taskbar notification would be hidden.
#include <windows.h>

#include <string>

namespace osd {

// Shows (or restyles while already visible) the card on the monitor of the foreground window.
// `caption` is the small grey line ("输出设备"), `text` the large one (the device name).
// `warning` paints the accent bar orange, for "that device is not connected" and friends.
void Show(const std::wstring& caption, const std::wstring& text, bool warning = false);

// Hides the card immediately.
void Hide();

bool Visible();

}  // namespace osd
