// What the app asks of Windows: opening things, the file dialogs, the timer's chime and
// starting at sign-in. Updates are found by the app itself (app/update.blood).
#include "win.h"

#include <mmsystem.h>
#include <shlguid.h>
#include <shobjidl.h>

#include "../common/sound.h"

#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define APPROVED_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"
#define RUN_VALUE L"SONA"
#define PROGRAM_CAP 1024

static void shell_open(const WCHAR *what) { ShellExecuteW(NULL, NULL, what, NULL, NULL, SW_SHOWNORMAL); }

// Shows a file selected in its folder without opening it, so it never runs.
static void reveal(const char *path) {
    WCHAR *wide = sona_absolute(path) ? sona_shell_path(path) : NULL;
    PIDLIST_ABSOLUTE item = wide ? ILCreateFromPathW(wide) : NULL;
    if (item) {
        SHOpenFolderAndSelectItems(item, 0, NULL, 0);
        ILFree(item);
    }
    free(wide);
}

// An entry of the Start menu, by the id `sona_installed_apps` gave.
static void launch(const char *id) {
    if (!*id || strstr(id, "..")) return;
    static const char prefix[] = "shell:AppsFolder\\";
    char *name = malloc(sizeof prefix + strlen(id));
    if (!name) return;
    memcpy(name, prefix, sizeof prefix - 1);
    strcpy(name + sizeof prefix - 1, id);
    WCHAR *wide = sona_wide(name);
    if (wide) shell_open(wide);
    free(wide);
    free(name);
}

void sona_open(const uint8_t *target, size_t len) {
    char *text = sona_text(target, len);
    if (!text || !*text) {
        free(text);
        return;
    }
    if (strcmp(text, "login-items") == 0) {
        shell_open(L"ms-settings:startupapps");
    } else if (sona_starts(text, "reveal:")) {
        reveal(text + 7);
    } else if (sona_starts(text, "app:")) {
        launch(text + 4);
    } else if (sona_starts(text, "https://") || sona_starts(text, "http://")) {
        WCHAR *wide = sona_wide(text);
        if (wide) shell_open(wide);
        free(wide);
    } else if (sona_absolute(text)) {
        WCHAR *wide = sona_shell_path(text);
        if (wide && GetFileAttributesW(wide) != INVALID_FILE_ATTRIBUTES) shell_open(wide);
        free(wide);
    }
    free(text);
}

// ---- The file dialog ----

// What a finished dialog chose, handed to the main thread.
typedef struct {
    uint32_t zone;
    size_t count;
    char *paths[SONA_MAX_PATHS];
} Picked;

static struct {
    DWORD thread; // of the open dialog
    HANDLE running;
    uint32_t zone;
} chooser;

static const char *const zone_words[] = { "shelf", "airdrop", "agent" };

void sona_desktop_picked(LPARAM lp) {
    Picked *picked = (Picked *)lp;
    if (picked->count) sona_event_paths("picked", zone_words[picked->zone], picked->paths, picked->count);
    for (size_t i = 0; i < picked->count; i++) free(picked->paths[i]);
    free(picked);
}

static void take_results(IFileOpenDialog *dialog, Picked *picked) {
    IShellItemArray *items = NULL;
    DWORD count = 0;
    if (FAILED(IFileOpenDialog_GetResults(dialog, &items))) return;
    if (FAILED(IShellItemArray_GetCount(items, &count))) count = 0;
    for (DWORD i = 0; i < count && picked->count < SONA_MAX_PATHS; i++) {
        IShellItem *item = NULL;
        WCHAR *wide = NULL;
        if (FAILED(IShellItemArray_GetItemAt(items, i, &item))) continue;
        if (SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &wide))) {
            char *path = sona_utf8(wide);
            if (path) picked->paths[picked->count++] = path;
            CoTaskMemFree(wide);
        }
        IShellItem_Release(item);
    }
    IShellItemArray_Release(items);
}

static DWORD WINAPI run_dialog(void *ctx) {
    Picked *picked = ctx;
    (void)CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog *dialog = NULL;
    if (SUCCEEDED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog,
                                   (void **)&dialog))) {
        DWORD options = 0;
        IFileOpenDialog_GetOptions(dialog, &options);
        IFileOpenDialog_SetOptions(dialog, options | FOS_ALLOWMULTISELECT | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
        IFileOpenDialog_SetTitle(dialog, picked->zone == 2 ? L"Choose files to attach to the chat"
                                                          : L"Choose files for the shelf");
        if (SUCCEEDED(IFileOpenDialog_Show(dialog, NULL))) take_results(dialog, picked);
        IFileOpenDialog_Release(dialog);
    }
    CoUninitialize();
    if (!PostMessageW(sona_message_window(), SONA_WM_PICKED, 0, (LPARAM)picked)) free(picked);
    return 0;
}

static BOOL CALLBACK close_dialog(HWND window, LPARAM unused) {
    WCHAR kind[16];
    (void)unused;
    if (GetClassNameW(window, kind, 16) && wcscmp(kind, L"#32770") == 0) PostMessageW(window, WM_CLOSE, 0, 0);
    return TRUE;
}

static BOOL CALLBACK raise_dialog(HWND window, LPARAM unused) {
    WCHAR kind[16];
    (void)unused;
    if (GetClassNameW(window, kind, 16) && wcscmp(kind, L"#32770") == 0) SetForegroundWindow(window);
    return TRUE;
}

void sona_choose_files(uint32_t zone) {
    if (zone > 2 || !sona_message_window()) return;
    if (chooser.running && WaitForSingleObject(chooser.running, 0) == WAIT_TIMEOUT) {
        if (chooser.zone == zone) {
            EnumThreadWindows(chooser.thread, raise_dialog, 0);
            return;
        }
        EnumThreadWindows(chooser.thread, close_dialog, 0); // the newer request wins
    }
    Picked *picked = calloc(1, sizeof *picked);
    if (!picked) return;
    picked->zone = zone;
    if (chooser.running) CloseHandle(chooser.running);
    chooser.running = CreateThread(NULL, 0, run_dialog, picked, 0, &chooser.thread);
    chooser.zone = zone;
    if (!chooser.running) free(picked);
}

// ---- The chime ----

void sona_chime(void) {
    size_t len = 0;
    const uint8_t *wav = sona_chime_wav(&len); // kept, so it can be played while we go on
    if (wav) PlaySoundW((LPCWSTR)wav, NULL, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
}

void sona_trim_memory(void) { HeapCompact(GetProcessHeap(), 0); }

// ---- Start at sign-in ----

// The installed program, which the installer puts its licences beside: a build in a source tree
// is not offered as a login item.
static bool installed_program(WCHAR *out) {
    DWORD len = GetModuleFileNameW(NULL, out, PROGRAM_CAP);
    if (!len || len >= PROGRAM_CAP) return false;
    WCHAR licenses[PROGRAM_CAP + 16];
    wcscpy(licenses, out);
    WCHAR *slash = wcsrchr(licenses, L'\\');
    if (!slash) return false;
    wcscpy(slash + 1, L"licenses");
    DWORD attributes = GetFileAttributesW(licenses);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
}

// Task Manager and Settings turn a login item off by marking it here with an odd first byte.
static bool turned_off_in_settings(void) {
    BYTE state[16] = { 0 };
    DWORD size = sizeof state;
    return RegGetValueW(HKEY_CURRENT_USER, APPROVED_KEY, RUN_VALUE, RRF_RT_REG_BINARY, NULL, state, &size) ==
               ERROR_SUCCESS && size && (state[0] & 1);
}

int32_t sona_login_status(void) {
    WCHAR program[PROGRAM_CAP];
    if (!installed_program(program)) return -1;
    if (RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, RRF_RT_REG_SZ, NULL, NULL, NULL) != ERROR_SUCCESS) {
        return 0;
    }
    return turned_off_in_settings() ? 2 : 1;
}

int32_t sona_set_login(uint32_t on) {
    WCHAR program[PROGRAM_CAP];
    if (!installed_program(program)) return -1;
    if (on) {
        WCHAR command[PROGRAM_CAP + 4] = L"\"";
        wcscat(command, program);
        wcscat(command, L"\"");
        RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, REG_SZ, command,
                        (DWORD)((wcslen(command) + 1) * sizeof *command));
    } else {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE);
    }
    return sona_login_status();
}

// Installers update Windows copies; the app looks at GitHub itself.
int32_t sona_updater_status(void) { return -1; }
void sona_check_updates(void) {}
void sona_set_auto_updates(uint32_t on) { (void)on; }
