#pragma once

#include <stdbool.h>
#include <stdint.h>


// Uncomment to enable test pattern generator
// #define RENDER_TEST_PATTERN

extern void render_init();
extern void render_loop();

extern void render_vga_testpattern();

// Display state captured at the start of each frame (see render.c)
extern bool frame_page2;
extern bool frame_80col;
extern bool frame_mixed;
extern bool frame_dlores;
extern bool frame_dhires;
extern bool frame_qhires;
extern bool frame_mhires;
extern uint16_t frame_palette[16];
extern uint32_t frame_palette32[32];
extern uint16_t frame_scroll_x;
extern uint8_t frame_scroll_y;
extern uint8_t frame_scroll_mask;

extern void render_latch_frame();

extern void update_text_flasher();
extern void render_text();
extern void render_multic();
extern void render_text_line(unsigned int line);

extern void render_lores();

extern void generate_hires_tables();
extern void render_hires();
