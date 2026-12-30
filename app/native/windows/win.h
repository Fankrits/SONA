// What the Windows modules share. Everything but a few worker threads runs on the app's main
// thread, which Blood UI's message pump serves: a hidden window takes what is sent to this side,
// and any message wakes the app's loop. The workers post their results to it.
#ifndef SONA_WIN_H
#define SONA_WIN_H

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00 // Windows 10, for the per-monitor DPI calls
#endif
#ifndef COBJMACROS
#define COBJMACROS
#endif

#include <windows.h>

#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../common/events.h"
#include "../common/text.h"
#include "../sona.h"

// The mutex that only one SONA holds, and the class of its hidden window.
#define SONA_MUTEX L"Local\\io.github.fankrits.sona"
#define SONA_WINDOW_CLASS L"SonaMessageWindow"

// What the hidden window is told.
enum {
    SONA_WM_TRAY = WM_APP + 1, // the tray icon (Shell_NotifyIcon)
    SONA_WM_POINTER,           // the pointer came onto the island (wParam 1) or left it (0)
    SONA_WM_PICKED,            // a file dialog finished (lParam: what was chosen, to free)
    SONA_WM_THUMBNAIL,         // a slow thumbnail is ready (lParam: its UTF-8 path, to free)
};

// loop.c
HWND sona_message_window(void); // made on the first call; NULL on failure

// util.c
WCHAR *sona_wide(const char *text);        // UTF-16 of UTF-8, to free; NULL on failure
char *sona_utf8(const WCHAR *text);        // UTF-8 of UTF-16, to free; NULL on failure
WCHAR *sona_shell_path(const char *path);  // UTF-16 with backslashes, which the shell wants
bool sona_absolute(const char *path);      // `C:\...` or `\\server\...`
void sona_backslashes(char *path);         // every `/` as `\`, as Windows writes a path
uint8_t *sona_read_file(const char *path, size_t max, size_t *len); // to free
bool sona_write_file(const char *path, const uint8_t *data, size_t len); // whole or not at all
bool sona_make_dirs(const char *dir);
void sona_drops_set(const char *dir);
// drops\<random>\<name>, its folder made; to free, or NULL.
char *sona_drop_path(const char *name);
// The files of a drop or the clipboard as UTF-8, at most SONA_MAX_PATHS; each to free.
size_t sona_hdrop_paths(HDROP drop, char *out[SONA_MAX_PATHS]);

// images.c
uint8_t *sona_png_of_dib(const uint8_t *dib, size_t len, size_t *out_len); // to free
uint8_t *sona_bgra_of_png(const uint8_t *png, size_t len, uint32_t *w, uint32_t *h); // to free
// Straight-alpha RGBA scaled with a box filter.
void sona_scale_rgba(const uint8_t *src, uint32_t sw, uint32_t sh, uint8_t *dst, uint32_t dw, uint32_t dh);
HICON sona_icon_of_rgba(const uint8_t *rgba, uint32_t size);
// The pixels of a shell bitmap (premultiplied BGRA), centred in a size by size straight-alpha
// RGBA picture.
bool sona_rgba_of_bitmap(HBITMAP bitmap, uint8_t *out, uint32_t size);

// window.c
HWND sona_window_island(void); // NULL before it is found
void sona_window_pointer(bool inside);
void sona_window_own_drag(bool on); // while on, only the island itself takes the pointer

// hotkeys.c
void sona_hotkeys_pressed(int slot);

// instance.c
bool sona_instance_command(const COPYDATASTRUCT *data);

// tray.c
void sona_tray_message(WPARAM wp, LPARAM lp);
void sona_tray_restore(void); // Explorer started anew
void sona_tray_remove(void);

// desktop.c
void sona_desktop_picked(LPARAM picked);

// apps.c
void sona_apps_thumbnail_ready(LPARAM thumbnail);

#endif
