// M0 spike for AudioSwitch: proves that the vendored Core Audio layer can list every endpoint on this
// machine and that IPolicyConfig::SetDefaultEndpoint really moves the Windows default device.
//
//   spike.exe                    list the active endpoints, the defaults marked
//   spike.exe set <index>        make endpoint <index> the default for its own direction
//   spike.exe toggle <a> <b>     flip between two endpoint indices (the switch scenario)
//
// Console only, no windows, no hotkeys: if this reports the readback matching, the rest of the app is UI.
#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <string>
#include <vector>

#include "../src/audio_mute.h"

namespace {

// stdout as UTF-8 through WriteFile: wprintf gives up on a redirected pipe as soon as a CJK name appears.
void Out(const std::wstring& s) {
    if (s.empty()) return;
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string bytes((size_t)(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &bytes[0], n, nullptr, nullptr);
    DWORD written = 0;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), bytes.data(), (DWORD)bytes.size(), &written, nullptr);
}

std::wstring Printf(const wchar_t* fmt, ...) {
    wchar_t buf[2048];
    va_list args;
    va_start(args, fmt);
    int n = _vsnwprintf_s(buf, _countof(buf), _TRUNCATE, fmt, args);
    va_end(args);
    return n > 0 ? std::wstring(buf, (size_t)n) : std::wstring();
}

const wchar_t* FlowText(bool capture) { return capture ? L"Capture" : L"Render"; }

std::wstring Tail(const std::wstring& s, size_t n) {
    return s.size() <= n ? s : s.substr(s.size() - n);
}

int List() {
    std::vector<audio_mute::Device> devices = audio_mute::ListDevices();
    if (devices.empty()) {
        Out(L"No active endpoints. Is the audio service running?\n");
        return 1;
    }
    std::wstring renderDefault = audio_mute::DefaultId(audio_mute::Flow::Render);
    std::wstring captureDefault = audio_mute::DefaultId(audio_mute::Flow::Capture);

    Out(Printf(L"%-3s %-7s %-2s %s\n", L"#", L"Flow", L"", L"Endpoint"));
    for (size_t i = 0; i < devices.size(); i++) {
        const audio_mute::Device& d = devices[i];
        bool isDefault = d.id == (d.capture ? captureDefault : renderDefault);
        Out(Printf(L"%-3zu %-7s %-2s %s  [%s]\n", i, FlowText(d.capture), isDefault ? L"*" : L"", d.name.c_str(),
                   Tail(d.id, 12).c_str()));
    }
    Out(Printf(L"\n%zu endpoints, %d default(s) marked *.\n", devices.size(),
               (int)(!renderDefault.empty() + !captureDefault.empty())));
    return 0;
}

int Set(size_t index) {
    std::vector<audio_mute::Device> devices = audio_mute::ListDevices();
    if (index >= devices.size()) {
        Out(Printf(L"No endpoint %zu (there are %zu).\n", index, devices.size()));
        return 1;
    }
    const audio_mute::Device& d = devices[index];
    audio_mute::Flow flow = d.capture ? audio_mute::Flow::Capture : audio_mute::Flow::Render;

    Out(Printf(L"Setting %s default to %s ...\n", FlowText(d.capture), d.name.c_str()));
    if (!audio_mute::SetDefault(d.id)) {
        Out(L"FAILED: SetDefaultEndpoint returned an error for every role.\n");
        return 2;
    }
    std::wstring now = audio_mute::DefaultId(flow);
    if (now != d.id) {
        Out(Printf(L"FAILED: readback still %s\n", audio_mute::DeviceName(now).c_str()));
        return 3;
    }
    Out(Printf(L"OK: %s is now the default %s device (readback matched).\n", d.name.c_str(),
               d.capture ? L"recording" : L"playback"));
    return 0;
}

int Toggle(size_t a, size_t b) {
    std::vector<audio_mute::Device> devices = audio_mute::ListDevices();
    if (a >= devices.size() || b >= devices.size()) {
        Out(L"Indices out of range.\n");
        return 1;
    }
    if (devices[a].capture != devices[b].capture) {
        Out(L"The two endpoints are of different directions.\n");
        return 1;
    }
    const audio_mute::Device& first = devices[a];
    const audio_mute::Device& second = devices[b];
    audio_mute::Flow flow = first.capture ? audio_mute::Flow::Capture : audio_mute::Flow::Render;
    std::wstring current = audio_mute::DefaultId(flow);

    const audio_mute::Device& target = (current == first.id) ? second : first;
    if (!audio_mute::SetDefault(target.id)) {
        Out(Printf(L"FAILED to set %s\n", target.name.c_str()));
        return 2;
    }
    std::wstring now = audio_mute::DefaultId(flow);
    Out(Printf(L"%s -> %s\n", current == first.id ? L"second" : L"first", now == target.id ? L"OK" : L"FAILED"));
    return now == target.id ? 0 : 3;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);
    std::wstring cmd = argc >= 2 ? argv[1] : L"list";
    if (cmd == L"list") return List();
    if (cmd == L"set" && argc >= 3) return Set((size_t)_wtoi64(argv[2]));
    if (cmd == L"toggle" && argc >= 4) return Toggle((size_t)_wtoi64(argv[2]), (size_t)_wtoi64(argv[3]));
    Out(L"usage: spike [list | set <index> | toggle <a> <b>]\n");
    return 1;
}
