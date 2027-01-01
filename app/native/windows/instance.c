// One SONA runs at a time. A later start, such as `sona.exe --search` from a shortcut, hands its
// command to the running one's hidden window and exits.
#include "win.h"

#include "../common/commands.h"

#define COMMAND_CAP 64
#define COMMAND_ID 0x534f4e41u // "SONA", so no other program's WM_COPYDATA is taken
#define FIND_TRIES 40          // 50 ms apart, for a first copy still starting

bool sona_instance_command(const COPYDATASTRUCT *data) {
    if (!data || data->dwData != COMMAND_ID || !data->lpData || data->cbData >= COMMAND_CAP) return false;
    char word[COMMAND_CAP] = { 0 };
    memcpy(word, data->lpData, data->cbData);
    sona_command(word);
    return true;
}

static void send_to_running(const char *word) {
    HWND running = NULL;
    for (int i = 0; i < FIND_TRIES && !running; i++) {
        running = FindWindowW(SONA_WINDOW_CLASS, NULL);
        if (!running) Sleep(50);
    }
    if (!running) return;
    DWORD process = 0;
    GetWindowThreadProcessId(running, &process);
    AllowSetForegroundWindow(process); // so it can take the keyboard, as for `--search`
    COPYDATASTRUCT data = { COMMAND_ID, (DWORD)strlen(word), (void *)word };
    DWORD_PTR answer = 0;
    SendMessageTimeoutW(running, WM_COPYDATA, 0, (LPARAM)&data, SMTO_ABORTIFHUNG, 5000, &answer);
}

uint32_t sona_claim_instance(const uint8_t *command, size_t len) {
    // Before the first window, so this one has it too; Blood UI asks for the same.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    char word[COMMAND_CAP] = { 0 };
    if (len < sizeof word && len) memcpy(word, command, len);
    const char *say = *word ? word : "show";
    HANDLE mutex = CreateMutexW(NULL, FALSE, SONA_MUTEX); // held until the process ends
    if (mutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        send_to_running(say);
        return 0;
    }
    if (strcmp(say, "quit") == 0) return 0; // nothing to quit
    sona_message_window(); // so a second start finds it at once
    if (*word) sona_command(word);
    return 1;
}
