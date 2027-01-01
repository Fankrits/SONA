// The clipboard: what is copied goes to the history, pictures can be put back, a paste of files
// or a picture goes to the agent, and the text selected in another program can be sent to it.
#include "win.h"

#include <stdio.h>

#include "../common/sha256.h"

#define CLIP_IMAGE_MAX (20u * 1024 * 1024) // as on macOS
#define DIB_MAX (96u * 1024 * 1024)        // an 8K screenshot uncompressed

static UINT png_format(void) {
    static UINT format;
    if (!format) format = RegisterClipboardFormatW(L"PNG");
    return format;
}

// The system tells of copies only while history is on, so that none wakes the app otherwise.
static void listen_for_copies(bool on) {
    static bool listening;
    if (on == listening) return;
    HWND window = sona_message_window();
    if (window && (on ? AddClipboardFormatListener(window) : RemoveClipboardFormatListener(window))) listening = on;
}

// Another program may be holding it for a moment.
static bool open_clipboard(void) {
    for (int i = 0; i < 5; i++) {
        if (OpenClipboard(sona_message_window())) return true;
        Sleep(10);
    }
    return false;
}

// Password managers mark what they copy to be left out of histories. With the clipboard open.
static bool is_secret(void) {
    UINT exclude = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    UINT ignore = RegisterClipboardFormatW(L"Clipboard Viewer Ignore");
    UINT history = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    if (IsClipboardFormatAvailable(exclude) || IsClipboardFormatAvailable(ignore)) return true;
    HANDLE data = IsClipboardFormatAvailable(history) ? GetClipboardData(history) : NULL;
    const DWORD *include = data && GlobalSize(data) >= sizeof *include ? GlobalLock(data) : NULL;
    bool keep_out = include && *include == 0;
    if (include) GlobalUnlock(data);
    return keep_out;
}

// The paths of copied files, one a line, or NULL.
static char *files_text(void) {
    HDROP drop = (HDROP)GetClipboardData(CF_HDROP);
    if (!drop) return NULL;
    char *paths[SONA_MAX_PATHS];
    size_t count = sona_hdrop_paths(drop, paths), len = 0;
    for (size_t i = 0; i < count; i++) len += strlen(paths[i]) + 1;
    char *text = count ? malloc(len) : NULL;
    if (text) {
        char *at = text;
        for (size_t i = 0; i < count; i++) {
            size_t part = strlen(paths[i]);
            memcpy(at, paths[i], part);
            at += part;
            *at++ = i + 1 < count ? '\n' : '\0';
        }
    }
    for (size_t i = 0; i < count; i++) free(paths[i]);
    return text;
}

// The clipboard's text with Unix line endings, or the paths of copied files; NULL when it holds
// neither. With the clipboard open.
static char *clipboard_text(void) {
    if (IsClipboardFormatAvailable(CF_HDROP)) return files_text();
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    const WCHAR *wide = data ? GlobalLock(data) : NULL;
    if (!wide) return NULL;
    size_t max = GlobalSize(data) / sizeof *wide, len = 0;
    while (len < max && wide[len]) len++;
    WCHAR *copy = malloc((len + 1) * sizeof *copy);
    if (copy) {
        size_t n = 0;
        for (size_t i = 0; i < len; i++) {
            if (wide[i] == L'\r' && i + 1 < len && wide[i + 1] == L'\n') continue;
            copy[n++] = wide[i];
        }
        copy[n] = L'\0';
    }
    GlobalUnlock(data);
    char *text = sona_utf8(copy);
    free(copy);
    return text;
}

// A picture as it lies on the clipboard, to be made a PNG once the clipboard is closed.
typedef struct {
    uint8_t *bytes;
    size_t len;
    bool png; // or a DIB
} Picture;

static bool has_picture(void) {
    return IsClipboardFormatAvailable(png_format()) || IsClipboardFormatAvailable(CF_DIB);
}

static Picture copy_picture(void) {
    Picture picture = { NULL, 0, IsClipboardFormatAvailable(png_format()) != 0 };
    HANDLE data = GetClipboardData(picture.png ? png_format() : CF_DIB);
    size_t len = data ? GlobalSize(data) : 0;
    const uint8_t *bytes = len && len <= DIB_MAX ? GlobalLock(data) : NULL;
    if (!bytes) return picture;
    picture.bytes = malloc(len);
    if (picture.bytes) {
        memcpy(picture.bytes, bytes, len);
        picture.len = len;
    }
    GlobalUnlock(data);
    return picture;
}

// The picture as PNG, taking it over; NULL when it cannot be one or is too large.
static uint8_t *as_png(Picture picture, size_t *len) {
    uint8_t *png = NULL;
    if (picture.bytes && picture.png) {
        png = picture.bytes;
        *len = picture.len;
    } else if (picture.bytes) {
        png = sona_png_of_dib(picture.bytes, picture.len, len);
        free(picture.bytes);
    }
    if (png && *len > CLIP_IMAGE_MAX) {
        free(png);
        return NULL;
    }
    return png;
}

// Writes a copied picture into `folder`, named by its content so a copy of it again is the same
// file. Returns the path, to free, or NULL.
static char *keep_picture(const uint8_t *png, size_t len, const char *folder) {
    char name[33];
    sona_picture_name(png, len, name);
    size_t cap = strlen(folder) + sizeof name + 8;
    char *path = malloc(cap);
    if (!path) return NULL;
    snprintf(path, cap, "%s\\%s.png", folder, name);
    WCHAR *wide = sona_shell_path(path);
    bool there = wide && GetFileAttributesW(wide) != INVALID_FILE_ATTRIBUTES;
    free(wide);
    if (there || (sona_make_dirs(folder) && sona_write_file(path, png, len))) return path;
    free(path);
    return NULL;
}

// What was copied, if the clipboard changed since the last call: 't' and its text, or 'i' and
// the path of its picture, written into `folder`. Text too long for `cap` is left out whole.
uint64_t sona_read_clipboard(uint32_t on, const uint8_t *folder, size_t folder_len, uint8_t *out, size_t cap) {
    static DWORD seen;
    static bool looked;
    listen_for_copies(on != 0);
    DWORD now = GetClipboardSequenceNumber();
    // The first look only notes where it stands, so nothing copied before is taken.
    if (!looked) {
        looked = true;
        seen = now;
    }
    if (now == seen) return 0;
    if (!on || !out || !cap) {
        seen = now;
        return 0;
    }
    if (!open_clipboard()) return 0; // asked again on the next turn
    seen = now;
    char *dir = sona_text(folder, folder_len);
    if (dir) sona_backslashes(dir);
    char *text = NULL;
    Picture picture = { 0 };
    if (!is_secret()) {
        text = clipboard_text();
        // A picture with ordinary text beside it (cells, a file's name) is taken as text.
        if (dir && *dir && has_picture() && (!text || sona_is_address_only(text))) picture = copy_picture();
    }
    CloseClipboard();
    char kind = 't';
    char *body = text;
    if (picture.bytes) {
        size_t len = 0;
        uint8_t *png = as_png(picture, &len);
        body = png ? keep_picture(png, len, dir) : NULL;
        kind = 'i';
        free(png);
        free(text);
    }
    free(dir);
    size_t len = body ? strlen(body) : 0;
    uint64_t written = 0;
    if (len && len < cap) {
        out[0] = (uint8_t)kind;
        memcpy(out + 1, body, len);
        written = len + 1;
    }
    free(body);
    return written;
}

static void set_clipboard(UINT format, const void *bytes, size_t len) {
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, len);
    void *at = data ? GlobalLock(data) : NULL;
    if (at) {
        memcpy(at, bytes, len);
        GlobalUnlock(data);
        if (SetClipboardData(format, data)) return; // the clipboard owns it now
    }
    if (data) GlobalFree(data);
}

// Puts the PNG file back, as a PNG and as a bitmap for programs that read no PNG.
void sona_copy_image(const uint8_t *path, size_t len) {
    char *name = sona_text(path, len);
    size_t size = 0;
    uint8_t *png = name ? sona_read_file(name, CLIP_IMAGE_MAX, &size) : NULL;
    free(name);
    uint32_t w = 0, h = 0;
    uint8_t *bgra = png ? sona_bgra_of_png(png, size, &w, &h) : NULL;
    size_t pixels = (size_t)w * h * 4;
    uint8_t *dib = bgra ? malloc(sizeof(BITMAPV5HEADER) + pixels) : NULL;
    if (dib && open_clipboard()) {
        BITMAPV5HEADER header = { 0 };
        header.bV5Size = sizeof header;
        header.bV5Width = (LONG)w;
        header.bV5Height = (LONG)h; // bottom up, which every reader understands
        header.bV5Planes = 1;
        header.bV5BitCount = 32;
        header.bV5Compression = BI_BITFIELDS;
        header.bV5RedMask = 0x00ff0000;
        header.bV5GreenMask = 0x0000ff00;
        header.bV5BlueMask = 0x000000ff;
        header.bV5AlphaMask = 0xff000000;
        header.bV5CSType = LCS_sRGB;
        header.bV5Intent = LCS_GM_IMAGES;
        memcpy(dib, &header, sizeof header);
        for (uint32_t y = 0; y < h; y++) {
            memcpy(dib + sizeof header + (size_t)y * w * 4, bgra + (size_t)(h - 1 - y) * w * 4, (size_t)w * 4);
        }
        EmptyClipboard();
        set_clipboard(png_format(), png, size);
        set_clipboard(CF_DIBV5, dib, sizeof header + pixels);
        CloseClipboard();
    }
    free(dib);
    free(bgra);
    free(png);
}

// Files or a picture on the clipboard go to the agent as attachments; 0 leaves text to the app.
uint32_t sona_paste_attach(void) {
    if (!open_clipboard()) return 0;
    char *paths[SONA_MAX_PATHS];
    size_t count = 0;
    Picture picture = { 0 };
    if (!is_secret()) {
        if (IsClipboardFormatAvailable(CF_HDROP)) {
            HDROP drop = (HDROP)GetClipboardData(CF_HDROP);
            count = drop ? sona_hdrop_paths(drop, paths) : 0;
        } else if (has_picture()) {
            char *text = clipboard_text();
            if (!text || sona_is_address_only(text)) picture = copy_picture();
            free(text);
        }
    }
    CloseClipboard();
    if (picture.bytes) {
        size_t len = 0;
        uint8_t *png = as_png(picture, &len);
        SYSTEMTIME now;
        GetLocalTime(&now);
        char name[64];
        snprintf(name, sizeof name, "Pasted %02u.%02u.%02u.png", now.wHour, now.wMinute, now.wSecond);
        char *path = png ? sona_drop_path(name) : NULL;
        if (path && sona_write_file(path, png, len)) paths[count++] = path;
        else free(path);
        free(png);
    }
    if (count) sona_event_paths("picked", "agent", paths, count);
    for (size_t i = 0; i < count; i++) free(paths[i]);
    return count ? 1 : 0;
}

// Ctrl+V reaches the app itself here, which asks sona_paste_attach.
void sona_set_paste_attach(uint32_t on) { (void)on; }

// ---- The selection ----

static bool key_down(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

static INPUT key_input(WORD key, DWORD flags) {
    INPUT input = { .type = INPUT_KEYBOARD };
    input.ki.wVk = key;
    input.ki.dwFlags = flags;
    return input;
}

// Presses Ctrl+Insert in the program with the keyboard, which copies its selection (in a
// terminal too, where Ctrl+C would interrupt). False when nothing was copied.
static bool copy_selection(void) {
    // The keys of the shortcut that asked are still down.
    for (int i = 0; i < 80 && (key_down(VK_CONTROL) || key_down(VK_MENU) || key_down(VK_SHIFT) ||
                               key_down(VK_LWIN) || key_down(VK_RWIN)); i++) {
        Sleep(10);
    }
    DWORD before = GetClipboardSequenceNumber();
    INPUT keys[4] = {
        key_input(VK_CONTROL, 0),
        key_input(VK_INSERT, KEYEVENTF_EXTENDEDKEY),
        key_input(VK_INSERT, KEYEVENTF_EXTENDEDKEY | KEYEVENTF_KEYUP),
        key_input(VK_CONTROL, KEYEVENTF_KEYUP),
    };
    if (SendInput(4, keys, sizeof *keys) != 4) return false;
    for (int i = 0; i < 30; i++) {
        Sleep(10);
        if (GetClipboardSequenceNumber() != before) {
            Sleep(20); // the program may still be adding formats
            return true;
        }
    }
    return false;
}

uint64_t sona_read_text_input(uint32_t mode, uint8_t *out, size_t cap) {
    if (!out || !cap) return 0;
    // Nothing was selected: what is on the clipboard already was not asked for.
    if (mode == 1 && !copy_selection()) return 0;
    if (!open_clipboard()) return 0;
    char *text = is_secret() ? NULL : clipboard_text();
    CloseClipboard();
    size_t len = text ? strlen(text) : 0;
    if (len > cap) {
        len = cap;
        while (len && ((uint8_t)text[len] & 0xc0) == 0x80) len--; // whole characters
    }
    if (len) memcpy(out, text, len);
    free(text);
    return len;
}
