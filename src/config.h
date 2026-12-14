#pragma once
// The hotkey file: %APPDATA%\AudioSwitch\bindings.txt, one "key = target" line per shortcut, plus two
// [cycle] sections listing the devices a cycle key goes through. Text on purpose: the file is readable,
// editable in Notepad, and survives versions of the app without a settings migration.
#include <string>
#include <vector>

#include "hotkey_model.h"

namespace cfg {

enum class Kind { Device, MicMute, SpeakerMute, CycleOutput, CycleInput };

struct Binding {
    hotkeys::Combo combo;
    Kind kind = Kind::Device;
    std::wstring device;  // friendly name as written in the file (Device and cycle entries)
    int line = 0;         // where it came from, for error messages
};

struct Config {
    std::vector<Binding> bindings;
    std::vector<std::wstring> cycleOutput;  // friendly names, in cycle order
    std::vector<std::wstring> cycleInput;
};

std::wstring Directory();
std::wstring FilePath();

// One place the config could live, and whether it can be used.
struct Location {
    std::wstring dir;
    bool writable = false;
    bool hasFile = false;
    bool active = false;  // the one Directory() picked
};
std::vector<Location> Probe();

// Reads FilePath(). Missing file is not an error: `out` comes back empty and `missing` is true.
bool Load(Config& out, bool& missing, std::vector<std::wstring>& errors);

// Writes FilePath(), creating the directory. The text is UTF-8 with CRLF, so Notepad shows it as intended.
bool Save(const Config& config);

// Win32 error from the last failed Save (0 when the last Save worked), for the message in the problems box.
int LastWriteError();

// The file as text, for Save and for the first-run file.
std::wstring Text(const Config& config);

}  // namespace cfg
