# ISA Sound Card

An 8-bit ISA card with an AY-3-8910 programmable sound generator (a YM2149 also fits) and two
Atari-style joystick ports. The sound chip has three square-wave tone channels, a noise generator
and an envelope generator. It isn't on the ISA bus directly: the host talks to it through an 8255
parallel interface in I/O space.

* `SOUND.kicad_pro` and the `.kicad_sch` / `.kicad_pcb` files - KiCad project (current board
  revision V0.96)
* `schematicv0.96.pdf`, `PCBV0.96.pdf` - schematic and board printouts
* `gerberV0.96.zip` - Gerbers for the current revision

The full programming details are in the **[Programmer's Reference](PROGRAMMERS_REFERENCE.md)**.

## I/O address

The card answers to a 16 byte block of ISA I/O space, chosen with DIP switch SW2. Switch 1 compares
address line A9, switch 2 compares A8, and so on through switch 6 for A4. A switch that is **ON**
matches a **0** and a switch that is **OFF** matches a **1**. For example, switches 1 and 2 OFF and
3-6 ON puts the card at `$300`-`$30F`.

All port addresses below are offsets from the base.

## I/O map

| Offset | Register       | Connected to                                         |
|--------|----------------|------------------------------------------------------|
| 0      | 8255 port A    | Nothing - free                                       |
| 1      | 8255 port B    | Sound chip data/address bus                          |
| 2      | 8255 port C    | Bit 2 BDIR, bit 3 BC1, bit 4 BC2 (sound chip control) |
| 3      | 8255 control   | Mode word                                            |

A2 and A3 aren't decoded, so offsets 4-15 repeat offsets 0-3.

## Programming the sound chip

Initialize the 8255 first: write `$80` (mode 0, all ports outputs) to offset 3, then `$10` (idle)
to offset 2.

**Write a register:**

| Step | Write to | Value          |
|------|----------|----------------|
| 1    | offset 1 | register 0-15  |
| 2    | offset 2 | `$1C` (latch address) |
| 3    | offset 2 | `$10` (idle)   |
| 4    | offset 1 | data           |
| 5    | offset 2 | `$14` (write)  |
| 6    | offset 2 | `$10` (idle)   |

**Read a register:** latch the register number as in steps 1-3, then write `$82` to offset 3 (port
B becomes an input), write `$18` (read) to offset 2, read offset 1, write `$10` to offset 2, write
`$80` to offset 3 and `$10` to offset 2.

Never write `$18` to port C while port B is an output, or the 8255 and the sound chip both drive the
data bus.

## Sound chip registers

| Reg         | Function                                                     |
|-------------|--------------------------------------------------------------|
| `$00`-`$01` | Channel A tone period (12 bits, low byte first)              |
| `$02`-`$03` | Channel B tone period                                        |
| `$04`-`$05` | Channel C tone period                                        |
| `$06`       | Noise period (1-31)                                          |
| `$07`       | Mixer: bits 0-2 tone A/B/C, bits 3-5 noise A/B/C, 0 = on. **Keep bits 6 and 7 at 0** |
| `$08`-`$0A` | Channel A/B/C volume 0-15, bit 4 = follow the envelope       |
| `$0B`-`$0C` | Envelope period (16 bits, low byte first)                    |
| `$0D`       | Envelope shape; writing it restarts the envelope             |
| `$0E`       | Joystick 1                                                   |
| `$0F`       | Joystick 2                                                   |

The sound chip is clocked from the ISA bus clock (CLK, pin B20), so pitch depends on the host:

```
tone frequency = bus clock / (16 x tone period)
```

At 4.77 MHz, A4 (440 Hz) is period 678. At 8 MHz it is 1136.

## Joysticks

Two DB9 connectors for Atari-style digital joysticks. Read them as sound chip registers `$0E`
(joystick 1) and `$0F` (joystick 2). A pressed switch reads **0**.

| Bit | 0  | 1    | 2    | 3     | 4      | 5      |
|-----|----|------|------|-------|--------|--------|
| Switch | Up | Down | Left | Right | Fire A | Fire B |
| DB9 pin | 1 | 2  | 3    | 4     | 6      | 9      |

Pin 7 is +5 V and pin 8 is ground.

## Audio output

Stereo 3.5 mm jack J8. Channel A plays on the right, channel C on the left and channel B on both.

| Part        | Purpose                        |
|-------------|--------------------------------|
| P2 pins 1-2 | Ties channel C to channel B    |
| P2 pins 3-4 | Ties channel A to channel B    |
| RV1         | Right output level             |
| RV2         | Left output level              |

With both P2 jumpers on, both sides carry the same mono mix.

## Notes

* The IRQ jumper block J2 has no interrupt source in this revision. Leave it unjumpered.
* AEN isn't used in the address decode, so pick a base address no DMA device uses.
