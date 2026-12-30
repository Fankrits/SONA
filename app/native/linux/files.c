// Paths, file URIs and whole-file reads and writes.
#include "linux.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <unistd.h>

static char *drops;

void sona_drops_set(const char *dir) {
    free(drops);
    drops = dir && *dir ? strdup(dir) : NULL;
}

const char *sona_drops_dir(void) { return drops; }

bool sona_make_dirs(const char *dir) {
    char *copy = strdup(dir);
    if (!copy) return false;
    bool ok = true;
    for (char *at = copy + 1; ok; at++) {
        if (*at && *at != '/') continue;
        char kept = *at;
        *at = '\0';
        ok = mkdir(copy, 0700) == 0 || errno == EEXIST;
        *at = kept;
        if (!kept) break;
    }
    free(copy);
    return ok;
}

// A folder of its own for one file, as macOS keeps promised files.
char *sona_drop_path(const char *name) {
    if (!drops) return NULL;
    uint8_t random[16];
    if (getrandom(random, sizeof random, 0) != sizeof random) return NULL;
    char id[33];
    for (int i = 0; i < 16; i++) snprintf(id + 2 * i, 3, "%02x", random[i]);
    char *folder = NULL;
    char *path = NULL;
    if (asprintf(&folder, "%s/%s", drops, id) < 0) return NULL;
    if (sona_make_dirs(folder) && asprintf(&path, "%s/%s", folder, name) < 0) path = NULL;
    free(folder);
    return path;
}

static int hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)tolower((unsigned char)c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

char *sona_uri_path(const char *uri, size_t len) {
    if (len < 8 || strncmp(uri, "file://", 7) != 0) return NULL;
    const char *end = uri + len;
    const char *at = uri + 7;
    // The host is empty, "localhost", or this machine's name; another's files are not ours.
    const char *slash = memchr(at, '/', (size_t)(end - at));
    if (!slash) return NULL;
    if (slash != at) {
        size_t host = (size_t)(slash - at);
        char name[256] = { 0 };
        gethostname(name, sizeof name - 1);
        bool local = (host == 9 && strncmp(at, "localhost", 9) == 0) ||
                     (host == strlen(name) && strncmp(at, name, host) == 0);
        if (!local) return NULL;
    }
    char *path = malloc((size_t)(end - slash) + 1);
    if (!path) return NULL;
    size_t n = 0;
    for (const char *p = slash; p < end; p++) {
        char c = *p;
        if (c == '%' && p + 2 < end && hex(p[1]) >= 0 && hex(p[2]) >= 0) {
            c = (char)(hex(p[1]) << 4 | hex(p[2]));
            p += 2;
        } else if (c == '?' || c == '#') {
            break;
        }
        if (!c) {
            free(path);
            return NULL;
        }
        path[n++] = c;
    }
    path[n] = '\0';
    return path;
}

char *sona_path_uri(const char *path) {
    static const char digits[] = "0123456789ABCDEF";
    char *out = malloc(8 + strlen(path) * 3);
    if (!out) return NULL;
    char *to = stpcpy(out, "file://");
    for (const unsigned char *p = (const unsigned char *)path; *p; p++) {
        if (isalnum(*p) || strchr("/-._~", *p)) {
            *to++ = (char)*p;
        } else {
            *to++ = '%';
            *to++ = digits[*p >> 4];
            *to++ = digits[*p & 15];
        }
    }
    *to = '\0';
    return out;
}

uint8_t *sona_read_file(const char *path, size_t max, size_t *len) {
    // Opening a pipe or a device would block, so only regular files are read.
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return NULL;
    struct stat info;
    uint8_t *data = NULL;
    if (fstat(fd, &info) == 0 && S_ISREG(info.st_mode) && info.st_size >= 0 && (uint64_t)info.st_size <= max) {
        size_t size = (size_t)info.st_size, done = 0;
        data = malloc(size + 1);
        while (data && done < size) {
            ssize_t n = read(fd, data + done, size - done);
            if (n <= 0) {
                free(data);
                data = NULL;
                break;
            }
            done += (size_t)n;
        }
        if (data) {
            data[size] = 0;
            *len = size;
        }
    }
    close(fd);
    return data;
}

bool sona_write_file(const char *path, const uint8_t *data, size_t len) {
    char *temp = NULL;
    if (asprintf(&temp, "%s.part", path) < 0) return false;
    int fd = open(temp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    bool ok = fd >= 0;
    for (size_t done = 0; ok && done < len;) {
        ssize_t n = write(fd, data + done, len - done);
        ok = n > 0;
        if (ok) done += (size_t)n;
    }
    if (fd >= 0) ok = close(fd) == 0 && ok;
    ok = ok && rename(temp, path) == 0;
    if (!ok) unlink(temp);
    free(temp);
    return ok;
}
