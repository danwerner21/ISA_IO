#include "render.h"
#include "buffers.h"
#include "colors.h"


// Display state captured at the start of each frame. The renderers use these copies instead of
// the live soft-switches, so a page flip, mode variation or palette change made by the host in
// the middle of a frame takes effect cleanly at the start of the next one (no tearing).
bool frame_page2;
bool frame_80col;
bool frame_mixed;
bool frame_dlores;
bool frame_dhires;
bool frame_qhires;
bool frame_mhires;

// The 16 colors used for this frame, in the 9-bit RGB333 format of the VGA output
uint16_t frame_palette[16];

// The same colors as 32-bit scanline words (each color twice, for 2 VGA pixels), ready to store.
// Entries 16-31 repeat 0-15, so a sprite color offset can be added to an index without wrapping.
uint32_t frame_palette32[32];

// Multicolor tile mode scroll position for this frame (see render_multic.c)
uint16_t frame_scroll_x;    // 0-319
uint8_t frame_scroll_y;     // 0-191, or 0-159 in mixed mode
uint8_t frame_scroll_mask;


// Convert an 8-bit color channel (0-255) to 3 bits (0-7), rounding to the nearest level
static inline uint16_t channel_8_to_3(uint8_t value) {
    return ((uint16_t)value * 7 + 127) / 255;
}


void render_latch_frame() {
    frame_page2 = soft_page2;
    frame_80col = soft_80col;
    frame_mixed = soft_mixed;
    frame_dlores = soft_dlores;
    frame_dhires = soft_dhires;
    frame_qhires = soft_qhires;
    frame_mhires = soft_mhires;

    // The scrolled map wraps at 320 steps across and at 24 rows (20 in mixed mode) down
    frame_scroll_x = soft_scroll_x % 320;
    frame_scroll_y = soft_scroll_y % (frame_mixed ? 20 * 8 : 24 * 8);
    frame_scroll_mask = soft_scroll_mask;

    if(soft_custom_palette) {
        // Palette table: 16 entries of 3 bytes (red, green, blue), 8 bits per channel
        const uint8_t *entry = palette_table;
        for(int i = 0; i < 16; i++) {
            frame_palette[i] = (channel_8_to_3(entry[0]) << 6) | (channel_8_to_3(entry[1]) << 3) |
                               channel_8_to_3(entry[2]);
            entry += 3;
        }
    } else {
        for(int i = 0; i < 16; i++) {
            frame_palette[i] = ntsc_palette[i];
        }
    }

    for(int i = 0; i < 16; i++) {
        const uint32_t c = (uint32_t)frame_palette[i] | ((uint32_t)frame_palette[i] << 16);
        frame_palette32[i] = c;
        frame_palette32[i + 16] = c;
    }
}


void render_loop() {
    // Each render function draws one complete frame
    while(1) {
        if(soft_lores)
            render_lores();
        if(soft_hires)
            render_hires();
        if(soft_text)
            render_text();
        if(soft_multic)
            render_multic();
    }
}
