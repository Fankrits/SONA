// One SONA runs at a time. A later start, such as `sona --search` bound to a key in the desktop's
// settings, hands its command to the running one over a socket and exits.
#include "linux.h"

#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "../common/commands.h"

#define COMMAND_CAP 64

static int listening = -1;

static bool socket_address(struct sockaddr_un *address) {
    memset(address, 0, sizeof *address);
    address->sun_family = AF_UNIX;
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    int n = runtime && *runtime
                ? snprintf(address->sun_path, sizeof address->sun_path, "%s/sona.sock", runtime)
                : snprintf(address->sun_path, sizeof address->sun_path, "/tmp/sona-%u.sock", (unsigned)getuid());
    return n > 0 && n < (int)sizeof address->sun_path;
}

static bool same_user(int fd) {
    struct ucred peer;
    socklen_t len = sizeof peer;
    return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &len) == 0 && peer.uid == getuid();
}

static bool send_to_running(const struct sockaddr_un *address, const char *word) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    bool sent = connect(fd, (const struct sockaddr *)address, sizeof *address) == 0 && same_user(fd) &&
                send(fd, word, strlen(word), MSG_NOSIGNAL) == (ssize_t)strlen(word);
    close(fd);
    return sent;
}

// Blood UI takes the Wayland display when there is one, but what the island needs (its place on
// screen, click-through, the keyboard, global keys) a Wayland window cannot do on every desktop,
// so it runs through XWayland where that is there.
static void prefer_xwayland(void) {
    const char *wayland = getenv("WAYLAND_DISPLAY");
    const char *x = getenv("DISPLAY");
    if (wayland && *wayland && x && *x) {
        setenv("SONA_WAYLAND_DISPLAY", wayland, 1);
        unsetenv("WAYLAND_DISPLAY");
    }
}

uint32_t sona_claim_instance(const uint8_t *command, size_t len) {
    prefer_xwayland();
    char word[COMMAND_CAP] = { 0 };
    if (len < sizeof word && len) memcpy(word, command, len);
    const char *say = *word ? word : "show";
    struct sockaddr_un address;
    if (!socket_address(&address)) return 1;
    if (send_to_running(&address, say)) return 0;
    if (strcmp(say, "quit") == 0) return 0; // nothing to quit
    unlink(address.sun_path); // left behind by a copy that has gone
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd >= 0) {
        mode_t before = umask(0077);
        bool ok = bind(fd, (struct sockaddr *)&address, sizeof address) == 0 && listen(fd, 4) == 0;
        umask(before);
        if (ok) {
            listening = fd;
        } else {
            close(fd);
        }
    }
    if (*word) sona_command(word);
    return 1;
}

static void accept_command(void *ctx) {
    (void)ctx;
    int fd = accept4(listening, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (fd < 0) return;
    char word[COMMAND_CAP] = { 0 };
    struct pollfd readable = { .fd = fd, .events = POLLIN };
    if (same_user(fd) && poll(&readable, 1, 200) == 1) {
        ssize_t n = recv(fd, word, sizeof word - 1, 0);
        if (n > 0) sona_command(word);
    }
    close(fd);
}

void sona_instance_listen(void) {
    if (listening >= 0) sona_loop_watch(listening, accept_command, NULL);
}
