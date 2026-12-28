// The game stops drawing when its window is not in front, which would freeze the picture in the headset whenever a
// SteamVR or desktop window takes over. While the headset is showing the game, it is told that it is still in front.
#pragma once
static bool holdFocus() { return g_xrReady && !g_xrGone; }   // from the moment a headset is found: the game also waits for focus while starting
static HWND g_wnd; static WNDPROC g_gameProc;
static decltype(&GetForegroundWindow) oGetForeground; static decltype(&GetActiveWindow) oGetActive; static decltype(&GetFocus) oGetFocus; static decltype(&IsIconic) oIsIconic;
static HWND WINAPI hGetForeground() { return holdFocus() && g_wnd ? g_wnd : oGetForeground(); }
static HWND WINAPI hGetActive() { return holdFocus() && g_wnd ? g_wnd : oGetActive(); }
static HWND WINAPI hGetFocus() { return holdFocus() && g_wnd ? g_wnd : oGetFocus(); }
static BOOL WINAPI hIsIconic(HWND w) { return holdFocus() && w == g_wnd ? FALSE : oIsIconic(w); }
static bool g_inputLog;   // testing: log what input reaches the game's window
static void logInput(HWND w, UINT m, WPARAM a, LPARAM b) {
    static int moves, keys, other;
    if (m == WM_MOUSEMOVE ? moves++ < 12 : (m >= WM_LBUTTONDOWN && m <= WM_MOUSEWHEEL) || (m >= WM_KEYFIRST && m <= WM_KEYLAST) ? keys++ < 40 : (m == WM_ACTIVATE || m == WM_ACTIVATEAPP || m == WM_SETFOCUS || m == WM_KILLFOCUS || m == WM_CAPTURECHANGED || m == WM_SIZE || m == WM_MOVE) && other++ < 40)
        logf("input: message %04x %08x %d,%d", m, a, (short)LOWORD(b), (short)HIWORD(b));
}
static void logWindow() {
    if (!g_inputLog || g_frame % 120) return;
    RECT c = {}, r = {}, k = {}; POINT p = {}; GetClientRect(g_wnd, &c); GetWindowRect(g_wnd, &r); GetClipCursor(&k); GetCursorPos(&p); CURSORINFO ci = { sizeof ci }; GetCursorInfo(&ci);
    logf("input: frame %u really in front %d, window %d,%d-%d,%d inside %dx%d, clip %d,%d-%d,%d, cursor %d,%d shown %d, capture %p", g_frame, oGetForeground() == g_wnd, r.left, r.top, r.right, r.bottom, c.right, c.bottom, k.left, k.top, k.right, k.bottom, p.x, p.y, ci.flags, GetCapture());
}
static LRESULT CALLBACK focusProc(HWND w, UINT m, WPARAM a, LPARAM b) {
    // The window covers the whole monitor, but the game works in its own picture size (1024x768): convert the pointer position.
    if (g_translate && m >= WM_MOUSEFIRST && m <= WM_MBUTTONDBLCLK) {
        RECT c; if (GetClientRect(w, &c) && c.right > 0 && c.bottom > 0 && g_gameW) {
            int x = MulDiv((short)LOWORD(b), g_gameW, c.right), y = MulDiv((short)HIWORD(b), g_gameH, c.bottom);
            g_pointerAt.x = x < 0 ? 0 : x >= (int)g_gameW ? g_gameW - 1 : x; g_pointerAt.y = y < 0 ? 0 : y >= (int)g_gameH ? g_gameH - 1 : y; b = MAKELPARAM(g_pointerAt.x, g_pointerAt.y);
        }
    }
    if (g_inputLog) logInput(w, m, a, b);
    if (holdFocus() && ((m == WM_ACTIVATEAPP && !a) || (m == WM_ACTIVATE && LOWORD(a) == WA_INACTIVE) || m == WM_KILLFOCUS)) return 0;
    return CallWindowProcA(g_gameProc, w, m, a, b);
}
// Windows sends mouse and keyboard only to the window that is really in front. When the headset starts showing the game
// (put on, or a headset menu closed) and another window is in front, take the front back for the first 10 seconds.
// After that it is left alone, so you can still switch to another program on purpose.
static void keepInput() {
    static HWND last; static DWORD tried; HWND f = oGetForeground ? oGetForeground() : 0; if (!g_wnd) return;
    if (f != last) {
        last = f; DWORD pid = 0; GetWindowThreadProcessId(f, &pid); char n[MAX_PATH] = "?"; DWORD k = sizeof n; HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (h) { QueryFullProcessImageNameA(h, 0, n, &k); CloseHandle(h); } char* s = strrchr(n, '\\');
        if (f == g_wnd) logf("focus: the game has the mouse and keyboard, frame %u", g_frame); else logf("focus: another program has the mouse and keyboard, frame %u: %s", g_frame, s ? s + 1 : n);
    }
    DWORD now = GetTickCount(); if (!holdFocus() || !g_xrFocused || f == g_wnd || now - g_xrFocusAt > 10000 || now - tried < 500) return;
    tried = now; DWORD me = GetCurrentThreadId(), other = GetWindowThreadProcessId(f, 0); bool joined = other && other != me && AttachThreadInput(me, other, TRUE);
    ShowWindow(g_wnd, SW_SHOW); BringWindowToTop(g_wnd); SetForegroundWindow(g_wnd); if (joined) AttachThreadInput(me, other, FALSE);
}
static void startFocus(HWND w) {
    if (g_wnd == w || !w) return;
    bool a = true, b = true, c = true, d = true;
    if (!g_wnd) { a = hookImport("GetForegroundWindow", (void*)&hGetForeground, (void**)&oGetForeground); b = hookImport("GetActiveWindow", (void*)&hGetActive, (void**)&oGetActive);
                  c = hookImport("GetFocus", (void*)&hGetFocus, (void**)&oGetFocus); d = hookImport("IsIconic", (void*)&hIsIconic, (void**)&oIsIconic); }
    g_wnd = w; g_gameProc = (WNDPROC)SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)&focusProc); bool front = oGetForeground && oGetForeground() == w; logf("focus: window %p, in front %d, hooks %d %d %d %d", w, front, a, b, c, d);
    if (!holdFocus()) return;
    if (!front) SetForegroundWindow(w);   // Windows may refuse; the messages below keep the game going either way
    PostMessageA(w, WM_ACTIVATEAPP, TRUE, 0); PostMessageA(w, WM_ACTIVATE, WA_ACTIVE, 0); PostMessageA(w, WM_SETFOCUS, 0, 0);
}
