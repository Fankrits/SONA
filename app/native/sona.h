// The C side of app/desktop.blood and app/pin.blood. macOS implements it in desktop_mac.m,
// pin_mac.m and shim_mac.c; Linux in linux/; Windows in windows/. Blood passes a `[u8]` as a
// pointer and a length.
#ifndef SONA_H
#define SONA_H

#include <stddef.h>
#include <stdint.h>

// The id the app registers with the desktop, the same as the macOS bundle identifier.
#define SONA_APP_ID "io.github.fankrits.sona"

// sona_set_hotkey slots, also the bits of the modifiers (see app/main.blood).
#define SONA_SLOTS 4
#define SONA_MOD_CMD 1u     // Command on macOS; Ctrl elsewhere, as Blood UI maps it.
#define SONA_MOD_SHIFT 2u
#define SONA_MOD_OPTION 4u  // Option on macOS; Alt elsewhere.
#define SONA_MOD_CONTROL 8u // Control on macOS; the Super or Windows key elsewhere.

// sona_set_hit_rect flags.
#define SONA_HIT_OPEN 1u
#define SONA_HIT_DROPS 2u
#define SONA_HIT_KEYS 4u

// sona_menu flags: State.menu_flags in app/model.blood.
#define SONA_MENU_ON 1u
#define SONA_MENU_SHELF 2u
#define SONA_MENU_AIRDROP 4u
#define SONA_MENU_FILES 8u
#define SONA_MENU_UPDATER 16u

// sona_prepare_window bits.
#define SONA_WINDOW_READY 1u
#define SONA_WINDOW_CLICK_THROUGH 2u

int32_t sona_start(const uint8_t *drops, size_t len);
uint32_t sona_claim_instance(const uint8_t *command, size_t len);
uint64_t sona_next_event(uint8_t *out, size_t cap);

uint32_t sona_prepare_window(void);
void sona_pin_top(float inset);
void sona_set_hit_rect(float w, float h, uint32_t flags);
void sona_set_key_window(uint32_t on);

// The closed island without a GPU, which stands in while its window is closed (app/rest.blood).
// `supported` is 0 where this system has none, 1 where it can draw a blank island, and 2 where it
// can also copy what the window shows. `show` puts it where the window shows the island, shaped by
// its size, ear and corner radii in points and its 1-point border (0xAARRGGBB, 0 for none): the
// window's picture with `copy`, else a blank island. It returns 1 when it is up. `paint` puts
// opaque RGBA pixels on it at (x, y) of it, `figures` writes a countdown's figure on it as the
// window writes it (ending `right` points from its left and centred `middle` points from its top,
// `size` points high in the gray `shade`, on black), `retire` takes it down once the window is
// back, and `wait` waits for the system while there is no window.
uint32_t sona_standin_supported(void);
uint32_t sona_standin_show(float w, float h, float ear, float top, float bottom, uint32_t border, uint32_t copy);
void sona_standin_paint(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t *rgba, size_t len);
void sona_standin_figures(const uint8_t *text, size_t len, float right, float middle, float size, uint8_t shade);
void sona_standin_retire(void);
void sona_standin_wait(uint32_t ms);

// Whether a media player may be running, asked every turn with `on` while music is on, so that the
// media helper starts only then. 1 where that can't be told.
uint32_t sona_media_players(uint32_t on);

void sona_set_hotkey(uint32_t slot, uint32_t mods, const uint8_t *key, size_t len);
uint32_t sona_system_hotkey(uint32_t mods, const uint8_t *key, size_t len);
uint64_t sona_latin_key(const uint8_t *key, size_t len, uint8_t *out, size_t cap);
uint32_t sona_shortcut_mode(void);
uint64_t sona_shortcut_label(uint32_t slot, uint8_t *out, size_t cap);

uint64_t sona_read_text_input(uint32_t mode, uint8_t *out, size_t cap);
uint64_t sona_read_clipboard(uint32_t on, const uint8_t *folder, size_t folder_len, uint8_t *out, size_t cap);
void sona_copy_image(const uint8_t *path, size_t len);
void sona_set_paste_attach(uint32_t on);
uint32_t sona_paste_attach(void);

void sona_accept_drops(uint32_t on);
void sona_drag_file(const uint8_t *path, size_t len);

void sona_menu(uint32_t flags);
void sona_set_tray_icon(const uint8_t *rgba, size_t len, uint32_t size);

void sona_airdrop(const uint8_t *paths, size_t len);
void sona_choose_files(uint32_t zone);
void sona_open(const uint8_t *target, size_t len);
// The installed apps as "name\ttarget\n" lines, UTF-8, as many whole lines as fit: the bytes
// written, or 0 where the app lists them itself.
uint64_t sona_installed_apps(uint8_t *out, size_t cap);
uint64_t sona_thumbnail(const uint8_t *path, size_t len, uint8_t *out, size_t cap);
uint64_t sona_airdrop_icon(uint8_t *out, size_t cap);
void sona_chime(void);

int32_t sona_login_status(void);
int32_t sona_set_login(uint32_t on);
int32_t sona_updater_status(void);
void sona_check_updates(void);
void sona_set_auto_updates(uint32_t on);

#endif
