// Starting the Windows side, and its hidden window: it takes the messages for the tray icon,
// the hotkeys, a second launch and the worker threads. Blood UI's loop pumps it along with its
// own windows, and a message is all it takes to wake that loop, so there is no descriptor to
// watch.
#include "win.h"

static HWND window;
static UINT taskbar_created; // Explorer started, or restarted: the tray icon is gone

static LRESULT CALLBACK message_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_COPYDATA:
        return sona_instance_command((const COPYDATASTRUCT *)lp);
    case WM_HOTKEY:
        sona_hotkeys_pressed((int)wp);
        return 0;
    case SONA_WM_TRAY:
        sona_tray_message(wp, lp);
        return 0;
    case SONA_WM_POINTER:
        sona_window_pointer(wp != 0);
        return 0;
    case SONA_WM_PICKED:
        sona_desktop_picked(lp);
        return 0;
    case SONA_WM_THUMBNAIL:
        sona_apps_thumbnail_ready(lp);
        return 0;
    case WM_CLIPBOARDUPDATE:
        return 0; // the message wakes the app, which reads the clipboard itself
    case WM_CLOSE: // `taskkill` and the like ask nicely
        sona_event("menu", "quit");
        return 0;
    default:
        if (msg == taskbar_created && taskbar_created) sona_tray_restore();
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

HWND sona_message_window(void) {
    if (window) return window;
    HINSTANCE self = GetModuleHandleW(NULL);
    WNDCLASSW kind = { 0 };
    kind.lpfnWndProc = message_proc;
    kind.hInstance = self;
    kind.lpszClassName = SONA_WINDOW_CLASS;
    if (!RegisterClassW(&kind) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return NULL;
    // A top-level window, never shown: a message-only one would not hear Explorer restarting.
    window = CreateWindowExW(WS_EX_TOOLWINDOW, SONA_WINDOW_CLASS, L"SONA", WS_POPUP, 0, 0, 0, 0, NULL, NULL,
                             self, NULL);
    taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    return window;
}

static void wake(void) {
    if (window) PostMessageW(window, WM_NULL, 0, 0);
}

// Blood UI's loop has dispatched the window messages, which queued what came of them.
uint64_t sona_next_event(uint8_t *out, size_t cap) { return sona_events_pop(out, cap); }

int32_t sona_start(const uint8_t *drops, size_t len) {
    char *dir = sona_text(drops, len);
    sona_drops_set(dir);
    free(dir);
    (void)OleInitialize(NULL); // drag and drop; Blood UI's own COM setup is compatible
    if (sona_message_window()) {
        sona_events_on_push(wake);
        AddClipboardFormatListener(window);
        atexit(sona_tray_remove);
    }
    return -1;
}
