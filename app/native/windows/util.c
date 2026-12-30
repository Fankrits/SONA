// Text, files and the folder for dropped files.
#include "win.h"

#include <stdio.h>

static char drops[MAX_PATH * 4];

WCHAR *sona_wide(const char *text) {
    if (!text) return NULL;
    int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    if (n <= 0) return NULL;
    WCHAR *out = malloc((size_t)n * sizeof *out);
    if (out && MultiByteToWideChar(CP_UTF8, 0, text, -1, out, n) != n) {
        free(out);
        return NULL;
    }
    return out;
}

char *sona_utf8(const WCHAR *text) {
    if (!text) return NULL;
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL);
    if (n <= 0) return NULL;
    char *out = malloc((size_t)n);
    if (out && WideCharToMultiByte(CP_UTF8, 0, text, -1, out, n, NULL, NULL) != n) {
        free(out);
        return NULL;
    }
    return out;
}

WCHAR *sona_shell_path(const char *path) {
    WCHAR *out = sona_wide(path);
    for (WCHAR *at = out; at && *at; at++) {
        if (*at == L'/') *at = L'\\';
    }
    return out;
}

bool sona_absolute(const char *path) {
    bool drive = ((path[0] | 0x20) >= 'a' && (path[0] | 0x20) <= 'z') && path[1] == ':' &&
                 (path[2] == '\\' || path[2] == '/');
    bool share = (path[0] == '\\' || path[0] == '/') && (path[1] == '\\' || path[1] == '/') && path[2];
    return drive || share;
}

uint8_t *sona_read_file(const char *path, size_t max, size_t *len) {
    WCHAR *wide = sona_shell_path(path);
    if (!wide) return NULL;
    HANDLE file = CreateFileW(wide, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wide);
    if (file == INVALID_HANDLE_VALUE) return NULL;
    LARGE_INTEGER size;
    uint8_t *data = NULL;
    if (GetFileSizeEx(file, &size) && size.QuadPart >= 0 && (uint64_t)size.QuadPart <= max) {
        data = malloc(size.QuadPart ? (size_t)size.QuadPart : 1);
        DWORD got = 0;
        if (data && (!ReadFile(file, data, (DWORD)size.QuadPart, &got, NULL) || got != (DWORD)size.QuadPart)) {
            free(data);
            data = NULL;
        }
        if (data) *len = (size_t)size.QuadPart;
    }
    CloseHandle(file);
    return data;
}

bool sona_write_file(const char *path, const uint8_t *data, size_t len) {
    char temp[MAX_PATH * 4];
    if (len > 0x7fffffff || snprintf(temp, sizeof temp, "%s.part", path) >= (int)sizeof temp) return false;
    WCHAR *to = sona_shell_path(path);
    WCHAR *from = sona_shell_path(temp);
    bool ok = false;
    HANDLE file = from ? CreateFileW(from, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)
                       : INVALID_HANDLE_VALUE;
    if (file != INVALID_HANDLE_VALUE) {
        DWORD wrote = 0;
        ok = WriteFile(file, data, (DWORD)len, &wrote, NULL) && wrote == (DWORD)len;
        CloseHandle(file);
        ok = ok && to && MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING);
        if (!ok) DeleteFileW(from);
    }
    free(from);
    free(to);
    return ok;
}

bool sona_make_dirs(const char *dir) {
    WCHAR *wide = sona_shell_path(dir);
    if (!wide) return false;
    int result = SHCreateDirectoryExW(NULL, wide, NULL);
    free(wide);
    return result == ERROR_SUCCESS || result == ERROR_ALREADY_EXISTS || result == ERROR_FILE_EXISTS;
}

size_t sona_hdrop_paths(HDROP drop, char *out[SONA_MAX_PATHS]) {
    UINT total = DragQueryFileW(drop, 0xffffffff, NULL, 0);
    size_t count = 0;
    for (UINT i = 0; i < total && count < SONA_MAX_PATHS; i++) {
        UINT len = DragQueryFileW(drop, i, NULL, 0);
        WCHAR *wide = malloc(((size_t)len + 1) * sizeof *wide);
        if (wide && DragQueryFileW(drop, i, wide, len + 1) == len) {
            char *path = sona_utf8(wide);
            if (path) out[count++] = path;
        }
        free(wide);
    }
    return count;
}

void sona_backslashes(char *path) {
    for (char *at = path; *at; at++) {
        if (*at == '/') *at = '\\';
    }
}

void sona_drops_set(const char *dir) {
    drops[0] = '\0';
    if (!dir || !sona_absolute(dir) || strlen(dir) >= sizeof drops) return;
    strcpy(drops, dir);
    sona_backslashes(drops); // so a dropped file's path reads like any other
}

// A file name the file system takes, from one a program offered: no folders, no reserved
// characters or device names.
static void clean_name(const char *name, char *out, size_t cap) {
    const char *base = name;
    for (const char *p = name; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    size_t n = 0;
    for (const char *p = base; *p && n + 1 < cap; p++) {
        unsigned char c = (unsigned char)*p;
        out[n++] = (char)(c < 32 || strchr("<>:\"|?*", c) ? '_' : c);
    }
    while (n && (out[n - 1] == '.' || out[n - 1] == ' ')) n--;
    out[n] = '\0';
    static const char *const devices[] = { "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4",
                                           "lpt1", "lpt2", "lpt3" };
    size_t stem = strcspn(out, ".");
    for (size_t i = 0; i < sizeof devices / sizeof *devices; i++) {
        if (stem == strlen(devices[i]) && _strnicmp(out, devices[i], stem) == 0) out[0] = '_';
    }
    if (!n) snprintf(out, cap, "file");
}

char *sona_drop_path(const char *name) {
    GUID id;
    if (!drops[0] || FAILED(CoCreateGuid(&id))) return NULL;
    char file[260];
    clean_name(name, file, sizeof file);
    size_t cap = strlen(drops) + strlen(file) + 48;
    char *path = malloc(cap);
    if (!path) return NULL;
    int n = snprintf(path, cap, "%s\\%08lx%04x%04x%02x%02x%02x%02x", drops, (unsigned long)id.Data1, id.Data2,
                     id.Data3, id.Data4[0], id.Data4[1], id.Data4[2], id.Data4[3]);
    if (n < 0 || !sona_make_dirs(path) || snprintf(path + n, cap - (size_t)n, "\\%s", file) < 0) {
        free(path);
        return NULL;
    }
    return path;
}
