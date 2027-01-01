// Starting the Linux side, and what desktop_mac.m does with the system: opening things, choosing
// files, the timer's sound and launching at login.
#include "linux.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "../common/sound.h"
#include "dbus.h"

static void x_ready(void *ctx) {
    (void)ctx;
    sona_x_dispatch();
}

// glibc raises its thresholds as large blocks are freed and then keeps that memory. Held down,
// freed buffers and pictures go back to the system, about 5 MB of it while idle.
static void return_freed_memory(void) {
#ifdef __GLIBC__
    mallopt(M_MMAP_THRESHOLD, 128 * 1024);
    mallopt(M_TRIM_THRESHOLD, 128 * 1024);
#endif
}

// Freed memory among what is still used stays until asked for, as after drawing the open island.
void sona_trim_memory(void) {
#ifdef __GLIBC__
    malloc_trim(0);
#endif
}

int32_t sona_start(const uint8_t *drops, size_t len) {
    return_freed_memory();
    char *dir = sona_text(drops, len);
    sona_drops_set(dir);
    free(dir);
    int loop = sona_loop_open();
    if (loop < 0) return -1;
    sona_gl_hide();
    signal(SIGPIPE, SIG_IGN); // a tray host or selection owner that goes must not end the app
    if (sona_x_open()) {
        sona_loop_watch(xcb_get_file_descriptor(sona_x.conn), x_ready, NULL);
        sona_hotkeys_init();
        sona_clipboard_init();
        sona_dnd_init();
    }
    sona_portal_init();
    sona_tray_init();
    sona_instance_listen();
    return loop;
}

// ---- Opening ----

static bool open_with(const char *program, const char *arg) {
    char *argv[] = { (char *)program, (char *)arg, NULL };
    return sona_spawn(argv);
}

static void reveal_done(DBusMessage *reply, void *ctx) {
    char *folder = ctx;
    // Without a file manager that can select the file, its folder is opened.
    if (dbus_message_get_type(reply) == DBUS_MESSAGE_TYPE_ERROR) open_with("xdg-open", folder);
    free(folder);
}

// Shows a file in the file manager without opening it, so it never runs.
static void reveal(const char *path) {
    char *folder = strdup(path);
    if (!folder) return;
    char *slash = strrchr(folder, '/');
    if (slash && slash != folder) *slash = '\0';
    char *uri = sona_path_uri(path);
    DBusMessage *call = uri && sona_dbus_open()
                            ? dbus_message_new_method_call("org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
                                                           "org.freedesktop.FileManager1", "ShowItems")
                            : NULL;
    if (!call) {
        open_with("xdg-open", folder);
        free(folder);
        free(uri);
        return;
    }
    DBusMessageIter out, list;
    dbus_message_iter_init_append(call, &out);
    dbus_message_iter_open_container(&out, DBUS_TYPE_ARRAY, "s", &list);
    sona_put_string(&list, DBUS_TYPE_STRING, uri);
    dbus_message_iter_close_container(&out, &list);
    sona_put_string(&out, DBUS_TYPE_STRING, ""); // no startup id
    sona_dbus_call(call, reveal_done, folder);
    free(uri);
}

// Whether `path` is a .desktop file of an installed application.
static bool installed_app(const char *path) {
    if (!sona_ends(path, ".desktop") || strstr(path, "/../")) return false;
    const char *home = getenv("HOME");
    const char *data_home = getenv("XDG_DATA_HOME");
    const char *data_dirs = getenv("XDG_DATA_DIRS");
    if (!data_dirs || !*data_dirs) data_dirs = "/usr/local/share:/usr/share";
    char dirs[8192];
    int n = snprintf(dirs, sizeof dirs,
                     "%s:%s/.local/share:/var/lib/flatpak/exports/share:%s/.local/share/flatpak/exports/share:"
                     "/var/lib/snapd/desktop:%s",
                     data_home && *data_home ? data_home : "/nonexistent", home ? home : "/nonexistent",
                     home ? home : "/nonexistent", data_dirs);
    if (n < 0 || n >= (int)sizeof dirs) return false;
    char *save = NULL;
    for (char *dir = strtok_r(dirs, ":", &save); dir; dir = strtok_r(NULL, ":", &save)) {
        char prefix[4096];
        if (*dir != '/' || snprintf(prefix, sizeof prefix, "%s/applications/", dir) >= (int)sizeof prefix) continue;
        if (sona_starts(path, prefix)) return access(path, R_OK) == 0;
    }
    return false;
}

static void launch(const char *path) {
    if (!installed_app(path)) return;
    if (sona_program("gio")) {
        char *argv[] = { "gio", "launch", (char *)path, NULL };
        sona_spawn(argv);
    } else if (sona_program("gtk-launch")) {
        const char *name = strrchr(path, '/') + 1;
        char *id = strndup(name, strlen(name) - strlen(".desktop"));
        if (id) open_with("gtk-launch", id);
        free(id);
    } else if (sona_program("kioclient")) {
        char *argv[] = { "kioclient", "exec", (char *)path, NULL };
        sona_spawn(argv);
    }
}

void sona_open(const uint8_t *target, size_t len) {
    char *text = sona_text(target, len);
    if (!text || !*text) {
        free(text);
        return;
    }
    if (sona_starts(text, "reveal:")) {
        if (text[7] == '/' && access(text + 7, F_OK) == 0) reveal(text + 7);
    } else if (sona_starts(text, "app:")) {
        launch(text + 4);
    } else if (sona_starts(text, "https://") || sona_starts(text, "http://")) {
        open_with("xdg-open", text);
    } else if (text[0] == '/' && access(text, F_OK) == 0) {
        open_with("xdg-open", text);
    }
    free(text);
}

// Apps are read from their .desktop files by the app itself (app/linux_apps.blood).
uint64_t sona_installed_apps(uint8_t *out, size_t cap) {
    (void)out;
    (void)cap;
    return 0;
}

// ---- The file chooser ----

static struct {
    pid_t pid;
    int fd;
    char zone[8];
    char *text;
    size_t len;
} picker = { .fd = -1 };

static void picker_close(void) {
    if (picker.fd >= 0) {
        sona_loop_unwatch(picker.fd);
        close(picker.fd);
        picker.fd = -1;
    }
    free(picker.text);
    picker.text = NULL;
    picker.len = 0;
}

static void picked(void) {
    char *paths[SONA_MAX_PATHS];
    size_t count = 0;
    char *save = NULL;
    for (char *line = picker.text ? strtok_r(picker.text, "\n", &save) : NULL; line && count < SONA_MAX_PATHS;
         line = strtok_r(NULL, "\n", &save)) {
        if (line[0] == '/') paths[count++] = line;
    }
    if (count) sona_event_paths("picked", picker.zone, paths, count);
}

static void picker_ready(void *ctx) {
    (void)ctx;
    char chunk[4096];
    ssize_t n = read(picker.fd, chunk, sizeof chunk);
    if (n > 0) {
        char *grown = realloc(picker.text, picker.len + (size_t)n + 1);
        if (!grown) return;
        picker.text = grown;
        memcpy(grown + picker.len, chunk, (size_t)n);
        picker.len += (size_t)n;
        grown[picker.len] = '\0';
        return;
    }
    if (n < 0) return; // nothing yet
    waitpid(picker.pid, NULL, 0);
    picked();
    picker_close();
    picker.pid = 0;
}

// zenity (GNOME, XFCE) or kdialog (KDE), when the desktop has no portal.
static void choose_with_program(const char *zone, const char *title) {
    if (picker.pid) { // one for another zone would send its files to the wrong place
        kill(picker.pid, SIGTERM);
        waitpid(picker.pid, NULL, 0);
        picker_close();
        picker.pid = 0;
    }
    char with_title[128];
    snprintf(with_title, sizeof with_title, "--title=%s", title);
    char *zenity[] = { "zenity", "--file-selection", "--multiple", "--separator=\n", with_title, NULL };
    char *kdialog[] = { "kdialog", "--title", (char *)title, "--multiple", "--separate-output",
                        "--getopenfilename", ".", NULL };
    char **argv = sona_program("zenity") ? zenity : sona_program("kdialog") ? kdialog : NULL;
    if (!argv) return;
    picker.pid = sona_spawn_piped(argv, &picker.fd);
    if (picker.pid < 0) {
        picker.pid = 0;
        return;
    }
    snprintf(picker.zone, sizeof picker.zone, "%s", zone);
    sona_loop_watch(picker.fd, picker_ready, NULL);
}

void sona_choose_files(uint32_t zone) {
    const char *word = zone == 2 ? "agent" : zone == 1 ? "airdrop" : "shelf";
    if (sona_portal_choose(word)) return;
    choose_with_program(word, zone == 2 ? "Choose files to attach to the chat" : "Choose files for the shelf");
}

// There is no AirDrop here; the app does not offer it.
void sona_airdrop(const uint8_t *paths, size_t len) {
    (void)paths;
    (void)len;
}

// Pictures are decoded by the app (app/assets.blood).
uint64_t sona_thumbnail(const uint8_t *path, size_t len, uint8_t *out, size_t cap) {
    (void)path;
    (void)len;
    (void)out;
    (void)cap;
    return 0;
}

uint64_t sona_airdrop_icon(uint8_t *out, size_t cap) {
    (void)out;
    (void)cap;
    return 0;
}

// ---- The chime ----

void sona_chime(void) {
    static char path[4096];
    if (!path[0]) {
        const char *runtime = getenv("XDG_RUNTIME_DIR");
        if (runtime && *runtime) {
            snprintf(path, sizeof path, "%s/sona-chime.wav", runtime);
        } else {
            snprintf(path, sizeof path, "/tmp/sona-chime-%u.wav", (unsigned)getuid());
        }
        size_t len = 0;
        const uint8_t *wav = sona_chime_wav(&len);
        if (!wav || !sona_write_file(path, wav, len)) {
            path[0] = '\0';
            return;
        }
    }
    static const char *const players[] = { "pw-play", "paplay", "aplay" };
    for (size_t i = 0; i < sizeof players / sizeof *players; i++) {
        if (sona_program(players[i])) {
            open_with(players[i], path);
            return;
        }
    }
}

// ---- Launch at login ----

// Where the app runs from, when installed: an AppImage, /usr, /opt or ~/.local. A build in a
// source tree is not offered as a login item.
static bool installed_program(char *out, size_t cap) {
    const char *appimage = getenv("APPIMAGE");
    if (appimage && *appimage) return snprintf(out, cap, "%s", appimage) < (int)cap;
    ssize_t n = readlink("/proc/self/exe", out, cap - 1);
    if (n <= 0) return false;
    out[n] = '\0';
    if (sona_starts(out, "/usr/") || sona_starts(out, "/opt/")) return true;
    const char *home = getenv("HOME");
    char local[4096];
    return home && snprintf(local, sizeof local, "%s/.local/", home) < (int)sizeof local && sona_starts(out, local);
}

static bool autostart_path(char *out, size_t cap) {
    const char *config = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    int n = config && *config ? snprintf(out, cap, "%s/autostart/" SONA_APP_ID ".desktop", config)
            : home          ? snprintf(out, cap, "%s/.config/autostart/" SONA_APP_ID ".desktop", home)
                            : -1;
    return n > 0 && n < (int)cap;
}

int32_t sona_login_status(void) {
    char program[4096], file[4096];
    if (!installed_program(program, sizeof program) || !autostart_path(file, sizeof file)) return -1;
    size_t len = 0;
    char *entry = (char *)sona_read_file(file, 1 << 16, &len);
    int32_t on = entry && !strstr(entry, "Hidden=true") && !strstr(entry, "X-GNOME-Autostart-enabled=false");
    free(entry);
    return on;
}

// The Exec value of a desktop entry, quoted as its specification asks.
static void quote_exec(const char *program, char *out, size_t cap) {
    size_t n = 0;
    out[n++] = '"';
    for (const char *p = program; *p && n + 4 < cap; p++) {
        if (strchr("\"`$\\", *p)) out[n++] = '\\';
        if (*p == '%') out[n++] = '%';
        out[n++] = *p;
    }
    out[n++] = '"';
    out[n] = '\0';
}

int32_t sona_set_login(uint32_t on) {
    char program[4096], file[4096];
    if (!installed_program(program, sizeof program) || !autostart_path(file, sizeof file)) return -1;
    if (!on) {
        unlink(file);
        return sona_login_status();
    }
    char folder[4096];
    snprintf(folder, sizeof folder, "%s", file);
    char *slash = strrchr(folder, '/');
    if (slash) *slash = '\0';
    char exec[8192];
    quote_exec(program, exec, sizeof exec);
    char entry[9000];
    int n = snprintf(entry, sizeof entry,
                     "[Desktop Entry]\nType=Application\nName=SONA\nExec=%s\nIcon=sona\n"
                     "X-GNOME-Autostart-enabled=true\n", exec);
    if (n > 0 && n < (int)sizeof entry && sona_make_dirs(folder)) {
        sona_write_file(file, (const uint8_t *)entry, (size_t)n);
    }
    return sona_login_status();
}

// Linux packages are updated by the package manager, and the app looks at GitHub itself.
int32_t sona_updater_status(void) { return -1; }
void sona_check_updates(void) {}
void sona_set_auto_updates(uint32_t on) { (void)on; }
