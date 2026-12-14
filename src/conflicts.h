#pragma once
// Turning "this hotkey could not be registered" into something a person can act on.
//
// Windows deliberately does not say who owns a registered hotkey: RegisterHotKey only fails with
// ERROR_HOTKEY_ALREADY_REGISTERED, and no API reports the owner (see the Stack Overflow thread this was
// checked against). So the best a program can do is a good guess: if the combination is a documented
// Windows shortcut, say which one; if it belongs to one of the overlay tools that grab keys system-wide,
// check whether that tool is running. When neither fits, say so honestly and offer a key that is free.
#include <windows.h>

#include <string>
#include <vector>

#include "hotkey_model.h"

namespace conflicts {

// Ready-to-show lines explaining why `combo` is taken, without the combo text itself.
std::vector<std::wstring> Explain(const hotkeys::Combo& combo);

// A combination with the same modifiers that can be registered right now; "" when none was found.
std::wstring Suggest(HWND owner, const hotkeys::Combo& combo);

// One paragraph for the problems box: the key, why it is taken, what to use instead.
std::wstring Describe(HWND owner, const hotkeys::Combo& combo);

}  // namespace conflicts
