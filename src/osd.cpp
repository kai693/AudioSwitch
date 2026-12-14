#include "osd.h"

#include <dwmapi.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace osd {
namespace {

constexpr wchar_t kClass[] = L"AudioSwitchOsd";
constexpr UINT_PTR kTimer = 1;
constexpr UINT kFrameMs = 16;

// Times in milliseconds: fade in, hold, fade out.
constexpr ULONGLONG kFadeIn = 110;
constexpr ULONGLONG kHold = 1500;
constexpr ULONGLONG kFadeOut = 240;

HWND g_hwnd = nullptr;
int g_dpi = 96;
int g_width = 0;
int g_height = 0;
int g_x = 0;
int g_y = 0;

HDC g_dc = nullptr;
HBITMAP g_bitmap = nullptr;
void* g_pixels = nullptr;
std::vector<unsigned char> g_base;   // finished card at full opacity, premultiplied BGRA
std::vector<unsigned char> g_frame;  // g_base scaled by the current fade

std::wstring g_caption;
std::wstring g_text;
bool g_warning = false;
ULONGLONG g_shownAt = 0;
bool g_visible = false;

int Px(double value) { return (int)std::lround(value * g_dpi / 96.0); }

// Width of `text` in the font BuildBase will use, so the card can be sized to fit instead of guessing from
// the character count (CJK names and Latin names differ a lot).
int MeasureWidth(const std::wstring& text, int pixels, int weight) {
    HDC dc = GetDC(nullptr);
    if (!dc) return 0;
    HFONT font = CreateFontW(-Px(pixels), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ old = font ? SelectObject(dc, font) : nullptr;
    SIZE size{};
    if (text.empty() || !GetTextExtentPoint32W(dc, text.c_str(), (int)text.size(), &size)) size.cx = 0;
    if (old) SelectObject(dc, old);
    if (font) DeleteObject(font);
    ReleaseDC(nullptr, dc);
    return size.cx;
}

COLORREF Accent() {
    DWORD argb = 0;
    if (SUCCEEDED(DwmGetColorizationColor(&argb, nullptr)) && argb) {
        // DwmGetColorizationColor returns 0xAARRGGBB.
        COLORREF c = RGB((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF);
        int lum = (GetRValue(c) * 299 + GetGValue(c) * 587 + GetBValue(c) * 114) / 1000;
        if (lum > 110 && lum < 245) return c;
    }
    return RGB(76, 194, 255);
}

void FreeSurface() {
    if (g_dc) {
        if (g_bitmap) {
            HGDIOBJ old = SelectObject(g_dc, g_bitmap);
            (void)old;
        }
        if (g_bitmap) DeleteObject(g_bitmap);
        DeleteDC(g_dc);
    }
    g_dc = nullptr;
    g_bitmap = nullptr;
    g_pixels = nullptr;
    g_base.clear();
    g_frame.clear();
}

bool MakeSurface(int width, int height) {
    FreeSurface();
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = width;
    bi.bmiHeader.biHeight = -height;  // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(nullptr);
    g_dc = CreateCompatibleDC(screen);
    ReleaseDC(nullptr, screen);
    if (!g_dc) return false;
    g_bitmap = CreateDIBSection(g_dc, &bi, DIB_RGB_COLORS, &g_pixels, nullptr, 0);
    if (!g_bitmap || !g_pixels) {
        FreeSurface();
        return false;
    }
    SelectObject(g_dc, g_bitmap);
    g_width = width;
    g_height = height;
    return true;
}

// Distance from (x, y) to a rounded rectangle, < 0 inside. Coverage softens the edge over one pixel so the
// corners stay smooth without a GDI path.
double RoundedCoverage(double x, double y, double left, double top, double right, double bottom, double radius) {
    double cx = std::min(std::max(x, left + radius), right - radius);
    double cy = std::min(std::max(y, top + radius), bottom - radius);
    double dx = x - cx, dy = y - cy;
    double dist = std::sqrt(dx * dx + dy * dy) - radius;
    return std::min(1.0, std::max(0.0, 0.5 - dist));
}

void BuildBase() {
    if (!g_dc || !g_pixels) return;
    const int width = g_width, height = g_height;
    auto* pixels = reinterpret_cast<unsigned char*>(g_pixels);
    memset(pixels, 0, (size_t)width * height * 4);

    const COLORREF accent = g_warning ? RGB(255, 170, 70) : Accent();
    const COLORREF background = RGB(30, 30, 30);
    const double radius = Px(14);
    const int barLeft = Px(14), barRight = Px(18), barTop = Px(24), barBottom = height - Px(24);

    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            double cov = RoundedCoverage(x + 0.5, y + 0.5, 0, 0, width, height, radius);
            if (cov <= 0.0) continue;
            bool bar = x >= barLeft && x < barRight && y >= barTop && y < barBottom;
            COLORREF c = bar ? accent : background;
            unsigned char* p = pixels + ((size_t)y * width + x) * 4;
            p[0] = (unsigned char)std::lround(GetBValue(c) * cov);  // BGRA, premultiplied
            p[1] = (unsigned char)std::lround(GetGValue(c) * cov);
            p[2] = (unsigned char)std::lround(GetRValue(c) * cov);
            p[3] = (unsigned char)std::lround(cov * 255.0);
        }
    }

    // Text goes on top of the filled card: GDI blends it against the (opaque there) background.
    SetBkMode(g_dc, TRANSPARENT);
    HFONT captionFont = CreateFontW(-Px(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                                    L"Segoe UI");
    HFONT textFont = CreateFontW(-Px(21), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
                                 L"Segoe UI");
    const int left = Px(30);
    const int right = width - Px(18);

    if (captionFont) {
        HGDIOBJ old = SelectObject(g_dc, captionFont);
        SetTextColor(g_dc, RGB(168, 168, 168));
        RECT rc{left, Px(17), right, Px(17) + Px(18)};
        DrawTextW(g_dc, g_caption.c_str(), (int)g_caption.size(), &rc,
                  DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(g_dc, old);
        DeleteObject(captionFont);
    }
    if (textFont) {
        HGDIOBJ old = SelectObject(g_dc, textFont);
        SetTextColor(g_dc, RGB(255, 255, 255));
        RECT rc{left, Px(36), right, Px(36) + Px(34)};
        DrawTextW(g_dc, g_text.c_str(), (int)g_text.size(), &rc,
                  DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(g_dc, old);
        DeleteObject(textFont);
    }

    // GDI does not maintain the alpha channel of a DIB: it often writes 0 there, which would make the
    // glyphs invisible. Recompute alpha from the shape alone, for every pixel.
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            double cov = RoundedCoverage(x + 0.5, y + 0.5, 0, 0, width, height, radius);
            unsigned char* p = pixels + ((size_t)y * width + x) * 4;
            p[3] = (unsigned char)std::lround(std::min(1.0, cov) * 255.0);
            if (p[3] == 0) p[0] = p[1] = p[2] = 0;
        }
    }

    g_base.assign(pixels, pixels + (size_t)width * height * 4);
}

void Paint(double fade) {
    if (g_base.empty()) return;
    g_frame.assign(g_base.size(), 0);
    const size_t count = g_base.size() / 4;
    for (size_t i = 0; i < count; i++) {
        unsigned char* src = g_base.data() + i * 4;
        unsigned char* dst = g_frame.data() + i * 4;
        dst[0] = (unsigned char)(src[0] * fade);
        dst[1] = (unsigned char)(src[1] * fade);
        dst[2] = (unsigned char)(src[2] * fade);
        dst[3] = (unsigned char)(src[3] * fade);
    }

    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateBitmap(g_width, g_height, 1, 32, g_frame.data());
    HGDIOBJ old = SelectObject(memory, bitmap);

    // UpdateLayeredWindow takes the window position as well as the pixels, so the card has to pass the spot
    // chosen by PlaceOnMonitor(), not 0,0.
    POINT dst{g_x, g_y};
    SIZE size{g_width, g_height};
    POINT src{0, 0};
    BLENDFUNCTION blend{};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(g_hwnd, screen, &dst, &size, memory, &src, 0, &blend, ULW_ALPHA);

    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
}

void PlaceOnMonitor() {
    HWND foreground = GetForegroundWindow();
    HMONITOR monitor = MonitorFromWindow(foreground ? foreground : g_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return;
    int width = info.rcWork.right - info.rcWork.left;
    g_x = info.rcWork.left + (width - g_width) / 2;
    g_y = info.rcWork.top + (info.rcWork.bottom - info.rcWork.top) / 12;
    SetWindowPos(g_hwnd, HWND_TOPMOST, g_x, g_y, g_width, g_height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_TIMER:
            if (wParam == kTimer) {
                ULONGLONG elapsed = GetTickCount64() - g_shownAt;
                double fade = 1.0;
                if (elapsed < kFadeIn) {
                    fade = (double)elapsed / kFadeIn;
                } else if (elapsed < kFadeIn + kHold) {
                    fade = 1.0;
                } else if (elapsed < kFadeIn + kHold + kFadeOut) {
                    fade = 1.0 - (double)(elapsed - kFadeIn - kHold) / kFadeOut;
                } else {
                    KillTimer(hwnd, kTimer);
                    ShowWindow(hwnd, SW_HIDE);
                    g_visible = false;
                    return 0;
                }
                Paint(fade < 0.0 ? 0.0 : (fade > 1.0 ? 1.0 : fade));
                return 0;
            }
            break;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool EnsureWindow() {
    if (g_hwnd) return true;
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    g_hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kClass, L"",
                             WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, wc.hInstance, nullptr);
    return g_hwnd != nullptr;
}

}  // namespace

void Show(const std::wstring& caption, const std::wstring& text, bool warning) {
    if (!EnsureWindow()) return;
    g_dpi = 96;
    HDC screen = GetDC(nullptr);
    g_dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);

    bool rebuild = g_caption != caption || g_text != text || g_warning != warning || g_base.empty();
    g_caption = caption;
    g_text = text;
    g_warning = warning;

    if (rebuild) {
        int content = std::max(MeasureWidth(text, 21, FW_SEMIBOLD), MeasureWidth(caption, 14, FW_NORMAL));
        int width = content + Px(30) + Px(24);
        width = std::max(width, Px(300));
        width = std::min(width, Px(680));
        if (!MakeSurface(width, Px(94))) return;
        BuildBase();
    }

    g_shownAt = GetTickCount64();
    PlaceOnMonitor();
    ShowWindow(g_hwnd, SW_SHOWNOACTIVATE);
    SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Paint(0.0);
    g_visible = true;
    SetTimer(g_hwnd, kTimer, kFrameMs, nullptr);
}

void Hide() {
    if (!g_hwnd) return;
    KillTimer(g_hwnd, kTimer);
    ShowWindow(g_hwnd, SW_HIDE);
    g_visible = false;
}

bool Visible() { return g_visible; }

}  // namespace osd
