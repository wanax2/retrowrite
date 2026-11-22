// winlin_ui.cpp - the windowing half of the Windows API stand-in, on SDL2: one top-level
// window with a message queue, the keyboard and mouse turned into WM_ messages, timers, the
// handful of GDI calls the host paints with, the clipboard and message boxes.
//
// RetroWrite draws everything itself into 32-bit pixels and blits them to its window, so "GDI"
// here is: a window device context that is a pixel buffer, StretchDIBits/BitBlt into it, and
// EndPaint showing it. Text in graphical looks goes through linux/canvas_ft.cpp instead.
#include <SDL.h>

#include <signal.h>
#include <sys/stat.h>

#include <algorithm>
#include <clocale>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "winlin.h"
#include "winlin_int.h"

// ================================================================== state
namespace {
struct DC {
    enum Kind { WINDOW, MEMORY } kind = MEMORY;
    uint32_t* bits = nullptr;  // 0x00RRGGBB rows, top-down; not owned for MEMORY
    int w = 0, h = 0;
    int stretchMode = COLORONCOLOR;
};
struct Timer {
    HWND hwnd;
    UINT_PTR id;
    UINT ms;
    TIMERPROC proc;
    ULONGLONG due;
};
struct Drop {
    std::vector<std::wstring> files;
};

SDL_Window* gWin = nullptr;
WNDPROC gProc = nullptr;
HWND const kHwnd = (HWND)(uintptr_t)0x10001;
std::vector<uint32_t> gBack;  // the window's pixels
DC gWinDC;
bool gDirty = false, gShown = false, gQuit = false, gFocused = true, gFullscreen = false, gDestroyed = false;
int gQuitCode = 0;
DWORD gStyle = WS_OVERLAPPEDWINDOW;
std::mutex gQueueMx;
std::deque<MSG> gQueue;
std::vector<Timer> gTimers;
UINT_PTR gNextTimerId = 0x7000;
bool gKeyDown[256];
Uint32 gWakeEvent = 0;
Drop* gPendingDrop = nullptr;
int gMinW = 360, gMinH = 240;

void post(UINT m, WPARAM wp, LPARAM lp) {
    MSG msg = {};
    msg.hwnd = kHwnd;
    msg.message = m;
    msg.wParam = wp;
    msg.lParam = lp;
    msg.time = GetTickCount();
    std::lock_guard<std::mutex> lk(gQueueMx);
    if (m == WM_MOUSEMOVE && !gQueue.empty() && gQueue.back().message == WM_MOUSEMOVE) gQueue.back() = msg;  // only the latest position matters
    else gQueue.push_back(msg);
}

void sizeBack() {
    int w = 0, h = 0;
    if (gWin) SDL_GetWindowSize(gWin, &w, &h);
    w = std::max(1, w);
    h = std::max(1, h);
    if (w != gWinDC.w || h != gWinDC.h || gBack.empty()) {
        gBack.assign((size_t)w * h, 0);
        gWinDC.kind = DC::WINDOW;
        gWinDC.bits = gBack.data();
        gWinDC.w = w;
        gWinDC.h = h;
    }
}

void present() {
    if (!gWin || gBack.empty()) return;
    SDL_Surface* ws = SDL_GetWindowSurface(gWin);
    if (!ws) return;
    SDL_Surface* src = SDL_CreateRGBSurfaceWithFormatFrom(gBack.data(), gWinDC.w, gWinDC.h, 32, gWinDC.w * 4, SDL_PIXELFORMAT_RGB888);
    if (!src) return;
    SDL_SetSurfaceBlendMode(src, SDL_BLENDMODE_NONE);
    SDL_BlitSurface(src, nullptr, ws, nullptr);
    SDL_FreeSurface(src);
    SDL_UpdateWindowSurface(gWin);
}

// ---- keys
int vkOf(const SDL_Keysym& k) {
    SDL_Keycode s = k.sym;
    if (s >= 'a' && s <= 'z') return 'A' + (s - 'a');
    if (s >= '0' && s <= '9') return s;
    if (s >= SDLK_F1 && s <= SDLK_F12) return VK_F1 + (s - SDLK_F1);
    if (s >= SDLK_F13 && s <= SDLK_F24) return VK_F13 + (s - SDLK_F13);
    bool num = (SDL_GetModState() & KMOD_NUM) != 0;
    switch (s) {
        case SDLK_RETURN: case SDLK_KP_ENTER: return VK_RETURN;
        case SDLK_ESCAPE: return VK_ESCAPE;
        case SDLK_BACKSPACE: return VK_BACK;
        case SDLK_TAB: return VK_TAB;
        case SDLK_SPACE: return VK_SPACE;
        case SDLK_INSERT: return VK_INSERT;
        case SDLK_DELETE: return VK_DELETE;
        case SDLK_HOME: return VK_HOME;
        case SDLK_END: return VK_END;
        case SDLK_PAGEUP: return VK_PRIOR;
        case SDLK_PAGEDOWN: return VK_NEXT;
        case SDLK_LEFT: return VK_LEFT;
        case SDLK_RIGHT: return VK_RIGHT;
        case SDLK_UP: return VK_UP;
        case SDLK_DOWN: return VK_DOWN;
        case SDLK_LSHIFT: case SDLK_RSHIFT: return VK_SHIFT;
        case SDLK_LCTRL: case SDLK_RCTRL: return VK_CONTROL;
        case SDLK_LALT: case SDLK_RALT: case SDLK_MODE: return VK_MENU;
        case SDLK_LGUI: return VK_LWIN;
        case SDLK_RGUI: return VK_RWIN;
        case SDLK_APPLICATION: case SDLK_MENU: return VK_APPS;
        case SDLK_CAPSLOCK: return VK_CAPITAL;
        case SDLK_NUMLOCKCLEAR: return VK_NUMLOCK;
        case SDLK_SCROLLLOCK: return VK_SCROLL;
        case SDLK_PAUSE: return VK_PAUSE;
        case SDLK_PRINTSCREEN: return VK_SNAPSHOT;
        case SDLK_KP_PLUS: return VK_ADD;
        case SDLK_KP_MINUS: return VK_SUBTRACT;
        case SDLK_KP_MULTIPLY: return VK_MULTIPLY;
        case SDLK_KP_DIVIDE: return VK_DIVIDE;
        case SDLK_KP_0: return num ? VK_NUMPAD0 : VK_INSERT;
        case SDLK_KP_1: return num ? VK_NUMPAD1 : VK_END;
        case SDLK_KP_2: return num ? VK_NUMPAD2 : VK_DOWN;
        case SDLK_KP_3: return num ? VK_NUMPAD3 : VK_NEXT;
        case SDLK_KP_4: return num ? VK_NUMPAD4 : VK_LEFT;
        case SDLK_KP_5: return num ? VK_NUMPAD5 : VK_CLEAR;
        case SDLK_KP_6: return num ? VK_NUMPAD6 : VK_RIGHT;
        case SDLK_KP_7: return num ? VK_NUMPAD7 : VK_HOME;
        case SDLK_KP_8: return num ? VK_NUMPAD8 : VK_UP;
        case SDLK_KP_9: return num ? VK_NUMPAD9 : VK_PRIOR;
        case SDLK_KP_PERIOD: return num ? VK_DECIMAL : VK_DELETE;
        default: break;
    }
    switch (k.scancode) {  // the punctuation keys by position, as Windows names them on a US keyboard
        case SDL_SCANCODE_SEMICOLON: return VK_OEM_1;
        case SDL_SCANCODE_EQUALS: return VK_OEM_PLUS;
        case SDL_SCANCODE_COMMA: return VK_OEM_COMMA;
        case SDL_SCANCODE_MINUS: return VK_OEM_MINUS;
        case SDL_SCANCODE_PERIOD: return VK_OEM_PERIOD;
        case SDL_SCANCODE_SLASH: return VK_OEM_2;
        case SDL_SCANCODE_GRAVE: return VK_OEM_3;
        case SDL_SCANCODE_LEFTBRACKET: return VK_OEM_4;
        case SDL_SCANCODE_BACKSLASH: return VK_OEM_5;
        case SDL_SCANCODE_RIGHTBRACKET: return VK_OEM_6;
        case SDL_SCANCODE_APOSTROPHE: return VK_OEM_7;
        case SDL_SCANCODE_NONUSBACKSLASH: return VK_OEM_102;
        case SDL_SCANCODE_A: case SDL_SCANCODE_B: case SDL_SCANCODE_C: case SDL_SCANCODE_D: case SDL_SCANCODE_E:
        case SDL_SCANCODE_F: case SDL_SCANCODE_G: case SDL_SCANCODE_H: case SDL_SCANCODE_I: case SDL_SCANCODE_J:
        case SDL_SCANCODE_K: case SDL_SCANCODE_L: case SDL_SCANCODE_M: case SDL_SCANCODE_N: case SDL_SCANCODE_O:
        case SDL_SCANCODE_P: case SDL_SCANCODE_Q: case SDL_SCANCODE_R: case SDL_SCANCODE_S: case SDL_SCANCODE_T:
        case SDL_SCANCODE_U: case SDL_SCANCODE_V: case SDL_SCANCODE_W: case SDL_SCANCODE_X: case SDL_SCANCODE_Y:
        case SDL_SCANCODE_Z:
            return 'A' + (k.scancode - SDL_SCANCODE_A);  // a non-Latin layout: the key's position
        case SDL_SCANCODE_1: case SDL_SCANCODE_2: case SDL_SCANCODE_3: case SDL_SCANCODE_4: case SDL_SCANCODE_5:
        case SDL_SCANCODE_6: case SDL_SCANCODE_7: case SDL_SCANCODE_8: case SDL_SCANCODE_9:
            return '1' + (k.scancode - SDL_SCANCODE_1);
        case SDL_SCANCODE_0: return '0';
        default: return 0;
    }
}
bool altGr() { return (SDL_GetModState() & (KMOD_RALT | KMOD_MODE)) != 0; }
bool altDown() { return (SDL_GetModState() & KMOD_ALT) != 0; }
bool ctrlDown() { return (SDL_GetModState() & KMOD_CTRL) != 0; }
bool shiftDown() { return (SDL_GetModState() & KMOD_SHIFT) != 0; }
WPARAM mouseKeys() {
    WPARAM k = 0;
    if (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK) k |= MK_LBUTTON;
    if (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK) k |= MK_RBUTTON;
    if (shiftDown()) k |= MK_SHIFT;
    if (ctrlDown()) k |= MK_CONTROL;
    return k;
}

void onEvent(const SDL_Event& e) {
    switch (e.type) {
        case SDL_QUIT:
            post(WM_CLOSE, 0, 0);
            break;
        case SDL_WINDOWEVENT:
            switch (e.window.event) {
                case SDL_WINDOWEVENT_CLOSE: post(WM_CLOSE, 0, 0); break;
                case SDL_WINDOWEVENT_SIZE_CHANGED:
                    sizeBack();
                    post(WM_SIZE, 0, MAKELPARAM(gWinDC.w, gWinDC.h));
                    gDirty = true;
                    break;
                case SDL_WINDOWEVENT_EXPOSED: case SDL_WINDOWEVENT_SHOWN: case SDL_WINDOWEVENT_RESTORED:
                    gDirty = true;
                    break;
                case SDL_WINDOWEVENT_FOCUS_GAINED:
                    gFocused = true;
                    post(WM_ACTIVATEAPP, 1, 0);
                    post(WM_SETFOCUS, 0, 0);
                    break;
                case SDL_WINDOWEVENT_FOCUS_LOST:
                    gFocused = false;
                    memset(gKeyDown, 0, sizeof gKeyDown);
                    post(WM_ACTIVATEAPP, 0, 0);
                    post(WM_KILLFOCUS, 0, 0);
                    break;
                default: break;
            }
            break;
        case SDL_KEYDOWN: {
            int vk = vkOf(e.key.keysym);
            if (!vk) break;
            bool was = gKeyDown[vk & 255];
            gKeyDown[vk & 255] = true;
            bool alt = altDown() && !altGr(), ctrl = ctrlDown();
            LPARAM lp = 1 | ((e.key.repeat || was) ? 0x40000000 : 0);
            post((alt && !ctrl) || vk == VK_F10 ? WM_SYSKEYDOWN : WM_KEYDOWN, (WPARAM)vk, lp);
            // the characters TranslateMessage would add for keys that are not text
            if (!alt) {
                if (vk == VK_RETURN) post(WM_CHAR, ctrl ? 10 : 13, lp);
                else if (vk == VK_BACK) post(WM_CHAR, ctrl ? 127 : 8, lp);
                else if (vk == VK_TAB && !ctrl) post(WM_CHAR, 9, lp);
                else if (vk == VK_ESCAPE) post(WM_CHAR, 27, lp);
                else if (ctrl && vk >= 'A' && vk <= 'Z') post(WM_CHAR, (WPARAM)(vk - 'A' + 1), lp);
            } else if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
                post(WM_SYSCHAR, (WPARAM)((vk >= 'A' && vk <= 'Z' && !shiftDown()) ? vk + 32 : vk), lp);
            }
            break;
        }
        case SDL_KEYUP: {
            int vk = vkOf(e.key.keysym);
            if (!vk) break;
            gKeyDown[vk & 255] = false;
            bool sys = vk == VK_MENU ? !ctrlDown() : (altDown() && !altGr() && !ctrlDown());
            post(sys ? WM_SYSKEYUP : WM_KEYUP, (WPARAM)vk, (LPARAM)0xC0000001);
            break;
        }
        case SDL_TEXTINPUT: {
            // Alt+letter and Ctrl+letter are commands on Windows, not text (AltGr still types)
            if ((altDown() && !altGr()) || (ctrlDown() && !altGr())) break;
            std::wstring w = rwW(e.text.text);
            for (wchar_t c : w)
                if ((uint32_t)c >= 32 && c != 127) post(WM_CHAR, (WPARAM)c, 1);
            break;
        }
        case SDL_MOUSEBUTTONDOWN:
            if (e.button.button == SDL_BUTTON_LEFT)
                post(e.button.clicks >= 2 && e.button.clicks % 2 == 0 ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN, mouseKeys() | MK_LBUTTON,
                     MAKELPARAM(e.button.x, e.button.y));
            else if (e.button.button == SDL_BUTTON_RIGHT) post(WM_RBUTTONDOWN, mouseKeys() | MK_RBUTTON, MAKELPARAM(e.button.x, e.button.y));
            else if (e.button.button == SDL_BUTTON_MIDDLE) post(WM_MBUTTONDOWN, mouseKeys(), MAKELPARAM(e.button.x, e.button.y));
            break;
        case SDL_MOUSEBUTTONUP:
            if (e.button.button == SDL_BUTTON_LEFT) post(WM_LBUTTONUP, mouseKeys(), MAKELPARAM(e.button.x, e.button.y));
            else if (e.button.button == SDL_BUTTON_RIGHT) post(WM_RBUTTONUP, mouseKeys(), MAKELPARAM(e.button.x, e.button.y));
            break;
        case SDL_MOUSEMOTION:
            post(WM_MOUSEMOVE, mouseKeys(), MAKELPARAM(e.motion.x, e.motion.y));
            break;
        case SDL_MOUSEWHEEL: {
            int x, y;
            SDL_GetMouseState(&x, &y);
            int d = e.wheel.y * WHEEL_DELTA * (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1);
            if (d) post(WM_MOUSEWHEEL, MAKEWPARAM(mouseKeys(), (short)d), MAKELPARAM(x, y));
            break;
        }
        case SDL_DROPFILE:
            if (!gPendingDrop) gPendingDrop = new Drop;
            gPendingDrop->files.push_back(rwWinPath(e.drop.file));
            SDL_free(e.drop.file);
            break;
        case SDL_DROPCOMPLETE:
            if (gPendingDrop) {
                post(WM_DROPFILES, (WPARAM)gPendingDrop, 0);
                gPendingDrop = nullptr;
            }
            break;
        default: break;
    }
}

// the next thing to do when the queue is empty: a timer that is due, else painting
bool idleMessage(MSG* m) {
    ULONGLONG now = GetTickCount64();
    for (Timer& t : gTimers)
        if (now >= t.due) {
            t.due = now + t.ms;
            *m = MSG{};
            m->hwnd = t.hwnd;
            m->message = WM_TIMER;
            m->wParam = t.id;
            m->lParam = (LPARAM)t.proc;
            m->time = (DWORD)now;
            return true;
        }
    if (gDirty && gShown && gProc) {
        gDirty = false;
        *m = MSG{};
        m->hwnd = kHwnd;
        m->message = WM_PAINT;
        m->time = (DWORD)now;
        return true;
    }
    return false;
}
int waitMs() {
    ULONGLONG now = GetTickCount64(), best = now + 1000;
    for (const Timer& t : gTimers) best = std::min(best, t.due);
    return best <= now ? 0 : (int)(best - now);
}
bool popQueue(MSG* m) {
    std::lock_guard<std::mutex> lk(gQueueMx);
    if (gQueue.empty()) return false;
    *m = gQueue.front();
    gQueue.pop_front();
    return true;
}
bool ensureSdl() {
    static bool tried = false, ok = false;
    if (!tried) {
        tried = true;
        SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
        SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
        SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");  // plain X11 blits: no OpenGL context for a text screen
        SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
        ok = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) == 0;
        if (!ok) fprintf(stderr, "RetroWrite: cannot open the display: %s\n", SDL_GetError());
        else {
            gWakeEvent = SDL_RegisterEvents(1);
            SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
            SDL_StartTextInput();
        }
    }
    return ok;
}
}  // namespace

// ================================================================== window
ATOM RegisterClassExW(const WNDCLASSEXW* wc) {
    gProc = wc->lpfnWndProc;
    return 1;
}
extern "C" {
extern const unsigned char rw_icon_start[], rw_icon_end[];  // res/icon64.png, see linux/res.S
}
bool rwDecodePicture(const unsigned char* data, size_t n, int& w, int& h, std::vector<uint32_t>& argb);  // picture_linux.cpp
HWND CreateWindowExW(DWORD, const wchar_t*, const wchar_t* title, DWORD style, int x, int y, int w, int h, HWND, HMENU, HINSTANCE, void* param) {
    if (gWin || !ensureSdl()) return nullptr;
    gStyle = style;
    w = std::max(w, gMinW);
    h = std::max(h, gMinH);
    SDL_Rect area;
    if (SDL_GetDisplayUsableBounds(0, &area) == 0) {  // never bigger than the screen (a netbook's is 1024x600)
        w = std::min(w, area.w);
        h = std::min(h, area.h);
    }
    gWin = SDL_CreateWindow(rwU8(title).c_str(), x == CW_USEDEFAULT ? SDL_WINDOWPOS_CENTERED : x, y == CW_USEDEFAULT ? SDL_WINDOWPOS_CENTERED : y, w, h,
                            SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
    if (!gWin) {
        fprintf(stderr, "RetroWrite: cannot create the window: %s\n", SDL_GetError());
        return nullptr;
    }
    SDL_SetWindowMinimumSize(gWin, gMinW, gMinH);
    {
        int iw = 0, ih = 0;
        std::vector<uint32_t> px;
        if (rwDecodePicture(rw_icon_start, (size_t)(rw_icon_end - rw_icon_start), iw, ih, px)) {
            if (SDL_Surface* icon = SDL_CreateRGBSurfaceWithFormatFrom(px.data(), iw, ih, 32, iw * 4, SDL_PIXELFORMAT_ARGB8888)) {
                SDL_SetWindowIcon(gWin, icon);
                SDL_FreeSurface(icon);
            }
        }
    }
    sizeBack();
    gDestroyed = false;
    CREATESTRUCTW cs = {param};
    if (gProc) gProc(kHwnd, WM_CREATE, 0, (LPARAM)&cs);
    return kHwnd;
}
BOOL DestroyWindow(HWND) {
    if (!gWin || gDestroyed) return FALSE;
    gDestroyed = true;
    if (gProc) gProc(kHwnd, WM_DESTROY, 0, 0);
    gTimers.clear();
    SDL_DestroyWindow(gWin);
    gWin = nullptr;
    return TRUE;
}
static void showFirst() {
    if (gShown || !gWin) return;
    gShown = true;
    SDL_ShowWindow(gWin);
    SDL_RaiseWindow(gWin);
    sizeBack();
    post(WM_SIZE, 0, MAKELPARAM(gWinDC.w, gWinDC.h));
    gDirty = true;
}
BOOL ShowWindow(HWND, int cmd) {
    if (!gWin) return FALSE;
    switch (cmd) {
        case SW_HIDE: SDL_HideWindow(gWin); gShown = false; return TRUE;
        case SW_SHOWMAXIMIZED: showFirst(); SDL_MaximizeWindow(gWin); break;
        case SW_MINIMIZE: case SW_SHOWMINIMIZED: case SW_SHOWMINNOACTIVE: showFirst(); SDL_MinimizeWindow(gWin); break;
        case SW_RESTORE: showFirst(); SDL_RestoreWindow(gWin); break;
        default: showFirst(); break;
    }
    return TRUE;
}
BOOL UpdateWindow(HWND) { return TRUE; }
BOOL IsWindow(HWND h) { return h == kHwnd && gWin && !gDestroyed; }
BOOL IsIconic(HWND) { return gWin && (SDL_GetWindowFlags(gWin) & SDL_WINDOW_MINIMIZED); }
BOOL IsZoomed(HWND) { return gWin && (SDL_GetWindowFlags(gWin) & SDL_WINDOW_MAXIMIZED); }
BOOL IsWindowVisible(HWND) { return gShown; }
BOOL GetClientRect(HWND, RECT* r) {
    int w = 0, h = 0;
    if (gWin) SDL_GetWindowSize(gWin, &w, &h);
    *r = RECT{0, 0, w, h};
    return gWin != nullptr;
}
BOOL GetWindowRect(HWND, RECT* r) {
    int x = 0, y = 0, w = 0, h = 0;
    if (gWin) {
        SDL_GetWindowPosition(gWin, &x, &y);
        SDL_GetWindowSize(gWin, &w, &h);
    }
    *r = RECT{x, y, x + w, y + h};
    return gWin != nullptr;
}
BOOL SetWindowPos(HWND, HWND, int x, int y, int w, int h, UINT flags) {
    if (!gWin) return FALSE;
    if (gFullscreen) return TRUE;  // the full-screen window is placed by the desktop
    if (!(flags & SWP_NOMOVE)) SDL_SetWindowPosition(gWin, x, y);
    if (!(flags & SWP_NOSIZE)) SDL_SetWindowSize(gWin, std::max(w, gMinW), std::max(h, gMinH));
    if (flags & SWP_SHOWWINDOW) showFirst();
    return TRUE;
}
BOOL MoveWindow(HWND h, int x, int y, int w, int cy, BOOL) { return SetWindowPos(h, nullptr, x, y, w, cy, 0); }
BOOL SetWindowTextW(HWND, const wchar_t* text) {
    if (gWin) SDL_SetWindowTitle(gWin, rwU8(text).c_str());
    return TRUE;
}
LONG_PTR GetWindowLongPtrW(HWND, int idx) { return idx == GWL_STYLE ? (LONG_PTR)gStyle : 0; }
LONG_PTR SetWindowLongPtrW(HWND, int idx, LONG_PTR v) {
    if (idx != GWL_STYLE) return 0;
    LONG_PTR old = (LONG_PTR)gStyle;
    gStyle = (DWORD)v;
    // a window without its caption and frame is how the host goes full screen
    bool full = (gStyle & WS_CAPTION) != WS_CAPTION;
    if (gWin && full != gFullscreen) {
        gFullscreen = full;
        SDL_SetWindowFullscreen(gWin, full ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        sizeBack();
        gDirty = true;
    }
    return old;
}
BOOL GetWindowPlacement(HWND h, WINDOWPLACEMENT* p) {
    if (!gWin) return FALSE;
    p->flags = 0;
    Uint32 f = SDL_GetWindowFlags(gWin);
    p->showCmd = (f & SDL_WINDOW_MAXIMIZED) ? SW_SHOWMAXIMIZED : (f & SDL_WINDOW_MINIMIZED) ? SW_SHOWMINIMIZED : SW_SHOWNORMAL;
    static RECT normal = {0, 0, 0, 0};
    if (!(f & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED | SDL_WINDOW_FULLSCREEN_DESKTOP)) || normal.right == 0) GetWindowRect(h, &normal);
    p->rcNormalPosition = normal;
    p->ptMinPosition = p->ptMaxPosition = POINT{-1, -1};
    return TRUE;
}
BOOL SetWindowPlacement(HWND, const WINDOWPLACEMENT* p) {
    if (!gWin) return FALSE;
    const RECT& r = p->rcNormalPosition;
    int w = r.right - r.left, h = r.bottom - r.top;
    SDL_Rect area;
    if (w > 0 && h > 0 && !gFullscreen) {
        int x = r.left, y = r.top;
        if (SDL_GetDisplayUsableBounds(0, &area) == 0) {  // keep it on the screen
            w = std::min(w, area.w);
            h = std::min(h, area.h);
            x = std::clamp(x, area.x, std::max(area.x, area.x + area.w - w));
            y = std::clamp(y, area.y, std::max(area.y, area.y + area.h - h));
        }
        SDL_SetWindowSize(gWin, std::max(w, gMinW), std::max(h, gMinH));
        SDL_SetWindowPosition(gWin, x, y);
    }
    ShowWindow(kHwnd, (int)p->showCmd);
    return TRUE;
}
BOOL AdjustWindowRectEx(RECT*, DWORD, BOOL, DWORD) { return TRUE; }  // sizes are client sizes here
BOOL SystemParametersInfoW(UINT action, UINT, void* data, UINT) {
    if (action != SPI_GETWORKAREA || !ensureSdl()) return FALSE;
    SDL_Rect a;
    if (SDL_GetDisplayUsableBounds(0, &a) != 0) a = SDL_Rect{0, 0, 1024, 600};
    // leave room for the window's title bar and frame, which SDL does not count
    *(RECT*)data = RECT{a.x, a.y, a.x + a.w, a.y + std::max(240, a.h - 28)};
    return TRUE;
}
int GetSystemMetrics(int idx) {
    SDL_Rect b = {0, 0, 1024, 768};
    if (ensureSdl()) SDL_GetDisplayBounds(0, &b);
    switch (idx) {
        case SM_CXSCREEN: case SM_CXVIRTUALSCREEN: return b.w;
        case SM_CYSCREEN: case SM_CYVIRTUALSCREEN: return b.h;
        case SM_MOUSEPRESENT: return 1;
        case SM_CMOUSEBUTTONS: return 3;
        default: return 0;
    }
}
HMONITOR MonitorFromWindow(HWND, DWORD) { return (HMONITOR)(uintptr_t)1; }
BOOL GetMonitorInfoW(HMONITOR, MONITORINFO* mi) {
    SDL_Rect b = {0, 0, 1024, 768}, u = b;
    int d = gWin ? std::max(0, SDL_GetWindowDisplayIndex(gWin)) : 0;
    SDL_GetDisplayBounds(d, &b);
    if (SDL_GetDisplayUsableBounds(d, &u) != 0) u = b;
    mi->rcMonitor = RECT{b.x, b.y, b.x + b.w, b.y + b.h};
    mi->rcWork = RECT{u.x, u.y, u.x + u.w, u.y + u.h};
    mi->dwFlags = 1;
    return TRUE;
}
HWND GetForegroundWindow() { return gFocused ? kHwnd : nullptr; }
BOOL SetForegroundWindow(HWND) {
    if (gWin) SDL_RaiseWindow(gWin);
    return TRUE;
}
BOOL AllowSetForegroundWindow(DWORD) { return TRUE; }
HWND GetActiveWindow() { return gFocused ? kHwnd : nullptr; }
HWND SetFocus(HWND) { return kHwnd; }
HWND GetFocus() { return gFocused ? kHwnd : nullptr; }
HWND SetCapture(HWND) {
    SDL_CaptureMouse(SDL_TRUE);
    return nullptr;
}
BOOL ReleaseCapture() {
    SDL_CaptureMouse(SDL_FALSE);
    return TRUE;
}
HWND FindWindowW(const wchar_t*, const wchar_t*) { return nullptr; }  // each copy is on its own here
DWORD GetWindowThreadProcessId(HWND, DWORD* pid) {
    if (pid) *pid = GetCurrentProcessId();
    return 1;
}
BOOL InvalidateRect(HWND, const RECT*, BOOL) {
    gDirty = true;
    return TRUE;
}
HDC BeginPaint(HWND, PAINTSTRUCT* ps) {
    sizeBack();
    memset(ps, 0, sizeof *ps);
    ps->hdc = (HDC)&gWinDC;
    ps->rcPaint = RECT{0, 0, gWinDC.w, gWinDC.h};
    return ps->hdc;
}
BOOL EndPaint(HWND, const PAINTSTRUCT*) {
    present();
    return TRUE;
}
HDC GetDC(HWND h) {
    if (!h) return nullptr;  // "the screen": only asked for its settings
    sizeBack();
    return (HDC)&gWinDC;
}
int ReleaseDC(HWND, HDC) { return 1; }
UINT_PTR SetTimer(HWND h, UINT_PTR id, UINT ms, TIMERPROC proc) {
    if (!h) id = ++gNextTimerId;
    for (Timer& t : gTimers)
        if (t.hwnd == h && t.id == id) {
            t.ms = ms;
            t.proc = proc;
            t.due = GetTickCount64() + ms;
            return id;
        }
    gTimers.push_back(Timer{h, id, std::max<UINT>(ms, 10), proc, GetTickCount64() + ms});
    return id;
}
BOOL KillTimer(HWND h, UINT_PTR id) {
    for (size_t i = 0; i < gTimers.size(); ++i)
        if (gTimers[i].hwnd == h && gTimers[i].id == id) {
            gTimers.erase(gTimers.begin() + (long)i);
            return TRUE;
        }
    return FALSE;
}
BOOL GetMessageW(MSG* m, HWND, UINT, UINT) {
    for (;;) {
        if (gQuit) {
            std::lock_guard<std::mutex> lk(gQueueMx);
            if (gQueue.empty()) {
                *m = MSG{};
                m->message = WM_QUIT;
                m->wParam = (WPARAM)gQuitCode;
                return FALSE;
            }
        }
        if (popQueue(m)) return TRUE;
        SDL_Event e;
        bool any = false;
        while (SDL_PollEvent(&e)) {
            onEvent(e);
            any = true;
        }
        if (any) continue;
        if (idleMessage(m)) return TRUE;
        if (SDL_WaitEventTimeout(&e, std::clamp(waitMs(), 1, 250))) onEvent(e);
    }
}
BOOL PeekMessageW(MSG* m, HWND, UINT, UINT, UINT remove) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) onEvent(e);
    std::lock_guard<std::mutex> lk(gQueueMx);
    if (gQueue.empty()) return FALSE;
    *m = gQueue.front();
    if (remove & PM_REMOVE) gQueue.pop_front();
    return TRUE;
}
BOOL TranslateMessage(const MSG*) { return TRUE; }  // WM_CHAR is made from the text events above
LRESULT DispatchMessageW(const MSG* m) {
    if (m->message == WM_TIMER && m->lParam) {
        ((TIMERPROC)m->lParam)(m->hwnd, WM_TIMER, (UINT_PTR)m->wParam, m->time);
        return 0;
    }
    if (m->message == WM_PAINT && (!gWin || gDestroyed)) return 0;
    return gProc && m->hwnd == kHwnd ? gProc(m->hwnd, m->message, m->wParam, m->lParam) : 0;
}
BOOL PostMessageW(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (h != kHwnd && h != HWND_BROADCAST) return FALSE;
    post(m, wp, lp);
    if (gWakeEvent) {  // from another thread: wake the loop
        SDL_Event e;
        SDL_zero(e);
        e.type = gWakeEvent;
        SDL_PushEvent(&e);
    }
    return TRUE;
}
LRESULT SendMessageW(HWND h, UINT m, WPARAM wp, LPARAM lp) { return gProc && h == kHwnd ? gProc(h, m, wp, lp) : 0; }
LRESULT SendMessageTimeoutW(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT, UINT, DWORD_PTR* result) {
    if (h != kHwnd || !gProc) return 0;
    LRESULT r = gProc(h, m, wp, lp);
    if (result) *result = (DWORD_PTR)r;
    return 1;
}
void PostQuitMessage(int code) {
    gQuit = true;
    gQuitCode = code;
}
LRESULT DefWindowProcW(HWND h, UINT m, WPARAM, LPARAM) {
    if (m == WM_CLOSE) DestroyWindow(h);
    return 0;
}
HCURSOR LoadCursorW(HINSTANCE, const wchar_t* name) { return (HCURSOR)name; }
HCURSOR SetCursor(HCURSOR c) {
    static HCURSOR cur = (HCURSOR)IDC_ARROW;
    static SDL_Cursor *arrow = nullptr, *wait = nullptr, *ibeam = nullptr;
    HCURSOR old = cur;
    cur = c;
    if (!ensureSdl()) return old;
    if (!arrow) {
        arrow = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
        wait = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_WAIT);
        ibeam = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_IBEAM);
    }
    SDL_SetCursor(c == (HCURSOR)IDC_WAIT ? wait : c == (HCURSOR)IDC_IBEAM ? ibeam : arrow);
    return old;
}
int ShowCursor(BOOL show) { return SDL_ShowCursor(show ? SDL_ENABLE : SDL_DISABLE); }
HICON LoadIconW(HINSTANCE, const wchar_t*) { return nullptr; }
HANDLE LoadImageW(HINSTANCE, const wchar_t*, UINT, int, int, UINT) { return nullptr; }
BOOL GetCursorPos(POINT* p) {
    int x, y;
    SDL_GetGlobalMouseState(&x, &y);
    *p = POINT{x, y};
    return TRUE;
}
BOOL ScreenToClient(HWND, POINT* p) {
    int x = 0, y = 0;
    if (gWin) SDL_GetWindowPosition(gWin, &x, &y);
    p->x -= x;
    p->y -= y;
    return TRUE;
}
BOOL ClientToScreen(HWND, POINT* p) {
    int x = 0, y = 0;
    if (gWin) SDL_GetWindowPosition(gWin, &x, &y);
    p->x += x;
    p->y += y;
    return TRUE;
}
SHORT GetKeyState(int vk) {
    SDL_Keymod m = SDL_GetModState();
    bool down = false, toggled = false;
    switch (vk) {
        case VK_SHIFT: down = m & KMOD_SHIFT; break;
        case VK_LSHIFT: down = m & KMOD_LSHIFT; break;
        case VK_RSHIFT: down = m & KMOD_RSHIFT; break;
        case VK_CONTROL: down = m & KMOD_CTRL; break;
        case VK_LCONTROL: down = m & KMOD_LCTRL; break;
        case VK_RCONTROL: down = m & KMOD_RCTRL; break;
        case VK_MENU: down = m & (KMOD_ALT | KMOD_MODE); break;
        case VK_LMENU: down = m & KMOD_LALT; break;
        case VK_RMENU: down = m & (KMOD_RALT | KMOD_MODE); break;
        case VK_CAPITAL: toggled = m & KMOD_CAPS; down = gKeyDown[VK_CAPITAL]; break;
        case VK_NUMLOCK: toggled = m & KMOD_NUM; down = gKeyDown[VK_NUMLOCK]; break;
#if SDL_VERSION_ATLEAST(2, 0, 18)
        case VK_SCROLL: toggled = m & KMOD_SCROLL; down = gKeyDown[VK_SCROLL]; break;
#else
        case VK_SCROLL: down = gKeyDown[VK_SCROLL]; break;
#endif
        case VK_LBUTTON: down = SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_LMASK; break;
        case VK_RBUTTON: down = SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK; break;
        default: down = vk >= 0 && vk < 256 && gKeyDown[vk]; break;
    }
    return (SHORT)((down ? 0x8000 : 0) | (toggled ? 1 : 0));
}
SHORT GetAsyncKeyState(int vk) { return GetKeyState(vk); }
static const struct { int vk; char plain, shifted; } kOem[] = {
    {VK_OEM_1, ';', ':'}, {VK_OEM_PLUS, '=', '+'}, {VK_OEM_COMMA, ',', '<'}, {VK_OEM_MINUS, '-', '_'}, {VK_OEM_PERIOD, '.', '>'},
    {VK_OEM_2, '/', '?'}, {VK_OEM_3, '`', '~'}, {VK_OEM_4, '[', '{'}, {VK_OEM_5, '\\', '|'}, {VK_OEM_6, ']', '}'},
    {VK_OEM_7, '\'', '"'}, {VK_OEM_102, '\\', '|'}};
UINT MapVirtualKeyW(UINT code, UINT type) {
    if (type != MAPVK_VK_TO_CHAR) return 0;
    if ((code >= 'A' && code <= 'Z') || (code >= '0' && code <= '9') || code == VK_SPACE) return code;
    if (code == VK_RETURN) return 13;
    if (code == VK_TAB) return 9;
    if (code == VK_BACK) return 8;
    if (code == VK_ESCAPE) return 27;
    if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9) return '0' + (code - VK_NUMPAD0);
    if (code == VK_MULTIPLY) return '*';
    if (code == VK_ADD) return '+';
    if (code == VK_SUBTRACT) return '-';
    if (code == VK_DECIMAL) return '.';
    if (code == VK_DIVIDE) return '/';
    for (const auto& o : kOem)
        if ((UINT)o.vk == code) return (UINT)o.plain;
    return 0;
}
SHORT VkKeyScanW(wchar_t ch) {
    if (ch >= L'a' && ch <= L'z') return (SHORT)(ch - 32);
    if (ch >= L'A' && ch <= L'Z') return (SHORT)(ch | 0x100);
    if ((ch >= L'0' && ch <= L'9') || ch == L' ') return (SHORT)ch;
    if (ch == L'\r' || ch == L'\n') return VK_RETURN;
    if (ch == L'\t') return VK_TAB;
    static const char* shiftedDigits = ")!@#$%^&*(";
    if (const char* p = ch < 128 && ch ? strchr(shiftedDigits, (char)ch) : nullptr) return (SHORT)(('0' + (p - shiftedDigits)) | 0x100);
    for (const auto& o : kOem) {
        if (ch == (wchar_t)o.plain) return (SHORT)o.vk;
        if (ch == (wchar_t)o.shifted) return (SHORT)(o.vk | 0x100);
    }
    return -1;
}
int GetKeyboardType(int which) { return which == 0 ? 4 : which == 2 ? 12 : 0; }
BOOL SetProcessDPIAware() { return TRUE; }
UINT GetDpiForWindow(HWND) { return 96; }
HMENU GetSystemMenu(HWND, BOOL) { return nullptr; }
int GetMenuItemCount(HMENU) { return 0; }
int GetMenuStringW(HMENU, UINT, wchar_t* buf, int n, UINT) {
    if (buf && n) buf[0] = 0;
    return 0;
}
BOOL DestroyMenu(HMENU) { return TRUE; }
HMENU CreatePopupMenu() { return nullptr; }
UINT GetMenuItemID(HMENU, int) { return (UINT)-1; }
UINT SendInput(UINT, INPUT*, int) { return 0; }
BOOL EnumDisplayDevicesW(const wchar_t*, DWORD i, DISPLAY_DEVICEW* dd, DWORD) {
    if (i != 0 || !ensureSdl()) return FALSE;
    wcscpy(dd->DeviceName, L"\\\\.\\DISPLAY1");
    const char* drv = SDL_GetCurrentVideoDriver();
    std::wstring name = rwW(std::string(drv ? drv : "video") + " display");
    wcsncpy(dd->DeviceString, name.c_str(), 127);
    dd->DeviceString[127] = 0;
    dd->StateFlags = DISPLAY_DEVICE_PRIMARY_DEVICE;
    return TRUE;
}
void DragAcceptFiles(HWND, BOOL) {}
UINT DragQueryFileW(HDROP drop, UINT i, wchar_t* buf, UINT n) {
    Drop* d = (Drop*)drop;
    if (!d) return 0;
    if (i == 0xFFFFFFFFu) return (UINT)d->files.size();
    if (i >= d->files.size()) return 0;
    const std::wstring& f = d->files[i];
    if (!buf) return (UINT)f.size();
    std::wstring s = f.substr(0, n ? n - 1 : 0);
    wcscpy(buf, s.c_str());
    return (UINT)s.size();
}
void DragFinish(HDROP drop) { delete (Drop*)drop; }

// ================================================================== message boxes and common dialogs
static int showBox(const std::string& text, const std::string& title, UINT type) {
    ensureSdl();
    struct B { int id; const char* label; };
    std::vector<B> bs;
    switch (type & 0xF) {
        case MB_OKCANCEL: bs = {{IDOK, "OK"}, {IDCANCEL, "Cancel"}}; break;
        case MB_YESNOCANCEL: bs = {{IDYES, "Yes"}, {IDNO, "No"}, {IDCANCEL, "Cancel"}}; break;
        case MB_YESNO: bs = {{IDYES, "Yes"}, {IDNO, "No"}}; break;
        case MB_RETRYCANCEL: bs = {{IDRETRY, "Retry"}, {IDCANCEL, "Cancel"}}; break;
        case MB_ABORTRETRYIGNORE: bs = {{IDABORT, "Abort"}, {IDRETRY, "Retry"}, {IDIGNORE, "Ignore"}}; break;
        default: bs = {{IDOK, "OK"}}; break;
    }
    int def = (type & MB_DEFBUTTON3) ? 2 : (type & MB_DEFBUTTON2) ? 1 : 0;
    std::vector<SDL_MessageBoxButtonData> data;
    for (size_t i = 0; i < bs.size(); ++i) {
        SDL_MessageBoxButtonData b = {0, bs[i].id, bs[i].label};
        if ((int)i == def) b.flags |= SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
        if (bs[i].id == IDCANCEL || (bs.size() == 1) || (bs[i].id == IDNO && (type & 0xF) == MB_YESNO)) b.flags |= SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
        data.push_back(b);
    }
    std::reverse(data.begin(), data.end());  // SDL lays the buttons out right to left on X11
    SDL_MessageBoxData box = {};
    UINT icon = type & 0xF0;
    box.flags = icon == MB_ICONERROR ? SDL_MESSAGEBOX_ERROR : icon == MB_ICONWARNING ? SDL_MESSAGEBOX_WARNING : SDL_MESSAGEBOX_INFORMATION;
    box.window = gWin;
    box.title = title.c_str();
    box.message = text.c_str();
    box.numbuttons = (int)data.size();
    box.buttons = data.data();
    int hit = -1;
    if (SDL_ShowMessageBox(&box, &hit) != 0) {
        fprintf(stderr, "%s: %s\n", title.c_str(), text.c_str());  // no display: say it on the terminal
        return bs[(size_t)def].id;
    }
    memset(gKeyDown, 0, sizeof gKeyDown);
    gDirty = true;
    if (hit < 0) return bs.size() == 1 ? IDOK : (type & 0xF) == MB_YESNO ? IDNO : IDCANCEL;
    return hit;
}
int MessageBoxW(HWND, const wchar_t* text, const wchar_t* title, UINT type) { return showBox(rwU8(text), title ? rwU8(title) : "RetroWrite", type); }
int MessageBoxA(HWND, const char* text, const char* title, UINT type) { return showBox(text ? text : "", title ? title : "RetroWrite", type); }
// The looks have their own file prompts; the Windows dialogs behind "browse" are not offered
BOOL GetOpenFileNameW(OPENFILENAMEW*) { return FALSE; }
BOOL GetSaveFileNameW(OPENFILENAMEW*) { return FALSE; }
DWORD CommDlgExtendedError() { return 0; }

// ================================================================== clipboard
namespace {
std::map<UINT, HGLOBAL> gClipData;      // what we put there, by format
std::string gClipText;                  // the text we last set or saw
bool gClipHaveText = false;
DWORD gClipSeq = 1;
std::map<std::wstring, UINT> gClipFormats;
HGLOBAL gClipTextHandle = nullptr;      // the block GetClipboardData(CF_UNICODETEXT) last returned

void dropPrivate() {
    for (auto& kv : gClipData) GlobalFree(kv.second);
    gClipData.clear();
}
// someone else put text on the clipboard: what we held in other formats is stale
void syncClip() {
    if (!ensureSdl()) return;
    char* t = SDL_HasClipboardText() ? SDL_GetClipboardText() : nullptr;
    std::string now = t ? t : "";
    if (t) SDL_free(t);
    if (now != gClipText) {
        gClipText = now;
        gClipHaveText = !now.empty();
        dropPrivate();
        ++gClipSeq;
    }
}
}  // namespace
BOOL OpenClipboard(HWND) {
    syncClip();
    return TRUE;
}
BOOL CloseClipboard() { return TRUE; }
BOOL EmptyClipboard() {
    dropPrivate();
    gClipText.clear();
    gClipHaveText = false;
    if (ensureSdl()) SDL_SetClipboardText("");
    ++gClipSeq;
    return TRUE;
}
HANDLE SetClipboardData(UINT fmt, HANDLE data) {
    if (!data) return nullptr;
    if (fmt == CF_UNICODETEXT) {
        const wchar_t* w = (const wchar_t*)data;
        size_t n = GlobalSize(data) / sizeof(wchar_t), len = 0;
        while (len < n && w[len]) ++len;
        gClipText = rwU8(w, len);
        gClipHaveText = true;
        if (ensureSdl()) SDL_SetClipboardText(gClipText.c_str());
        GlobalFree(data);  // the clipboard owns it from here
        ++gClipSeq;
        return (HANDLE)(uintptr_t)1;
    }
    auto it = gClipData.find(fmt);
    if (it != gClipData.end()) GlobalFree(it->second);
    gClipData[fmt] = data;
    ++gClipSeq;
    return data;
}
HANDLE GetClipboardData(UINT fmt) {
    syncClip();
    if (fmt == CF_UNICODETEXT) {
        if (!gClipHaveText) return nullptr;
        std::wstring w = rwW(gClipText);
        if (gClipTextHandle) GlobalFree(gClipTextHandle);
        gClipTextHandle = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
        memcpy(gClipTextHandle, w.c_str(), (w.size() + 1) * sizeof(wchar_t));
        return gClipTextHandle;
    }
    auto it = gClipData.find(fmt);
    return it == gClipData.end() ? nullptr : it->second;
}
BOOL IsClipboardFormatAvailable(UINT fmt) {
    syncClip();
    if (fmt == CF_UNICODETEXT || fmt == CF_TEXT) return gClipHaveText;
    return gClipData.count(fmt) != 0;
}
UINT RegisterClipboardFormatW(const wchar_t* name) {
    auto it = gClipFormats.find(name);
    if (it != gClipFormats.end()) return it->second;
    UINT id = 0xC000 + (UINT)gClipFormats.size();
    gClipFormats[name] = id;
    return id;
}
DWORD GetClipboardSequenceNumber() {
    syncClip();
    return gClipSeq;
}

// ================================================================== GDI
namespace {
struct GdiObj {
    int kind;  // 1 brush, 2 anything else
    COLORREF color;
};
GdiObj gBlackBrush{1, 0}, gWhiteBrush{1, 0x00FFFFFF}, gNull{2, 0};
DC* dcOf(HDC h) { return (DC*)h; }
uint32_t rgbOf(COLORREF c) { return ((c & 0xFF) << 16) | (c & 0xFF00) | ((c >> 16) & 0xFF); }
}  // namespace

HDC rwCreateMemDC() { return (HDC) new DC; }
void rwSetMemDC(HDC h, uint32_t* bits, int w, int cy) {
    DC* d = dcOf(h);
    d->kind = DC::MEMORY;
    d->bits = bits;
    d->w = w;
    d->h = cy;
}
void rwDeleteMemDC(HDC h) { delete dcOf(h); }

HGDIOBJ GetStockObject(int which) { return which == BLACK_BRUSH ? &gBlackBrush : which == WHITE_BRUSH ? &gWhiteBrush : &gNull; }
HBRUSH CreateSolidBrush(COLORREF c) { return new GdiObj{1, c}; }
HPEN CreatePen(int, int, COLORREF c) { return new GdiObj{2, c}; }
BOOL DeleteObject(HGDIOBJ o) {
    if (o && o != &gBlackBrush && o != &gWhiteBrush && o != &gNull) delete (GdiObj*)o;
    return TRUE;
}
int SetStretchBltMode(HDC dc, int mode) {
    if (!dc) return 0;
    int old = dcOf(dc)->stretchMode;
    dcOf(dc)->stretchMode = mode;
    return old;
}
BOOL SetBrushOrgEx(HDC, int, int, POINT*) { return TRUE; }
int FillRect(HDC dc, const RECT* r, HBRUSH b) {
    DC* d = dcOf(dc);
    if (!d || !d->bits || !b) return 0;
    uint32_t c = rgbOf(((GdiObj*)b)->color);
    int x0 = std::max<int>(0, r->left), y0 = std::max<int>(0, r->top), x1 = std::min<int>(d->w, r->right), y1 = std::min<int>(d->h, r->bottom);
    for (int y = y0; y < y1; ++y) std::fill(d->bits + (size_t)y * d->w + x0, d->bits + (size_t)y * d->w + std::max(x0, x1), c);
    return 1;
}
// src (sw x sh, rows top-down, pitch spitch pixels) scaled into the (x, y, w, h) rectangle of d
static void stretch(DC* d, int x, int y, int w, int h, const uint32_t* src, int spitch, int sx, int sy, int sw, int sh, bool smooth) {
    if (!d || !d->bits || w <= 0 || h <= 0 || sw <= 0 || sh <= 0) return;
    int x0 = std::max(0, x), y0 = std::max(0, y), x1 = std::min(d->w, x + w), y1 = std::min(d->h, y + h);
    if (w == sw && h == sh) {
        for (int yy = y0; yy < y1; ++yy)
            memcpy(d->bits + (size_t)yy * d->w + x0, src + (size_t)(sy + yy - y) * spitch + sx + (x0 - x), (size_t)std::max(0, x1 - x0) * 4);
        return;
    }
    std::vector<int> colA((size_t)std::max(0, x1 - x0) + 1);
    for (int xx = x0; xx <= x1; ++xx) colA[(size_t)(xx - x0)] = sx + (int)((long long)(xx - x) * sw / w);
    bool shrink = smooth && (w < sw || h < sh);
    for (int yy = y0; yy < y1; ++yy) {
        int ya = sy + (int)((long long)(yy - y) * sh / h), yb = sy + (int)((long long)(yy - y + 1) * sh / h);
        uint32_t* out = d->bits + (size_t)yy * d->w;
        if (!shrink) {
            const uint32_t* row = src + (size_t)ya * spitch;
            for (int xx = x0; xx < x1; ++xx) out[xx] = row[colA[(size_t)(xx - x0)]];
            continue;
        }
        if (yb <= ya) yb = ya + 1;
        for (int xx = x0; xx < x1; ++xx) {  // the average of the source pixels that fall on this one
            int xa = colA[(size_t)(xx - x0)], xb = std::max(xa + 1, colA[(size_t)(xx - x0) + 1]);
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int j = ya; j < yb && j < sy + sh; ++j) {
                const uint32_t* row = src + (size_t)j * spitch;
                for (int i = xa; i < xb && i < sx + sw; ++i) {
                    uint32_t p = row[i];
                    r += (p >> 16) & 255;
                    g += (p >> 8) & 255;
                    b += p & 255;
                    ++n;
                }
            }
            out[xx] = n ? ((r / n) << 16) | ((g / n) << 8) | (b / n) : 0;
        }
    }
}
int StretchDIBits(HDC dc, int x, int y, int w, int h, int sx, int sy, int sw, int sh, const void* bits, const BITMAPINFO* bi, UINT, DWORD) {
    DC* d = dcOf(dc);
    if (!d || !bits || bi->bmiHeader.biBitCount != 32) return 0;
    int pw = bi->bmiHeader.biWidth, ph = bi->bmiHeader.biHeight;
    if (ph < 0) {
        stretch(d, x, y, w, h, (const uint32_t*)bits, pw, sx, sy, sw, sh, d->stretchMode == HALFTONE);
    } else {  // a bottom-up bitmap: turn it over first
        std::vector<uint32_t> flip((size_t)pw * ph);
        for (int j = 0; j < ph; ++j) memcpy(&flip[(size_t)j * pw], (const uint32_t*)bits + (size_t)(ph - 1 - j) * pw, (size_t)pw * 4);
        stretch(d, x, y, w, h, flip.data(), pw, sx, ph - sy - sh, sw, sh, d->stretchMode == HALFTONE);
    }
    return sh;
}
int SetDIBitsToDevice(HDC dc, int x, int y, DWORD w, DWORD h, int sx, int sy, UINT, UINT, const void* bits, const BITMAPINFO* bi, UINT u) {
    return StretchDIBits(dc, x, y, (int)w, (int)h, sx, sy, (int)w, (int)h, bits, bi, u, SRCCOPY);
}
BOOL BitBlt(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD) {
    DC *d = dcOf(dst), *s = dcOf(src);
    if (!d || !s || !s->bits) return FALSE;
    w = std::min(w, s->w - sx);
    h = std::min(h, s->h - sy);
    stretch(d, x, y, w, h, s->bits, s->w, sx, sy, w, h, false);
    return TRUE;
}
BOOL StretchBlt(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, int sw, int sh, DWORD) {
    DC *d = dcOf(dst), *s = dcOf(src);
    if (!d || !s || !s->bits) return FALSE;
    stretch(d, x, y, w, h, s->bits, s->w, sx, sy, sw, sh, d->stretchMode == HALFTONE);
    return TRUE;
}
int GetDeviceCaps(HDC dc, int idx) {
    DC* d = dcOf(dc);
    switch (idx) {
        case LOGPIXELSX: case LOGPIXELSY: return 96;
        case HORZRES: return d ? d->w : GetSystemMetrics(SM_CXSCREEN);
        case VERTRES: return d ? d->h : GetSystemMetrics(SM_CYSCREEN);
        default: return 0;
    }
}
BOOL GdiFlush() { return TRUE; }
int MulDiv(int a, int b, int c) { return c ? (int)(((long long)a * b + (c > 0 ? c / 2 : -(-c / 2))) / c) : -1; }

// ---- printing with GDI: not offered. (The looks' own "print" reports that no printer is set
// up; a document can be exported to PDF and printed from there.) The calls exist so that the
// code which would drive a printer links; none of them is reached without a printer DC.
BOOL PrintDlgW(PRINTDLGW* pd) {
    pd->hDC = nullptr;
    return FALSE;
}
BOOL GetDefaultPrinterW(wchar_t* buf, DWORD* n) {
    std::string name;
    if (FILE* f = popen("lpstat -d 2>/dev/null", "r")) {
        char line[512];
        while (fgets(line, sizeof line, f))
            if (const char* colon = strstr(line, "destination") ? strrchr(line, ':') : nullptr) name = colon + 1;
        pclose(f);
    }
    while (!name.empty() && (name.back() == '\n' || name.back() == ' ')) name.pop_back();
    while (!name.empty() && name[0] == ' ') name.erase(0, 1);
    std::wstring w = rwW(name);
    if (w.empty() || !n || w.size() + 1 > *n) return FALSE;
    wcscpy(buf, w.c_str());
    *n = (DWORD)w.size() + 1;
    return TRUE;
}
HDC CreateDCW(const wchar_t*, const wchar_t*, const wchar_t*, const DEVMODEW*) { return nullptr; }
HDC CreateCompatibleDC(HDC) { return nullptr; }
BOOL DeleteDC(HDC) { return TRUE; }
HGDIOBJ SelectObject(HDC, HGDIOBJ) { return nullptr; }
HBITMAP CreateDIBSection(HDC, const BITMAPINFO*, UINT, void** bits, HANDLE, DWORD) {
    if (bits) *bits = nullptr;
    return nullptr;
}
HBITMAP CreateCompatibleBitmap(HDC, int, int) { return nullptr; }
HFONT CreateFontIndirectW(const LOGFONTW*) { return nullptr; }
HFONT CreateFontW(int, int, int, int, int, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, const wchar_t*) { return nullptr; }
HRGN CreateRectRgn(int, int, int, int) { return nullptr; }
int SelectClipRgn(HDC, HRGN) { return 0; }
int IntersectClipRect(HDC, int, int, int, int) { return 0; }
int SaveDC(HDC) { return 1; }
BOOL RestoreDC(HDC, int) { return TRUE; }
int SetBkMode(HDC, int) { return 0; }
COLORREF SetBkColor(HDC, COLORREF) { return 0; }
COLORREF SetTextColor(HDC, COLORREF) { return 0; }
UINT SetTextAlign(HDC, UINT) { return 0; }
int SetMapMode(HDC, int) { return 0; }
BOOL Rectangle(HDC, int, int, int, int) { return FALSE; }
BOOL MoveToEx(HDC, int, int, POINT*) { return FALSE; }
BOOL LineTo(HDC, int, int) { return FALSE; }
BOOL GetTextMetricsW(HDC, TEXTMETRICW* tm) {
    memset(tm, 0, sizeof *tm);
    return FALSE;
}
BOOL GetTextExtentPoint32W(HDC, const wchar_t*, int, SIZE* sz) {
    sz->cx = sz->cy = 0;
    return FALSE;
}
BOOL ExtTextOutW(HDC, int, int, UINT, const RECT*, const wchar_t*, UINT, const INT*) { return FALSE; }
BOOL TextOutW(HDC, int, int, const wchar_t*, int) { return FALSE; }
int StartDocW(HDC, const DOCINFOW*) { return -1; }
int EndDoc(HDC) { return -1; }
int AbortDoc(HDC) { return -1; }
int StartPage(HDC) { return -1; }
int EndPage(HDC) { return -1; }

// ================================================================== program entry
// Windows hands the program its command line as one string; here it is rebuilt from argv with
// file arguments turned into Windows-style paths. RetroWrite's switches start with a slash
// (/wp51); since a Unix path does too, "--wp51" is accepted for them as well.
namespace {
std::wstring gCmdLine;
std::vector<std::wstring> gArgs;
}
wchar_t* GetCommandLineW() { return &gCmdLine[0]; }
wchar_t** CommandLineToArgvW(const wchar_t*, int* argc) {
    size_t bytes = (gArgs.size() + 1) * sizeof(wchar_t*);
    for (const std::wstring& a : gArgs) bytes += (a.size() + 1) * sizeof(wchar_t);
    wchar_t** v = (wchar_t**)malloc(bytes);  // one block, freed with LocalFree like the real one
    wchar_t* text = (wchar_t*)(v + gArgs.size() + 1);
    for (size_t i = 0; i < gArgs.size(); ++i) {
        v[i] = text;
        wcscpy(text, gArgs[i].c_str());
        text += gArgs[i].size() + 1;
    }
    v[gArgs.size()] = nullptr;
    *argc = (int)gArgs.size();
    return v;
}
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show);
int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);
    setlocale(LC_CTYPE, "");
    gArgs.push_back(rwWinPath(rwExePath()));
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a.size() > 2 && a[0] == '-' && a[1] == '-') {
            gArgs.push_back(L"/" + rwW(a.substr(2)));
            continue;
        }
        bool path = !rwLooksWin(a.c_str()) && a.find("://") == std::string::npos;
        if (path && a[0] == '/') {  // "/wp51" is a switch unless there is such a file or folder
            struct stat st;
            std::string dir = a.substr(0, a.rfind('/'));
            path = stat(a.c_str(), &st) == 0 || (a.find('/', 1) != std::string::npos && stat(dir.c_str(), &st) == 0);
        }
        if (path && a[0] == '/') gArgs.push_back(rwWinPath(a));
        else if (path) {
            std::wstring w = rwW(a);
            std::replace(w.begin(), w.end(), L'/', L'\\');
            gArgs.push_back(w);
        } else gArgs.push_back(rwW(a));
    }
    for (size_t i = 0; i < gArgs.size(); ++i) {
        if (i) gCmdLine += L' ';
        gCmdLine += gArgs[i].find(L' ') != std::wstring::npos ? L"\"" + gArgs[i] + L"\"" : gArgs[i];
    }
    std::wstring tail;
    for (size_t i = 1; i < gArgs.size(); ++i) tail += (i > 1 ? L" " : L"") + gArgs[i];
    int rc = wWinMain((HINSTANCE)(uintptr_t)1, nullptr, &tail[0], SW_SHOWNORMAL);
    if (gWin) SDL_DestroyWindow(gWin);
    SDL_Quit();
    return rc;
}
