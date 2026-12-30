// Linux and Windows place and resize the window correctly by themselves. See pin.blood.
#include <stdint.h>

void sona_pin_top(float inset) { (void)inset; }
void sona_set_hit_rect(float w, float h, uint32_t flags) {
    (void)w;
    (void)h;
    (void)flags;
}
