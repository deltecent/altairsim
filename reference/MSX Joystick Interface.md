# MSX joystick interface — two joysticks on the I/O ports of an AY-3-8910

Source: [MSX Joystick Interface.png](#), [MSX Joystick Interface KZ80-YM2149.pdf](#)

The MSX home computers read two joysticks through the two I/O ports of their AY-3-8910 (PSG). The
same circuit can be built on a small add-on board and connected to P2 of the
[EDA Color Video and Sound Generator](EDA_Video_Sound.md). EDA did not make this add-on. The
registers of the PSG are in
[AY-3-8910 Programmable Sound Generator](AY-3-8910%20Programmable%20Sound%20Generator.md).

**Emulated as the `joystick1` and `joystick2` properties of `edacvs`** (`docs/boards/eda-cvs.md`).

| Short name | Source | Used for |
|---|---|---|
| **[S]** | One page of an MSX schematic, a picture of 1022 × 882 pixels. ⚠ It does not name the machine. | The circuit |
| **[H]** | *MSX2 Technical Handbook*, chapter 5, sections 5.1 to 5.3 (`konamiman.github.io/MSX2-Technical-Handbook`) | The registers, pin 8 |
| **[R]** | *The MSX Red Book*, chapter 3 | The registers, the stick select |
| **[F]** | FRS' MSX Page, *JoyMega* (`frs.badcoffee.info/hardware/joymega-en.html`) | The registers, the connector |
| **[K]** | *KZ80 Series YM2149 (AY-3-8910) Board*, rev. 2, KUNI-NET, 2021-03-22, one page. A modern board, not an MSX and not a period source. | A second reading of the circuit |
| **[O]** | openMSX source, `src/sound/MSXPSG.cc` and `src/input/MSXJoystick.cc`. An emulator, not a period source. | A second reading of port B and pin 8 |

---

## 1. Connector

Each joystick has a 9-pin connector. [F] and [S] agree.

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 1 | Up | 6 | Trigger A |
| 2 | Down | 7 | Trigger B |
| 3 | Left | 8 | Output from the computer |
| 4 | Right | 9 | Ground |
| 5 | +5 V | | |

**Pin 8 is the common of the six switches** ([H] Figure 5.23). A program sends 0 to pin 8, then reads the
switches ([H] 5.2). A closed switch connects its pin to pin 8, and the pin reads 0. While pin 8 is 1, a
closed switch changes nothing and all six lines read 1. [O] does the same.

## 2. Registers

A program must make port A an input and port B an output. Register 7 is `10xxxxxx` ([R], [H]).

**Register 14 (`0EH`), port A, input.** 0 = pressed. It reads the stick that register 15 selects.

| Bit | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|---|---|---|---|---|---|---|---|---|
| Signal | Cassette input | Keyboard type, or ground | Trigger B | Trigger A | Right | Left | Down | Up |

**Register 15 (`0FH`), port B, output.**

| Bit | Signal |
|---|---|
| 0 | Pin 6 of joystick 1 |
| 1 | Pin 7 of joystick 1 |
| 2 | Pin 6 of joystick 2 |
| 3 | Pin 7 of joystick 2 |
| 4 | Pin 8 of joystick 1 |
| 5 | Pin 8 of joystick 2 |
| 6 | Joystick select: 0 = joystick 1, 1 = joystick 2 |
| 7 | Kana lamp of the MSX. Not part of the joystick circuit |

Keep bits 0 to 3 at 1. A 0 holds that trigger line low, and the trigger reads as pressed.

| To read | Send to register 15 |
|---|---|
| Joystick 1 | `2FH` (select 0, pin 8 of joystick 1 at 0) |
| Joystick 2 | `5FH` (select 1, pin 8 of joystick 2 at 0) |

These two values are worked out from the table. No source prints them.

## 3. The circuit ([S])

- **Two 74LS157 multiplexers** (IC33, IC28) connect one joystick at a time to IOA0–IOA5. IOB6 drives
  the select input of both. The enable inputs are at ground.
- **Four gates of a 7407** (IC37, open collector) connect IOB0–IOB3 to pins 6 and 7 of the two
  joysticks. A gate can only pull its line low. The trigger line is therefore the AND of the switch and
  the port B bit.
- **IOB4 and IOB5** go directly to pin 8 of joystick 1 and joystick 2.
- **A 10 kΩ resistor to +5 V** is on each of pins 1, 2, 3, 4, 6 and 7. Pin 8 has none.
- **IOA6** is at ground, and **IOA7** goes to another part of the machine. IOB7 is not connected on this page.

| Joystick pin | Multiplexer | PSG pin |
|---|---|---|
| 1, 2, 3, 4 | IC33, channels 1 to 4 | IOA0, IOA1, IOA2, IOA3 |
| 6, 7 | IC28, channels 1 and 2 | IOA4, IOA5 |

Input A of each multiplexer channel is joystick 1, and input B is joystick 2.

[K] is the same circuit on a YM2149, with two 74HC157s and 10 kΩ pull-ups. IOB6 selects the joystick, 0 for
joystick 1. IOB4 and IOB5 go to pin 8, and the switches reach IOA0–IOA5 in the same order. **[K] has no gates on
the trigger lines**: IOB0–IOB3 are not connected, so register 15 cannot hold a trigger at 0. IOA6 is not
connected, and IOA7 is a cassette input.

## 4. On P2 of the EDA board

The P2 pins are from [EDA Color Video and Sound Generator](EDA_Video_Sound.md), section 12. Both ports need
the wire jumpers of its section 11. With a 74LS04 in U28 and U29, port A cannot be an input.

| PSG pin | P2 pin | Use | PSG pin | P2 pin | Use |
|---|---|---|---|---|---|
| IOA0 | 23 | Up | IOB0 | 3 | Trigger A of joystick 1, output |
| IOA1 | 10 | Down | IOB1 | 5 | Trigger B of joystick 1, output |
| IOA2 | 9 | Left | IOB2 | 17 | Trigger A of joystick 2, output |
| IOA3 | 24 | Right | IOB3 | 19 | Trigger B of joystick 2, output |
| IOA4 | 11 | Trigger A | IOB4 | 21 | Pin 8 of joystick 1 |
| IOA5 | 22 | Trigger B | IOB5 | 18 | Pin 8 of joystick 2 |
| IOA6 | 7 | Not used | IOB6 | 6 | Joystick select |
| IOA7 | 20 | Not used | IOB7 | 8 | Not used |

P2 pin 2 gives +5 V, 100 mA maximum, and pin 13 is the digital ground.

## Quirks worth carrying

- **After a reset, the circuit selects joystick 2.** Both ports are inputs then, and the pull-up resistors
  of the PSG hold IOB6 at 1. Pin 8 is also 1, so no switch can be read. This is a conclusion from the
  circuit and the PSG data sheet.
- **A write to register 7 for the sound also sets the port directions.** A program that writes the mixer
  must keep bit 7 at 1 and bit 6 at 0, or the joystick stops working.
- ⚠ **Pin 8 and an Atari joystick.** The Atari type uses pin 8 as its ground. It works only while pin 8 is 0.
- ⚠ **The trigger lines in openMSX.** Its source has the AND of section 3, and leaves it out because it
  breaks a test program for another device. [S] shows the open-collector gates, so this file keeps the AND.
- ⚠ **Bits 0 to 3 of register 15.** [H] calls them unused (Figure 5.22). [S], [F] and [O] connect them to
  pins 6 and 7, and [R] says to keep them at 1.
- ⚠ **Bits 4 and 5 of register 15.** [R] calls them the pulse outputs for paddles. They are the same pin 8
  outputs: a paddle is started with a pulse on pin 8 ([H] 5.3).
- ⚠ **The cassette input.** One sentence in [H] (section 2.2) puts it on register 15. Its own program reads
  register 14, and [R] agrees with the program.
- ⚠ **Bit 6 of register 14.** [R] says that Japanese machines use it for the keyboard type. [S] connects it to
  ground. An add-on board has no use for bits 6 and 7. If they are not connected, they read 1.
