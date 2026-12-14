#pragma once
// The settings window: the device list from the mockup, drawn by hand in the same dark language as the OSD.
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "audio_mute.h"
#include "config.h"

namespace settingsui {

struct Callbacks {
    // "保存并生效": write bindings.txt, register the new hotkeys, refresh the tray.
    std::function<void(const cfg::Config&)> apply;
    // "关闭应用" in the close prompt.
    std::function<void()> quit;
    // Around a key capture the global hotkeys are unregistered, so the combination being recorded can be
    // pressed even when it is the one currently in use.
    std::function<void(bool)> suspendHotkeys;
};

// Shows the window, or brings it to the front when it is already open.
void Open(HWND owner, const std::vector<audio_mute::Device>& devices, const cfg::Config& config,
          const std::wstring& defaultRenderId, const std::wstring& defaultCaptureId, const Callbacks& callbacks);

bool IsOpen();

}  // namespace settingsui
