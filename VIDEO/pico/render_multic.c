#include "render.h"

#include <pico/stdlib.h>
#include "buffers.h"
#include "colors.h"
#include "vga.h"

// Multicolor tile mode
//
// Uses the same 24 row character grid as text mode, but each row of a glyph is read as four
// 2-bit pixels instead of seven 1-bit pixels, so every cell can show four colors.
//
//   character byte   text page  + offset           glyph number in the character generator
//   color byte       text page  + 0x800 + offset   low nibble = FG,  high nibble = BG
//   multicolor byte  multicolor page + offset      low nibble = FG2, high nibble = BG2
//
// Each glyph row byte holds four pixels, leftmost pixel in bits 1:0, rightmost in bits 7:6:
//   00 = BG2   01 = BG   10 = FG2   11 = FG
//
// 80 column mode: 80 cells x 4 pixels, each pixel 2 VGA pixels wide = 640 pixels
// 40 column mode: 40 cells x 4 pixels, each pixel 4 VGA pixels wide = 640 pixels
//
// The multicolor image fills the full 640 pixel width (text mode is 560 pixels, centered).
// With mixed mode on, rows 20-23 are shown as normal text.
//
// Scrolling
//
// The tile map wraps around in both directions and the screen shows a window into it:
//   frame_scroll_x  0-319, in steps of 2 VGA pixels (one scanline word). The map is 320 steps
//                   wide in both 40 and 80 column mode: 4 steps per tile in 80 column mode,
//                   8 steps per tile in 40 column mode.
//   frame_scroll_y  0-191, in glyph rows (2 VGA lines each), 8 per tile row. In mixed mode only
//                   rows 0-19 scroll, so the map wraps at 160 and the text rows stay in place.
// When the scroll position is not a whole tile, the tile column (row) that is partly visible at
// the left (top) edge is the same map column (row) that is partly visible at the right (bottom)
// edge. frame_scroll_mask can hide the left column and/or top row so the host can update that
// column or row off screen:
//   bit 0      hide the leftmost tile column (8 VGA pixels in 80 column mode, 16 in 40 column)
//   bit 1      hide the top tile row (16 VGA lines)
//   bits 7-4   palette entry shown in the hidden area

//
// Sprites
//
// 32 sprites are drawn over the tiles (not over the text rows of mixed mode). The sprite table at
// $0200 has 8 bytes per sprite:
//   0-1  X, signed 16-bit little endian, in scroll steps (2 VGA pixels). 0 = left edge of screen
//   2-3  Y, signed 16-bit little endian, in glyph rows (2 VGA lines). 0 = top of the tile area
//   4    pattern number. The pattern is at (sprite base register x $100) + number x 128
//   5    flags: bit 0 shown, bit 1 flip horizontally, bit 2 flip vertically, bit 3 double size,
//        bits 7-4 color offset added to every non-transparent pixel (mod 16)
//   6-7  reserved
// A pattern is 16x16 pixels, 4 bits per pixel, 8 bytes per row, top row first. In each byte bits
// 3-0 are the left pixel and bits 7-4 the right pixel. Pixel value 0 is transparent. A sprite pixel
// is one step wide and one glyph row tall (2x2 VGA pixels), or 2x2 steps at double size.
// Sprite 0 is on top. The table is copied at the start of each frame unless the hold flag is set.
// Sprites are hidden under the scroll mask like the tiles.

#define SCANLINE_WORDS 320   // 640 VGA pixels, 2 per word

#define NUM_SPRITES          32
#define SPRITE_ENTRY_BYTES   8
#define SPRITE_PATTERN_BYTES 128

#define SPRITE_SHOWN   0x01
#define SPRITE_FLIP_H  0x02
#define SPRITE_FLIP_V  0x04
#define SPRITE_DOUBLE  0x08

struct sprite {
    int x;                    // left edge, in scanline words
    int y;                    // top edge, in glyph rows
    int size;                 // 16, or 32 at double size
    uint8_t flags;
    uint8_t color_offset;
    const uint8_t *pattern;
};

// Visible sprites, in drawing order (highest sprite number first, so sprite 0 ends up on top)
static struct sprite sprites[NUM_SPRITES];
static uint sprite_count;
static bool frame_sprites;


// Copy the sprite table at the start of a frame
static void latch_sprites() {
    frame_sprites = soft_sprites;
    if(soft_sprite_hold)
        return;

    const uint32_t base = (uint32_t)soft_sprite_base << 8;
    sprite_count = 0;
    for(int i = NUM_SPRITES - 1; i >= 0; i--) {
        const uint8_t *entry = sprite_table + i * SPRITE_ENTRY_BYTES;
        const uint8_t flags = entry[5];
        if(!(flags & SPRITE_SHOWN))
            continue;

        // The pattern must be inside the stored video memory ($0000-$9FFF)
        const uint32_t address = base + (uint32_t)entry[4] * SPRITE_PATTERN_BYTES;
        if(address + SPRITE_PATTERN_BYTES > 0xA000)
            continue;

        struct sprite *s = &sprites[sprite_count++];
        s->x = (int16_t)(entry[0] | (entry[1] << 8));
        s->y = (int16_t)(entry[2] | (entry[3] << 8));
        s->size = (flags & SPRITE_DOUBLE) ? 32 : 16;
        s->flags = flags;
        s->color_offset = flags >> 4;
        s->pattern = main_memory + address;
    }
}


// Draw one row of a sprite that is entirely on screen. Called with constant flip and dbl, so the
// compiler builds a separate loop for each case with no per-pixel tests other than transparency.
// pal is the 32-bit palette with the sprite's color offset already applied.
static inline __attribute__((always_inline)) void draw_sprite_row(uint32_t *out, const uint8_t *src,
                                                                  const uint32_t *pal, const bool flip,
                                                                  const bool dbl) {
    for(int i = 0; i < 8; i++) {
        // Each pattern byte is two pixels: bits 3-0 left, bits 7-4 right. Flipped, the bytes are
        // read from the right and the two pixels swap.
        const uint_fast8_t pair = flip ? src[7 - i] : src[i];
        const uint_fast8_t first = flip ? (pair >> 4) : (pair & 0x0f);
        const uint_fast8_t second = flip ? (pair & 0x0f) : (pair >> 4);

        if(pair) {
            if(dbl) {
                if(first) {
                    out[0] = pal[first];
                    out[1] = pal[first];
                }
                if(second) {
                    out[2] = pal[second];
                    out[3] = pal[second];
                }
            } else {
                if(first)
                    out[0] = pal[first];
                if(second)
                    out[1] = pal[second];
            }
        }
        out += dbl ? 4 : 2;
    }
}


// Draw one row of a sprite that crosses the left or right edge of the screen, clipping each word
static void draw_sprite_row_clipped(uint32_t *line, int x, const uint8_t *src, const uint32_t *pal,
                                    bool flip, bool dbl) {
    const int pixel_words = dbl ? 2 : 1;
    for(int p = 0; p < 16; p++, x += pixel_words) {
        const int sp = flip ? 15 - p : p;
        const uint_fast8_t value = (src[sp >> 1] >> ((sp & 1) << 2)) & 0x0f;
        if(value == 0)
            continue;
        for(int k = 0; k < pixel_words; k++) {
            const int wx = x + k;
            if(wx >= 0 && wx < SCANLINE_WORDS)
                line[wx] = pal[value];
        }
    }
}


// Draw the sprites that cross screen glyph row screen_line into a 320 word scanline
static void draw_sprites(uint32_t *line, int screen_line) {
    for(uint n = 0; n < sprite_count; n++) {
        const struct sprite *s = &sprites[n];

        const int dy = screen_line - s->y;
        if(dy < 0 || dy >= s->size)
            continue;
        const int x = s->x;
        if(x >= SCANLINE_WORDS || x + s->size <= 0)
            continue;

        const bool dbl = (s->flags & SPRITE_DOUBLE) != 0;
        const bool flip = (s->flags & SPRITE_FLIP_H) != 0;
        uint row = dbl ? (dy >> 1) : dy;
        if(s->flags & SPRITE_FLIP_V)
            row = 15 - row;
        const uint8_t *src = s->pattern + row * 8;

        // Skip a row that is all transparent (patterns are 8-byte aligned)
        const uint32_t *src_words = (const uint32_t *)src;
        if((src_words[0] | src_words[1]) == 0)
            continue;

        // frame_palette32 holds the palette twice, so adding the color offset needs no wrap
        const uint32_t *pal = frame_palette32 + s->color_offset;

        if(x < 0 || x + s->size > SCANLINE_WORDS) {
            draw_sprite_row_clipped(line, x, src, pal, flip, dbl);
        } else if(dbl) {
            if(flip)
                draw_sprite_row(line + x, src, pal, true, true);
            else
                draw_sprite_row(line + x, src, pal, false, true);
        } else {
            if(flip)
                draw_sprite_row(line + x, src, pal, true, false);
            else
                draw_sprite_row(line + x, src, pal, false, false);
        }
    }
}


// Write the scanline words for one tile's glyph row, returns the advanced output pointer
static inline uint32_t *render_multic_cell(uint32_t *out, uint_fast8_t ch, uint_fast8_t color,
                                           uint_fast8_t multic, uint glyph_line, bool cols80) {
    const uint_fast8_t bits = character_rom[((uint_fast16_t)ch << 3) + glyph_line];

    // Indexed by the 2-bit pixel value. Each entry is one 32-bit scanline word, which
    // holds the same color twice (2 VGA pixels).
    uint32_t cell_colors[4];
    cell_colors[0] = frame_palette32[multic >> 4];    // 00 = BG2
    cell_colors[1] = frame_palette32[color >> 4];     // 01 = BG
    cell_colors[2] = frame_palette32[multic & 0x0f];  // 10 = FG2
    cell_colors[3] = frame_palette32[color & 0x0f];   // 11 = FG

    if(cols80) {
        // 4 pixels, 2 VGA pixels each
        *out++ = cell_colors[bits & 0x03];
        *out++ = cell_colors[(bits >> 2) & 0x03];
        *out++ = cell_colors[(bits >> 4) & 0x03];
        *out++ = cell_colors[(bits >> 6) & 0x03];
    } else {
        // 4 pixels, 4 VGA pixels each
        uint32_t px;
        px = cell_colors[bits & 0x03];
        *out++ = px;
        *out++ = px;
        px = cell_colors[(bits >> 2) & 0x03];
        *out++ = px;
        *out++ = px;
        px = cell_colors[(bits >> 4) & 0x03];
        *out++ = px;
        *out++ = px;
        px = cell_colors[(bits >> 6) & 0x03];
        *out++ = px;
        *out++ = px;
    }
    return out;
}


// Render one scanline pair from map glyph row map_line (0-191) at screen glyph row screen_line.
// If hidden is set, the whole line is drawn in the mask color.
static void render_multic_scanline(uint map_line, uint screen_line, bool hidden) {
    const bool cols80 = frame_80col;
    const uint columns = cols80 ? 80 : 40;
    const uint cell_words = cols80 ? 4 : 8;
    const uint glyph_line = map_line & 7;
    const uint line_offset = (map_line >> 3) * columns;

    const uint8_t *line_char = (frame_page2 ? text_mainmem_page2 : text_mainmem_page1) + line_offset;
    const uint8_t *line_color = line_char + 0x800;
    const uint8_t *line_multic = (frame_page2 ? multic_mainmem_page2 : multic_mainmem_page1) + line_offset;

    const uint32_t mask_color = frame_palette32[frame_scroll_mask >> 4];

    struct vga_scanline *sl = vga_prepare_scanline();
    uint32_t *out = sl->data;

    if(hidden) {
        for(uint i = 0; i < SCANLINE_WORDS; i++)
            *out++ = mask_color;
    } else {
        uint col = frame_scroll_x / cell_words;         // map column at the left edge
        const uint fine = frame_scroll_x % cell_words;  // words of that column scrolled off
        uint32_t cell[8];

        // Left edge: the part of the first tile that is still on screen
        render_multic_cell(cell, line_char[col], line_color[col], line_multic[col], glyph_line, cols80);
        for(uint i = fine; i < cell_words; i++)
            *out++ = cell[i];
        if(++col == columns)
            col = 0;

        // Whole tiles
        for(uint n = 1; n < columns; n++) {
            out = render_multic_cell(out, line_char[col], line_color[col], line_multic[col], glyph_line, cols80);
            if(++col == columns)
                col = 0;
        }

        // Right edge: the start of the next tile, which is the same map column as the left edge
        if(fine) {
            render_multic_cell(cell, line_char[col], line_color[col], line_multic[col], glyph_line, cols80);
            for(uint i = 0; i < fine; i++)
                *out++ = cell[i];
        }

        // Sprites go over the tiles
        if(frame_sprites)
            draw_sprites(sl->data, screen_line);

        // Hide the left tile column (and any sprites over it)
        if(frame_scroll_mask & 0x01) {
            for(uint i = 0; i < cell_words; i++)
                sl->data[i] = mask_color;
        }
    }

    uint sl_pos = SCANLINE_WORDS;
    if(soft_scanline_emulation) {
        // Just insert a blank scanline between each rendered scanline
        sl->data[sl_pos++] = THEN_WAIT_HSYNC;
    } else {
        sl->repeat_count = 1;
    }
    sl->length = sl_pos;
    vga_submit_scanline(sl);
}


void render_multic() {
    vga_prepare_frame();
    render_latch_frame();
    latch_sprites();
    // Skip 48 lines to center vertically
    vga_skip_lines(48);

    const uint multic_rows = frame_mixed ? 20 : 24;
    const uint map_lines = multic_rows * 8;
    const bool hide_top = (frame_scroll_mask & 0x02) != 0;

    uint map_line = frame_scroll_y;
    for(uint screen_line = 0; screen_line < map_lines; screen_line++) {
        render_multic_scanline(map_line, screen_line, hide_top && screen_line < 8);
        if(++map_line == map_lines)
            map_line = 0;
    }

    for(uint line = multic_rows; line < 24; line++) {
        render_text_line(line);
    }
}
