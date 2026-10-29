#include "hud.hpp"

#include <Geode/loader/Log.hpp>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  define NOMINMAX
#  include <windows.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cwchar>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace hud {

std::atomic<bool>  inLevel{false};
std::atomic<bool>  visible{true};
std::atomic<float> levelTime{0.f};

Config config;
std::mutex configMutex;

std::string macroName;
std::vector<Note> notes;
std::mutex macroMutex;

#ifdef _WIN32

namespace {

constexpr wchar_t kWindowClass[] = L"GdStreamLaneWindow";
constexpr DWORD   kWdaExcludeFromCapture = 0x00000011u;
constexpr int     kPlateAlpha = 70;

HWND  g_window     = nullptr;
HWND  g_gameWindow = nullptr;

HDC       g_screenDC  = nullptr;
HDC       g_maskDC    = nullptr;
HDC       g_outDC     = nullptr;
void*     g_maskBits  = nullptr;
void*     g_outBits   = nullptr;
HBITMAP   g_maskBmp   = nullptr;
HBITMAP   g_outBmp    = nullptr;
HFONT     g_font      = nullptr;
HFONT     g_smallFont = nullptr;
HBRUSH    g_white     = nullptr;
HBRUSH    g_black     = nullptr;

int g_dpi    = 96;
int g_width  = 0;
int g_height = 0;

BOOL CALLBACK enumWindowsProc(HWND hwnd, LPARAM param) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (hwnd == g_window) return TRUE;

    wchar_t cls[128] = {};
    GetClassNameW(hwnd, cls, 128);
    if (wcscmp(cls, kWindowClass) == 0) return TRUE;

    RECT rc{};
    GetClientRect(hwnd, &rc);
    if (rc.right - rc.left < 320 || rc.bottom - rc.top < 240) return TRUE;

    *reinterpret_cast<HWND*>(param) = hwnd;
    return FALSE;
}

HWND findGameWindow() {
    HWND found = nullptr;
    EnumWindows(enumWindowsProc, reinterpret_cast<LPARAM>(&found));
    return found;
}

std::wstring widen(std::string const& utf8) {
    if (utf8.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0);
    if (size <= 0) return L"";
    std::wstring out((size_t)size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), out.data(), size);
    return out;
}

bool ensureBuffers(int width, int height) {
    if (g_maskDC && g_width == width && g_height == height) {
        return true;
    }

    if (g_maskDC) { DeleteDC(g_maskDC); g_maskDC = nullptr; }
    if (g_outDC)  { DeleteDC(g_outDC);  g_outDC = nullptr; }
    if (g_maskBmp) { DeleteObject(g_maskBmp); g_maskBmp = nullptr; }
    if (g_outBmp)  { DeleteObject(g_outBmp);  g_outBmp = nullptr; }

    g_width = width;
    g_height = height;

    BITMAPINFO bi{};
    bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth       = width;
    bi.bmiHeader.biHeight      = -height;
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    g_maskDC = CreateCompatibleDC(g_screenDC);
    g_maskBmp = CreateDIBSection(g_maskDC, &bi, DIB_RGB_COLORS, &g_maskBits, nullptr, 0);
    if (!g_maskBmp) return false;
    SelectObject(g_maskDC, g_maskBmp);

    g_outDC = CreateCompatibleDC(g_screenDC);
    g_outBmp = CreateDIBSection(g_outDC, &bi, DIB_RGB_COLORS, &g_outBits, nullptr, 0);
    if (!g_outBmp) return false;
    SelectObject(g_outDC, g_outBmp);

    return true;
}

// Alpha is rebuilt from the GDI coverage and premultiplied with the tint.
void compose(bool plate, int tintR, int tintG, int tintB) {
    uint32_t* src = static_cast<uint32_t*>(g_maskBits);
    uint32_t* dst = static_cast<uint32_t*>(g_outBits);
    if (!src || !dst) return;

    int under = plate ? kPlateAlpha : 0;

    for (int y = 0; y < g_height; ++y) {
        for (int x = 0; x < g_width; ++x) {
            int i = y * g_width + x;
            int cov = (int)((src[i] >> 16) & 0xFF);

            int alpha = cov + under * (255 - cov) / 255;
            if (alpha <= 0) {
                dst[i] = 0;
                continue;
            }

            uint32_t r = (uint32_t)(cov * tintR / 255);
            uint32_t g = (uint32_t)(cov * tintG / 255);
            uint32_t b = (uint32_t)(cov * tintB / 255);
            dst[i] = ((uint32_t)alpha << 24) | (r << 16) | (g << 8) | b;
        }
    }
}

void paint(HWND game, Config const& cfg, std::string const& name, std::vector<Note> const& list, float now) {
    int width  = MulDiv(cfg.laneWidth, g_dpi, 96);
    int margin = MulDiv(10, g_dpi, 96);

    RECT client{};
    GetClientRect(game, &client);
    int clientW = client.right - client.left;
    int clientH = client.bottom - client.top;

    width = std::max(MulDiv(60, g_dpi, 96), std::min(width, clientW / 3));
    int height = clientH;

    if (width <= 0 || height <= 0) {
        ShowWindow(g_window, SW_HIDE);
        return;
    }

    if (!ensureBuffers(width, height)) {
        return;
    }

    int pad    = MulDiv(8, g_dpi, 96);
    int noteH  = std::max(3, MulDiv(7, g_dpi, 96));
    int hitY   = height - MulDiv(90, g_dpi, 96);
    int top    = MulDiv(40, g_dpi, 96);
    float span = std::max(0.4f, cfg.window);
    float pxPerSecond = (float)(hitY - top) / span;

    RECT full{0, 0, g_width, g_height};
    FillRect(g_maskDC, &full, g_black);
    SelectObject(g_maskDC, g_font);
    SetBkMode(g_maskDC, TRANSPARENT);
    SetTextColor(g_maskDC, RGB(255, 255, 255));

    RECT line{pad, hitY - 1, g_width - pad, hitY + 2};
    FillRect(g_maskDC, &line, g_white);

    if (cfg.showName && !name.empty()) {
        if (g_smallFont) SelectObject(g_maskDC, g_smallFont);
        RECT box{pad, pad, g_width - pad, pad + MulDiv(24, g_dpi, 96)};
        auto wide = widen(name);
        DrawTextW(g_maskDC, wide.c_str(), (int)wide.size(), &box,
                  DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(g_maskDC, g_font);
    }

    int noteW = g_width - pad * 2;
    for (auto const& note : list) {
        float dt = note.time - now;
        if (dt < -0.05f || dt > span) {
            continue;
        }
        int y = hitY - (int)std::lround(dt * pxPerSecond);
        int half = note.player2 ? noteH / 2 + 1 : noteH;
        RECT bar{pad, y - half / 2, pad + noteW, y + half / 2};
        if (bar.top < 0) bar.top = 0;
        if (bar.bottom > g_height) bar.bottom = g_height;
        if (bar.bottom <= bar.top) continue;
        FillRect(g_maskDC, &bar, g_white);
    }

    GdiFlush();
    compose(cfg.background, (cfg.color >> 16) & 0xFF, (cfg.color >> 8) & 0xFF, cfg.color & 0xFF);

    POINT origin{0, 0};
    ClientToScreen(game, &origin);

    int x = origin.x + (cfg.laneSide == 0 ? margin : clientW - g_width - margin);
    int y = origin.y;

    BLENDFUNCTION blend{};
    blend.BlendOp             = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat         = AC_SRC_ALPHA;

    POINT dst{x, y};
    SIZE  size{g_width, g_height};
    POINT srcPt{0, 0};

    BOOL ok = UpdateLayeredWindow(g_window, g_screenDC, &dst, &size, g_outDC, &srcPt, 0, &blend, ULW_ALPHA);
    ShowWindow(g_window, SW_SHOWNOACTIVATE);
    SetWindowPos(g_window, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);

    static int frames = 0;
    if (++frames % 30 == 1) {
        geode::log::info("Stream Lane: paint {}x{} at {},{} ulw={} err={} notes={} now={:.1f}",
            g_width, g_height, (int)dst.x, (int)dst.y, (int)ok, (int)GetLastError(),
            (int)list.size(), now);
    }
}

void tick() {
    g_gameWindow = findGameWindow();

    if (!g_gameWindow || !inLevel.load() || !visible.load()) {
        static int lastState = -1;
        int state = (g_gameWindow ? 1 : 0) | (inLevel.load() ? 2 : 0) | (visible.load() ? 4 : 0);
        if (state != lastState) {
            lastState = state;
            geode::log::info("Stream Lane: hidden (game={} level={} visible={})",
                g_gameWindow != nullptr, inLevel.load(), visible.load());
        }
        ShowWindow(g_window, SW_HIDE);
        return;
    }

    Config cfg;
    {
        std::lock_guard<std::mutex> lock(configMutex);
        cfg = config;
    }

    std::string name;
    std::vector<Note> list;
    {
        std::lock_guard<std::mutex> lock(macroMutex);
        name = macroName;
        list = notes;
    }

    if (list.empty()) {
        static bool warned = false;
        if (!warned) {
            warned = true;
            geode::log::warn("Stream Lane: no notes loaded, lane hidden");
        }
        ShowWindow(g_window, SW_HIDE);
        return;
    }

    paint(g_gameWindow, cfg, name, list, levelTime.load());
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_TIMER:
            tick();
            return 0;
        case WM_HOTKEY:
            visible.store(!visible.load());
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

void threadProc() {
    g_screenDC = GetDC(nullptr);
    g_dpi = GetDeviceCaps(g_screenDC, LOGPIXELSY);
    if (g_dpi <= 0) g_dpi = 96;

    WNDCLASSEXW wc{};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = wndProc;
    wc.hInstance     = GetModuleHandleW(nullptr);
    wc.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&wc)) {
        geode::log::error("Stream Lane: RegisterClassExW failed ({})", (int)GetLastError());
        return;
    }

    g_window = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        kWindowClass, L"Stream Lane", WS_POPUP, 0, 0, 1, 1,
        nullptr, nullptr, wc.hInstance, nullptr
    );
    if (!g_window) {
        geode::log::error("Stream Lane: CreateWindowExW failed ({})", (int)GetLastError());
        return;
    }

    geode::log::info("Stream Lane: overlay window ready, dpi={}", g_dpi);

    // Invisible to OBS and other capture APIs.
    SetWindowDisplayAffinity(g_window, kWdaExcludeFromCapture);

    g_white = CreateSolidBrush(RGB(255, 255, 255));
    g_black = CreateSolidBrush(RGB(0, 0, 0));

    g_font = CreateFontW(-MulDiv(22, g_dpi, 96), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    g_smallFont = CreateFontW(-MulDiv(15, g_dpi, 96), 0, 0, 0, FW_DONTCARE, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    RegisterHotKey(g_window, 1, MOD_CONTROL, VK_F8);
    SetTimer(g_window, 1, 33, nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

} // namespace

void start() {
    geode::log::info("Stream Lane: starting overlay thread");
    std::thread(threadProc).detach();
}

void setMacro(std::string const& name, std::vector<Note> const& list) {
    std::lock_guard<std::mutex> lock(macroMutex);
    macroName = name;
    notes = list;
}

#else

void start() {}
void setMacro(std::string const&, std::vector<Note> const&) {}

#endif

} // namespace hud
