#include "settings_window.h"

#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>

#include "conflicts.h"
#include "hotkey_model.h"
#include "osd.h"
#include "settings.h"

namespace settingsui {
namespace {

// ---- palette (same as the OSD card) ---------------------------------------------------------------
const COLORREF kBg = RGB(32, 32, 32);
const COLORREF kHover = RGB(52, 52, 52);
const COLORREF kLine = RGB(58, 58, 58);
const COLORREF kText = RGB(242, 242, 242);
const COLORREF kDim = RGB(168, 168, 168);
const COLORREF kFaint = RGB(128, 128, 128);
const COLORREF kAccent = RGB(76, 194, 255);
const COLORREF kDanger = RGB(255, 107, 107);
const COLORREF kChip = RGB(58, 58, 58);
const COLORREF kChipEdge = RGB(74, 74, 74);
const COLORREF kField = RGB(43, 43, 43);

constexpr int kClientW = 900;
constexpr int kClientH = 680;
constexpr wchar_t kClass[] = L"AudioSwitchSettings";

enum class Kind {
    None,
    Row,
    Chip,          // index >= 0: device row, index == -1: the cycle hotkey
    Cycle,         // membership checkbox of a device row
    HintSwitch,
    HintError,
    HintFullscreen,
    CloseAsk,
    CloseTray,
    CloseQuit,
    Apply,
    CloseButton,
};

struct Hit {
    RECT rc{};
    Kind kind = Kind::None;
    int index = -1;
};

struct State {
    HWND hwnd = nullptr;
    HDC mem = nullptr;
    HBITMAP memBitmap = nullptr;
    int width = 0;
    int height = 0;
    int dpi = 96;
    std::vector<audio_mute::Device> devices;
    cfg::Config config;
    std::wstring defaultRender;
    std::wstring defaultCapture;
    Callbacks callbacks;

    bool dirty = false;
    int capturing = -1;  // -1 idle, -2 cycle key, otherwise device row index
    std::wstring captureError;
    int hover = -1;
    std::vector<Hit> hits;

    HFONT fTitle = nullptr;
    HFONT fSub = nullptr;
    HFONT fSection = nullptr;
    HFONT fRow = nullptr;
    HFONT fChip = nullptr;
    HFONT fButton = nullptr;
    HFONT fSmall = nullptr;

    int Px(int value) const { return MulDiv(value, dpi, 96); }
};

State* g_state = nullptr;

// Opt-in trace (AUDIOSWITCH_DEBUG=1) into %TEMP%\audioswitch-ui.log: what a click hit, and what the window
// decided to do about it. Kept out of the way of a normal run.
void Trace(const std::wstring& line) {
    static int enabled = -1;
    if (enabled < 0) {
        wchar_t value[8]{};
        DWORD length = GetEnvironmentVariableW(L"AUDIOSWITCH_DEBUG", value, ARRAYSIZE(value));
        enabled = (length > 0 && value[0] == L'1') ? 1 : 0;
    }
    if (!enabled) return;
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    std::wstring path = module;
    size_t slash = path.find_last_of(L'\\');
    path = (slash == std::wstring::npos ? std::wstring(L".") : path.substr(0, slash)) + L"\\ui-trace.log";
    std::string utf8;
    int bytes = WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), nullptr, 0, nullptr, nullptr);
    utf8.resize((size_t)(bytes > 0 ? bytes : 0));
    if (bytes > 0) WideCharToMultiByte(CP_UTF8, 0, line.c_str(), (int)line.size(), &utf8[0], bytes, nullptr, nullptr);
    utf8 += "\r\n";
    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    SetFilePointer(file, 0, nullptr, FILE_END);
    DWORD written = 0;
    WriteFile(file, utf8.data(), (DWORD)utf8.size(), &written, nullptr);
    CloseHandle(file);
}

// ---- small drawing helpers -----------------------------------------------------------------------

void FillRectColor(HDC dc, const RECT& r, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &r, brush);
    DeleteObject(brush);
}

void RoundRectColor(HDC dc, const RECT& r, int radius, COLORREF fill, bool border, COLORREF edge) {
    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = border ? CreatePen(PS_SOLID, 1, edge) : (HPEN)GetStockObject(NULL_PEN);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius, radius);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    if (border) DeleteObject(pen);
}

void DrawTextIn(HDC dc, HFONT font, COLORREF color, const RECT& r, const std::wstring& text, UINT flags) {
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    RECT copy = r;
    DrawTextW(dc, text.c_str(), (int)text.size(), &copy, flags);
    SelectObject(dc, old);
}

int TextWidth(HDC dc, HFONT font, const std::wstring& text) {
    HGDIOBJ old = SelectObject(dc, font);
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), (int)text.size(), &size);
    SelectObject(dc, old);
    return size.cx;
}

void DrawSpeaker(HDC dc, const RECT& box, COLORREF color) {
    int w = box.right - box.left;
    int h = box.bottom - box.top;
    int x = box.left, y = box.top;
    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));

    RECT body{x + w * 4 / 100, y + h * 36 / 100, x + w * 30 / 100, y + h * 64 / 100};
    FillRect(dc, &body, brush);

    POINT cone[4] = {
        {x + w * 28 / 100, y + h * 40 / 100},
        {x + w * 58 / 100, y + h * 20 / 100},
        {x + w * 58 / 100, y + h * 80 / 100},
        {x + w * 28 / 100, y + h * 60 / 100},
    };
    Polygon(dc, cone, 4);

    HPEN pen = CreatePen(PS_SOLID, std::max(1, w / 10), color);
    SelectObject(dc, pen);
    for (int radius : {16, 30}) {
        Arc(dc, x + w * (58 - radius) / 100, y + h * (50 - radius) / 100, x + w * (58 + radius) / 100,
            y + h * (50 + radius) / 100, x + w * 58 / 100, y + h * (50 - radius) / 100,
            x + w * 58 / 100, y + h * (50 + radius) / 100);
    }
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

void DrawMicrophone(HDC dc, const RECT& box, COLORREF color) {
    int w = box.right - box.left;
    int h = box.bottom - box.top;
    int x = box.left, y = box.top;
    HBRUSH brush = CreateSolidBrush(color);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    RoundRect(dc, x + w * 34 / 100, y + h * 12 / 100, x + w * 58 / 100, y + h * 52 / 100, w / 4, w / 4);
    HPEN pen = CreatePen(PS_SOLID, std::max(1, w / 12), color);
    SelectObject(dc, pen);
    Arc(dc, x + w * 20 / 100, y + h * 30 / 100, x + w * 72 / 100, y + h * 68 / 100, x + w * 20 / 100,
        y + h * 49 / 100, x + w * 72 / 100, y + h * 49 / 100);
    MoveToEx(dc, x + w * 46 / 100, y + h * 66 / 100, nullptr);
    LineTo(dc, x + w * 46 / 100, y + h * 84 / 100);
    MoveToEx(dc, x + w * 30 / 100, y + h * 84 / 100, nullptr);
    LineTo(dc, x + w * 62 / 100, y + h * 84 / 100);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);
}

void DrawCheckbox(HDC dc, const RECT& box, bool checked, State& s) {
    if (checked) {
        RoundRectColor(dc, box, s.Px(4), kAccent, false, kAccent);
        HPEN pen = CreatePen(PS_SOLID, std::max(1, s.Px(2)), RGB(20, 30, 40));
        HGDIOBJ old = SelectObject(dc, pen);
        int w = box.right - box.left;
        POINT check[3] = {
            {box.left + w * 26 / 100, box.top + w * 52 / 100},
            {box.left + w * 44 / 100, box.top + w * 70 / 100},
            {box.left + w * 76 / 100, box.top + w * 30 / 100},
        };
        Polyline(dc, check, 3);
        SelectObject(dc, old);
        DeleteObject(pen);
    } else {
        RoundRectColor(dc, box, s.Px(4), kBg, true, RGB(100, 100, 100));
    }
}

void DrawRadio(HDC dc, const RECT& box, bool selected, State& s) {
    int w = box.right - box.left;
    HBRUSH outline = CreateSolidBrush(selected ? kAccent : RGB(100, 100, 100));
    HGDIOBJ oldBrush = SelectObject(dc, outline);
    HPEN pen = CreatePen(PS_SOLID, 1, selected ? kAccent : RGB(100, 100, 100));
    HGDIOBJ oldPen = SelectObject(dc, pen);
    Ellipse(dc, box.left, box.top, box.right, box.bottom);
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(outline);
    DeleteObject(pen);
    if (selected) {
        RECT dot{box.left + w * 30 / 100, box.top + w * 30 / 100, box.left + w * 70 / 100,
                 box.top + w * 70 / 100};
        HBRUSH fill = CreateSolidBrush(kAccent);
        oldBrush = SelectObject(dc, fill);
        oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
        Ellipse(dc, dot.left, dot.top, dot.right, dot.bottom);
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(fill);
    }
}

// ---- model helpers -------------------------------------------------------------------------------

cfg::Binding* FindDeviceBinding(State& s, const std::wstring& device) {
    for (auto& binding : s.config.bindings)
        if (binding.kind == cfg::Kind::Device && binding.device == device) return &binding;
    return nullptr;
}

std::vector<std::wstring>& CycleList(State& s, bool capture) {
    return capture ? s.config.cycleInput : s.config.cycleOutput;
}

bool InCycle(State& s, const std::wstring& device, bool capture) {
    const auto& list = CycleList(s, capture);
    return std::find(list.begin(), list.end(), device) != list.end();
}

cfg::Binding* FindKind(State& s, cfg::Kind kind) {
    for (auto& binding : s.config.bindings)
        if (binding.kind == kind) return &binding;
    return nullptr;
}

void RebuildFonts(State& s) {
    for (HFONT* f : {&s.fTitle, &s.fSub, &s.fSection, &s.fRow, &s.fChip, &s.fButton, &s.fSmall}) {
        if (*f) DeleteObject(*f);
        *f = nullptr;
    }
    auto make = [&](int px, int weight) {
        return CreateFontW(-s.Px(px), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                           CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    };
    s.fTitle = make(20, FW_SEMIBOLD);
    s.fSub = make(12, FW_NORMAL);
    s.fSection = make(13, FW_SEMIBOLD);
    s.fRow = make(13, FW_NORMAL);
    s.fChip = make(11, FW_NORMAL);
    s.fButton = make(12, FW_SEMIBOLD);
    s.fSmall = make(11, FW_NORMAL);
}

// ---- the window itself ---------------------------------------------------------------------------

void AddHit(State& s, RECT rc, Kind kind, int index = -1) { s.hits.push_back({rc, kind, index}); }

const Hit* HitTest(State& s, POINT pt) {
    for (auto it = s.hits.rbegin(); it != s.hits.rend(); ++it) {
        if (PtInRect(&it->rc, pt)) return &*it;
    }
    return nullptr;
}

const wchar_t* KindName(cfg::Kind kind) {
    switch (kind) {
        case cfg::Kind::MicMute: return L"麦克风静音";
        case cfg::Kind::SpeakerMute: return L"扬声器静音";
        case cfg::Kind::CycleOutput: return L"循环输出";
        case cfg::Kind::CycleInput: return L"循环录音";
        case cfg::Kind::Device: break;
    }
    return L"设备";
}

void StartCapture(State& s, int index) {
    s.capturing = index;
    s.captureError.clear();
    if (s.callbacks.suspendHotkeys) s.callbacks.suspendHotkeys(true);
    InvalidateRect(s.hwnd, nullptr, FALSE);
}

void StopCapture(State& s) {
    if (s.capturing == -1) return;
    s.capturing = -1;
    s.captureError.clear();
    if (s.callbacks.suspendHotkeys) s.callbacks.suspendHotkeys(false);
    InvalidateRect(s.hwnd, nullptr, FALSE);
}

void ApplyCapture(State& s, UINT vk) {
    if (s.capturing == -1) return;

    unsigned mods = 0;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= hotkeys::kCtrl;
    if (GetKeyState(VK_MENU) & 0x8000) mods |= hotkeys::kAlt;
    if (GetKeyState(VK_SHIFT) & 0x8000) mods |= hotkeys::kShift;
    if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) mods |= hotkeys::kWin;

    if (vk == VK_ESCAPE) {
        StopCapture(s);
        return;
    }
    if (vk == VK_BACK) {
        // Clear: the device keeps its row but loses the key.
        if (s.capturing >= 0) {
            const auto& device = s.devices[(size_t)s.capturing];
            for (size_t i = 0; i < s.config.bindings.size(); i++) {
                auto& binding = s.config.bindings[i];
                if (binding.kind == cfg::Kind::Device && binding.device == device.name) {
                    s.config.bindings.erase(s.config.bindings.begin() + (ptrdiff_t)i);
                    s.dirty = true;
                    break;
                }
            }
        }
        StopCapture(s);
        return;
    }
    if (vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU || vk == VK_LWIN || vk == VK_RWIN) return;
    if (!mods) {
        s.captureError = L"至少要带一个 Ctrl / Alt / Shift / Win 修饰键";
        InvalidateRect(s.hwnd, nullptr, FALSE);
        return;
    }

    hotkeys::Combo combo{mods, vk};

    // Already used by another line of this config?
    for (const auto& binding : s.config.bindings) {
        if (binding.combo == combo && binding.kind != cfg::Kind::Device) {
            s.captureError = hotkeys::ComboText(combo) + L" 已经绑给「" + KindName(binding.kind) + L"」了";
            InvalidateRect(s.hwnd, nullptr, FALSE);
            return;
        }
        if (binding.combo == combo && binding.kind == cfg::Kind::Device &&
            (s.capturing < 0 || binding.device != s.devices[(size_t)s.capturing].name)) {
            s.captureError = hotkeys::ComboText(combo) + L" 已经绑给「" + binding.device + L"」了";
            InvalidateRect(s.hwnd, nullptr, FALSE);
            return;
        }
    }

    // Taken by another program? Ask the system the same way RegisterHotKey would.
    if (!RegisterHotKey(s.hwnd, 0x7FFD, combo.mods | MOD_NOREPEAT, combo.vk)) {
        std::wstring reason = hotkeys::ComboText(combo) + L" 被占用";
        std::vector<std::wstring> lines = conflicts::Explain(combo);
        if (!lines.empty()) reason += L"：" + lines.front();
        std::wstring suggestion = conflicts::Suggest(s.hwnd, combo);
        if (!suggestion.empty()) reason += L"，可以改用 " + suggestion;
        s.captureError = reason;
        InvalidateRect(s.hwnd, nullptr, FALSE);
        return;
    }
    UnregisterHotKey(s.hwnd, 0x7FFD);

    if (s.capturing == -2) {
        // The window edits one cycle key; it lives on the CycleOutput binding (created when missing).
        cfg::Binding* binding = FindKind(s, cfg::Kind::CycleOutput);
        if (!binding) {
            cfg::Binding created;
            created.kind = cfg::Kind::CycleOutput;
            s.config.bindings.push_back(created);
            binding = &s.config.bindings.back();
        }
        binding->combo = combo;
        s.dirty = true;
    } else {
        const auto& device = s.devices[(size_t)s.capturing];
        cfg::Binding* binding = FindDeviceBinding(s, device.name);
        if (!binding) {
            cfg::Binding created;
            created.kind = cfg::Kind::Device;
            created.device = device.name;
            s.config.bindings.push_back(created);
            binding = &s.config.bindings.back();
        }
        binding->combo = combo;
        s.dirty = true;
    }
    StopCapture(s);
}

// ---- painting ------------------------------------------------------------------------------------

void Paint(State& s, HDC dc) {
    s.hits.clear();
    RECT full{0, 0, s.width, s.height};
    FillRectColor(dc, full, kBg);
    SetBkMode(dc, TRANSPARENT);

    const int pad = s.Px(24);
    const int rowH = s.Px(46);
    int y = s.Px(16);

    // ---- header ----
    RECT icon{pad, y, pad + s.Px(36), y + s.Px(36)};
    RoundRectColor(dc, icon, s.Px(9), kAccent, false, kAccent);
    RECT glyph = icon;
    InflateRect(&glyph, -s.Px(6), -s.Px(6));
    DrawSpeaker(dc, glyph, RGB(255, 255, 255));

    RECT title{pad + s.Px(46), y - s.Px(2), s.width - pad - s.Px(120), y + s.Px(26)};
    DrawTextIn(dc, s.fTitle, kText, title, L"AudioSwitch", DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    RECT sub{pad + s.Px(46), y + s.Px(24), s.width - pad - s.Px(120), y + s.Px(42)};
    DrawTextIn(dc, s.fSub, kDim, sub, L"按一下快捷键，换掉 Windows 的默认播放 / 录音设备",
               DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    // Status pill.
    const wchar_t* status = L"运行中";
    int pillW = TextWidth(dc, s.fSmall, status) + s.Px(34);
    RECT pill{s.width - pad - pillW, y + s.Px(6), s.width - pad, y + s.Px(30)};
    RoundRectColor(dc, pill, s.Px(12), RGB(38, 58, 44), false, kBg);
    HBRUSH dot = CreateSolidBrush(RGB(90, 200, 120));
    HGDIOBJ oldBrush = SelectObject(dc, dot);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, pill.left + s.Px(10), pill.top + s.Px(8), pill.left + s.Px(18), pill.top + s.Px(16));
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(dot);
    RECT statusRect{pill.left + s.Px(24), pill.top, pill.right - s.Px(8), pill.bottom};
    DrawTextIn(dc, s.fSmall, RGB(140, 220, 165), statusRect, status,
               DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    y += s.Px(62);

    // ---- device sections ----
    for (int flow = 0; flow < 2; flow++) {
        const bool capture = flow == 1;
        const wchar_t* heading = capture ? L"录音设备" : L"输出设备";
        std::wstring current = L"当前 · ";
        bool haveDefault = false;
        for (size_t i = 0; i < s.devices.size(); i++) {
            if (s.devices[i].capture != capture) continue;
            if (s.devices[i].id == (capture ? s.defaultCapture : s.defaultRender)) {
                current += s.devices[i].name;
                haveDefault = true;
                break;
            }
        }
        if (!haveDefault) current += L"（无）";

        RECT head{pad, y, s.width - pad, y + s.Px(20)};
        DrawTextIn(dc, s.fSection, kDim, head, heading, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        RECT headRight{pad, y, s.width - pad, y + s.Px(20)};
        DrawTextIn(dc, s.fSmall, kFaint, headRight, current, DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
        y += s.Px(26);

        for (size_t i = 0; i < s.devices.size(); i++) {
            const audio_mute::Device& device = s.devices[i];
            if (device.capture != capture) continue;

            RECT row{pad, y, s.width - pad, y + rowH};
            // Added first: HitTest walks the list backwards, so the chips and checkboxes drawn next win
            // over the row rectangle that contains them.
            AddHit(s, row, Kind::Row, (int)i);
            const bool active = s.capturing >= 0 && (size_t)s.capturing == i;
            if (active) {
                RoundRectColor(dc, row, s.Px(8), kField, true, kAccent);
            } else if (s.hover == (int)i) {
                RoundRectColor(dc, row, s.Px(8), kHover, false, kHover);
            }

            RECT iconBox{row.left + s.Px(14), row.top + s.Px(12), row.left + s.Px(34), row.top + s.Px(32)};
            if (device.capture) DrawMicrophone(dc, iconBox, RGB(232, 232, 232));
            else DrawSpeaker(dc, iconBox, RGB(232, 232, 232));

            RECT nameRect{row.left + s.Px(44), row.top, row.right - s.Px(300), row.bottom};
            DrawTextIn(dc, s.fRow, kText, nameRect, device.name,
                       DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

            int right = row.right - s.Px(14);

            // Cycle membership checkbox.
            RECT box{right - s.Px(15), row.top + (rowH - s.Px(15)) / 2, right, row.top + (rowH + s.Px(15)) / 2};
            DrawCheckbox(dc, box, InCycle(s, device.name, capture), s);
            AddHit(s, box, Kind::Cycle, (int)i);
            right = box.left - s.Px(10);

            // Hotkey chip.
            const cfg::Binding* binding = nullptr;
            for (const auto& b : s.config.bindings)
                if (b.kind == cfg::Kind::Device && b.device == device.name) binding = &b;
            std::wstring keyText = binding && binding->combo.vk ? hotkeys::ComboText(binding->combo) : L"未设置";
            if (active) keyText = L"按下…";
            int chipW = TextWidth(dc, s.fChip, keyText) + s.Px(18);
            RECT chip{right - chipW, row.top + (rowH - s.Px(24)) / 2, right,
                      row.top + (rowH + s.Px(24)) / 2};
            RoundRectColor(dc, chip, s.Px(6), kChip, true, active ? kAccent : kChipEdge);
            DrawTextIn(dc, s.fChip, binding && binding->combo.vk ? kText : kFaint, chip, keyText,
                       DT_CENTER | DT_SINGLELINE | DT_VCENTER);
            AddHit(s, chip, Kind::Chip, (int)i);
            right = chip.left - s.Px(10);

            // "默认" marker.
            if (device.id == (capture ? s.defaultCapture : s.defaultRender)) {
                int labelW = TextWidth(dc, s.fSmall, L"默认");
                RECT dotRect{right - labelW - s.Px(14), row.top + rowH / 2 - s.Px(4),
                             right - labelW - s.Px(6), row.top + rowH / 2 + s.Px(4)};
                HBRUSH brush = CreateSolidBrush(kAccent);
                HGDIOBJ dotBrush = SelectObject(dc, brush);
                HGDIOBJ dotPen = SelectObject(dc, GetStockObject(NULL_PEN));
                Ellipse(dc, dotRect.left, dotRect.top, dotRect.right, dotRect.bottom);
                SelectObject(dc, dotBrush);
                SelectObject(dc, dotPen);
                DeleteObject(brush);
                RECT labelRect{dotRect.right + s.Px(2), row.top, right, row.bottom};
                DrawTextIn(dc, s.fSmall, kAccent, labelRect, L"默认", DT_LEFT | DT_SINGLELINE | DT_VCENTER);
            }

            y += rowH;
        }
        y += s.Px(10);
    }

    // ---- options ----
    // Anchored to the footer instead of trailing the list: with seven devices the list ends well above the
    // footer, and a fixed gap would leave a dead band in the middle of the window.
    const int footY = s.height - s.Px(60);
    const int optionsTop = footY - s.Px(112);
    if (y < optionsTop) y = optionsTop;
    y += s.Px(2);
    RECT label{pad, y, pad + s.Px(88), y + s.Px(22)};
    DrawTextIn(dc, s.fSection, kText, label, L"屏幕提示", DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    int x = pad + s.Px(92);
    struct HintItem {
        Kind kind;
        const wchar_t* text;
        bool on;
    };
    const HintItem hints[3] = {
        {Kind::HintSwitch, L"切换设备时", settings::ShowSwitchOsd()},
        {Kind::HintError, L"出问题时", settings::ShowErrorOsd()},
        {Kind::HintFullscreen, L"游戏全屏时", settings::ShowInFullscreen()},
    };
    for (const auto& hint : hints) {
        RECT box{x, y + s.Px(4), x + s.Px(15), y + s.Px(19)};
        DrawCheckbox(dc, box, hint.on, s);
        AddHit(s, box, hint.kind);
        int textW = TextWidth(dc, s.fRow, hint.text);
        RECT textRect{box.right + s.Px(7), y, box.right + s.Px(7) + textW, y + s.Px(22)};
        DrawTextIn(dc, s.fRow, hint.on ? kText : kDim, textRect, hint.text,
                   DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        RECT hitRect{box.left - s.Px(4), y, textRect.right + s.Px(6), y + s.Px(26)};
        AddHit(s, hitRect, hint.kind);
        x = hitRect.right + s.Px(22);
    }
    y += s.Px(34);

    // Close behaviour.
    RECT closeLabel{pad, y, pad + s.Px(88), y + s.Px(22)};
    DrawTextIn(dc, s.fSection, kText, closeLabel, L"关闭窗口时", DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    int rx = pad + s.Px(104);
    const settings::CloseAction currentAction = settings::CloseWindowAction();
    struct Choice {
        Kind kind;
        const wchar_t* text;
        settings::CloseAction value;
    };
    const Choice choices[3] = {
        {Kind::CloseAsk, L"每次询问", settings::CloseAction::Ask},
        {Kind::CloseTray, L"隐藏到托盘", settings::CloseAction::Tray},
        {Kind::CloseQuit, L"退出应用", settings::CloseAction::Quit},
    };
    for (const auto& choice : choices) {
        RECT circle{rx, y + s.Px(4), rx + s.Px(15), y + s.Px(19)};
        DrawRadio(dc, circle, currentAction == choice.value, s);
        AddHit(s, circle, choice.kind);
        int textW = TextWidth(dc, s.fRow, choice.text);
        RECT textRect{circle.right + s.Px(7), y, circle.right + s.Px(7) + textW, y + s.Px(22)};
        DrawTextIn(dc, s.fRow, currentAction == choice.value ? kText : kDim, textRect, choice.text,
                   DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        RECT hitRect{circle.left - s.Px(4), y, textRect.right + s.Px(6), y + s.Px(26)};
        AddHit(s, hitRect, choice.kind);
        rx = hitRect.right + s.Px(22);
    }
    y += s.Px(34);

    // Cycle key.
    RECT cycleLabel{pad, y, pad + s.Px(88), y + s.Px(26)};
    DrawTextIn(dc, s.fSection, kText, cycleLabel, L"循环切换", DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    {
        const cfg::Binding* cycle = nullptr;
        for (const auto& b : s.config.bindings)
            if (b.kind == cfg::Kind::CycleOutput) cycle = &b;
        std::wstring keyText = cycle && cycle->combo.vk ? hotkeys::ComboText(cycle->combo) : L"未设置";
        if (s.capturing == -2) keyText = L"按下…";
        int chipW = TextWidth(dc, s.fChip, keyText) + s.Px(18);
        RECT chip{pad + s.Px(92), y + s.Px(1), pad + s.Px(92) + chipW, y + s.Px(25)};
        RoundRectColor(dc, chip, s.Px(6), kChip, true, s.capturing == -2 ? kAccent : kChipEdge);
        DrawTextIn(dc, s.fChip, kText, chip, keyText, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        AddHit(s, chip, Kind::Chip, -2);

        RECT note{chip.right + s.Px(14), y, s.width - pad, y + s.Px(26)};
        wchar_t buffer[128];
        size_t renderCount = s.config.cycleOutput.size();
        size_t captureCount = s.config.cycleInput.size();
        swprintf(buffer, 128, L"按顺序走 · %zu 个播放设备 / %zu 个录音设备", renderCount, captureCount);
        DrawTextIn(dc, s.fSmall, kFaint, note, buffer, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
    }

    // ---- footer ----
    HPEN linePen = CreatePen(PS_SOLID, 1, kLine);
    HGDIOBJ oldPen2 = SelectObject(dc, linePen);
    MoveToEx(dc, pad, footY, nullptr);
    LineTo(dc, s.width - pad, footY);
    SelectObject(dc, oldPen2);
    DeleteObject(linePen);

    if (s.capturing != -1) {
        std::wstring hint;
        COLORREF color = kAccent;
        if (!s.captureError.empty()) {
            hint = s.captureError;
            color = kDanger;
        } else if (s.capturing == -2) {
            hint = L"按下新的循环切换键 · Esc 取消 · Backspace 清除";
        } else {
            hint = L"按下新的组合键 · Esc 取消 · Backspace 清除";
        }
        RECT hintRect{pad, footY + s.Px(10), s.width - pad, footY + s.Px(30)};
        DrawTextIn(dc, s.fSmall, color, hintRect, hint, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    } else {
        RECT pathRect{pad, footY + s.Px(10), s.width - pad - s.Px(220), footY + s.Px(30)};
        DrawTextIn(dc, s.fSmall, kFaint, pathRect, cfg::FilePath(),
                   DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_PATH_ELLIPSIS);
    }

    // Buttons.
    const int buttonH = s.Px(34);
    const int buttonY = footY + s.Px(13);
    int bx = s.width - pad - s.Px(112);
    RECT apply{bx, buttonY, bx + s.Px(112), buttonY + buttonH};
    RoundRectColor(dc, apply, s.Px(6), kAccent, false, kAccent);
    DrawTextIn(dc, s.fButton, RGB(18, 28, 38), apply, L"保存并生效", DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    AddHit(s, apply, Kind::Apply);

    int bx2 = bx - s.Px(12) - s.Px(84);
    RECT closeButton{bx2, buttonY, bx2 + s.Px(84), buttonY + buttonH};
    RoundRectColor(dc, closeButton, s.Px(6), kBg, true, RGB(86, 86, 86));
    DrawTextIn(dc, s.fButton, kText, closeButton, L"关闭", DT_CENTER | DT_SINGLELINE | DT_VCENTER);
    AddHit(s, closeButton, Kind::CloseButton);
}

// ---- close prompt --------------------------------------------------------------------------------

struct CloseDialog {
    HWND hwnd = nullptr;
    bool remember = false;
    bool hover = false;
    int result = 0;  // 1 tray, 2 quit, 0 cancelled
    bool done = false;
    HFONT title = nullptr;
    HFONT body = nullptr;
    HFONT button = nullptr;
};

CloseDialog* g_close = nullptr;

void PaintCloseDialog(CloseDialog& d, HDC dc, int w, int h) {
    RECT full{0, 0, w, h};
    FillRectColor(dc, full, kBg);
    SetBkMode(dc, TRANSPARENT);

    RECT title{24, 22, w - 24, 48};
    DrawTextIn(dc, d.title, kText, title, L"关闭 AudioSwitch", DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    RECT body{24, 56, w - 24, 104};
    DrawTextIn(dc, d.body, kDim, body,
               L"窗口关掉后，程序可以继续在托盘里跑（热键照常有效）。\r\n你想隐藏到托盘，还是直接退出？",
               DT_LEFT | DT_WORDBREAK);

    RECT box{24, 112, 39, 127};
    DrawCheckbox(dc, box, d.remember, *g_state);
    RECT rememberRect{46, 108, w - 24, 132};
    DrawTextIn(dc, d.body, d.remember ? kText : kDim, rememberRect, L"记住我的选择",
               DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    const int buttonH = 32;
    const int y = h - 24 - buttonH;
    int right = w - 24;
    RECT quit{right - 100, y, right, y + buttonH};
    RoundRectColor(dc, quit, 6, kBg, true, RGB(120, 120, 120));
    DrawTextIn(dc, d.button, kText, quit, L"关闭应用", DT_CENTER | DT_SINGLELINE | DT_VCENTER);

    right = quit.left - 10;
    RECT tray{right - 112, y, right, y + buttonH};
    RoundRectColor(dc, tray, 6, kAccent, false, kAccent);
    DrawTextIn(dc, d.button, RGB(18, 28, 38), tray, L"隐藏到托盘", DT_CENTER | DT_SINGLELINE | DT_VCENTER);
}

LRESULT CALLBACK CloseProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    CloseDialog* d = (CloseDialog*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = (CREATESTRUCTW*)lParam;
            d = (CloseDialog*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)d);
            d->hwnd = hwnd;
            return TRUE;
        }
        case WM_PAINT:
            if (d) {
                PAINTSTRUCT ps{};
                HDC dc = BeginPaint(hwnd, &ps);
                RECT rc{};
                GetClientRect(hwnd, &rc);
                PaintCloseDialog(*d, dc, rc.right, rc.bottom);
                EndPaint(hwnd, &ps);
            }
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_LBUTTONUP:
            if (d) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                RECT rc{};
                GetClientRect(hwnd, &rc);
                RECT rememberHit{24, 104, rc.right - 24, 132};
                if (PtInRect(&rememberHit, pt)) {
                    d->remember = !d->remember;
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (pt.y > rc.bottom - 80) {
                    const int buttonH = 32;
                    const int y = rc.bottom - 24 - buttonH;
                    RECT quit{rc.right - 24 - 100, y, rc.right - 24, y + buttonH};
                    RECT tray{quit.left - 10 - 112, y, quit.left - 10, y + buttonH};
                    if (PtInRect(&tray, pt)) {
                        d->result = 1;
                        d->done = true;
                    } else if (PtInRect(&quit, pt)) {
                        d->result = 2;
                        d->done = true;
                    }
                    if (d->done) DestroyWindow(hwnd);
                }
            }
            return 0;
        case WM_KEYDOWN:
            if (d) {
                if (wParam == VK_ESCAPE) {
                    d->result = 0;
                    d->done = true;
                    DestroyWindow(hwnd);
                } else if (wParam == VK_RETURN) {
                    d->result = 1;
                    d->done = true;
                    DestroyWindow(hwnd);
                }
            }
            return 0;
        case WM_CLOSE:
            if (d) {
                d->result = 0;
                d->done = true;
            }
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (d) {
                if (d->title) DeleteObject(d->title);
                if (d->body) DeleteObject(d->body);
                if (d->button) DeleteObject(d->button);
                d->hwnd = nullptr;
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int AskCloseAction(HWND owner, bool& rememberOut) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = CloseProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"AudioSwitchClosePrompt";
    wc.hbrBackground = nullptr;
    RegisterClassExW(&wc);

    CloseDialog dialog;
    dialog.title = CreateFontW(-17, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                               CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    dialog.body = CreateFontW(-12, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                              CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    dialog.button = CreateFontW(-12, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                                CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    g_close = &dialog;

    const int w = 440, h = 190;
    RECT ownerRect{};
    GetWindowRect(owner, &ownerRect);
    int x = ownerRect.left + ((ownerRect.right - ownerRect.left) - w) / 2;
    int y = ownerRect.top + ((ownerRect.bottom - ownerRect.top) - h) / 2;

    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOPMOST, L"AudioSwitchClosePrompt", L"关闭",
                                WS_POPUP | WS_BORDER, x, y, w, h, owner, nullptr, GetModuleHandleW(nullptr),
                                &dialog);
    if (!hwnd) return 0;
    EnableWindow(owner, FALSE);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);

    MSG msg{};
    while (!dialog.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    EnableWindow(owner, TRUE);
    SetForegroundWindow(owner);
    g_close = nullptr;
    rememberOut = dialog.remember;
    return dialog.result;
}

// ---- settings window -----------------------------------------------------------------------------

void ApplyAndClose(State& s) {
    if (s.callbacks.apply) s.callbacks.apply(s.config);
    s.dirty = false;
}

void RequestClose(State& s) {
    settings::CloseAction action = settings::CloseWindowAction();
    if (action == settings::CloseAction::Ask) {
        bool remember = false;
        int result = AskCloseAction(s.hwnd, remember);
        if (result == 0) return;
        if (remember) settings::SetCloseWindowAction(
            result == 1 ? settings::CloseAction::Tray : settings::CloseAction::Quit);
        action = result == 1 ? settings::CloseAction::Tray : settings::CloseAction::Quit;
    }
    if (action == settings::CloseAction::Quit) {
        if (s.callbacks.quit) s.callbacks.quit();
        DestroyWindow(s.hwnd);
        return;
    }
    ShowWindow(s.hwnd, SW_HIDE);
}

void OnClick(State& s, const Hit& hit) {
    switch (hit.kind) {
        case Kind::Chip:
            StartCapture(s, hit.index);
            break;
        case Kind::Cycle: {
            const auto& device = s.devices[(size_t)hit.index];
            auto& list = CycleList(s, device.capture);
            auto it = std::find(list.begin(), list.end(), device.name);
            if (it == list.end()) list.push_back(device.name);
            else list.erase(it);
            s.dirty = true;
            InvalidateRect(s.hwnd, nullptr, FALSE);
            break;
        }
        case Kind::HintSwitch: settings::SetShowSwitchOsd(!settings::ShowSwitchOsd()); InvalidateRect(s.hwnd, nullptr, FALSE); break;
        case Kind::HintError: settings::SetShowErrorOsd(!settings::ShowErrorOsd()); InvalidateRect(s.hwnd, nullptr, FALSE); break;
        case Kind::HintFullscreen: settings::SetShowInFullscreen(!settings::ShowInFullscreen()); InvalidateRect(s.hwnd, nullptr, FALSE); break;
        case Kind::CloseAsk: settings::SetCloseWindowAction(settings::CloseAction::Ask); InvalidateRect(s.hwnd, nullptr, FALSE); break;
        case Kind::CloseTray: settings::SetCloseWindowAction(settings::CloseAction::Tray); InvalidateRect(s.hwnd, nullptr, FALSE); break;
        case Kind::CloseQuit: settings::SetCloseWindowAction(settings::CloseAction::Quit); InvalidateRect(s.hwnd, nullptr, FALSE); break;
        case Kind::Apply:
            ApplyAndClose(s);
            InvalidateRect(s.hwnd, nullptr, FALSE);
            break;
        case Kind::CloseButton:
            RequestClose(s);
            break;
        case Kind::Row:
        case Kind::None:
            break;
    }
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    State* s = g_state;
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            if (s) {
                if (!s->mem || s->width <= 0 || s->height <= 0) {
                    RECT rc{};
                    GetClientRect(hwnd, &rc);
                    s->width = rc.right;
                    s->height = rc.bottom;
                    s->mem = CreateCompatibleDC(dc);
                    s->memBitmap = CreateCompatibleBitmap(dc, s->width, s->height);
                    SelectObject(s->mem, s->memBitmap);
                }
                Paint(*s, s->mem);
                BitBlt(dc, 0, 0, s->width, s->height, s->mem, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE:
            if (s) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                int row = -1;
                for (const auto& hit : s->hits)
                    if (hit.kind == Kind::Row && PtInRect(&hit.rc, pt)) row = hit.index;
                if (row != s->hover) {
                    s->hover = row;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&track);
            }
            return 0;
        case WM_MOUSELEAVE:
            if (s && s->hover != -1) {
                s->hover = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONUP:
            if (s) {
                POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                const Hit* hit = HitTest(*s, pt);
                Trace(L"click " + std::to_wstring(pt.x) + L"," + std::to_wstring(pt.y) + L" client " +
                      std::to_wstring(s->width) + L"x" + std::to_wstring(s->height) + L" hits=" +
                      std::to_wstring(s->hits.size()) + L" kind=" +
                      std::to_wstring(hit ? (int)hit->kind : -1) + L" rect=" +
                      (hit ? std::to_wstring(hit->rc.left) + L"," + std::to_wstring(hit->rc.top) + L"-" +
                                 std::to_wstring(hit->rc.right) + L"," + std::to_wstring(hit->rc.bottom)
                           : std::wstring(L"none")));
                if (hit) OnClick(*s, *hit);
            }
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if (s && s->capturing != -1) {
                ApplyCapture(*s, (UINT)wParam);
                return 0;
            }
            return 0;
        case WM_CLOSE:
            if (s) RequestClose(*s);
            return 0;
        case WM_DESTROY:
            if (s) {
                if (s->mem) DeleteDC(s->mem);
                if (s->memBitmap) DeleteObject(s->memBitmap);
                for (HFONT f : {s->fTitle, s->fSub, s->fSection, s->fRow, s->fChip, s->fButton, s->fSmall})
                    if (f) DeleteObject(f);
                if (s->capturing != -1 && s->callbacks.suspendHotkeys) s->callbacks.suspendHotkeys(false);
                delete s;
                g_state = nullptr;
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void MakeDarkTitleBar(HWND hwnd) {
    BOOL dark = TRUE;
    // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE on Windows 10 2004+, 19 on older builds.
    if (FAILED(DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark)))) DwmSetWindowAttribute(hwnd, 19, &dark, sizeof(dark));
}

}  // namespace

void Open(HWND owner, const std::vector<audio_mute::Device>& devices, const cfg::Config& config,
          const std::wstring& defaultRenderId, const std::wstring& defaultCaptureId,
          const Callbacks& callbacks) {
    if (g_state && g_state->hwnd) {
        // A tray click is not always enough to be allowed to steal the foreground, so ask twice and put the
        // window on top as well.
        ShowWindow(g_state->hwnd, SW_SHOW);
        SetWindowPos(g_state->hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(g_state->hwnd);
        return;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);

    auto* s = new State();
    s->devices = devices;
    s->config = config;
    s->defaultRender = defaultRenderId;
    s->defaultCapture = defaultCaptureId;
    s->callbacks = callbacks;
    HDC screen = GetDC(nullptr);
    s->dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    RebuildFonts(*s);
    g_state = s;

    s->hwnd = CreateWindowExW(0, kClass, L"AudioSwitch 设置", WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
                              CW_USEDEFAULT, CW_USEDEFAULT, 0, 0, owner, nullptr, wc.hInstance, nullptr);
    if (!s->hwnd) {
        delete s;
        g_state = nullptr;
        return;
    }

    // Client area of exactly the height the seven rows need, on the monitor the tray is on.
    int renderCount = 0, captureCount = 0;
    for (const auto& device : s->devices) (device.capture ? captureCount : renderCount)++;
    const int logicalHeight =
        16 + 62 + (26 + renderCount * 46 + 10) + (26 + captureCount * 46 + 10) + 24 + 172;
    RECT wanted{0, 0, MulDiv(kClientW, s->dpi, 96), MulDiv(logicalHeight, s->dpi, 96)};
    AdjustWindowRectExForDpi(&wanted, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE, 0, s->dpi);
    int w = wanted.right - wanted.left;
    int h = wanted.bottom - wanted.top;

    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromWindow(owner ? owner : GetForegroundWindow(), MONITOR_DEFAULTTONEAREST), &info);
    int x = info.rcWork.left + ((info.rcWork.right - info.rcWork.left) - w) / 2;
    int y = info.rcWork.top + ((info.rcWork.bottom - info.rcWork.top) - h) / 2;
    SetWindowPos(s->hwnd, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);

    MakeDarkTitleBar(s->hwnd);
    ShowWindow(s->hwnd, SW_SHOW);
    SetForegroundWindow(s->hwnd);
    SetFocus(s->hwnd);
}

bool IsOpen() { return g_state && g_state->hwnd; }

}  // namespace settingsui
