// Linux and Windows have none of desktop_mac.m's features: every call does nothing and reports
// "not available", except opening a web page. See desktop.blood.
#include <stdint.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <spawn.h>
#include <sys/wait.h>
extern char **environ;
#endif

int32_t blood_island_start(const uint8_t *drops, uint64_t len) { (void)drops; (void)len; return -1; }
void blood_island_accept_drops(uint32_t on) { (void)on; }
void blood_island_set_key_window(uint32_t on) { (void)on; }
void blood_island_set_search_hotkey(uint32_t kind) { (void)kind; }
void blood_island_set_agent_hotkey(uint32_t kind) { (void)kind; }
void blood_island_set_send_hotkey(uint32_t kind) { (void)kind; }
uint64_t blood_island_read_text_input(uint32_t mode, uint8_t *out, uint64_t cap) { (void)mode; (void)out; (void)cap; return 0; }
uint64_t blood_island_next_event(uint8_t *out, uint64_t cap) { (void)out; (void)cap; return 0; }
void blood_island_drag_file(const uint8_t *path, uint64_t len) { (void)path; (void)len; }
void blood_island_menu(uint32_t flags) { (void)flags; }
void blood_island_airdrop(const uint8_t *paths, uint64_t len) { (void)paths; (void)len; }
void blood_island_choose_files(uint32_t zone) { (void)zone; }
uint64_t blood_island_thumbnail(const uint8_t *path, uint64_t len, uint8_t *out, uint64_t cap) {
    (void)path; (void)len; (void)out; (void)cap;
    return 0;
}
uint64_t blood_island_airdrop_icon(uint8_t *out, uint64_t cap) {
    (void)out; (void)cap;
    return 0;
}
void blood_island_chime(void) {}
int32_t blood_island_login_status(void) { return -1; }
int32_t blood_island_set_login(uint32_t on) { (void)on; return -1; }
int32_t blood_island_updater_status(void) { return -1; }
void blood_island_check_updates(void) {}
void blood_island_set_auto_updates(uint32_t on) { (void)on; }

// Only https addresses; anything else is ignored.
void blood_island_open(const uint8_t *target, uint64_t len) {
    char url[512];
    if (len < 8 || len >= sizeof url || memcmp(target, "https://", 8) != 0) return;
    memcpy(url, target, len);
    url[len] = '\0';
#ifdef _WIN32
    ShellExecuteA(NULL, "open", url, NULL, NULL, SW_SHOWNORMAL);
#else
    // Through sh, which exits at once, so the browser is not a child to wait for. The address
    // is the script's $0, never part of the script.
    char *argv[] = { "sh", "-c", "xdg-open \"$0\" >/dev/null 2>&1 &", url, NULL };
    pid_t shell;
    if (posix_spawn(&shell, "/bin/sh", NULL, NULL, argv, environ) == 0) waitpid(shell, NULL, 0);
#endif
}
