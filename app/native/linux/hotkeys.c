// The global shortcuts. On an X11 session they are grabbed on the root window. A Wayland session
// only hands them out through the desktop's portal (portal.c): grabbing there would work only
// while an X11 window has the keyboard.
#include "linux.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <xkbcommon/xkbcommon.h>

#include "../common/commands.h"

#define KEY_CAP 16
#define TAKEN_CACHE_MS 2000

typedef struct {
    uint32_t mods;
    char key[KEY_CAP];
    xcb_keycode_t code; // 0 when not grabbed
    bool down;          // held, so auto-repeat does not fire again
} Slot;

static Slot slots[SONA_SLOTS];
static xcb_timestamp_t released_at;
static xcb_keycode_t released_code;
static uint16_t num_lock; // the modifier Num Lock is on, 0 when none

typedef struct {
    const char *name;
    xcb_keysym_t sym;
} Named;

uint32_t sona_keysym_of(const char *key) {
    static const Named named[] = {
        { "space", XKB_KEY_space },     { "enter", XKB_KEY_Return },   { "left", XKB_KEY_Left },
        { "right", XKB_KEY_Right },     { "up", XKB_KEY_Up },          { "down", XKB_KEY_Down },
        { "home", XKB_KEY_Home },       { "end", XKB_KEY_End },        { "pageup", XKB_KEY_Prior },
        { "pagedown", XKB_KEY_Next },   { "f1", XKB_KEY_F1 },          { "f2", XKB_KEY_F2 },
        { "f3", XKB_KEY_F3 },           { "f4", XKB_KEY_F4 },          { "f5", XKB_KEY_F5 },
        { "f6", XKB_KEY_F6 },           { "f7", XKB_KEY_F7 },          { "f8", XKB_KEY_F8 },
        { "f9", XKB_KEY_F9 },           { "f10", XKB_KEY_F10 },        { "f11", XKB_KEY_F11 },
        { "f12", XKB_KEY_F12 },
    };
    for (size_t i = 0; i < sizeof named / sizeof *named; i++) {
        if (strcmp(named[i].name, key) == 0) return named[i].sym;
    }
    // One character, in UTF-8.
    const unsigned char *u = (const unsigned char *)key;
    uint32_t cp;
    if (u[0] < 0x80 && u[0] && !u[1]) {
        cp = u[0];
    } else if ((u[0] & 0xe0) == 0xc0 && u[1] && !u[2]) {
        cp = (u[0] & 0x1fu) << 6 | (u[1] & 0x3fu);
    } else if ((u[0] & 0xf0) == 0xe0 && u[1] && u[2] && !u[3]) {
        cp = (u[0] & 0x0fu) << 12 | (u[1] & 0x3fu) << 6 | (u[2] & 0x3fu);
    } else {
        return 0;
    }
    return xkb_utf32_to_keysym(cp);
}

typedef struct {
    xcb_get_keyboard_mapping_reply_t *reply;
    xcb_keycode_t min, max;
} Keymap;

static Keymap keymap_open(void) {
    const xcb_setup_t *setup = xcb_get_setup(sona_x.conn);
    Keymap map = { NULL, setup->min_keycode, setup->max_keycode };
    map.reply = xcb_get_keyboard_mapping_reply(
        sona_x.conn,
        xcb_get_keyboard_mapping(sona_x.conn, map.min, (uint8_t)(map.max - map.min + 1)), NULL);
    return map;
}

static xcb_keysym_t sym_at(const Keymap *map, xcb_keycode_t code, int column) {
    int per = map->reply->keysyms_per_keycode;
    if (column >= per) return XCB_NO_SYMBOL;
    return xcb_get_keyboard_mapping_keysyms(map->reply)[(code - map->min) * per + column];
}

// The key that types `sym`, in the first column it appears in: 0 when none does.
static xcb_keycode_t keycode_of(const Keymap *map, xcb_keysym_t sym) {
    if (!map->reply || !sym) return 0;
    int per = map->reply->keysyms_per_keycode;
    for (int column = 0; column < per; column++) {
        for (int code = map->min; code <= map->max; code++) {
            if (sym_at(map, (xcb_keycode_t)code, column) == sym) return (xcb_keycode_t)code;
        }
    }
    return 0;
}

static uint16_t find_num_lock(const Keymap *map) {
    xcb_keycode_t key = keycode_of(map, XKB_KEY_Num_Lock);
    xcb_get_modifier_mapping_reply_t *mods =
        xcb_get_modifier_mapping_reply(sona_x.conn, xcb_get_modifier_mapping(sona_x.conn), NULL);
    uint16_t mask = 0;
    if (mods && key) {
        const xcb_keycode_t *codes = xcb_get_modifier_mapping_keycodes(mods);
        for (int i = 0; i < 8 * mods->keycodes_per_modifier; i++) {
            if (codes[i] == key) mask = (uint16_t)(1u << (i / mods->keycodes_per_modifier));
        }
    }
    free(mods);
    return mask;
}

static uint16_t x_mods(uint32_t mods) {
    return (uint16_t)((mods & SONA_MOD_CMD ? XCB_MOD_MASK_CONTROL : 0) |
                      (mods & SONA_MOD_SHIFT ? XCB_MOD_MASK_SHIFT : 0) |
                      (mods & SONA_MOD_OPTION ? XCB_MOD_MASK_1 : 0) |
                      (mods & SONA_MOD_CONTROL ? XCB_MOD_MASK_4 : 0));
}

// The grab is made with Caps Lock and Num Lock in every state, or it would fail while on.
static void locks(uint16_t out[4]) {
    out[0] = 0;
    out[1] = XCB_MOD_MASK_LOCK;
    out[2] = num_lock;
    out[3] = (uint16_t)(XCB_MOD_MASK_LOCK | num_lock);
}

static void ungrab(xcb_keycode_t code, uint16_t mods) {
    uint16_t lock[4];
    locks(lock);
    for (int i = 0; i < 4; i++) xcb_ungrab_key(sona_x.conn, code, sona_x.root, (uint16_t)(mods | lock[i]));
}

// False when another program holds the keys.
static bool grab(xcb_keycode_t code, uint16_t mods) {
    uint16_t lock[4];
    locks(lock);
    xcb_void_cookie_t asked[4];
    for (int i = 0; i < 4; i++) {
        asked[i] = xcb_grab_key_checked(sona_x.conn, 1, sona_x.root, (uint16_t)(mods | lock[i]), code,
                                        XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC);
    }
    bool ok = true;
    for (int i = 0; i < 4; i++) {
        xcb_generic_error_t *error = xcb_request_check(sona_x.conn, asked[i]);
        if (error) ok = false;
        free(error);
    }
    if (!ok) ungrab(code, mods);
    return ok;
}

static void release_slot(Slot *slot) {
    if (slot->code) ungrab(slot->code, x_mods(slot->mods));
    slot->code = 0;
    slot->down = false;
}

static void grab_slot(Slot *slot, const Keymap *map) {
    xcb_keycode_t code = keycode_of(map, sona_keysym_of(slot->key));
    if (code && grab(code, x_mods(slot->mods))) slot->code = code;
}

static void grab_all(void) {
    Keymap map = keymap_open();
    num_lock = find_num_lock(&map);
    for (int i = 0; i < SONA_SLOTS; i++) {
        if (slots[i].key[0]) grab_slot(&slots[i], &map);
    }
    free(map.reply);
    xcb_flush(sona_x.conn);
}

void sona_hotkeys_init(void) {
    if (!sona_x.conn || sona_x.wayland) return;
    Keymap map = keymap_open();
    num_lock = find_num_lock(&map);
    free(map.reply);
}

uint32_t sona_shortcut_mode(void) {
    if (sona_x.conn && !sona_x.wayland) return 0;
    return sona_portal_shortcuts() ? 1 : 2;
}

uint64_t sona_shortcut_label(uint32_t slot, uint8_t *out, size_t cap) {
    const char *label = sona_shortcut_mode() == 1 && slot >= 1 && slot <= SONA_SLOTS
                            ? sona_portal_trigger(slot) : NULL;
    size_t len = label ? strlen(label) : 0;
    if (!len || len > cap) return 0;
    memcpy(out, label, len);
    return len;
}

void sona_set_hotkey(uint32_t slot, uint32_t mods, const uint8_t *key, size_t len) {
    if (slot < 1 || slot > SONA_SLOTS || len >= KEY_CAP) return;
    Slot *s = &slots[slot - 1];
    char name[KEY_CAP] = { 0 };
    if (len) memcpy(name, key, len);
    if (s->mods == mods && strcmp(s->key, name) == 0) return; // asked every turn
    uint32_t mode = sona_shortcut_mode();
    if (mode == 0) release_slot(s);
    s->mods = mods;
    memcpy(s->key, name, sizeof s->key);
    if (mode == 1) {
        sona_portal_prefer(slot, mods, s->key);
    } else if (mode == 0 && s->key[0]) {
        Keymap map = keymap_open();
        grab_slot(s, &map);
        free(map.reply);
        xcb_flush(sona_x.conn);
    }
}

static int64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// Whether another program holds these keys; found by grabbing them for a moment.
uint32_t sona_system_hotkey(uint32_t mods, const uint8_t *key, size_t len) {
    static struct {
        uint32_t mods, taken;
        char key[KEY_CAP];
        int64_t at;
    } cache[SONA_SLOTS * 2];
    static int next;
    if (len >= KEY_CAP || !len || sona_shortcut_mode() != 0) return 0;
    char name[KEY_CAP] = { 0 };
    memcpy(name, key, len);
    for (int i = 0; i < SONA_SLOTS; i++) {
        if (slots[i].code && slots[i].mods == mods && strcmp(slots[i].key, name) == 0) return 0;
    }
    int64_t now = now_ms();
    for (size_t i = 0; i < sizeof cache / sizeof *cache; i++) {
        if (cache[i].at && now - cache[i].at < TAKEN_CACHE_MS && cache[i].mods == mods &&
            strcmp(cache[i].key, name) == 0) return cache[i].taken;
    }
    Keymap map = keymap_open();
    xcb_keycode_t code = keycode_of(&map, sona_keysym_of(name));
    free(map.reply);
    uint32_t taken = 0;
    if (code) {
        if (grab(code, x_mods(mods))) {
            ungrab(code, x_mods(mods));
        } else {
            taken = 1;
        }
        xcb_flush(sona_x.conn);
    }
    cache[next].mods = mods;
    cache[next].taken = taken;
    cache[next].at = now;
    memcpy(cache[next].key, name, sizeof name);
    next = (next + 1) % (int)(sizeof cache / sizeof *cache);
    return taken;
}

// A recorded key's name as the Latin layout has it, for the same physical key, without Shift:
// Alt with a key arrives as the character it types, so Shift+1 comes as "!".
uint64_t sona_latin_key(const uint8_t *key, size_t len, uint8_t *out, size_t cap) {
    if (!sona_x.conn || !len || len >= KEY_CAP || !cap) return 0;
    char name[KEY_CAP] = { 0 };
    memcpy(name, key, len);
    xcb_keysym_t sym = sona_keysym_of(name);
    Keymap map = keymap_open();
    xcb_keycode_t code = keycode_of(&map, sym);
    uint64_t written = 0;
    for (int column = 0; code && !written && column < map.reply->keysyms_per_keycode; column++) {
        xcb_keysym_t latin = sym_at(&map, code, column);
        if (latin > 0x20 && latin < 0x7f) {
            out[0] = (uint8_t)(latin >= 'A' && latin <= 'Z' ? latin - 'A' + 'a' : latin);
            written = 1;
        }
    }
    free(map.reply);
    return written;
}

static void pressed(const xcb_key_press_event_t *press) {
    uint16_t held = press->state & (XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_1 | XCB_MOD_MASK_4);
    for (int i = 0; i < SONA_SLOTS; i++) {
        Slot *slot = &slots[i];
        if (!slot->code || slot->code != press->detail || x_mods(slot->mods) != held) continue;
        // Auto-repeat sends a release with the time of the press that follows it.
        bool repeated = slot->down || (press->detail == released_code && press->time == released_at);
        slot->down = true;
        if (!repeated) sona_event("hotkey", sona_slot_word((uint32_t)i + 1));
        return;
    }
}

void sona_hotkeys_event(const xcb_generic_event_t *event) {
    if (!sona_x.conn || sona_x.wayland) return;
    switch (event->response_type & 0x7f) {
    case XCB_KEY_PRESS:
        if (((const xcb_key_press_event_t *)event)->event == sona_x.root) pressed((const void *)event);
        break;
    case XCB_KEY_RELEASE: {
        const xcb_key_release_event_t *release = (const void *)event;
        released_code = release->detail;
        released_at = release->time;
        for (int i = 0; i < SONA_SLOTS; i++) {
            if (slots[i].code == release->detail) slots[i].down = false;
        }
        break;
    }
    case XCB_MAPPING_NOTIFY:
        // A new keyboard layout moves the keys around.
        for (int i = 0; i < SONA_SLOTS; i++) release_slot(&slots[i]);
        grab_all();
        break;
    default:
        break;
    }
}
