#pragma once

#include <stdint.h>
#include <stdbool.h>


extern volatile bool soft_multic;
extern volatile bool soft_80col;
extern volatile bool soft_page2;
extern volatile bool soft_lores;
extern volatile bool soft_dlores;
extern volatile bool soft_hires;
extern volatile bool soft_dhires;
extern volatile bool soft_text;
extern volatile bool soft_mixed;
extern volatile bool soft_qhires;
extern volatile bool soft_mhires;

extern volatile bool soft_scanline_emulation;
extern volatile bool soft_custom_palette;
extern volatile uint16_t soft_scroll_x;
extern volatile uint8_t soft_scroll_y;
extern volatile uint8_t soft_scroll_mask;
extern volatile bool soft_sprites;
extern volatile bool soft_sprite_hold;
extern volatile uint8_t soft_sprite_base;

#define CHARACTER_ROM_SIZE 2048

extern uint8_t character_rom[CHARACTER_ROM_SIZE];

extern uint8_t main_memory[48 * 1024];
extern uint8_t *palette_table;
extern uint8_t *sprite_table;
extern uint8_t *text_mainmem_page1;
extern uint8_t *text_mainmem_page2;
extern uint8_t *text_mainmem_page3;
extern uint8_t *text_mainmem_page4;
extern uint8_t *text_mainmem_page5;
extern uint8_t *text_mainmem_page6;
extern uint8_t *multic_mainmem_page1;
extern uint8_t *multic_mainmem_page2;
extern uint8_t *hires_mainmem_page1;
extern uint8_t *hires_mainmem_page2;
