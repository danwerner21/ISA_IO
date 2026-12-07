# ISA Multi I/O Card

An 8-bit ISA card with three ports:

* **Parallel printer port.** A standard PC style port with a bidirectional data register.
* **PS/2 keyboard and mouse.** An 8042 compatible keyboard controller with a PS/2 mouse port.
* **Commodore IEC serial port.** For 1541/1571 drives, printers and other IEC devices. Software
  runs the bus protocol by setting and reading the lines.

* `MULTIIO/` - KiCad project, schematics (`SCHEMATIC-v1.1.pdf`), PCB plots and Gerbers (current
  board revision v1.1, `gerberV1.1.zip`)

The full programming details are in the **[Programmer's Reference](PROGRAMMERS_REFERENCE.md)**.

## I/O address

The card answers to a 32 byte block of ISA I/O space, chosen with DIP switch SW1. Switch 1 compares
address line A9, switch 2 compares A8, and so on through switch 5 for A5. A switch that is **ON**
matches a **0** and a switch that is **OFF** matches a **1**.

| Base  | SW1 1 2 3 4 5         |
|-------|-----------------------|
| `300` | OFF OFF ON  ON  ON    |
| `320` | OFF OFF ON  ON  OFF   |
| `340` | OFF OFF ON  OFF ON    |

The ports can't be placed at the PC standard addresses (`378` for the printer, `60`/`64` for the
keyboard), so BIOS and DOS drivers won't find them. Use your own driver.

## I/O map

All addresses are offsets from the base.

| Offset      | Read                           | Write                      |
|-------------|--------------------------------|----------------------------|
| `$00`       | IEC: bit 0 CLK, bit 1 DATA     | IEC: bit 0 ATN, bit 1 CLK, bit 2 DATA (1 = pull low) |
| `$01`-`$0F` | same as `$00`                  | same as `$00`              |
| `$10`       | Parallel data (connector pins) | Parallel data              |
| `$11`       | Parallel status                | -                          |
| `$12`       | Parallel control (read back)   | Parallel control           |
| `$1E`       | Keyboard controller data       | Keyboard controller data   |
| `$1F`       | Keyboard controller status     | Keyboard controller command |

The parallel port uses the PC register layout (data, status, control) and the keyboard controller
works like the PC's ports `60` and `64`, so existing code only needs new port addresses.

Parallel control bits 6 and 7 are spare outputs that turn on the STATUS0 and STATUS1 LEDs. Bit 6
also appears on pin 26 of the parallel header.

## Start-up

None of the output latches are reset at power-on, so the IEC lines or the printer strobe may be held
active until software writes them. Write these first:

| Offset | Value  | Effect                                              |
|--------|--------|-----------------------------------------------------|
| `$00`  | `$00`  | release the IEC bus                                 |
| `$10`  | `$00`  | parallel data lines low                             |
| `$12`  | `$0C`  | printer strobe off, INIT released, data outputs on  |

## Interrupts

Jumper J2 connects the keyboard controller's interrupt to one of IRQ2-IRQ7. Keyboard and mouse share
that one IRQ. The interrupt is active high and can't be shared with another card.

| J2 pins | 1-12 | 2-11 | 3-10 | 4-9  | 5-8  | 6-7  |
|---------|------|------|------|------|------|------|
| IRQ     | 2    | 3    | 4    | 5    | 6    | 7    |

J5 is the same header for the parallel port, but on v1.1 nothing drives it, so the parallel port
can't interrupt. Leave J5 open and poll the status register.

## Connectors

| Ref | Connector                                                  |
|-----|------------------------------------------------------------|
| P1  | Parallel port, 26-pin header for an IDC ribbon to a DB25 female (pin 26 = STATUS0, not on the DB25) |
| J4  | PS/2 keyboard, 6-pin mini-DIN                              |
| J3  | PS/2 mouse, 6-pin mini-DIN                                 |
| J7  | IEC, 6-pin DIN (ATN, CLK, DATA; SRQ and RESET not connected) |

## LEDs

| LED | Label  | Lit when                                    |
|-----|--------|---------------------------------------------|
| D1  | KB/MS  | the keyboard controller is accessed         |
| D4  | PAR    | the parallel port is accessed               |
| D6  | IEC    | the IEC port is accessed                    |
| D2  | ST0    | parallel control bit 6 = 1                  |
| D3  | ST1    | parallel control bit 7 = 1                  |
| D5  | PARINT | the IRQ line jumpered on J5 is low          |

## Keyboard controller chip

U11 must be an 8042 compatible controller with PS/2 mouse support. It is clocked at 8 MHz by U10.

| Chip                         | Status                     |
|------------------------------|----------------------------|
| VIA VT82C42N                 | known to work              |
| Holtek HT6542B               | likely to work, untested   |
| Western Digital 83C42        | likely to work, untested   |
| SMSC KBD42W11                | likely to work, untested   |
| Intel 8042 and PC/AT era clones | **don't work**          |

## Known issues (v1.1)

* The parallel port interrupt isn't connected (see [Interrupts](#interrupts)).
* The parallel and IEC output latches aren't reset at power-on (see [Start-up](#start-up)).
* AEN isn't used in the address decode, so ISA DMA cycles can select the card if the low address
  bits match its block.

## BOM

Qty|Reference(s)|Value|Notes
---|------------|-----|-----
16|C1-C16|0.1uF|bypass
4|C17-C20|10uF|electrolytic
9|C21-C29|2.2nF|parallel port line filters
6|D1-D6|LED|5 mm
2|J2, J5|Pin header 2x6|IRQ select, with one jumper each
2|J3, J4|6-pin mini-DIN (PS/2)|mouse, keyboard
1|J7|6-pin DIN|IEC port
1|P1|Pin header 2x13|parallel port, IDC to DB25 female cable
9|R1-R9|27 ohm|
3|R10-R12|1K ohm|IEC pull-ups
1|RN1|470 ohm, bussed, 9 pin, 8 resistor|LEDs
3|RN2, RN3, RN4|4.7K ohm, bussed, 9 pin, 8 resistor|pull-ups
1|SW1|5 position DIP switch|I/O base address
1|U1|74LS08|
2|U2, U4|74LS32|
1|U3|7406|must be open collector
2|U5, U12|74LS06|must be open collector
1|U6|74LS04|
1|U7|74LS688|
2|U8, U9|74LS138|
1|U10|8 MHz oscillator|full can, DIP14
1|U11|VT82C42N|see [Keyboard controller chip](#keyboard-controller-chip)
3|U13, U14, U19|74LS374|
4|U15, U16, U17, U20|74LS244|
