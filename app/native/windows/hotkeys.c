// The global shortcuts, registered on the hidden window. Ctrl stands for Command, Alt for
// Option and the Windows key for Control, as Blood UI maps them.
#include "win.h"

#include "../common/commands.h"

#define KEY_CAP 16
#define PROBE_ID 100
#define RETRY_MS 2000 // another program may let the keys go
#define TAKEN_CACHE_MS 2000

typedef struct {
    uint32_t mods;
    char key[KEY_CAP];
    bool held;
    ULONGLONG tried;
} Slot;

static Slot slots[SONA_SLOTS];

static UINT windows_mods(uint32_t mods) {
    UINT out = MOD_NOREPEAT;
    if (mods & SONA_MOD_CMD) out |= MOD_CONTROL;
    if (mods & SONA_MOD_SHIFT) out |= MOD_SHIFT;
    if (mods & SONA_MOD_OPTION) out |= MOD_ALT;
    if (mods & SONA_MOD_CONTROL) out |= MOD_WIN;
    return out;
}

// The key that types a stored shortcut key, such as "space" or "j". 0 when unknown.
static UINT virtual_key(const char *key) {
    static const struct {
        const char *name;
        UINT vk;
    } named[] = {
        { "space", VK_SPACE }, { "enter", VK_RETURN }, { "left", VK_LEFT },      { "right", VK_RIGHT },
        { "up", VK_UP },       { "down", VK_DOWN },    { "home", VK_HOME },      { "end", VK_END },
        { "pageup", VK_PRIOR }, { "pagedown", VK_NEXT }, { "f1", VK_F1 },        { "f2", VK_F2 },
        { "f3", VK_F3 },       { "f4", VK_F4 },        { "f5", VK_F5 },          { "f6", VK_F6 },
        { "f7", VK_F7 },       { "f8", VK_F8 },        { "f9", VK_F9 },          { "f10", VK_F10 },
        { "f11", VK_F11 },     { "f12", VK_F12 },
    };
    for (size_t i = 0; i < sizeof named / sizeof *named; i++) {
        if (strcmp(named[i].name, key) == 0) return named[i].vk;
    }
    WCHAR *wide = sona_wide(key);
    UINT vk = 0;
    if (wide && wide[0] && !wide[1]) {
        SHORT typed = VkKeyScanExW(wide[0], GetKeyboardLayout(0));
        if (typed != -1) vk = LOBYTE(typed);
    }
    free(wide);
    if (vk || strlen(key) != 1) return vk;
    // A layout that cannot type it (Cyrillic, say): the key at that place on a US keyboard.
    static const char punctuation[] = ";=,-./`[\\]'";
    static const UINT oem[] = { VK_OEM_1, VK_OEM_PLUS, VK_OEM_COMMA, VK_OEM_MINUS, VK_OEM_PERIOD, VK_OEM_2,
                                VK_OEM_3, VK_OEM_4,    VK_OEM_5,     VK_OEM_6,     VK_OEM_7 };
    char c = key[0];
    if (c >= 'a' && c <= 'z') return (UINT)(c - 'a' + 'A');
    if (c >= '0' && c <= '9') return (UINT)c;
    const char *at = c ? strchr(punctuation, c) : NULL;
    return at ? oem[at - punctuation] : 0;
}

static void try_slot(int i) {
    Slot *slot = &slots[i];
    slot->tried = GetTickCount64();
    UINT vk = slot->key[0] ? virtual_key(slot->key) : 0;
    slot->held = vk && RegisterHotKey(sona_message_window(), i + 1, windows_mods(slot->mods), vk);
}

// All are taken up again, so two shortcuts can swap keys.
static void register_all(void) {
    for (int i = 0; i < SONA_SLOTS; i++) {
        if (slots[i].held) UnregisterHotKey(sona_message_window(), i + 1);
        slots[i].held = false;
    }
    for (int i = 0; i < SONA_SLOTS; i++) try_slot(i);
}

void sona_set_hotkey(uint32_t slot, uint32_t mods, const uint8_t *key, size_t len) {
    if (slot < 1 || slot > SONA_SLOTS || len >= KEY_CAP) return;
    Slot *s = &slots[slot - 1];
    char name[KEY_CAP] = { 0 };
    if (len) memcpy(name, key, len);
    if (s->mods == mods && strcmp(s->key, name) == 0) { // asked every turn
        if (!s->held && s->key[0] && GetTickCount64() - s->tried >= RETRY_MS) try_slot((int)slot - 1);
        return;
    }
    s->mods = mods;
    memcpy(s->key, name, sizeof s->key);
    register_all();
}

void sona_hotkeys_pressed(int slot) {
    const char *word = sona_slot_word((uint32_t)slot);
    if (word) sona_event("hotkey", word);
}

// Whether Windows or another program holds these keys; found by registering them for a moment.
uint32_t sona_system_hotkey(uint32_t mods, const uint8_t *key, size_t len) {
    static struct {
        uint32_t mods, taken;
        char key[KEY_CAP];
        ULONGLONG at;
    } cache[SONA_SLOTS * 2];
    static int next;
    if (!len || len >= KEY_CAP) return 0;
    char name[KEY_CAP] = { 0 };
    memcpy(name, key, len);
    for (int i = 0; i < SONA_SLOTS; i++) {
        if (slots[i].held && slots[i].mods == mods && strcmp(slots[i].key, name) == 0) return 0;
    }
    ULONGLONG now = GetTickCount64();
    for (size_t i = 0; i < sizeof cache / sizeof *cache; i++) {
        if (cache[i].at && now - cache[i].at < TAKEN_CACHE_MS && cache[i].mods == mods &&
            strcmp(cache[i].key, name) == 0) {
            return cache[i].taken;
        }
    }
    UINT vk = virtual_key(name);
    if (!vk) return 0;
    uint32_t taken = 0;
    if (RegisterHotKey(sona_message_window(), PROBE_ID, windows_mods(mods), vk)) {
        UnregisterHotKey(sona_message_window(), PROBE_ID);
    } else {
        taken = GetLastError() == ERROR_HOTKEY_ALREADY_REGISTERED;
    }
    cache[next].mods = mods;
    cache[next].taken = taken;
    cache[next].at = now;
    memcpy(cache[next].key, name, sizeof name);
    next = (next + 1) % (int)(sizeof cache / sizeof *cache);
    return taken;
}

// A recorded key's name as a US keyboard has it, for the same physical key.
uint64_t sona_latin_key(const uint8_t *key, size_t len, uint8_t *out, size_t cap) {
    // US scan codes 0x02 to 0x35.
    static const char us[] = "1234567890-=\0\0qwertyuiop[]\0\0asdfghjkl;'`\0\\zxcvbnm,./";
    if (!len || len >= KEY_CAP || !cap) return 0;
    char name[KEY_CAP] = { 0 };
    memcpy(name, key, len);
    if ((unsigned char)name[0] < 0x80) return 0; // Latin already, or a named key
    WCHAR *wide = sona_wide(name);
    uint64_t written = 0;
    if (wide && wide[0] && !wide[1]) {
        HKL layout = GetKeyboardLayout(0);
        SHORT typed = VkKeyScanExW(wide[0], layout);
        UINT code = typed != -1 ? MapVirtualKeyExW(LOBYTE(typed), MAPVK_VK_TO_VSC, layout) : 0;
        if (code >= 0x02 && code - 0x02 < sizeof us - 1 && us[code - 0x02]) {
            out[0] = (uint8_t)us[code - 0x02];
            written = 1;
        }
    }
    free(wide);
    return written;
}

// The app records shortcuts itself and Windows names none.
uint32_t sona_shortcut_mode(void) { return 0; }

uint64_t sona_shortcut_label(uint32_t slot, uint8_t *out, size_t cap) {
    (void)slot;
    (void)out;
    (void)cap;
    return 0;
}
