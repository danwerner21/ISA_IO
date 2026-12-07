# ISA Memory-Mapped Video Card

An 8-bit ISA card that produces 640x480 VGA output. The host writes to a 32 KB window of on-card
RAM. A Raspberry Pi Pico watches those writes, keeps its own copy of video memory, and generates the
picture. The firmware is derived from the [AppleII-VGA](https://github.com/markadev/AppleII-VGA)
project, so the mode names follow the Apple II.

* `HARDWARE/` - KiCad project, schematics and Gerbers (current board revision V1.6)
* `pico/` - Pico firmware source. See [pico/README.md](pico/README.md) for build instructions.
* `bin/vga.uf2` - Prebuilt firmware image

The full programming details are in the **[Programmer's Reference](PROGRAMMERS_REFERENCE.md)**.

## Memory window

The card answers to a 32 KB block of ISA memory space, chosen with DIP switch SW2. Switch 1 compares
address line A15, switch 2 compares A16, and so on through switch 5 for A19. A switch that is **ON**
matches a **0** and a switch that is **OFF** matches a **1**. With all switches OFF the window is at
`F8000`-`FFFFF`.

All addresses below are offsets from the start of the window.

## VRAM memory map

| Offset          | Contents                                                     |
|-----------------|--------------------------------------------------------------|
| `$0000`-`$000F` | Control registers                                            |
| `$0010`-`$00FF` | Extended registers                                           |
| `$0100`-`$012F` | Palette table (16 entries x red, green, blue)                |
| `$0130`-`$01FF` | Reserved for future tables - don't use as scratch memory     |
| `$0200`-`$02FF` | Sprite table (32 sprites x 8 bytes)                          |
| `$0300`-`$0FFF` | Reserved for future tables - don't use as scratch memory     |
| `$1000`-`$177F` | Text page 1: characters (40 col uses `$1000`-`$13BF`)        |
| `$1800`-`$1F7F` | Text page 1: colors                                          |
| `$2000`-`$277F` | Text page 2: characters                                      |
| `$2800`-`$2F7F` | Text page 2: colors                                          |
| `$3000`-`$377F` | Multicolor page 1: second color pair                         |
| `$3800`-`$3F7F` | Multicolor page 2: second color pair                         |
| `$2000`-`$547F` | Hires page 1 (also Quad Hires; Mono Hires uses `$2000`-`$3A3F`) |
| `$6000`-`$947F` | Hires page 2 (Mono Hires uses `$6000`-`$7A3F`)               |
| `$2000`-`$88FF` | Double Hires (page 1 only)                                   |
| `$4000`-`$7FFF` | Sprite patterns (default location, 128 patterns)             |

Lores and Double Lores use the text page areas. The graphics pages overlap text page 2 and the
multicolor pages, so they cannot be used at the same time.

Offsets `$0000`-`$7FFF` are written through the window and can be read back from the on-card SRAM.
Offsets `$8000`-`$9FFF` are written by writing to any 32 KB block **outside** the window: the Pico
sees those writes at `$8000` + (address AND `$7FFF`). That area is write-only. It holds the upper
part of Hires page 2 and Double Hires. See the Programmer's Reference for details.

## Control registers

Write to offsets `$00`-`$0F` of the window, or `$10`-`$FF` for the extended registers. For the
on/off registers, writing `$01` turns the feature on and writing `$02` turns it off.

| Reg  | Function                  | Values                                                  |
|------|---------------------------|---------------------------------------------------------|
| `$00` | Scanline emulation       | `$01` on, `$02` off                                     |
| `$01` | Display page             | `$01` page 1, `$02` page 2                              |
| `$02` | Character generator address | glyph number (address = value x 8)                   |
| `$03` | Character generator data | glyph row byte, address auto-increments                 |
| `$04` | Device command           | `$00` load defaults, `$01` load saved config, `$02` save config |
| `$05` | Text mode                | `$01` on, `$02` off                                     |
| `$06` | Lores mode               | `$01` on, `$02` off                                     |
| `$07` | Double Lores             | `$01` on, `$02` off                                     |
| `$08` | Hires mode               | `$01` on, `$02` off                                     |
| `$09` | Double Hires             | `$01` on, `$02` off                                     |
| `$0A` | 80 column                | `$01` on, `$02` off                                     |
| `$0B` | Mixed (4 text rows at the bottom) | `$01` on, `$02` off                            |
| `$0C` | Quad Hires               | `$01` on, `$02` off                                     |
| `$0D` | Mono Hires               | `$01` on, `$02` off                                     |
| `$0E` | Multicolor tile mode     | `$01` on, `$02` off                                     |
| `$10` | Palette select           | `$01` custom palette table, `$02` built-in palette      |
| `$11` | Multicolor scroll X, low byte | 0-255, held until `$12` is written                 |
| `$12` | Multicolor scroll X, high byte | 0-1, applies the X position (0-319)               |
| `$13` | Multicolor scroll Y      | 0-191 (0-159 in Mixed mode)                             |
| `$14` | Multicolor scroll mask   | bit 0 hide left column, bit 1 hide top row, bits 7-4 fill color |
| `$15` | Sprite pattern base      | patterns start at value x `$100` (default `$40` = `$4000`) |
| `$16` | Sprites                  | `$01` on, `$02` off                                     |
| `$17` | Sprite table hold        | `$01` hold (keep the last copy), `$02` release         |

Turn on only one of Text (`$05`), Lores (`$06`), Hires (`$08`) or Multicolor (`$0E`) at a time.
Double Lores is a variation of Lores. Double, Quad and Mono Hires are variations of Hires.

Mode, page, palette, scroll and sprite table changes take effect at the start of the next frame,
so page flips, palette changes and sprite moves never tear. To double buffer, draw into the hidden page, flip with register `$01`,
then wait at least 17 ms (one frame) before drawing into the page that was just hidden.

## Custom palette

All modes use a 16-entry palette. Each entry can be any of 512 colors (8 levels each of red, green
and blue).

1. Write the 16 entries to `$0100`-`$012F`, 3 bytes each: red, green, blue, 0-255 per channel.
   Entry *n* starts at `$0100 + n*3`. The card rounds each channel to its nearest level.
2. Write `$01` to register `$10` to use the table. Write `$02` to go back to the built-in palette.

At power-on the built-in palette is used and the table is all zero, so fill all 16 entries before
turning it on. Changes to the table show at the next frame, which allows fades and color cycling.
The built-in colors are listed in the Programmer's Reference.

## Video modes

| Mode            | Resolution          | Colors                    |
|-----------------|---------------------|---------------------------|
| Text 40 / 80    | 40x24 / 80x24 characters | 2 per character (FG/BG) |
| Multicolor tile | 40x24 / 80x24 tiles, 4x8 pixels per tile | 4 per tile |
| Lores           | 40x48 blocks        | 16                        |
| Double Lores    | 80x48 blocks        | 16                        |
| Hires           | 140x192             | 16                        |
| Double Hires    | 280x192             | 16                        |
| Quad Hires      | 560x192             | 2 (palette entries 0 and 15) |
| Mono Hires      | 280x192             | 2 (palette entries 0 and 15) |

### Multicolor tile mode

Multicolor tile mode uses the same character grid and character generator as text mode, but each
glyph row is read as four 2-bit pixels, so every tile can show four colors:

* the **color byte** (text color area) gives FG (low nibble) and BG (high nibble)
* the **multicolor byte** (`$3000`/`$3800` area) gives FG2 (low nibble) and BG2 (high nibble)

In each glyph row byte, bits 1-0 are the leftmost pixel and bits 7-6 the rightmost. The pixel values
are `00` = BG2, `01` = BG, `10` = FG2 and `11` = FG.

The 80 column flag (`$0A`) selects 80x24 tiles or 40x24 wider tiles. Mixed mode (`$0B`) shows the
bottom four rows as normal text. The multicolor image is the full 640 pixels wide. Text mode is 560
pixels wide and centered.

#### Scrolling

The tile map scrolls smoothly in both directions and wraps around at its edges.

* **X** (`$11` low byte, then `$12` high byte): 0-319 in steps of 2 screen pixels. A tile is 4 steps
  wide in 80 column mode and 8 steps in 40 column mode. Always write the low byte first. The new
  position is applied when the high byte is written, so the picture never jumps.
* **Y** (`$13`): 0-191 in steps of 2 screen lines, 8 steps per tile row. In Mixed mode only rows
  0-19 scroll, Y wraps at 160 and the text rows stay in place.
* **Mask** (`$14`): when the position isn't a whole tile, the column cut off at the left edge is the
  same map column as the one cut off at the right edge (and the same for top and bottom). Bit 0
  hides the leftmost tile column and bit 1 hides the top tile row, filled with the palette entry in
  bits 7-4. That lets you rewrite the hidden column or row with the next part of a larger world map
  before it scrolls into view.

The Programmer's Reference (section 7.7 and example 12.7) shows how to scroll through a map larger
than the screen.

#### Sprites

Up to 32 sprites of 16x16 pixels are drawn over the tiles. A sprite pixel is 2x2 screen pixels
(4x4 at double size), and each sprite has up to 15 colors plus transparent. Sprites aren't drawn
over the text rows in Mixed mode, and they don't move with the scroll.

1. Load patterns. A pattern is 128 bytes: 16 rows of 8 bytes, 4 bits per pixel, bits 3-0 = left
   pixel, value 0 = transparent, 1-15 = palette entry. Pattern *n* is at
   (register `$15` x `$100`) + *n* x 128, which is `$4000` + *n* x 128 by default.
2. Fill in the sprite table. Sprite *n* is 8 bytes at `$0200 + n*8`:

   | Byte | Contents |
   |------|----------|
   | 0-1  | X, signed 16-bit, low byte first. Screen position in 2-pixel steps, 0 = left edge |
   | 2-3  | Y, signed 16-bit, low byte first. 2-line steps, 0 = top |
   | 4    | Pattern number |
   | 5    | Flags: bit 0 shown, bit 1 flip horizontally, bit 2 flip vertically, bit 3 double size, bits 7-4 color offset added to each pixel value |
   | 6-7  | Reserved, write 0 |

3. Write `$01` to register `$16` to turn sprites on.

Sprite 0 is in front, sprite 31 at the back, and all sprites are in front of the tiles. The table
is copied at the start of each frame. To move many sprites in the same frame, write `$01` to `$17`
(hold), update the table, then write `$02` to `$17` (release). There is no collision
detection in hardware; the host checks for it in software. Details are in section 7.8 of the
Programmer's Reference, with a sprite example in 12.8 and pixel-accurate collision routines in 12.9.

## Bench test notes

```
>EFE2 00
>EFE1 03
>EFD0 00 01 02 03 04 05 06 07
>EFD8 F8 F9 FA FB 0C 0D 0E 0F
>EFE0 03
>EFE2 01

>9000 65 66 67 68 69 70 71 72
>9800 12 13 32 23 43 45 54 31
```
