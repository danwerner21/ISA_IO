# ISA Dual ESP32 Card - Programmer's Reference

This document covers everything software needs to drive the ISA dual ESP32 card: how the card
appears on the bus, the status register, the byte protocol used to talk to each ESP32, and every
command the two ESP32s understand.

Applies to board revision V1.2 and the firmware in `ESP0Firmware/` and `ESP1Firmware/` (the
DISCOVER command returns `ESP32V1`). The ESP0 graphics, terminal and sound features are built on
the [FabGL library](http://www.fabglib.org/) version 1.0.9.

---

## 1. How the card works

The card holds two ESP32 modules, called **ESP0** and **ESP1**. Each one has its own job:

| Module | Handles                                                           |
|--------|-------------------------------------------------------------------|
| ESP0   | VGA output (ANSI terminal and graphics), PS/2 keyboard, sound, a serial port |
| ESP1   | WiFi and TCP/IP, PS/2 mouse, a serial port                        |

The host talks to each ESP through one I/O port. Every byte goes through a shift register on the
card: a write loads a byte that the ESP then shifts in, and a read returns a byte the ESP shifted
out beforehand. A status port shows whether each ESP is busy moving a byte and whether it has a
byte waiting for the host.

What this means for software:

* **One byte at a time, with a handshake.** After each write or read, the ESP needs a few
  microseconds to move the byte. Watch the BUSY bit before the next access
  ([section 4](#4-the-byte-protocol)).
* **Commands are byte streams.** Each ESP waits for a command byte, then reads that command's
  parameters. A command that returns data puts its reply bytes in a queue for the host to read.
* **I/O ports only.** The card uses no memory space, interrupts or DMA. Poll the status port.
* **The ESPs don't see the ISA RESET line.** Rebooting the host doesn't reset them
  ([section 4.6](#46-power-on-and-reset)).

## 2. I/O ports

The card decodes a block of four I/O ports:

| Port      | Read                                    | Write                    |
|-----------|-----------------------------------------|--------------------------|
| base + 0  | ESP0 data                               | ESP0 data                |
| base + 1  | ESP1 data                               | ESP1 data                |
| base + 2  | Status ([section 3](#3-status-register)) | ignored                 |
| base + 3  | Status (same as base + 2)               | ignored                  |

### 2.1 Choosing the base address

Address lines A9-A2 are compared against DIP switch SW1, so the base can be any multiple of 4
from `$000` to `$3FC`. A0 and A1 select the port in the block. A10 and above aren't decoded, as is
usual for ISA cards.

| SW1 switch | Address line |
|------------|--------------|
| 1          | A2           |
| 2          | A3           |
| 3          | A4           |
| 4          | A5           |
| 5          | A6           |
| 6          | A7           |
| 7          | A8           |
| 8          | A9           |

A switch that is **ON** (closed) matches a **0** on that address line. A switch that is **OFF**
(open) matches a **1**.

| Base   | SW1 1 2 3 4 5 6 7 8               |
|--------|-----------------------------------|
| `$300` | ON  ON  ON  ON  ON  ON  OFF OFF   |
| `$310` | ON  ON  OFF ON  ON  ON  OFF OFF   |
| `$320` | ON  ON  ON  OFF ON  ON  OFF OFF   |
| `$280` | ON  ON  ON  ON  ON  OFF ON  OFF   |
| `$09C` | OFF OFF OFF ON  ON  OFF ON  ON    |

`$09C` is the address used by the test programs in `test/`. On a PC, `$000`-`$0FF` belongs to the
motherboard, so choose a free address in `$100`-`$3FF` instead, such as `$300`.

## 3. Status register

| Bit | Name   | Meaning when 1                                              |
|-----|--------|-------------------------------------------------------------|
| 0   | READY0 | ESP0 has a reply byte waiting to be read                    |
| 1   | BUSY0  | ESP0 is moving a byte to or from its shift register         |
| 2   | -      | ESP0 spare output. The current firmware holds it at 0       |
| 3   | READY1 | ESP1 has a reply byte waiting to be read                    |
| 4   | BUSY1  | ESP1 is moving a byte to or from its shift register         |
| 5-7 | -      | Always 0                                                    |

While an ESP is starting up, its bits have no meaning.

## 4. The byte protocol

### 4.1 Writing a byte

A write to an ESP's data port loads the byte into a shift register on the card and interrupts the
ESP. The ESP raises BUSY, shifts the byte in, adds it to a 256 byte receive buffer and drops BUSY.
Until the ESP has shifted the byte in, the byte is held only in the shift register, so **a second
write too soon replaces the first byte**.

To write a byte:

1. Wait until the BUSY bit is 0. Use a timeout.
2. Write the byte to the data port.
3. Wait until the BUSY bit is 1, with a short timeout of about 100 µs.

Step 3 makes sure the ESP has started taking the byte before the next write. The timeout is
needed because BUSY lasts only a few microseconds, so a slow host can miss the whole pulse. Step 1
of the next write then waits for the end of BUSY.

### 4.2 Reading a byte

Each ESP keeps its next reply byte in an output register on the card, and READY shows that it's
there. Reading the data port returns that byte and interrupts the ESP. The ESP raises BUSY, loads
the next reply byte into the register, and drops BUSY. If no reply bytes are left, it loads `$00`
and clears READY.

To read a byte:

1. Wait until BUSY is 0 and READY is 1. Use a timeout.
2. Read the data port.
3. Wait until the BUSY bit is 1, with a short timeout as in [4.1](#41-writing-a-byte).

A read while READY is 0 returns `$00` and does nothing else.

### 4.3 Commands and replies

Each ESP sits waiting for a command byte. The command byte is followed by its parameters, which
come in one of three forms:

* a fixed number of bytes
* a string ending in `$00`
* a fixed header that holds a length, followed by that many data bytes

Command values that aren't listed in this document are ignored, and no parameters are read
for them. Commands run strictly in the order they're received.

A command that returns data adds its reply bytes to a 256 byte send queue as it runs. The reply
can appear some time after the command was written, so wait for READY with a timeout.

**Read the whole reply before sending the next command that replies.** If the last byte of
a reply is still unread when the next reply starts, the new reply overwrites it. Before sending a
command that replies, it's good practice to read and throw away anything left over until READY
is 0.

Because commands run in order, a reply also shows that **every earlier command has finished**.
Sending a command that replies, such as Discover (`$FF`), and waiting for the reply is a good way
to wait for slow commands to finish.

### 4.4 Flow control

BUSY covers the transfer of one byte only. It doesn't show how full the 256 byte receive buffer
is, and the buffer isn't protected against overflow. The ESP empties the buffer as it runs
commands. If it's held up in a slow command while the host sends more than 256 bytes, the oldest
unread bytes are overwritten and the command stream is corrupted.

Commands that hold an ESP up:

| Command                                  | Holds up                             |
|------------------------------------------|--------------------------------------|
| ESP0 Set Resolution (`$0F`)              | ESP0 restarts. Wait at least 3 s. Anything sent before it is ready again is lost |
| ESP0 Play Note String (`$0C`)            | ESP0, for the whole tune             |
| ESP0 drawing commands                    | ESP0, until the drawing is finished (milliseconds for large areas) |
| ESP1 Open Connection (`$17`)             | ESP1, for the DNS lookup and connect (up to about 3 s, more if DNS is slow) |
| Commands that save to flash              | the ESP, for a few milliseconds      |

After one of these commands, wait for a reply from that ESP before sending more than 256 bytes.

### 4.5 Getting back in step

If the host loses track of where an ESP is in the command stream, send it `$00` bytes. `$00` is the
No Operation command. If the ESP is part way through a command, the `$00`s are taken as
parameters: they finish fixed-size parameters and end strings. The longest fixed-size parameter
block is 24 bytes, so **32 `$00` bytes always bring the ESP back to waiting for a command**, with
one exception (below).

A full resync:

1. Write 32 `$00` bytes.
2. Read and discard bytes until READY is 0.
3. Send Discover (`$FF`) and check that the reply is `E` `S` `P` `3` `2` `V` `1`.

The exception is the length-prefixed commands: Draw Bitmap (`$13`), Draw Glyph (`$16`) and Set
Sprite Bitmap (`$2A`). If the host stops part way through one, ESP0 keeps reading data until it
has the number of bytes given in the header, which can be up to about 32 KB. If the header
itself was cut short, the `$00`s can complete it with a length of 0, and then ESP0 never leaves
the command. In those cases, reset the ESP with the EN button on the module or by turning the
power off and on.

### 4.6 Power-on and reset

* The ISA RESET line isn't connected to the ESPs. A host reboot leaves them as they were: screen
  contents, display mode, WiFi connection, open TCP connections, and possibly a half-received
  command. **Resync both ESPs every time your software starts** ([4.5](#45-getting-back-in-step)).
* After power-on, the ESPs take a moment to start. Retry Discover until it answers, with a timeout
  of a few seconds.

Settings at start-up:

| Setting                 | At start-up                                                  |
|-------------------------|--------------------------------------------------------------|
| Display resolution      | Saved value, otherwise 640x384 at 60 Hz (mode 18)            |
| Terminal                | Cleared, green on black, cursor on, font 28 (Sans Serif 8x16) |
| Palette, pen, brush     | FabGL defaults                                               |
| Sprites, mouse pointer  | None shown                                                   |
| Sound volume            | 126                                                          |
| Serial ports (both ESPs) | 115200 baud, 8N1                                            |
| WiFi                    | Not connected. SSID, password and IP settings loaded from flash |
| TCP                     | No connections, not listening                                |
| Mouse area (ESP1)       | 640x384, position at the center                              |

## 5. Parameter formats

* **Numbers are little-endian:** the low byte comes first.
* Sizes in the tables are `u8`, `u16` and `u32` (unsigned 8, 16 and 32 bit), or `s8` and `s16`
  (signed, two's complement).
* **Coordinates** are `s16` pixels, with 0,0 at the top left of the screen.
* **Strings** are the characters followed by `$00`. The maximum length is given for each command.
* Replies use the same formats.

The C structures in `test/testesp.h` match these layouts when compiled with 8-bit `char` and
16-bit `int`, with no padding.

## 6. ESP0 command summary

ESP0 is at **base + 0**.

| Cmd  | Hex   | Name                    | Parameters               | Reply |
|------|-------|-------------------------|--------------------------|-------|
| 0    | `$00` | No Operation            | -                        | -     |
| 1    | `$01` | Terminal Write Char     | 1                        | -     |
| 2    | `$02` | Terminal Write String   | string                   | -     |
| 3    | `$03` | Keyboard Read           | -                        | 1     |
| 4    | `$04` | Keyboard Count          | -                        | 1     |
| 5    | `$05` | Terminal Cursor         | 1                        | -     |
| 6    | `$06` | Serial Set Baud Rate    | 4                        | -     |
| 7    | `$07` | Serial Set Mode         | 1                        | -     |
| 8    | `$08` | Serial Send Char        | 1                        | -     |
| 9    | `$09` | Serial Send String      | string                   | -     |
| 10   | `$0A` | Serial Receive          | -                        | 1     |
| 11   | `$0B` | Serial Count            | -                        | 1     |
| 12   | `$0C` | Play Note String        | string                   | -     |
| 13   | `$0D` | Play Sound              | 24                       | -     |
| 14   | `$0E` | Set Volume              | 1                        | -     |
| 15   | `$0F` | Set Resolution          | 1                        | -     |
| 16   | `$10` | Load Font               | 1                        | -     |
| 17   | `$11` | Clear Display           | -                        | -     |
| 18   | `$12` | Copy Rectangle          | 12                       | -     |
| 19   | `$13` | Draw Bitmap             | 11 + data                | -     |
| 20   | `$14` | Draw Char               | 6                        | -     |
| 21   | `$15` | Draw Ellipse            | 8                        | -     |
| 22   | `$16` | Draw Glyph              | 12 + data                | -     |
| 23   | `$17` | Draw Line               | 8                        | -     |
| 24   | `$18` | Draw Rectangle          | 8                        | -     |
| 25   | `$19` | Fill Ellipse            | 8                        | -     |
| 26   | `$1A` | Fill Rectangle          | 8                        | -     |
| 27   | `$1B` | Get Pixel               | 4                        | 3     |
| 28   | `$1C` | Invert Rectangle        | 8                        | -     |
| 29   | `$1D` | Line To                 | 4                        | -     |
| 30   | `$1E` | Move To                 | 4                        | -     |
| 31   | `$1F` | Scroll                  | 4                        | -     |
| 32   | `$20` | Set Brush Color         | 1                        | -     |
| 33   | `$21` | Set Line Ends           | 1                        | -     |
| 34   | `$22` | Set Pen Color           | 1                        | -     |
| 35   | `$23` | Set Pen Width           | 1                        | -     |
| 36   | `$24` | Set Pixel               | 4                        | -     |
| 37   | `$25` | Set Glyph Options       | 7                        | -     |
| 38   | `$26` | Set Palette Entry       | 4                        | -     |
| 39   | `$27` | Set Mouse Pointer Shape | 1                        | -     |
| 40   | `$28` | Set Mouse Pointer Position | 4                     | -     |
| 41   | `$29` | Remove Sprites          | -                        | -     |
| 42   | `$2A` | Set Sprite Bitmap       | 8 + data                 | -     |
| 43   | `$2B` | Set Sprite Position     | 5                        | -     |
| 44   | `$2C` | Set Sprite Visibility   | 2                        | -     |
| 255  | `$FF` | Discover                | -                        | 7     |

Commands `$06`-`$0B` work the same way on both ESPs ([section 8](#8-serial-ports-both-esps)).

**Discover (`$FF`)** replies with the 7 ASCII bytes `E` `S` `P` `3` `2` `V` `1`. ESP1 gives the
same reply.

## 7. ESP0 terminal and keyboard

ESP0 runs a FabGL ANSI/VT terminal on the VGA output. Text written to the terminal is
interpreted as it would be on a VT100-style terminal, so escape sequences move the cursor, set
colors and clear the screen. For example, `ESC [ 2 J` clears the screen and `ESC [ H` homes the
cursor.

The PS/2 keyboard on ESP0 feeds the terminal's keyboard buffer. Keys arrive as the bytes a
VT terminal would send: printable characters as ASCII, and keys such as the arrows as escape
sequences (for example `ESC [ A` for up). The keyboard layout is US.

| Cmd   | Name                  | Parameters                     | Reply |
|-------|-----------------------|--------------------------------|-------|
| `$01` | Terminal Write Char   | `u8` character                 | -     |
| `$02` | Terminal Write String | string, any length             | -     |
| `$03` | Keyboard Read         | -                              | `u8` next byte from the keyboard buffer, or `$00` if it's empty |
| `$04` | Keyboard Count        | -                              | `u8` number of bytes in the keyboard buffer |
| `$05` | Terminal Cursor       | `u8` 0 = cursor off, anything else = on | -  |

Terminal Write String can't send a `$00` byte, because `$00` ends the string. Use Write Char for
that.

The terminal and the graphics commands draw on the same screen. Terminal output, and the
terminal scrolling, can draw over graphics, and Clear Display (`$11`) clears both.

## 8. Serial ports (both ESPs)

Each ESP has a serial port (its UART0). The port goes to the 3-pin header on the card (J4
ESP_SERIAL_0 for ESP0, J3 ESP_SERIAL_1 for ESP1: RX, GND, TX at 3.3 V levels) and to the
USB-serial chip on the ESP module. These commands are the same on both ESPs.

| Cmd   | Name                 | Parameters                       | Reply |
|-------|----------------------|----------------------------------|-------|
| `$06` | Serial Set Baud Rate | `u32` baud rate                  | -     |
| `$07` | Serial Set Mode      | `u8` mode (below)                | -     |
| `$08` | Serial Send Char     | `u8` byte                        | -     |
| `$09` | Serial Send String   | string, any length               | -     |
| `$0A` | Serial Receive       | -                                | `u8` next received byte, or `$00` if none |
| `$0B` | Serial Count         | -                                | `u8` number of received bytes waiting |

| Mode | Format                          |
|------|---------------------------------|
| 0    | 8 data bits, no parity, 1 stop  |
| 1    | 8 data bits, even parity, 1 stop |
| 2    | 8 data bits, odd parity, 1 stop |
| 3    | 7 data bits, no parity, 1 stop  |
| 4    | 7 data bits, even parity, 1 stop |
| 5    | 7 data bits, odd parity, 1 stop |

Any other mode value selects mode 0.

* Serial Receive returns `$00` both for a received `$00` and for "nothing waiting". If `$00` can
  occur in your data, check Serial Count first.
* Serial Count is a single byte, so counts above 255 wrap around.
* The ESP32 boot ROM prints a few lines on this port at power-on.

## 9. ESP0 sound

The audio output is line level from ESP0's DAC, on the AUDIO OUT jack. It needs an amplifier.

| Cmd   | Name             | Parameters                         | Reply |
|-------|------------------|------------------------------------|-------|
| `$0C` | Play Note String | string, at most 255 characters     | -     |
| `$0D` | Play Sound       | 24 bytes (below)                   | -     |
| `$0E` | Set Volume       | `u8` master volume 0-127 (126 at start-up) | - |

### 9.1 Play Note String (`$0C`)

The string is a list of notes separated by spaces. Each note is three fields:

```
A#4 8 1
|   | |-- waveform: 0 square, 1 sine, 2 triangle, 3 sawtooth, 4 noise
|   |---- tempo 1-99: the note lasts 1000 / tempo ms
|-------- note A-G (capitals), optional # or b, then octave 2-7 with no space
```

A rest is `P`, a space, the tempo and the waveform: for example `P 8 0`. The waveform field must
be there even for a rest.

Example: `"C4 4 0 E4 4 0 G4 4 0 C5 2 0 P 4 0"`.

**ESP0 does nothing else until the whole tune has played.** Keep the total length of the tune
in mind ([section 4.4](#44-flow-control)).

### 9.2 Play Sound (`$0D`)

Play Sound starts one sound with an envelope and returns at once. The sound plays in the
background, and several sounds can play together.

| Offset | Size  | Field       | Meaning                                                 |
|--------|-------|-------------|---------------------------------------------------------|
| 0      | `u32` | attack      | ms to rise from silence to full volume                  |
| 4      | `u32` | decay       | ms to fall from full volume to the sustain level        |
| 8      | `u16` | sustain     | sustain level 0-127, as a fraction of volume            |
| 10     | `u32` | release     | ms to fall to silence at the end of the sound           |
| 14     | `u8`  | waveform    | 0 square, 1 sine, 2 triangle, 3 sawtooth, 4 noise       |
| 15     | `u16` | volume      | peak volume 0-127                                       |
| 17     | `u16` | duration    | total length in ms, including the release               |
| 19     | `u16` | start freq  | Hz                                                      |
| 21     | `u16` | end freq    | Hz, used by the frequency sweep                         |
| 23     | `u8`  | sweep mode  | see below                                               |

| Sweep mode | Frequency goes from start freq to end freq...      |
|------------|----------------------------------------------------|
| 0          | no sweep: start freq throughout                    |
| 1          | over the whole duration                            |
| 2          | until the release starts                           |
| 3          | until the sustain starts (attack + decay)          |

## 10. ESP0 display setup

### 10.1 Resolution

Set Resolution (`$0F`) takes one `u8`, a mode number from the table below. ESP0 saves the mode in flash
and **restarts** so the new mode takes effect. The mode stays set after power-off.

1. Send `$0F` and the mode number.
2. Wait at least 3 seconds. ESP0 ignores everything during the restart.
3. Resync ESP0 ([4.5](#45-getting-back-in-step)) and send Clear Display (`$11`).
4. If you use the mouse, send the new size to ESP1 with Set Mouse Area (`$1F`)
   ([section 16](#16-esp1-mouse)).

The restart resets everything else on ESP0 to its start-up state ([4.6](#46-power-on-and-reset)),
including the font, palette, sprites and serial settings.

| Mode | Resolution             | Colors |
|------|------------------------|--------|
| 0    | 320x200 70 Hz          | 64     |
| 1    | 320x200 75 Hz          | 64     |
| 2    | 320x200 75 Hz retro    | 64     |
| 3    | 320x240 60 Hz          | 64     |
| 4    | 400x300 60 Hz          | 64     |
| 5    | 480x300 75 Hz          | 16     |
| 6    | 512x192 60 Hz          | 16     |
| 7    | 512x384 60 Hz          | 16     |
| 8    | 512x448 60 Hz          | 16     |
| 9    | 512x512 58 Hz          | 16     |
| 10   | 640x200 60 Hz doublescan | 16   |
| 11   | 640x200 70 Hz          | 16     |
| 12   | 640x200 70 Hz retro    | 16     |
| 13   | 640x240 60 Hz          | 16     |
| 14   | 640x350 70 Hz          | 16     |
| 15   | 640x350 70 Hz alt      | 16     |
| 16   | 640x350 85 Hz          | 16     |
| 17   | 640x382 60 Hz          | 16     |
| 18   | 640x384 60 Hz (default) | 16    |
| 19   | 640x400 70 Hz          | 16     |
| 20   | 640x400 60 Hz          | 16     |
| 21   | 640x480 60 Hz          | 16     |
| 22   | 640x480 60 Hz alt      | 16     |
| 23   | 640x480 60 Hz doublescan | 16   |
| 24   | 640x480 73 Hz          | 16     |
| 25   | 640x480 75 Hz          | 16     |
| 26   | 720x348 50 Hz doublescan | 16   |
| 27   | 720x348 59 Hz doublescan | 16   |
| 28   | 720x348 73 Hz          | 16     |
| 29   | 720x350 70 Hz          | 16     |
| 30   | 720x400 70 Hz          | 16     |
| 31   | 720x400 85 Hz          | 16     |
| 32   | 720x576 50 Hz          | 8      |
| 33   | 768x576 60 Hz          | 8      |
| 34   | 800x300 60 Hz          | 8      |
| 35   | 800x600 56 Hz          | 4      |
| 36   | 800x600 60 Hz          | 4      |
| 37   | 960x540 60 Hz          | 4      |
| 38   | 1024x768 60 Hz         | 2      |
| 39   | 1024x768 70 Hz         | 2      |
| 40   | 1024x768 75 Hz         | 2      |
| 41   | 1280x600 60 Hz         | 2      |
| 42   | 1280x720 60 Hz         | 2      |
| 43   | 1280x720 60 Hz alt     | 2      |
| 44   | 1280x768 50 Hz         | 2      |

A value above 44 is saved as it is and gives 640x480 60 Hz, 16 colors.

### 10.2 Colors and palette

The VGA output has 2 bits each of red, green and blue, so there are 64 possible colors.

**Pen and brush colors** (`$20`, `$22`) take one of FabGL's 16 named colors:

| Value | Color          | Value | Color          |
|-------|----------------|-------|----------------|
| 0     | Black          | 8     | Bright Black (gray) |
| 1     | Red            | 9     | Bright Red     |
| 2     | Green          | 10    | Bright Green   |
| 3     | Yellow         | 11    | Bright Yellow  |
| 4     | Blue           | 12    | Bright Blue    |
| 5     | Magenta        | 13    | Bright Magenta |
| 6     | Cyan           | 14    | Bright Cyan    |
| 7     | White          | 15    | Bright White   |

How a color value appears depends on how many colors the mode has:

* **64-color modes (0-4):** the colors are always as named. There's no palette, and Set Palette
  Entry is ignored.
* **16-color modes:** color value N uses palette entry N. Set Palette Entry changes what entry N
  looks like, and **pixels already drawn with entry N change at once**. This is useful for color
  cycling.
* **8, 4 and 2-color modes:** FabGL maps the 16 color values onto the smaller palette.

**Set Palette Entry (`$26`):**

| Offset | Size | Field                               |
|--------|------|-------------------------------------|
| 0      | `u8` | palette entry (0-15 in 16-color modes) |
| 1      | `u8` | blue 0-255                          |
| 2      | `u8` | green 0-255                         |
| 3      | `u8` | red 0-255                           |

Note the order: blue, green, red. Only the top 2 bits of each value reach the VGA output.

### 10.3 Fonts

Load Font (`$10`) takes one `u8`, a font number. It sets the terminal font. Draw Char selects its font
separately, by the same numbers.

| No. | Font       | No. | Font            | No. | Font              |
|-----|------------|-----|-----------------|-----|-------------------|
| 0   | 4x6        | 11  | 8x9             | 22  | Broadway 8x14     |
| 1   | 5x7        | 12  | 8x13            | 23  | Computer 8x14     |
| 2   | 5x8        | 13  | 8x14            | 24  | Courier 8x14      |
| 3   | 6x8        | 14  | 8x16            | 25  | LCD 8x14          |
| 4   | 6x9        | 15  | 8x19            | 26  | Old English 8x16  |
| 5   | 6x10       | 16  | 9x15            | 27  | Sans Serif 8x14   |
| 6   | 6x12       | 17  | 9x18            | 28  | Sans Serif 8x16 (default) |
| 7   | 6x13       | 18  | 10x20           | 29  | Slant 8x14        |
| 8   | 7x13       | 19  | Big Serif 8x14  | 30  | Wiggly 8x16       |
| 9   | 7x14       | 20  | Big Serif 8x16  |     |                   |
| 10  | 8x8        | 21  | Block 8x14      |     |                   |

**Font numbers above 30 aren't checked and can crash ESP0.** The font isn't saved, so it returns
to 28 at start-up.

## 11. ESP0 drawing

### 11.1 Drawing state

ESP0 keeps a current drawing state that the drawing commands use:

| Cmd   | Name              | Parameter | Used by                                        |
|-------|-------------------|-----------|------------------------------------------------|
| `$22` | Set Pen Color     | `u8` color ([10.2](#102-colors-and-palette)) | outlines, lines, pixels, characters, glyphs |
| `$20` | Set Brush Color   | `u8` color | fills, Clear Display, background of characters and glyphs, area uncovered by Scroll |
| `$23` | Set Pen Width     | `u8` width in pixels | lines and outlines              |
| `$21` | Set Line Ends     | `u8` 0 = square, 1 = rounded | thick lines              |
| `$1E` | Move To           | X, Y      | the start of Line To                           |
| `$25` | Set Glyph Options | 7 bytes ([11.3](#113-characters-and-glyphs)) | Draw Char and Draw Glyph |

**The terminal sets the pen, brush and glyph options itself when it draws text.** After sending
terminal output, set them again before drawing.

### 11.2 Shapes

All shape commands take `s16` values, low byte first.

| Cmd   | Name             | Parameters              | Draws                                  |
|-------|------------------|-------------------------|----------------------------------------|
| `$24` | Set Pixel        | X, Y                    | one pixel in the pen color             |
| `$17` | Draw Line        | X1, Y1, X2, Y2          | a line in the pen color; the pen position ends at X2, Y2 |
| `$1D` | Line To          | X, Y                    | a line from the pen position to X, Y, which becomes the new pen position |
| `$18` | Draw Rectangle   | X1, Y1, X2, Y2          | the outline of the rectangle with corners X1,Y1 and X2,Y2, in the pen color |
| `$1A` | Fill Rectangle   | X1, Y1, X2, Y2          | the rectangle filled with the brush color, no outline |
| `$15` | Draw Ellipse     | X, Y, width, height     | the outline of an ellipse **centered** on X, Y, in the pen color |
| `$19` | Fill Ellipse     | X, Y, width, height     | an ellipse centered on X, Y, filled with the brush color, no outline |
| `$1C` | Invert Rectangle | X1, Y1, X2, Y2          | inverts the colors of every pixel in the rectangle |
| `$11` | Clear Display    | -                       | the whole screen filled with the brush color |

To draw a filled shape with an outline, send the Fill command, then the Draw command.

Clear Display doesn't move the terminal cursor. To clear the terminal and home its cursor, send
`ESC [ 2 J ESC [ H` through Terminal Write String instead.

### 11.3 Characters and glyphs

**Draw Char (`$14`)** draws one character from any font, in the pen color:

| Offset | Size  | Field                                 |
|--------|-------|---------------------------------------|
| 0      | `s16` | X of the top left corner              |
| 2      | `s16` | Y of the top left corner              |
| 4      | `u8`  | character code                        |
| 5      | `u8`  | font number ([10.3](#103-fonts))      |

**Draw Glyph (`$16`)** draws a 1-bit-per-pixel image of your own, in the pen color:

| Offset | Size  | Field                                                      |
|--------|-------|------------------------------------------------------------|
| 0      | `s16` | X of the top left corner                                   |
| 2      | `s16` | Y of the top left corner                                   |
| 4      | `u16` | width in pixels                                            |
| 6      | `u16` | height in pixels                                           |
| 8      | `u16` | index: which glyph in the data to draw (0 for the first)   |
| 10     | `u16` | data length n, at least 1                                  |
| 12     | n     | glyph data                                                 |

Each row of the glyph is a whole number of bytes, `(width + 7) / 8`, with bit 7 of the first byte
being the leftmost pixel. A 1 bit is drawn and a 0 bit is left alone (or filled with the brush
color if Fill Background is on). The data can hold several glyphs of the same size, one after
another, and index picks one.

**Set Glyph Options (`$25`)** changes how Draw Char and Draw Glyph draw. Each byte is 0 for off
and 1 for on:

| Offset | Field           | When on                                               |
|--------|-----------------|-------------------------------------------------------|
| 0      | blank           | the glyph isn't drawn; only the background (if filled) |
| 1      | bold            | bold                                                  |
| 2      | double width    | 1 = double width, 2 = double width and height, top half, 3 = bottom half |
| 3      | fill background | the background of the glyph's box is filled with the brush color |
| 4      | invert          | pen and brush colors swapped                          |
| 5      | italic          | italic                                                |
| 6      | underline       | underlined                                            |

### 11.4 Bitmaps

**Draw Bitmap (`$13`)** draws a color or masked image:

| Offset | Size  | Field                                   |
|--------|-------|-----------------------------------------|
| 0      | `s16` | X of the top left corner                |
| 2      | `s16` | Y of the top left corner                |
| 4      | `s16` | width in pixels                         |
| 6      | `s16` | height in pixels                        |
| 8      | `u8`  | pixel format (below)                    |
| 9      | `u16` | data length n, at least 1               |
| 11     | n     | pixel data, rows from the top           |

| Format | Name     | Pixel data                                                          | n                    |
|--------|----------|---------------------------------------------------------------------|----------------------|
| 1      | Native   | FabGL's internal format. Don't use.                                 | -                    |
| 2      | Mask     | 1 bit per pixel, each row padded to whole bytes, bit 7 leftmost. 1 = white, 0 = transparent | `(width + 7) / 8 * height` |
| 3      | RGBA2222 | 1 byte per pixel: bits 7-6 alpha, 5-4 blue, 3-2 green, 1-0 red. Alpha 0 = transparent, 3 = opaque | `width * height`     |
| 4      | RGBA8888 | 4 bytes per pixel: red, green, blue, alpha, each 0-255              | `width * height * 4` |

* n must match the format and size exactly. ESP0 counts data bytes until it has n.
* **n can be at most 32757.** ESP0 holds the whole command in a 32 KB buffer, and a larger n
  overruns it and crashes ESP0. Draw a large image in strips.

### 11.5 Copy, scroll and read

**Copy Rectangle (`$12`)** copies part of the screen to another place:

| Offset | Size  | Field                       |
|--------|-------|-----------------------------|
| 0      | `s16` | source X                    |
| 2      | `s16` | source Y                    |
| 4      | `s16` | destination X               |
| 6      | `s16` | destination Y               |
| 8      | `s16` | width                       |
| 10     | `s16` | height                      |

**Scroll (`$1F`)** moves the whole screen by `s16` X and `s16` Y pixels. Positive X moves the
picture right, negative left. Positive Y moves it down, negative up. The area uncovered is filled
with the brush color.

**Get Pixel (`$1B`)** takes X, Y and replies with 3 bytes: **blue, green, red** (each 0-255). It
waits for all earlier drawing to finish first.

## 12. ESP0 sprites and mouse pointer

### 12.1 Sprites

Sprites are images that move over the screen without damaging what's under them. There are 32
sprites, numbered 0-31. Where sprites overlap, the higher number is drawn on top.

**Set Sprite Bitmap (`$2A`)** sets a sprite's image:

| Offset | Size  | Field                                         |
|--------|-------|-----------------------------------------------|
| 0      | `u8`  | sprite number 0-31                            |
| 1      | `s16` | width in pixels                               |
| 3      | `s16` | height in pixels                              |
| 5      | `u8`  | pixel format 2, 3 or 4, as for Draw Bitmap ([11.4](#114-bitmaps)) |
| 6      | `u16` | data length n, at least 1, at most 32760      |
| 8      | n     | pixel data                                    |

* ESP0 keeps its own copy of the pixels, so later commands can't damage the image.
* Sending Set Sprite Bitmap again for the same sprite **replaces** its image. The sprite keeps
  its position and visibility.
* A sprite whose number has never been used is visible from the start, at 0,0. To place it before
  it appears, send Set Sprite Visibility (hidden) and Set Sprite Position first, then the bitmap.
* The command is ignored if the sprite number is above 31, the format is 1 (Native) or unknown,
  the width or height is 0 or less, n is smaller than the image needs, or ESP0 is out of memory.
  Sprites are kept in ESP0's internal RAM, so keep them small: a 32x32 RGBA8888 sprite needs 4 KB,
  and the same sprite in RGBA2222 needs 1 KB.

**Set Sprite Position (`$2B`):** `s16` X, `s16` Y, then `u8` sprite number. Note that the
sprite number comes last. The position is the sprite's top left corner. The sprite moves at once.

**Set Sprite Visibility (`$2C`):** `u8` sprite number, then `u8` 0 = hidden, 1 = shown.

**Remove Sprites (`$29`):** takes every sprite off the screen and frees its image. Every sprite
goes back to its start-up state: no image, at 0,0, visible.

Sprite numbers of 32 and above are ignored by all four commands.

ESP0 draws only sprites 0 up to the highest number given an image, so using low numbers costs
less time.

### 12.2 Mouse pointer

ESP0 can draw a mouse pointer, but it doesn't read the mouse. The mouse is on ESP1
([section 16](#16-esp1-mouse)), so the host has to read it there and move the pointer here.

**Set Mouse Pointer Shape (`$27`)** takes a `u8` shape number and shows the pointer. There's no
command to hide it again: only a restart of ESP0 removes it.

| No. | Shape                     | No. | Shape                     |
|-----|---------------------------|-----|---------------------------|
| 0   | 11x11 Amiga-style pointer | 10  | 11x11 right arrow         |
| 1   | 10x15 pointer             | 11  | 11x11 down arrow          |
| 2   | 11x19 pointer             | 12  | 11x11 up arrow            |
| 3   | 11x19 pointer with shadow | 13  | 19x19 move                |
| 4   | 12x17 pointer             | 14  | 12x12 resize 1            |
| 5   | 16x16 pen                 | 15  | 12x12 resize 2            |
| 6   | 9x9 cross                 | 16  | 11x17 resize 3            |
| 7   | 11x11 cross               | 17  | 17x11 resize 4            |
| 8   | 5x5 point                 | 18  | 7x15 text cursor          |
| 9   | 11x11 left arrow          |     |                           |

**Set Mouse Pointer Position (`$28`):** `s16` X, `s16` Y.

## 13. ESP1 command summary

ESP1 is at **base + 1**.

| Cmd  | Hex   | Name                     | Parameters              | Reply |
|------|-------|--------------------------|-------------------------|-------|
| 0    | `$00` | No Operation             | -                       | -     |
| 1    | `$01` | Set SSID                 | string                  | -     |
| 2    | `$02` | Set Password             | string                  | -     |
| 3    | `$03` | WiFi Connect             | -                       | -     |
| 4    | `$04` | WiFi Status              | -                       | 1     |
| 5    | `$05` | Signal Strength          | -                       | 1     |
| 6    | `$06` | Serial Set Baud Rate     | 4                       | -     |
| 7    | `$07` | Serial Set Mode          | 1                       | -     |
| 8    | `$08` | Serial Send Char         | 1                       | -     |
| 9    | `$09` | Serial Send String       | string                  | -     |
| 10   | `$0A` | Serial Receive           | -                       | 1     |
| 11   | `$0B` | Serial Count             | -                       | 1     |
| 12   | `$0C` | Get IP Address           | -                       | 4     |
| 13   | `$0D` | Get Subnet Mask          | -                       | 4     |
| 14   | `$0E` | Get Gateway              | -                       | 4     |
| 15   | `$0F` | Get Primary DNS          | -                       | 4     |
| 16   | `$10` | Get Secondary DNS        | -                       | 4     |
| 17   | `$11` | Set IP Address           | 4                       | -     |
| 18   | `$12` | Set Subnet Mask          | 4                       | -     |
| 19   | `$13` | Set Gateway              | 4                       | -     |
| 20   | `$14` | Set Primary DNS          | 4                       | -     |
| 21   | `$15` | Set Secondary DNS        | 4                       | -     |
| 22   | `$16` | Set Hostname             | string                  | -     |
| 23   | `$17` | Open Connection          | 3 + string              | -     |
| 24   | `$18` | Listen                   | 2                       | -     |
| 25   | `$19` | Send Byte                | 2                       | -     |
| 26   | `$1A` | Send String              | 1 + string              | -     |
| 27   | `$1B` | Receive Byte             | 1                       | 1     |
| 28   | `$1C` | Receive Count            | 1                       | 1     |
| 29   | `$1D` | Get Mouse                | -                       | 8     |
| 30   | `$1E` | Get MAC Address          | -                       | 6     |
| 31   | `$1F` | Set Mouse Area           | 4                       | -     |
| 255  | `$FF` | Discover                 | -                       | 7     |

The serial commands (`$06`-`$0B`) are described in [section 8](#8-serial-ports-both-esps).

## 14. ESP1 WiFi

ESP1 connects to a WiFi network as a client (station).

| Cmd   | Name            | Parameters                         | Reply |
|-------|-----------------|------------------------------------|-------|
| `$01` | Set SSID        | string, at most 63 characters. Saved in flash | - |
| `$02` | Set Password    | string, at most 63 characters. Saved in flash | - |
| `$16` | Set Hostname    | string, at most 63 characters. Saved in flash | - |
| `$03` | WiFi Connect    | -                                  | -     |
| `$04` | WiFi Status     | -                                  | `u8` status (below) |
| `$05` | Signal Strength | -                                  | `s8` RSSI in dBm, for example `$C4` = -60 dBm. 0 when not connected |
| `$1E` | Get MAC Address | -                                  | 6 bytes, first byte first |

**WiFi Connect** starts connecting with the saved SSID and password and returns at once. Poll WiFi
Status until it reports connected (3) or a failure.

| Status | Meaning              |
|--------|----------------------|
| 0      | Idle                 |
| 1      | SSID not found       |
| 2      | Scan completed       |
| 3      | **Connected**        |
| 4      | Connect failed       |
| 5      | Connection lost      |
| 6      | Disconnected         |
| 255    | WiFi not started     |

### 14.1 IP settings

| Cmd   | Name              | Parameters / reply                     |
|-------|-------------------|----------------------------------------|
| `$0C` | Get IP Address    | reply: 4 bytes, first octet first      |
| `$0D` | Get Subnet Mask   | reply: 4 bytes                         |
| `$0E` | Get Gateway       | reply: 4 bytes                         |
| `$0F` | Get Primary DNS   | reply: 4 bytes                         |
| `$10` | Get Secondary DNS | reply: 4 bytes                         |
| `$11` | Set IP Address    | 4 bytes, first octet first. Saved in flash |
| `$12` | Set Subnet Mask   | 4 bytes. Saved in flash                |
| `$13` | Set Gateway       | 4 bytes. Saved in flash                |
| `$14` | Set Primary DNS   | 4 bytes. Saved in flash                |
| `$15` | Set Secondary DNS | 4 bytes. Saved in flash                |

The Get commands return the settings currently in use, so they're all zero until ESP1 is
connected.

The Set commands are used at the next WiFi Connect:

* If the saved IP address is `0.0.0.0` (the default), ESP1 uses DHCP and ignores the other saved
  settings.
* Otherwise ESP1 uses the saved IP address, subnet mask, gateway and DNS servers. Set all five
  before connecting.

Going back to DHCP by setting `0.0.0.0` takes effect only after ESP1 restarts.

## 15. ESP1 TCP connections

ESP1 has 64 TCP connection slots, numbered 0-63:

* **Connection 0** is for incoming connections. It accepts one client at a time.
* **Connections 1-63** are for outgoing connections.

| Cmd   | Name            | Parameters                                    | Reply |
|-------|-----------------|-----------------------------------------------|-------|
| `$17` | Open Connection | `u8` connection 1-63, `u16` port, string host name or IP address (as text) | - |
| `$18` | Listen          | `u16` port                                    | -     |
| `$19` | Send Byte       | `u8` connection, `u8` byte                    | -     |
| `$1A` | Send String     | `u8` connection, string, at most 254 characters | -   |
| `$1B` | Receive Byte    | `u8` connection                               | `u8` next byte, or `$FF` if none |
| `$1C` | Receive Count   | `u8` connection                               | `u8` bytes waiting |

* **Open Connection** closes anything already open on that slot, then connects. It waits for the
  connection to complete or fail, which can take several seconds ([4.4](#44-flow-control)).
  There's no command that reports whether it worked. Connection number 0 is ignored.
* **Listen** starts listening on the given port, stopping any earlier listener. ESP1 then accepts
  the next incoming client into connection 0 whenever connection 0 isn't connected.
* **Receive Byte returns `$FF` when nothing is waiting,** which can't be told apart from a
  received `$FF`. Check Receive Count first.
* Receive Count is one byte, so counts above 255 wrap around.
* Send String can't send `$00`. Use Send Byte for that.
* **Connection numbers aren't checked.** A value above 63 in Send Byte, Send String, Receive Byte
  or Receive Count can crash ESP1.

## 16. ESP1 mouse

ESP1 turns the mouse's movements into a position inside an area that the host sets, usually the
size of ESP0's screen.

| Cmd   | Name           | Parameters                 | Reply   |
|-------|----------------|----------------------------|---------|
| `$1F` | Set Mouse Area | `u16` width, `u16` height  | -       |
| `$1D` | Get Mouse      | -                          | 8 bytes |

**Set Mouse Area (`$1F`)** sets the area. X stays within 0 to width - 1 and Y within 0 to
height - 1. The area starts as 640x384, ESP0's default resolution. When the area changes, the
position moves to its center. A width or height of 0 is ignored. Send this after changing ESP0's
resolution ([10.1](#101-resolution)).

**Get Mouse (`$1D`)** replies with 8 bytes:

| Offset | Size  | Field                                                  |
|--------|-------|--------------------------------------------------------|
| 0      | `u8`  | left button, 1 = pressed                               |
| 1      | `u8`  | middle button                                          |
| 2      | `u8`  | right button                                           |
| 3      | `s8`  | wheel movement since the last Get Mouse, -128 to 127   |
| 4      | `s16` | X, 0 = left edge                                       |
| 6      | `s16` | Y, 0 = top edge                                        |

The buttons, X and Y show the mouse as it is when the command runs. FabGL speeds up the pointer
when the mouse moves fast, as a desktop does.

To show a pointer, poll Get Mouse and pass X and Y to ESP0's Set Mouse Pointer Position
([12.2](#122-mouse-pointer)).

## 17. Connectors

| Connector          | ESP  | Notes                                               |
|--------------------|------|-----------------------------------------------------|
| J5 VGA             | ESP0 | 2 bits each of red, green and blue                  |
| J8 KEYBOARD        | ESP0 | PS/2 mini-DIN                                       |
| J9 AUDIO OUT       | ESP0 | Line level, needs an amplifier                      |
| J4 ESP_SERIAL_0    | ESP0 | RX, GND, TX, 3.3 V levels                           |
| J7 MOUSE           | ESP1 | PS/2 mini-DIN                                       |
| J3 ESP_SERIAL_1    | ESP1 | RX, GND, TX, 3.3 V levels                           |
| SW1 IO PORT ADDR   | -    | Base address ([2.1](#21-choosing-the-base-address)) |

## 18. Known limitations and quirks

* **No overflow protection.** Each ESP's receive buffer is 256 bytes, and BUSY doesn't show when
  it's full ([4.4](#44-flow-control)).
* **No byte-taken flag.** The only sign that an ESP has taken a written byte is the short BUSY
  pulse, which a slow host can miss ([4.1](#41-writing-a-byte)).
* **An unread reply byte can be overwritten** by the next reply ([4.3](#43-commands-and-replies)).
* **The ESPs ignore ISA RESET** ([4.6](#46-power-on-and-reset)).
* **The card doesn't decode AEN.** During a DMA transfer, the address bus holds a memory address
  while the DMA controller pulses IOR or IOW. If the low 10 bits of that address fall in the card's
  four ports, the card responds: a stray byte goes into an ESP, or the card drives the data bus
  during the transfer. This only matters on hosts that use ISA DMA, such as a PC with a floppy
  drive or a sound card.
* **"Nothing waiting" looks like data.** Keyboard Read and Serial Receive return `$00`, and TCP
  Receive Byte returns `$FF`. Check the matching count command first.
* **The mouse pointer can't be hidden** once a shape is set ([12.2](#122-mouse-pointer)).
* **The mouse area doesn't follow ESP0's resolution.** ESP1 doesn't know the screen size, so send
  Set Mouse Area after changing resolution ([section 16](#16-esp1-mouse)).
* **No range checks** on font numbers (ESP0), TCP connection numbers (ESP1), or string and data
  lengths. Out-of-range values can crash an ESP. The ESP restarts by itself after a crash.
* **Bit 2 of the status register** is reserved and always 0.

## 19. Programming examples

These examples use C on a real-mode x86 host with the `inp()` and `outp()` functions from
`<conio.h>`, and the card at `$300`. Adapt the port functions and base address to your system.
For a Z80 version of the low-level routines, see `test/esplowlevel.c`.

```c
#include <conio.h>

#define ESP_BASE    0x300
#define ESP0        (ESP_BASE + 0)
#define ESP1        (ESP_BASE + 1)
#define ESP_STATUS  (ESP_BASE + 2)

#define ST_READY0   0x01
#define ST_BUSY0    0x02
#define ST_READY1   0x08
#define ST_BUSY1    0x10

#define LONG_WAIT   60000u      /* polls while waiting for the ESP */
#define SHORT_WAIT  100u        /* polls while waiting for BUSY to start (about 100 us) */

static unsigned char busy_bit(unsigned port)  { return port == ESP0 ? ST_BUSY0  : ST_BUSY1;  }
static unsigned char ready_bit(unsigned port) { return port == ESP0 ? ST_READY0 : ST_READY1; }

static void wait_busy_start(unsigned port)
{
    unsigned n = SHORT_WAIT;
    while (!(inp(ESP_STATUS) & busy_bit(port)) && --n)
        ;
}
```

### 19.1 Writing and reading bytes

```c
/* Send one byte. Returns 0, or -1 on timeout. */
int esp_put(unsigned port, unsigned char b)
{
    unsigned n = LONG_WAIT;

    while (inp(ESP_STATUS) & busy_bit(port))
        if (--n == 0) return -1;
    outp(port, b);
    wait_busy_start(port);
    return 0;
}

/* Read one reply byte. Returns 0-255, or -1 on timeout. */
int esp_get(unsigned port)
{
    unsigned n = LONG_WAIT;
    unsigned char st, b;

    for (;;) {
        st = inp(ESP_STATUS);
        if (!(st & busy_bit(port)) && (st & ready_bit(port)))
            break;
        if (--n == 0) return -1;
    }
    b = inp(port);
    wait_busy_start(port);
    return b;
}

void esp_put16(unsigned port, unsigned v)
{
    esp_put(port, v & 0xFF);            /* low byte first */
    esp_put(port, v >> 8);
}

void esp_put32(unsigned port, unsigned long v)
{
    esp_put16(port, (unsigned)(v & 0xFFFF));
    esp_put16(port, (unsigned)(v >> 16));
}

void esp_put_str(unsigned port, const char *s)
{
    while (*s) esp_put(port, *s++);
    esp_put(port, 0);
}
```

### 19.2 Resync and discover

```c
/* Read and discard reply bytes until READY is 0. */
void esp_drain(unsigned port)
{
    unsigned n;
    for (;;) {
        for (n = LONG_WAIT; (inp(ESP_STATUS) & busy_bit(port)) && --n; )
            ;
        if (!(inp(ESP_STATUS) & ready_bit(port)))
            return;
        inp(port);
        wait_busy_start(port);
    }
}

/* Returns 0 if the ESP answers Discover correctly. */
int esp_sync(unsigned port)
{
    static const char id[] = "ESP32V1";
    int i;

    for (i = 0; i < 32; i++)
        esp_put(port, 0x00);            /* No Operation */
    esp_drain(port);
    esp_put(port, 0xFF);                /* Discover */
    for (i = 0; i < 7; i++)
        if (esp_get(port) != id[i])
            return -1;
    return 0;
}

int card_init(void)
{
    return (esp_sync(ESP0) == 0 && esp_sync(ESP1) == 0) ? 0 : -1;
}
```

### 19.3 Terminal output and keyboard echo

```c
void term_puts(const char *s)
{
    esp_put(ESP0, 0x02);                /* Terminal Write String */
    esp_put_str(ESP0, s);
}

void echo_keys(void)
{
    int key;

    term_puts("\x1b[2J\x1b[HType something, Ctrl+C to stop\r\n");
    for (;;) {
        esp_put(ESP0, 0x03);            /* Keyboard Read */
        key = esp_get(ESP0);
        if (key <= 0) continue;         /* 0 = no key, -1 = timeout */
        if (key == 0x03) break;         /* Ctrl+C */
        esp_put(ESP0, 0x01);            /* Terminal Write Char */
        esp_put(ESP0, (unsigned char)key);
    }
}
```

A real program would check the keyboard less often, for example once per main loop pass.

### 19.4 Shapes

```c
static void put_xyxy(unsigned char cmd, int x1, int y1, int x2, int y2)
{
    esp_put(ESP0, cmd);
    esp_put16(ESP0, x1);  esp_put16(ESP0, y1);
    esp_put16(ESP0, x2);  esp_put16(ESP0, y2);
}

void draw_demo(void)
{
    esp_put(ESP0, 0x20); esp_put(ESP0, 0);      /* brush: black */
    esp_put(ESP0, 0x11);                        /* Clear Display */

    esp_put(ESP0, 0x20); esp_put(ESP0, 12);     /* brush: bright blue */
    put_xyxy(0x1A, 20, 20, 219, 119);           /* Fill Rectangle */

    esp_put(ESP0, 0x22); esp_put(ESP0, 15);     /* pen: bright white */
    esp_put(ESP0, 0x23); esp_put(ESP0, 3);      /* pen width 3 */
    put_xyxy(0x18, 20, 20, 219, 119);           /* Draw Rectangle (outline) */
    put_xyxy(0x17, 20, 20, 219, 119);           /* Draw Line, corner to corner */

    esp_put(ESP0, 0x20); esp_put(ESP0, 11);     /* brush: bright yellow */
    put_xyxy(0x19, 320, 70, 80, 80);            /* Fill Ellipse, centered on 320,70 */
}
```

### 19.5 Drawing a bitmap

```c
/* Draw an 8x8 RGBA2222 checkerboard of red and transparent pixels. */
void draw_checker(int x, int y)
{
    unsigned i;

    esp_put(ESP0, 0x13);                /* Draw Bitmap */
    esp_put16(ESP0, x);
    esp_put16(ESP0, y);
    esp_put16(ESP0, 8);                 /* width */
    esp_put16(ESP0, 8);                 /* height */
    esp_put(ESP0, 3);                   /* format: RGBA2222 */
    esp_put16(ESP0, 64);                /* length: 8 * 8 * 1 */
    for (i = 0; i < 64; i++)
        /* AABBGGRR: alpha 3, red 3 = 0xC3. Alpha 0 = transparent. */
        esp_put(ESP0, ((i ^ (i >> 3)) & 1) ? 0xC3 : 0x00);
}
```

### 19.6 A sound effect

```c
/* A falling "zap": square wave sweeping from 2000 Hz to 200 Hz over 300 ms. */
void zap(void)
{
    esp_put(ESP0, 0x0D);                /* Play Sound */
    esp_put32(ESP0, 0);                 /* attack ms */
    esp_put32(ESP0, 0);                 /* decay ms */
    esp_put16(ESP0, 127);               /* sustain level */
    esp_put32(ESP0, 50);                /* release ms */
    esp_put(ESP0, 0);                   /* waveform: square */
    esp_put16(ESP0, 100);               /* volume */
    esp_put16(ESP0, 300);               /* duration ms */
    esp_put16(ESP0, 2000);              /* start Hz */
    esp_put16(ESP0, 200);               /* end Hz */
    esp_put(ESP0, 1);                   /* sweep over the whole duration */
}
```

### 19.7 WiFi and a TCP client

```c
/* Connect to WiFi. Returns 0 when connected. */
int wifi_connect(const char *ssid, const char *password)
{
    unsigned tries;
    int status;

    esp_put(ESP1, 0x01); esp_put_str(ESP1, ssid);       /* Set SSID */
    esp_put(ESP1, 0x02); esp_put_str(ESP1, password);   /* Set Password */
    esp_put(ESP1, 0x03);                                /* WiFi Connect */

    for (tries = 0; tries < 200; tries++) {             /* about 20 s */
        delay(100);                                     /* host's ms delay */
        esp_put(ESP1, 0x04);                            /* WiFi Status */
        status = esp_get(ESP1);
        if (status == 3) return 0;                      /* connected */
        if (status == 1 || status == 4) return -1;      /* no SSID, failed */
    }
    return -1;
}

/* esp_get with a longer timeout, for a reply that follows a slow command. */
int esp_get_slow(unsigned port, unsigned tries)
{
    int b;
    while ((b = esp_get(port)) < 0 && --tries)
        ;
    return b;
}

/* Fetch a web page on connection 1 and copy it to the terminal. */
void http_get(const char *host)
{
    unsigned idle = 0;
    int count;

    esp_put(ESP1, 0x17);                /* Open Connection */
    esp_put(ESP1, 1);                   /* connection 1 */
    esp_put16(ESP1, 80);                /* port */
    esp_put_str(ESP1, host);

    esp_put(ESP1, 0x1A);                /* Send String */
    esp_put(ESP1, 1);
    esp_put_str(ESP1, "GET / HTTP/1.0\r\n\r\n");

    while (idle < 50) {                 /* stop after 5 s without data */
        esp_put(ESP1, 0x1C);            /* Receive Count */
        esp_put(ESP1, 1);
        count = esp_get_slow(ESP1, 200);
        if (count <= 0) { idle++; delay(100); continue; }
        idle = 0;
        while (count--) {
            esp_put(ESP1, 0x1B);        /* Receive Byte */
            esp_put(ESP1, 1);
            esp_put(ESP0, 0x01);        /* Terminal Write Char */
            esp_put(ESP0, (unsigned char)esp_get(ESP1));
        }
    }
}
```

ESP1 runs commands in order. Its first reply after Open Connection comes only once the connect has
finished, which can take seconds. That's why the example uses `esp_get_slow` there
([4.3](#43-commands-and-replies)).
