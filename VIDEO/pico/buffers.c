#include "buffers.h"

// Shadow copy of the Apple soft-switches
volatile bool soft_80col=false;
volatile bool soft_multic=false;
volatile bool soft_page2=false;
volatile bool soft_lores=false;
volatile bool soft_dlores=false;
volatile bool soft_hires=false;
volatile bool soft_dhires=false;
volatile bool soft_qhires=false;
volatile bool soft_mhires=false;
volatile bool soft_text=true;
volatile bool soft_mixed=false;


// Custom device soft-switches
volatile bool soft_scanline_emulation;
volatile bool soft_custom_palette=false;

// Multicolor tile mode scrolling (see device_regs.c, registers $11-$14)
volatile uint16_t soft_scroll_x=0;    // 0-319, in steps of 2 VGA pixels
volatile uint8_t soft_scroll_y=0;     // 0-191, in glyph rows (2 VGA lines each)
volatile uint8_t soft_scroll_mask=0;  // bit 0 hide left column, bit 1 hide top row, bits 7-4 color

// Multicolor tile mode sprites (registers $15-$17, sprite table at $0200)
volatile bool soft_sprites=false;          // sprites shown
volatile bool soft_sprite_hold=false;      // keep using the last copy of the sprite table
volatile uint8_t soft_sprite_base=0x40;    // pattern base address / 256

// The currently programmed character generator ROM for text mode
uint8_t character_rom[256 * 8];

// Video memory, as seen from the bus (offsets $0000-$9FFF are stored)
// Word aligned so the renderers can read it 32 bits at a time
uint8_t main_memory[48 * 1024] __attribute__((aligned(4)));

// Extended area tables
uint8_t *palette_table = main_memory + 0x0100;
uint8_t *sprite_table = main_memory + 0x0200;

uint8_t *text_mainmem_page1 = main_memory + 0x1000;
uint8_t *text_mainmem_page2 = main_memory + 0x2000;
uint8_t *text_mainmem_page3 = main_memory + 0x3000;
uint8_t *text_mainmem_page4 = main_memory + 0x4000;
uint8_t *text_mainmem_page5 = main_memory + 0x5000;
uint8_t *text_mainmem_page6 = main_memory + 0x6000;
// Multicolor tile mode color planes (second FG/BG pair per cell)
uint8_t *multic_mainmem_page1 = main_memory + 0x3000;
uint8_t *multic_mainmem_page2 = main_memory + 0x3800;
uint8_t *hires_mainmem_page1 = main_memory + 0x2000;
uint8_t *hires_mainmem_page2 = main_memory + 0x6000;
