// The calls only Linux and Windows need, on macOS: desktop_mac.m and pin_mac.m already do the
// rest, and the system does these itself. See sona.h.
#include "sona.h"

// Launch Services starts an app once.
uint32_t sona_claim_instance(const uint8_t *command, size_t len) {
    (void)command;
    (void)len;
    return 1;
}

// The panel is set up when it is first drawn (pin_mac.m), and passes clicks through.
uint32_t sona_prepare_window(void) { return SONA_WINDOW_READY | SONA_WINDOW_CLICK_THROUGH; }

// The app records its shortcuts.
uint32_t sona_shortcut_mode(void) { return 0; }
uint64_t sona_shortcut_label(uint32_t slot, uint8_t *out, size_t cap) {
    (void)slot;
    (void)out;
    (void)cap;
    return 0;
}

// desktop_mac.m takes the Cmd+V of a file or picture itself.
uint32_t sona_paste_attach(void) { return 0; }

// The menu bar item has a system symbol.
void sona_set_tray_icon(const uint8_t *rgba, size_t len, uint32_t size) {
    (void)rgba;
    (void)len;
    (void)size;
}

// The app finds its .app bundles itself.
uint64_t sona_installed_apps(uint8_t *out, size_t cap) {
    (void)out;
    (void)cap;
    return 0;
}
