// The installed apps, as the Start menu lists them, and the pictures of files and apps.
#include "win.h"

#include <shlguid.h>
#include <shobjidl.h>

#define THUMB_PX 96 // THUMB_PX in app/assets.blood
#define THUMB_BYTES (THUMB_PX * THUMB_PX * 4)
#define QUEUE_CAP 64
#define KEPT_CAP 64  // thumbnails held until the app asks for them again
#define SEEN_CAP 512 // files already queued once

typedef struct {
    char *path;
    uint8_t pixels[THUMB_BYTES];
} Thumbnail;

static struct {
    CRITICAL_SECTION lock;
    CONDITION_VARIABLE waiting;
    char *paths[QUEUE_CAP];
    int count;
    bool started;
} queue;

// Main thread only.
static Thumbnail *kept[KEPT_CAP];
static int next_kept;
static char *seen[SEEN_CAP];
static int next_seen;

static char *display_name(IShellItem *item, SIGDN kind) {
    WCHAR *wide = NULL;
    if (FAILED(IShellItem_GetDisplayName(item, kind, &wide))) return NULL;
    char *out = sona_utf8(wide);
    CoTaskMemFree(wide);
    return out;
}

// A web link among the Start menu's entries is not a program.
static bool is_app(const char *name, const char *id) {
    return *name && *id && !strpbrk(name, "\t\r\n") && !strpbrk(id, "\t\r\n") && _strnicmp(id, "http:", 5) != 0 &&
           _strnicmp(id, "https:", 6) != 0;
}

uint64_t sona_installed_apps(uint8_t *out, size_t cap) {
    HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IShellItem *folder = NULL;
    IEnumShellItems *items = NULL;
    size_t used = 0;
    if (SUCCEEDED(SHGetKnownFolderItem(&FOLDERID_AppsFolder, KF_FLAG_DEFAULT, NULL, &IID_IShellItem,
                                       (void **)&folder)) &&
        SUCCEEDED(IShellItem_BindToHandler(folder, NULL, &BHID_EnumItems, &IID_IEnumShellItems, (void **)&items))) {
        IShellItem *item = NULL;
        while (IEnumShellItems_Next(items, 1, &item, NULL) == S_OK) {
            char *name = display_name(item, SIGDN_NORMALDISPLAY);
            char *id = display_name(item, SIGDN_PARENTRELATIVEPARSING);
            if (name && id && is_app(name, id)) {
                size_t name_len = strlen(name), id_len = strlen(id);
                size_t need = name_len + id_len + 6; // "\tapp:" and the newline
                if (need <= cap - used) {
                    uint8_t *at = out + used;
                    memcpy(at, name, name_len);
                    memcpy(at + name_len, "\tapp:", 5);
                    memcpy(at + name_len + 5, id, id_len);
                    at[need - 1] = '\n';
                    used += need;
                }
            }
            free(name);
            free(id);
            IShellItem_Release(item);
        }
    }
    if (items) IEnumShellItems_Release(items);
    if (folder) IShellItem_Release(folder);
    if (SUCCEEDED(com)) CoUninitialize();
    return used;
}

// The file, or the program of an `app:` target, or SONA's own for an empty path.
static IShellItemImageFactory *item_of(const char *path) {
    WCHAR *name = NULL;
    WCHAR own[MAX_PATH * 4];
    if (!*path) {
        DWORD len = GetModuleFileNameW(NULL, own, MAX_PATH * 4);
        if (!len || len >= MAX_PATH * 4) return NULL;
    } else if (strncmp(path, "app:", 4) == 0) {
        WCHAR *id = sona_wide(path + 4);
        size_t len = id ? wcslen(id) : 0;
        static const WCHAR prefix[] = L"shell:AppsFolder\\";
        name = len ? malloc(sizeof prefix + len * sizeof *name) : NULL;
        if (name) {
            memcpy(name, prefix, sizeof prefix - sizeof *prefix);
            memcpy(name + sizeof prefix / sizeof *prefix - 1, id, (len + 1) * sizeof *name);
        }
        free(id);
        if (!name) return NULL;
    } else {
        name = sona_shell_path(path);
        if (!name) return NULL;
    }
    IShellItemImageFactory *factory = NULL;
    if (FAILED(SHCreateItemFromParsingName(name ? name : own, NULL, &IID_IShellItemImageFactory, (void **)&factory))) {
        factory = NULL;
    }
    free(name);
    return factory;
}

static bool draw(IShellItemImageFactory *item, SIIGBF flags, uint8_t *out) {
    SIZE size = { THUMB_PX, THUMB_PX };
    HBITMAP bitmap = NULL;
    if (FAILED(IShellItemImageFactory_GetImage(item, size, flags, &bitmap))) return false;
    bool ok = sona_rgba_of_bitmap(bitmap, out, THUMB_PX);
    DeleteObject(bitmap);
    return ok;
}

// Makes thumbnails that are not at hand, which can take long for a video or a large document.
static DWORD WINAPI make_thumbnails(void *messages) {
    (void)CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    for (;;) {
        EnterCriticalSection(&queue.lock);
        while (!queue.count) SleepConditionVariableCS(&queue.waiting, &queue.lock, INFINITE);
        char *path = queue.paths[0];
        memmove(queue.paths, queue.paths + 1, (size_t)(--queue.count) * sizeof *queue.paths);
        LeaveCriticalSection(&queue.lock);
        Thumbnail *made = malloc(sizeof *made);
        IShellItemImageFactory *item = made ? item_of(path) : NULL;
        bool ok = item && draw(item, SIIGBF_THUMBNAILONLY, made->pixels);
        if (item) IShellItemImageFactory_Release(item);
        if (ok) {
            made->path = path;
            if (PostMessageW(messages, SONA_WM_THUMBNAIL, 0, (LPARAM)made)) continue;
        }
        free(made);
        free(path);
    }
}

// Each file is queued once: one with no thumbnail keeps its icon.
static void queue_thumbnail(const char *path) {
    for (int i = 0; i < SEEN_CAP; i++) {
        if (seen[i] && strcmp(seen[i], path) == 0) return;
    }
    if (!queue.started) {
        InitializeCriticalSection(&queue.lock);
        InitializeConditionVariable(&queue.waiting);
        HANDLE thread = CreateThread(NULL, 0, make_thumbnails, sona_message_window(), 0, NULL);
        if (!thread) return;
        CloseHandle(thread);
        queue.started = true;
    }
    char *copy = _strdup(path);
    if (!copy) return;
    EnterCriticalSection(&queue.lock);
    bool room = queue.count < QUEUE_CAP;
    if (room) queue.paths[queue.count++] = copy;
    LeaveCriticalSection(&queue.lock);
    if (!room) {
        free(copy);
        return;
    }
    WakeConditionVariable(&queue.waiting);
    free(seen[next_seen]);
    seen[next_seen] = _strdup(path);
    next_seen = (next_seen + 1) % SEEN_CAP;
}

void sona_apps_thumbnail_ready(LPARAM thumbnail) {
    Thumbnail *made = (Thumbnail *)thumbnail;
    if (kept[next_kept]) {
        free(kept[next_kept]->path);
        free(kept[next_kept]);
    }
    kept[next_kept] = made;
    next_kept = (next_kept + 1) % KEPT_CAP;
    sona_event("thumbnail", made->path); // the app asks for it again
}

uint64_t sona_thumbnail(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    char *name = sona_text(path, len);
    if (!name || cap < THUMB_BYTES) {
        free(name);
        return 0;
    }
    for (int i = 0; i < KEPT_CAP; i++) {
        if (kept[i] && strcmp(kept[i]->path, name) == 0) {
            memcpy(out, kept[i]->pixels, THUMB_BYTES);
            free(name);
            return 1;
        }
    }
    bool ok = false;
    IShellItemImageFactory *item = item_of(name);
    if (item) {
        bool file = *name && strncmp(name, "app:", 4) != 0;
        ok = file && draw(item, SIIGBF_THUMBNAILONLY | SIIGBF_INCACHEONLY, out);
        if (!ok) {
            ok = draw(item, SIIGBF_ICONONLY, out);
            if (ok && file) queue_thumbnail(name);
        }
        IShellItemImageFactory_Release(item);
    }
    free(name);
    return ok ? 1 : 0;
}

// AirDrop is macOS only.
uint64_t sona_airdrop_icon(uint8_t *out, size_t cap) {
    (void)out;
    (void)cap;
    return 0;
}

void sona_airdrop(const uint8_t *paths, size_t len) {
    (void)paths;
    (void)len;
}
