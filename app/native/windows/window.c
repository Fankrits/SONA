// Blood UI's island window: at the top centre of its display, above the taskbar, clickable only
// on the island itself, and given the keyboard when asked.
//
// Windows passes clicks on to other programs only for a whole window, so a thread watches the
// pointer and switches that on and off as it leaves and reaches the island.
#include "win.h"

#include <dwmapi.h>
#include <math.h>

// Windows 11 DWM attributes (Build 22000+), defined here for older SDK headers.
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_COLOR_NONE
#define DWMWA_COLOR_NONE 0xFFFFFFFEu
#endif
#ifndef DWMWCP_DONOTROUND
#define DWMWCP_DONOTROUND 1
#endif

#define ISLAND_CLASS L"BloodUiWindowClass"
#define SEARCH_TURNS 40    // turns of the app's loop to look for the window before giving up
#define RAISE_EVERY_MS 500 // the taskbar and other windows that are always on top rise too
#define NEAR_MS 15         // how often the pointer is looked at near the island
#define FAR_MS 60          // and away from it
#define NEAR_PX 200
#define DRAG_PAD_W 40      // points a drag from elsewhere finds the window early
#define DRAG_PAD_H 16
#define KEY_TURNS 10       // turns of the app's loop to ask for the keyboard before giving up

static struct {
    HWND window;
    WNDPROC blood;   // the procedure it came with
    int searches;
    float w, h;      // the hit box in points; 0 for the whole window
    uint32_t flags;
    bool through;    // clicks pass through the window now
    bool keys;       // the app has the keyboard
    int key_tries;   // turns it has asked for it without getting it
    HWND before;     // what had it
    ULONGLONG raised;
    bool released;   // the button came up, and the pointer has not moved since
    LPARAM released_at;
} island;

// What the pointer thread reads, in screen pixels.
static struct {
    SRWLOCK lock;
    RECT hit;      // the island
    RECT drag;     // the island and a margin, for drags from elsewhere
    bool drops;    // files may be dropped
    bool open;
    bool own_drag; // a file is being dragged out of the island
} watch;

HWND sona_window_island(void) { return island.window; }

void sona_window_own_drag(bool on) {
    AcquireSRWLockExclusive(&watch.lock);
    watch.own_drag = on;
    ReleaseSRWLockExclusive(&watch.lock);
}

static float scale_of(HWND window) {
    UINT dpi = GetDpiForWindow(window);
    return dpi >= 48 ? (float)dpi / 96.0f : 1.0f;
}

// The hit box, centred at the top of the window, with `pad` points around the sides and below.
static bool hit_box(float pad_w, float pad_h, RECT *out) {
    RECT at;
    if (!island.window || !GetWindowRect(island.window, &at)) return false;
    float scale = scale_of(island.window);
    long width = at.right - at.left, height = at.bottom - at.top;
    long w = island.w > 0 ? lroundf((island.w + pad_w) * scale) : width;
    long h = island.h > 0 ? lroundf((island.h + pad_h) * scale) : height;
    if (w > width) w = width;
    if (h > height) h = height;
    out->left = at.left + (width - w) / 2;
    out->right = out->left + w;
    out->top = at.top;
    out->bottom = at.top + h;
    return true;
}

static void publish(void) {
    RECT hit, drag;
    if (!hit_box(0, 0, &hit) || !hit_box(DRAG_PAD_W, DRAG_PAD_H, &drag)) return;
    AcquireSRWLockExclusive(&watch.lock);
    watch.hit = hit;
    watch.drag = drag;
    watch.drops = (island.flags & SONA_HIT_DROPS) != 0;
    watch.open = (island.flags & SONA_HIT_OPEN) != 0;
    ReleaseSRWLockExclusive(&watch.lock);
}

static bool button_held(void) {
    return (GetAsyncKeyState(VK_LBUTTON) & 0x8000) || (GetAsyncKeyState(VK_RBUTTON) & 0x8000);
}

static DWORD WINAPI watch_pointer(void *messages) {
    bool held_before = false, held_here = false, told = true;
    for (DWORD pause = NEAR_MS;; Sleep(pause)) {
        POINT at;
        if (!GetCursorPos(&at)) continue;
        AcquireSRWLockShared(&watch.lock);
        RECT hit = watch.hit, drag = watch.drag;
        bool drops = watch.drops, open = watch.open, own_drag = watch.own_drag;
        ReleaseSRWLockShared(&watch.lock);
        bool held = button_held();
        bool inside = PtInRect(&hit, at);
        if (held && !held_before) held_here = inside;
        held_before = held;
        if (own_drag) {
            // A file dragged out must be able to land on whatever is around the island.
        } else if (held && held_here) {
            inside = true; // pressed on the island (a slider, say): it keeps the pointer
        } else if (held && drops && !open) {
            inside = PtInRect(&drag, at); // a drag must find the window before it gets there
        }
        if (inside != told && PostMessageW(messages, SONA_WM_POINTER, inside, 0)) told = inside;
        RECT near_it = { hit.left - NEAR_PX, hit.top - NEAR_PX, hit.right + NEAR_PX, hit.bottom + NEAR_PX };
        pause = PtInRect(&near_it, at) ? NEAR_MS : FAR_MS;
    }
}

void sona_window_pointer(bool inside) {
    if (!island.window || island.through == !inside) return;
    island.through = !inside;
    LONG_PTR style = GetWindowLongPtrW(island.window, GWL_EXSTYLE);
    style = inside ? style & ~(LONG_PTR)WS_EX_TRANSPARENT : style | WS_EX_TRANSPARENT;
    SetWindowLongPtrW(island.window, GWL_EXSTYLE, style);
    if (!inside) {
        // It hears nothing more of the pointer, so it is told the pointer left.
        PostMessageW(island.window, WM_MOUSELEAVE, 0, 0);
        return;
    }
    POINT at; // and told where it is, in case it does not move again
    if (!button_held() && GetCursorPos(&at) && ScreenToClient(island.window, &at)) {
        PostMessageW(island.window, WM_MOUSEMOVE, 0, MAKELPARAM(at.x, at.y));
    }
}

static void bring_forward(HWND window);

static LRESULT CALLBACK island_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SYSCOMMAND && (wp & 0xfff0) == SC_CLOSE) return 0; // Alt+F4 must not end the app
    // Another window may have taken the keyboard while the app still wants it: a click on the
    // island takes it back, as a click on any window does.
    if (msg == WM_LBUTTONDOWN && island.keys && GetForegroundWindow() != window) bring_forward(window);
    // Windows reports a move as the button comes up, before the view is drawn again: after a click
    // that removes its own button (Clear, say), Blood UI takes that move for the pointer leaving.
    if (msg == WM_LBUTTONUP) {
        island.released = true;
        island.released_at = lp;
    } else if (msg == WM_MOUSEMOVE && island.released) {
        island.released = false;
        if (lp == island.released_at) return 0; // nothing moved
    }
    WNDPROC blood = island.blood;
    if (msg == WM_NCDESTROY) island.window = NULL;
    return CallWindowProcW(blood, window, msg, wp, lp);
}

static BOOL CALLBACK find_island(HWND window, LPARAM out) {
    WCHAR kind[64];
    LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    // The settings window is Blood UI's too, but takes the keyboard like any other.
    if (GetClassNameW(window, kind, 64) && wcscmp(kind, ISLAND_CLASS) == 0 && (style & WS_EX_NOACTIVATE) &&
        (style & WS_EX_TOOLWINDOW)) {
        *(HWND *)out = window;
        return FALSE;
    }
    return TRUE;
}

// ---- The keyboard's last owner ----

// The taskbar and its tray take the keyboard when the tray icon is clicked.
static bool is_taskbar(HWND window) {
    static const WCHAR *const kinds[] = { L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"NotifyIconOverflowWindow",
                                          L"TopLevelWindowForOverflowXamlIsland" };
    WCHAR kind[64];
    if (!GetClassNameW(window, kind, 64)) return false;
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++) {
        if (wcscmp(kind, kinds[i]) == 0) return true;
    }
    return false;
}

// Remembers where the keyboard should go when the island lets it go.
static void note_foreground(HWND window) {
    if (window && window != island.window && window != sona_message_window() && !is_taskbar(window)) {
        island.before = window;
    }
}

static void CALLBACK on_foreground(HWINEVENTHOOK hook, DWORD event, HWND window, LONG object, LONG child,
                                   DWORD thread, DWORD time) {
    (void)hook;
    (void)event;
    (void)thread;
    (void)time;
    if (object == OBJID_WINDOW && child == CHILDID_SELF) note_foreground(window);
}

static void set_up(HWND window) {
    island.window = window;
    island.blood = (WNDPROC)SetWindowLongPtrW(window, GWLP_WNDPROC, (LONG_PTR)island_proc);
    // Only a layered window passes clicks to other programs. As Blood UI does for its own, one
    // drawn through DirectComposition needs no attributes; any other does.
    LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
    SetWindowLongPtrW(window, GWL_EXSTYLE, style | WS_EX_LAYERED);
    if (!(style & WS_EX_NOREDIRECTIONBITMAP)) SetLayeredWindowAttributes(window, 0, 255, LWA_ALPHA);
    // Windows 11 adds rounded corners and a 1-pixel border to top-level windows, which shows as
    // a faint frame around the transparent panel. Ignored on Windows 10, which lacks both.
    DWORD corner = DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof corner);
    COLORREF border = DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(window, DWMWA_BORDER_COLOR, &border, sizeof border);
    publish();
    static bool watching;
    if (watching) return;
    watching = true;
    HANDLE thread = CreateThread(NULL, 0, watch_pointer, sona_message_window(), 0, NULL);
    if (thread) CloseHandle(thread);
    note_foreground(GetForegroundWindow());
    // Delivered through this thread's message loop.
    SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL, on_foreground, 0, 0,
                    WINEVENT_OUTOFCONTEXT);
}

uint32_t sona_prepare_window(void) {
    if (!island.window) {
        HWND found = NULL;
        EnumThreadWindows(GetCurrentThreadId(), find_island, (LPARAM)&found);
        if (!found) return ++island.searches >= SEARCH_TURNS ? SONA_WINDOW_READY : 0;
        set_up(found);
    }
    return SONA_WINDOW_READY | SONA_WINDOW_CLICK_THROUGH;
}

void sona_pin_top(float inset) {
    if (!island.window) return;
    MONITORINFO monitor = { .cbSize = sizeof monitor };
    RECT at;
    if (!GetMonitorInfoW(MonitorFromWindow(island.window, MONITOR_DEFAULTTOPRIMARY), &monitor) ||
        !GetWindowRect(island.window, &at)) {
        return;
    }
    long x = monitor.rcMonitor.left + (monitor.rcMonitor.right - monitor.rcMonitor.left - (at.right - at.left)) / 2;
    long y = monitor.rcMonitor.top + lroundf(inset * scale_of(island.window));
    ULONGLONG now = GetTickCount64();
    if (x == at.left && y == at.top && now - island.raised < RAISE_EVERY_MS) return;
    island.raised = now;
    SetWindowPos(island.window, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    publish();
}

void sona_set_hit_rect(float w, float h, uint32_t flags) {
    island.w = w;
    island.h = h;
    island.flags = flags;
    publish();
}

// ---- The keyboard ----

static bool pointer_over_island(void) {
    RECT hit;
    POINT at;
    return hit_box(0, 0, &hit) && GetCursorPos(&at) && PtInRect(&hit, at);
}

static void bring_forward(HWND window) {
    if (SetForegroundWindow(window)) {
        SetFocus(window);
        return;
    }
    // Windows lets the thread that has the foreground hand it on.
    DWORD theirs = GetWindowThreadProcessId(GetForegroundWindow(), NULL);
    DWORD ours = GetCurrentThreadId();
    if (theirs && theirs != ours && AttachThreadInput(theirs, ours, TRUE)) {
        SetForegroundWindow(window);
        SetFocus(window);
        AttachThreadInput(theirs, ours, FALSE);
    }
}

void sona_set_key_window(uint32_t on) {
    bool want = on != 0;
    if (!want) island.key_tries = 0;
    if (want == island.keys || !island.window) return;
    if (want) {
        if (!IsWindowVisible(island.window)) return; // not shown yet: asked again on the next turn
        HWND foreground = GetForegroundWindow();
        note_foreground(foreground);
        if (foreground != island.window) bring_forward(island.window);
        // Refused, it is asked again: a click cannot give a window like this the keyboard.
        if (GetForegroundWindow() != island.window && ++island.key_tries < KEY_TURNS) return;
    } else if ((island.flags & SONA_HIT_OPEN) && pointer_over_island()) {
        // Blood UI cancels its input when the window loses the keyboard, which reads as the
        // pointer leaving and would close the island (switching tabs from a text field, say).
        // It is asked again every turn, so the keys go back once the pointer has left.
        return;
    } else if (GetForegroundWindow() == island.window && island.before && IsWindowVisible(island.before)) {
        // The user may have moved on to another window, which keeps the keyboard.
        SetForegroundWindow(island.before);
    }
    island.keys = want;
}
