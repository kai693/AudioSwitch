#pragma once
// Two on/off switches for the OSD cards. They live in HKCU, not in bindings.txt, so flipping one from the
// tray menu never rewrites (and never loses the comments in) the user's hotkey file.
namespace settings {

bool ShowSwitchOsd();      // the "输出设备 / 扬声器 (…)" card after a switch
void SetShowSwitchOsd(bool value);

bool ShowErrorOsd();       // "未连接", "已被占用", "切换失败" cards
void SetShowErrorOsd(bool value);

// Off by default: while a game or a video is fullscreen, no card is drawn at all (see fullscreen.cpp).
bool ShowInFullscreen();
void SetShowInFullscreen(bool value);

// What the settings window does when it is closed: 0 = ask, 1 = hide to tray, 2 = quit the app.
enum class CloseAction { Ask = 0, Tray = 1, Quit = 2 };
CloseAction CloseWindowAction();
void SetCloseWindowAction(CloseAction action);

}  // namespace settings
