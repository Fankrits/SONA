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

int32_t sona_start(const uint8_t *drops, uint64_t len) { (void)drops; (void)len; return -1; }
void sona_accept_drops(uint32_t on) { (void)on; }
void sona_set_paste_attach(uint32_t on) { (void)on; }
void sona_set_key_window(uint32_t on) { (void)on; }
void sona_set_hotkey(uint32_t slot, uint32_t mods, const uint8_t *key, uint64_t len) { (void)slot; (void)mods; (void)key; (void)len; }
uint32_t sona_system_hotkey(uint32_t mods, const uint8_t *key, uint64_t len) { (void)mods; (void)key; (void)len; return 0; }
uint64_t sona_latin_key(const uint8_t *key, uint64_t len, uint8_t *out, uint64_t cap) { (void)key; (void)len; (void)out; (void)cap; return 0; }
uint64_t sona_read_text_input(uint32_t mode, uint8_t *out, uint64_t cap) { (void)mode; (void)out; (void)cap; return 0; }
uint64_t sona_next_event(uint8_t *out, uint64_t cap) { (void)out; (void)cap; return 0; }
uint64_t sona_read_clipboard(uint32_t on, const uint8_t *folder, uint64_t folder_len, uint8_t *out, uint64_t cap) { (void)on; (void)folder; (void)folder_len; (void)out; (void)cap; return 0; }
void sona_copy_image(const uint8_t *path, uint64_t len) { (void)path; (void)len; }
void sona_drag_file(const uint8_t *path, uint64_t len) { (void)path; (void)len; }
void sona_menu(uint32_t flags) { (void)flags; }
void sona_airdrop(const uint8_t *paths, uint64_t len) { (void)paths; (void)len; }
void sona_choose_files(uint32_t zone) { (void)zone; }
uint64_t sona_thumbnail(const uint8_t *path, uint64_t len, uint8_t *out, uint64_t cap) {
    (void)path; (void)len; (void)out; (void)cap;
    return 0;
}
uint64_t sona_airdrop_icon(uint8_t *out, uint64_t cap) {
    (void)out; (void)cap;
    return 0;
}
void sona_chime(void) {}
int32_t sona_login_status(void) { return -1; }
int32_t sona_set_login(uint32_t on) { (void)on; return -1; }
int32_t sona_updater_status(void) { return -1; }
void sona_check_updates(void) {}
void sona_set_auto_updates(uint32_t on) { (void)on; }

// Only https addresses; anything else is ignored.
void sona_open(const uint8_t *target, uint64_t len) {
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
