// Other programs, started the way a desktop starts them. Ours runs on XWayland, so a program
// started from it gets the Wayland display back (see instance.c).
#include "linux.h"

#include <fcntl.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

#define ARG_CAP 32

// The environment for a program of the desktop's; to free with free_env.
static char **child_env(void) {
    const char *wayland = getenv("SONA_WAYLAND_DISPLAY");
    size_t count = 0;
    while (environ[count]) count++;
    char **out = calloc(count + 2, sizeof *out);
    if (!out) return NULL;
    size_t n = 0;
    for (size_t i = 0; i < count; i++) {
        if (wayland && sona_starts(environ[i], "WAYLAND_DISPLAY=")) continue;
        out[n++] = environ[i];
    }
    static char restored[256];
    if (wayland && snprintf(restored, sizeof restored, "WAYLAND_DISPLAY=%s", wayland) < (int)sizeof restored) {
        out[n++] = restored;
    }
    return out;
}

bool sona_spawn(char *const argv[]) {
    // Through sh, which exits at once, so the program is not a child to wait for. The words are
    // passed as the script's $0 and arguments, never as part of the script.
    char *full[ARG_CAP + 4] = { "sh", "-c", "exec \"$0\" \"$@\" </dev/null >/dev/null 2>&1 &" };
    int n = 3;
    for (int i = 0; argv[i]; i++) {
        if (n >= ARG_CAP + 3) return false;
        full[n++] = argv[i];
    }
    full[n] = NULL;
    char **env = child_env();
    pid_t shell;
    int failed = posix_spawn(&shell, "/bin/sh", NULL, NULL, full, env ? env : environ);
    free(env);
    if (failed) return false;
    int status = 0;
    waitpid(shell, &status, 0);
    return true;
}

pid_t sona_spawn_piped(char *const argv[], int *out_fd) {
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) != 0) return -1;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, ends[1], STDOUT_FILENO);
    char **env = child_env();
    pid_t pid = -1;
    int failed = posix_spawnp(&pid, argv[0], &actions, NULL, argv, env ? env : environ);
    free(env);
    posix_spawn_file_actions_destroy(&actions);
    close(ends[1]);
    if (failed) {
        close(ends[0]);
        return -1;
    }
    fcntl(ends[0], F_SETFL, O_NONBLOCK);
    *out_fd = ends[0];
    return pid;
}

bool sona_program(const char *name) {
    const char *path = getenv("PATH");
    if (!path) path = "/usr/local/bin:/usr/bin:/bin";
    char candidate[4096];
    while (*path) {
        size_t len = strcspn(path, ":");
        if (len && snprintf(candidate, sizeof candidate, "%.*s/%s", (int)len, path, name) < (int)sizeof candidate &&
            access(candidate, X_OK) == 0) return true;
        path += len;
        if (*path == ':') path++;
    }
    return false;
}
