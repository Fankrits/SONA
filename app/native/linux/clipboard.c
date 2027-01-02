// The clipboard: what others copy (for the history), the text to send to the agent, files and
// pictures to attach, and pictures put back. X hands a selection over only on request, so each
// read is a short conversation with its owner, answered through events. Text a password manager
// marks as secret is never read.
#include "linux.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <xcb/xfixes.h>

#include "../common/sha256.h"
#include "selection.h"

#define IMAGE_MAX (20u << 20) // as macOS keeps pictures
#define CHUNK_MAX (256u << 10)
#define SENDING_CAP 4
#define WAIT_MS 1000

typedef enum { IDLE, ASKING_TARGETS, ASKING_TEXT, ASKING_IMAGE } Step;

// What the history is reading, on a window of its own.
static struct {
    xcb_window_t window;
    Step step;
    bool image; // the copy has a picture as well as text
    xcb_timestamp_t time;
    SonaAnswer answer;
    bool recording;
    bool refused;  // the owner would not answer, as a Wayland compositor does without focus
    char *folder;  // where pictures go
    char kind;     // 't' or 'i', of `body`
    char *body;    // waiting for the app
    char *last_text;
} history;

// What an immediate read is waiting for, on another window.
static struct {
    xcb_window_t window;
    SonaAnswer answer;
} asking;

// Our own clipboard: a picture put back.
static struct {
    uint8_t *png;
    size_t len;
    char *path;
    xcb_timestamp_t since;
} own;

typedef struct {
    xcb_window_t requestor; // 0 when the slot is free
    xcb_atom_t property;
    uint8_t *data;
    size_t len, sent;
} Sending;

static Sending sending[SENDING_CAP];

static xcb_window_t new_window(void) {
    xcb_window_t window = xcb_generate_id(sona_x.conn);
    uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
    xcb_create_window(sona_x.conn, XCB_COPY_FROM_PARENT, window, sona_x.root, -1, -1, 1, 1, 0,
                      XCB_WINDOW_CLASS_INPUT_ONLY, XCB_COPY_FROM_PARENT, XCB_CW_EVENT_MASK, &events);
    return window;
}

void sona_clipboard_init(void) {
    if (!sona_x.conn || history.window) return;
    history.window = new_window();
    asking.window = new_window();
}

// Other programs' copies wake the app only while history is on.
static void watch_copies(bool on) {
    if (!sona_x.conn || !sona_x.xfixes || !history.window) return;
    xcb_xfixes_select_selection_input(sona_x.conn, history.window, sona_atom("CLIPBOARD"),
                                      on ? XCB_XFIXES_SELECTION_EVENT_MASK_SET_SELECTION_OWNER : 0);
    xcb_flush(sona_x.conn);
}

static xcb_window_t owner_of(xcb_atom_t selection) {
    xcb_get_selection_owner_reply_t *reply = xcb_get_selection_owner_reply(
        sona_x.conn, xcb_get_selection_owner(sona_x.conn, selection), NULL);
    xcb_window_t owner = reply ? reply->owner : XCB_WINDOW_NONE;
    free(reply);
    return owner;
}

// Blood UI's own window: it could not answer while we wait, as it shares this thread.
static bool is_blood_window(xcb_window_t window) {
    size_t len = 0;
    uint32_t *pid = sona_x_property(window, sona_atom("_NET_WM_PID"), XCB_ATOM_CARDINAL, &len);
    bool ours = pid && len >= 4 && pid[0] == (uint32_t)getpid();
    free(pid);
    return ours;
}

// ---- Immediate reads ----

static bool asked_done(void *ctx) {
    const SonaAnswer *answer = ctx;
    return answer->done || answer->failed;
}

// The selection converted to `target`, to free; NULL when the owner does not answer.
static uint8_t *ask(xcb_atom_t selection, xcb_atom_t target, size_t *len) {
    sona_selection_ask(&asking.answer, asking.window, selection, target, sona_x_now());
    bool ok = sona_x_wait(asked_done, &asking.answer, WAIT_MS) && asking.answer.done;
    uint8_t *data = NULL;
    if (ok) {
        data = asking.answer.data ? asking.answer.data : calloc(1, 1);
        *len = asking.answer.len;
        asking.answer.data = NULL;
    }
    sona_selection_clear(&asking.answer);
    return data;
}

typedef struct {
    xcb_atom_t *atoms;
    size_t count;
} Targets;

static bool has(const Targets *targets, const char *name) {
    xcb_atom_t atom = sona_atom(name);
    for (size_t i = 0; i < targets->count; i++) {
        if (targets->atoms[i] == atom) return true;
    }
    return false;
}

// The best text the owner offers, or NULL.
static const char *text_target(const Targets *targets) {
    static const char *const kinds[] = { "UTF8_STRING", "text/plain;charset=utf-8", "text/plain", "STRING" };
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++) {
        if (has(targets, kinds[i])) return kinds[i];
    }
    return NULL;
}

// The hint KDE and password managers put on a secret.
static bool is_secret(const Targets *targets) { return has(targets, "x-kde-passwordManagerHint"); }

// What `selection` offers. False when its owner does not answer.
static bool targets_of(xcb_atom_t selection, Targets *targets) {
    size_t len = 0;
    targets->atoms = (xcb_atom_t *)ask(selection, sona_atom("TARGETS"), &len);
    targets->count = targets->atoms ? len / sizeof *targets->atoms : 0;
    return targets->atoms != NULL;
}

// ICCCM's STRING is Latin-1; everything else here is UTF-8.
static uint8_t *to_utf8(uint8_t *data, size_t *len, const char *target) {
    if (strcmp(target, "STRING") != 0 || !data) return data;
    uint8_t *out = malloc(*len * 2 + 1);
    if (!out) return data;
    size_t n = 0;
    for (size_t i = 0; i < *len; i++) {
        if (data[i] < 0x80) {
            out[n++] = data[i];
        } else {
            out[n++] = (uint8_t)(0xc0 | data[i] >> 6);
            out[n++] = (uint8_t)(0x80 | (data[i] & 0x3f));
        }
    }
    out[n] = 0;
    free(data);
    *len = n;
    return out;
}

// Copies text, cut at a character boundary when it is longer than `cap`.
static uint64_t copy_text(const uint8_t *text, size_t len, uint8_t *out, size_t cap) {
    if (len > cap) {
        len = cap;
        while (len && (text[len] & 0xc0) == 0x80) len--;
    }
    memcpy(out, text, len);
    return len;
}

static uint8_t *selection_text(xcb_atom_t selection, size_t *len) {
    Targets targets = { 0 };
    if (!targets_of(selection, &targets)) return NULL;
    const char *kind = is_secret(&targets) ? NULL : text_target(&targets);
    uint8_t *data = kind ? ask(selection, sona_atom(kind), len) : NULL;
    free(targets.atoms);
    return kind ? to_utf8(data, len, kind) : NULL;
}

uint64_t sona_read_text_input(uint32_t mode, uint8_t *out, size_t cap) {
    if (!sona_x.conn || !out || !cap) return 0;
    // Mode 1 asks for the selected text, which X keeps as the PRIMARY selection.
    xcb_atom_t selection = sona_atom(mode == 1 ? "PRIMARY" : "CLIPBOARD");
    xcb_window_t owner = owner_of(selection);
    if (owner == XCB_WINDOW_NONE || owner == history.window) return 0;
    if (is_blood_window(owner)) {
        // Our own window; the history has what was copied there.
        if (mode == 1 || !history.last_text) return 0;
        return copy_text((const uint8_t *)history.last_text, strlen(history.last_text), out, cap);
    }
    size_t len = 0;
    uint8_t *text = selection_text(selection, &len);
    if (!text && sona_x.wayland) {
        // Compositors let X programs read only while one of their windows has the keyboard,
        // which the island is about to take anyway.
        sona_window_take_focus();
        text = selection_text(selection, &len);
    }
    uint64_t copied = text ? copy_text(text, len, out, cap) : 0;
    free(text);
    return copied;
}

// ---- The history ----

static void history_stop(void) {
    history.step = IDLE;
    sona_selection_clear(&history.answer);
}

static void history_ask(Step step, xcb_atom_t target) {
    history.step = step;
    sona_selection_ask(&history.answer, history.window, sona_atom("CLIPBOARD"), target, history.time);
    xcb_flush(sona_x.conn);
}

static void deliver(char kind, const char *body) {
    char *copy = strdup(body);
    if (!copy) return;
    free(history.body);
    history.body = copy;
    history.kind = kind;
    sona_loop_wake();
}

// Writes a copied picture into the history's folder, named after its contents so a copy of it
// again is the same file. The path, to free, or NULL.
static char *keep_picture(const uint8_t *png, size_t len) {
    if (!len || len > IMAGE_MAX || !history.folder || !*history.folder) return NULL;
    char name[33];
    sona_picture_name(png, len, name);
    char *path = NULL;
    if (asprintf(&path, "%s/%s.png", history.folder, name) < 0) return NULL;
    if (access(path, F_OK) == 0) return path;
    if (sona_make_dirs(history.folder) && sona_write_file(path, png, len)) return path;
    free(path);
    return NULL;
}

static void history_answer(void) {
    if (history.answer.failed) {
        history.refused = history.step == ASKING_TARGETS;
        history_stop();
        return;
    }
    SonaAnswer answer = history.answer;
    memset(&history.answer, 0, sizeof history.answer);
    Step step = history.step;
    history.step = IDLE;
    if (step == ASKING_TARGETS) {
        history.refused = false;
        Targets targets = { (xcb_atom_t *)answer.data, answer.len / sizeof(xcb_atom_t) };
        const char *text = text_target(&targets);
        history.image = has(&targets, "image/png") && history.folder && *history.folder;
        if (!is_secret(&targets)) {
            if (text) {
                history_ask(ASKING_TEXT, sona_atom(text));
            } else if (history.image) {
                history_ask(ASKING_IMAGE, sona_atom("image/png"));
            }
        }
    } else if (step == ASKING_TEXT) {
        const char *text = answer.data ? (const char *)answer.data : "";
        // A picture copied with only its address is the picture.
        if (history.image && sona_is_address_only(text)) {
            history_ask(ASKING_IMAGE, sona_atom("image/png"));
        } else if (*text) {
            deliver('t', text);
            free(history.last_text);
            history.last_text = strdup(text);
        }
    } else if (step == ASKING_IMAGE) {
        char *path = keep_picture(answer.data, answer.len);
        if (path) deliver('i', path);
        free(path);
    }
    free(answer.data);
}

// Starts reading what was just copied.
static void history_read(xcb_timestamp_t time) {
    if (!history.recording) return;
    history.time = time;
    history_ask(ASKING_TARGETS, sona_atom("TARGETS"));
}

void sona_clipboard_focused(void) {
    if (history.refused && history.recording) history_read(sona_x.time);
}

uint64_t sona_read_clipboard(uint32_t on, const uint8_t *folder, size_t folder_len, uint8_t *out, size_t cap) {
    if ((on != 0) != history.recording) {
        history.recording = on != 0;
        watch_copies(history.recording);
    }
    if (!history.folder || strlen(history.folder) != folder_len ||
        memcmp(history.folder, folder, folder_len) != 0) {
        free(history.folder);
        history.folder = sona_text(folder, folder_len);
    }
    if (!history.recording) {
        history_stop();
        history.refused = false;
        free(history.body);
        history.body = NULL;
        free(history.last_text);
        history.last_text = NULL;
        return 0;
    }
    if (!history.body || !out) return 0;
    size_t len = strlen(history.body);
    uint64_t written = 0;
    if (len && len < cap) { // text too long for the app is left out whole
        out[0] = (uint8_t)history.kind;
        memcpy(out + 1, history.body, len);
        written = len + 1;
    }
    free(history.body);
    history.body = NULL;
    return written;
}

// ---- Putting a picture back ----

static void own_clear(void) {
    free(own.png);
    free(own.path);
    memset(&own, 0, sizeof own);
}

void sona_copy_image(const uint8_t *path, size_t len) {
    if (!sona_x.conn || !history.window) return;
    char *file = sona_text(path, len);
    size_t size = 0;
    uint8_t *png = file ? sona_read_file(file, IMAGE_MAX, &size) : NULL;
    if (!png || size < 8 || memcmp(png, "\x89PNG\r\n\x1a\n", 8) != 0) {
        free(png);
        free(file);
        return;
    }
    own_clear();
    own.png = png;
    own.len = size;
    own.path = file;
    own.since = sona_x_now();
    xcb_set_selection_owner(sona_x.conn, history.window, sona_atom("CLIPBOARD"), own.since);
    if (owner_of(sona_atom("CLIPBOARD")) != history.window) own_clear();
    xcb_flush(sona_x.conn);
}

static size_t chunk_size(void) {
    size_t most = (size_t)xcb_get_maximum_request_length(sona_x.conn) * 4;
    most = most > 1024 ? most - 1024 : 1024;
    return most < CHUNK_MAX ? most : CHUNK_MAX;
}

static void send_property(const xcb_selection_request_event_t *request, xcb_atom_t type, int format,
                          const void *data, uint32_t count) {
    xcb_change_property(sona_x.conn, XCB_PROP_MODE_REPLACE, request->requestor, request->property, type,
                        (uint8_t)format, count, data);
}

// Large pictures go in pieces: the requestor deletes each one to ask for the next.
static bool start_sending(const xcb_selection_request_event_t *request) {
    for (int i = 0; i < SENDING_CAP; i++) {
        Sending *s = &sending[i];
        if (s->requestor) continue;
        s->data = malloc(own.len);
        if (!s->data) return false;
        memcpy(s->data, own.png, own.len);
        s->len = own.len;
        s->sent = 0;
        s->requestor = request->requestor;
        s->property = request->property;
        uint32_t events = XCB_EVENT_MASK_PROPERTY_CHANGE;
        xcb_change_window_attributes(sona_x.conn, s->requestor, XCB_CW_EVENT_MASK, &events);
        uint32_t size = (uint32_t)own.len;
        send_property(request, sona_atom("INCR"), 32, &size, 1);
        return true;
    }
    return false;
}

static void send_more(const xcb_property_notify_event_t *property) {
    for (int i = 0; i < SENDING_CAP; i++) {
        Sending *s = &sending[i];
        if (!s->requestor || property->window != s->requestor || property->atom != s->property ||
            property->state != XCB_PROPERTY_DELETE) continue;
        size_t left = s->len - s->sent;
        size_t n = left < chunk_size() ? left : chunk_size();
        xcb_change_property(sona_x.conn, XCB_PROP_MODE_REPLACE, s->requestor, s->property,
                            sona_atom("image/png"), 8, (uint32_t)n, s->data + s->sent);
        s->sent += n;
        if (!n) { // the empty piece ends the transfer
            uint32_t none = 0;
            xcb_change_window_attributes(sona_x.conn, s->requestor, XCB_CW_EVENT_MASK, &none);
            free(s->data);
            memset(s, 0, sizeof *s);
        }
    }
}

static void requested(const xcb_selection_request_event_t *request) {
    xcb_atom_t property = request->property ? request->property : request->target;
    xcb_selection_request_event_t to = *request;
    to.property = property;
    bool sent = false;
    bool current = own.png && (request->time == XCB_CURRENT_TIME || request->time >= own.since);
    if (current && request->target == sona_atom("TARGETS")) {
        xcb_atom_t offered[] = { sona_atom("TARGETS"), sona_atom("TIMESTAMP"), sona_atom("image/png") };
        send_property(&to, XCB_ATOM_ATOM, 32, offered, 3);
        sent = true;
    } else if (current && request->target == sona_atom("TIMESTAMP")) {
        send_property(&to, XCB_ATOM_INTEGER, 32, &own.since, 1);
        sent = true;
    } else if (current && request->target == sona_atom("image/png")) {
        if (own.len <= chunk_size()) {
            send_property(&to, request->target, 8, own.png, (uint32_t)own.len);
            sent = true;
        } else {
            sent = start_sending(&to);
        }
    }
    xcb_selection_notify_event_t notify = { 0 };
    notify.response_type = XCB_SELECTION_NOTIFY;
    notify.time = request->time;
    notify.requestor = request->requestor;
    notify.selection = request->selection;
    notify.target = request->target;
    notify.property = sent ? property : XCB_ATOM_NONE;
    xcb_send_event(sona_x.conn, 0, request->requestor, XCB_EVENT_MASK_NO_EVENT, (const char *)&notify);
    xcb_flush(sona_x.conn);
}

// ---- Attaching to the agent ----

// Sends the files an URI list names to the agent; false when it names none that exist.
static bool attach_files(const uint8_t *list) {
    char *paths[SONA_MAX_PATHS];
    size_t count = 0;
    const char *line = (const char *)list;
    while (*line && count < SONA_MAX_PATHS) {
        size_t len = strcspn(line, "\r\n");
        char *path = len && *line != '#' ? sona_uri_path(line, len) : NULL;
        struct stat info;
        if (path && stat(path, &info) == 0 && (S_ISREG(info.st_mode) || S_ISDIR(info.st_mode))) {
            paths[count++] = path;
        } else {
            free(path);
        }
        line += len;
        while (*line == '\r' || *line == '\n') line++;
    }
    if (count) sona_event_paths("picked", "agent", paths, count);
    for (size_t i = 0; i < count; i++) free(paths[i]);
    return count > 0;
}

// Saves a pasted picture among the dropped files, so it is pruned once nothing points at it.
static bool attach_picture(const uint8_t *png, size_t len) {
    if (!len) return false;
    char name[32];
    time_t now = time(NULL);
    struct tm local;
    if (!localtime_r(&now, &local) || !strftime(name, sizeof name, "Pasted %H.%M.%S.png", &local)) return false;
    char *path = sona_drop_path(name);
    bool ok = path && sona_write_file(path, png, len);
    if (ok) sona_event_paths("picked", "agent", &path, 1);
    free(path);
    return ok;
}

uint32_t sona_paste_attach(void) {
    if (!sona_x.conn) return 0;
    xcb_atom_t clipboard = sona_atom("CLIPBOARD");
    xcb_window_t owner = owner_of(clipboard);
    if (owner == XCB_WINDOW_NONE || is_blood_window(owner)) return 0;
    if (owner == history.window) return own.png && attach_picture(own.png, own.len);
    Targets targets = { 0 };
    if (!targets_of(clipboard, &targets)) return 0;
    uint32_t attached = 0;
    size_t len = 0;
    if (is_secret(&targets)) {
        attached = 0;
    } else if (has(&targets, "text/uri-list")) {
        uint8_t *list = ask(clipboard, sona_atom("text/uri-list"), &len);
        attached = list && attach_files(list);
        free(list);
    }
    if (!attached && !is_secret(&targets) && has(&targets, "image/png")) {
        // A picture with ordinary text is pasted as text by the field.
        const char *kind = text_target(&targets);
        uint8_t *text = kind ? ask(clipboard, sona_atom(kind), &len) : NULL;
        if (!text || sona_is_address_only((const char *)text)) {
            uint8_t *png = ask(clipboard, sona_atom("image/png"), &len);
            attached = png && attach_picture(png, len);
            free(png);
        }
        free(text);
    }
    free(targets.atoms);
    return attached;
}

// Blood UI offers no hook for Ctrl+V, so the app asks through sona_paste_attach instead.
void sona_set_paste_attach(uint32_t on) { (void)on; }

void sona_clipboard_event(const xcb_generic_event_t *event) {
    if (!history.window) return;
    uint8_t type = event->response_type & 0x7f;
    if (sona_x.xfixes && type == sona_x.xfixes + XCB_XFIXES_SELECTION_NOTIFY) {
        const xcb_xfixes_selection_notify_event_t *change = (const void *)event;
        if (change->selection != sona_atom("CLIPBOARD") || change->owner == XCB_WINDOW_NONE) return;
        if (change->owner == history.window) { // a picture we put back moves to the top
            if (history.recording && own.path) deliver('i', own.path);
        } else {
            history_read(change->selection_timestamp);
        }
        return;
    }
    if (history.step != IDLE && sona_selection_event(&history.answer, history.window, event)) history_answer();
    sona_selection_event(&asking.answer, asking.window, event);
    switch (type) {
    case XCB_PROPERTY_NOTIFY:
        send_more((const void *)event);
        break;
    case XCB_SELECTION_REQUEST: {
        const xcb_selection_request_event_t *request = (const void *)event;
        if (request->owner == history.window) requested(request);
        break;
    }
    case XCB_SELECTION_CLEAR: {
        const xcb_selection_clear_event_t *clear = (const void *)event;
        if (clear->owner == history.window && clear->selection == sona_atom("CLIPBOARD")) own_clear();
        break;
    }
    default:
        break;
    }
}
