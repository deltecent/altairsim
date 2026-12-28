# EDA Color Video & Sound Generator

**Status:** done. The four ports, all video modes, the sprites, the interrupt, the wait state and
the sound are modeled. An MSX joystick adapter can be on connector P2. The external video input is
not modeled (see [Limitations](#limitations-and-deliberate-departures)).

## The real hardware

Electronic Design Associates (EDA) of Houston, Texas, sold this S-100 board in 1980. It has two
chips that do the work:

- **U13**, a Texas Instruments TMS9918 or TMS9918A Video Display Processor (VDP), with 16 KB of
  RAM of its own (U1-U8).
- **U20**, a General Instrument AY-3-8910 Programmable Sound Generator (PSG).

The parts that matter to a program:

- **U11 and U12** are the address switch and its comparator. They compare A7-A2 for an `IN` or an
  `OUT`. The board decodes no memory.
- **A1** selects the chip: 1 the VDP, 0 the PSG.
- **J4** connects the VDP's interrupt, through the buffer U30, to one of VI0-VI7. The typical setup
  leaves it open.
- **J5 and J6** add one wait state to each access.
- **U15** divides the VDP's color clock by two, which gives the PSG 1.789772 MHz.
- **U23**, an LM386, amplifies the sum of the three sound channels. It drives an 8 ohm speaker through
  C33 and C34, two 250 µF capacitors in parallel.
- **NPOC** is the only reset source. RESET does not reach the board.
- **P2** has the two I/O ports of the PSG. The jumpers at U24 and U27-U29 set their directions.

**The MSX joystick adapter is not an EDA product.** The EDA manual names joysticks as a use of P2, and
gives no circuit. The adapter is the joystick circuit of the MSX computers, which have the same sound
chip. A small add-on board can hold it. It is off by default.

## Sources

| Source | Path | Authority |
|---|---|---|
| EDA *Color Video and Sound Generator User's Manual*, 11/80 | `reference/EDA_Video_Sound.md` | The ports, the jumpers, the clocks, the reset, the driver examples, the parts. |
| EDA schematic, PN 1002, 2 pages, 9-1-80 | `reference/EDA_Video_Sound.md`, section 15 | The select logic, the reset, the interrupt buffer, the bus pins, the sound path. |
| `TONE.ASM` and `KAL.ASM`, two 8080 programs for the board | `reference/EDA_Video_Sound.md`, section 16 | Programs to run that were not written for this project. They name no author and no date. |
| TI *TMS9918A/TMS9928A/TMS9929A Video Display Processors*, 1982, and the TI papers named in that file | `reference/TMS9918A Video Display Processor.md` | The video chip. |
| GI *AY-3-8910* data sheet and data manual | `reference/AY-3-8910 Programmable Sound Generator.md` | The sound chip. |
| A page of an MSX schematic, and the MSX books named in that file | `reference/MSX Joystick Interface.md` | The joystick adapter. |

**Where the sources disagree.**

- The EDA manual divides the color clock by 60192 for the interrupt, which is 264 lines. TI gives
  262 lines, 59.92 Hz. TI wins, because it made the chip.
- The EDA manual names both the 9918 and the 9918A. The parts list says 9918A, so that is the
  default. The `vdp` property selects the other one.
- The J4 table prints VI0-VI7 as bus pins 3 to 10. The schematic shows pins 4 to 11, which is
  correct. The model uses the signal names.
- The EDA manual says that U31 buffers the interrupt. The schematic shows U30.
- openMSX leaves out the AND of port B and the triggers, because it breaks a test program for another
  device. The schematic shows open-collector gates there, so the model has the AND.

## Register reference

The default `BASE` is `80`.

| Addr | OUT (write) | IN (read) |
|---|---|---|
| `BASE+0` | Latch the PSG register number. Bits 7-4 must be 0, or the PSG ignores later accesses. | The selected PSG register |
| `BASE+1` | The selected PSG register | Undefined in the manual. `FF` here |
| `BASE+2` | Video RAM data, then address + 1 | Video RAM data, then address + 1 |
| `BASE+3` | Two setup bytes: a VDP register, or a video RAM address | The VDP status. The read clears it |

The second setup byte gives the operation: `80` + register number, `40` + high address byte to
write, or the high address byte alone to read. The registers of each chip are in its reference file.

The manual asks for 3 µs between two VDP accesses, and 8 µs without VDP activity before a video RAM
access. See [Limitations](#limitations-and-deliberate-departures).

## How it is simulated

- **Decode.** `decodes()` claims `IoRead` and `IoWrite` for `BASE` to `BASE+3`.
- **The chips.** `Tms9918` (`src/chips/tms9918.{h,cpp}`) and `Ay38910`
  (`src/chips/ay38910.{h,cpp}`) are the chips at their pins (`DESIGN.md` §7.8). Neither knows of
  S-100.
- **The frame.** The VDP has its own crystal, so frames keep real time. The board works out the
  frame number from the bus's `BusClock`. It looks at the number before each VDP access and in
  `pump()`, and calls `verticalBlank()` when a frame has ended. No other event can change the VDP
  between two accesses, so the sprite flags are the same as at the moment itself.
- **The interrupt.** The line is a level: the VDP's frame flag AND its interrupt enable. A
  `Clock` deadline at the end of the frame is queued only while the interrupt is enabled, J4 is
  fitted and the flag is 0. At all other times nothing is queued, so a `HLT` can stop the machine.
- **The picture.** `pump()` draws when a register or the video RAM has changed and the host wants
  a frame. The surface is `Indexed8`, 284 × 243 pixels, with the border.
- **The sound.** A write to a PSG register is queued with its T-state. `pump()` renders the chip
  up to now, applies a high-pass filter at 40 Hz, then the volume. The rules for when a slice is
  played are the same as for the `Speaker` (`planSlice()` in `src/host/speaker.h`).
- **The joysticks.** `drivePortA()` works out the pins of port A from port B and the switches:

  | Port B | Effect |
  |---|---|
  | IOB6 | 0 selects joystick 1, 1 selects joystick 2 |
  | IOB4, IOB5 | Pin 8 of joystick 1, joystick 2. While it is 1, no switch of that stick can be read |
  | IOB0, IOB1 | A 0 holds trigger A or B of joystick 1 at 0 |
  | IOB2, IOB3 | The same for joystick 2 |

  Port A has up, down, left, right, trigger A and trigger B in bits 0 to 5. A 0 is a closed switch. Bits
  6 and 7 are not connected and read 1. The board calls `drivePortA()` after each PSG write, so a program
  can select a stick and read it in one time slice.
- **The host's sticks.** `pump()` polls the injected `Joystick` service, and only when a stick is not
  `none`. A bus cycle never polls. A direction is on past half of full deflection (`kStickOn`). Trigger A
  is host button 1 and trigger B is host button 2. The code that reads the setting is in
  `src/host/joystick_strap.{h,cpp}`, and the D+7A uses it too.
- **`properties()`:** `port` (a multiple of 4), `vdp` (`9918a` or `9918`), `interrupt` (`none`, or
  `vi0` to `vi7`), `wait`, `joystick1` and `joystick2` (`none`, `auto`, `keyboard` or a device number),
  `volume` and `width`.
- **No DMA.**

### Reset

- `Reset::PowerOn` (POC): both chips are new. The picture is blank, the interrupt is off, the
  sound is off, and the video RAM is 0.
- `Reset::Bus` (RESET): no effect.

### Snapshots

Both chips are saved, with the video RAM. The straps are configuration. The position in the frame
is real time and is not saved. The switches of the joysticks belong to the host and are not saved.

## Quirks reproduced

| Quirk | If you get it wrong |
|---|---|
| A status read between the two setup bytes starts the pair again. | A program with an interrupt routine that reads the status works here and fails on the real board. |
| The VDP reads one byte ahead. | The first `IN` after a new address gives the wrong byte. |
| The frame flag is set with the interrupt off. | A program that polls the status waits for ever. |
| A line shows four sprites. The fifth is hidden and sets a flag. | A game shows sprites that the real chip hides, or never sees the flag. |
| `D0` as a vertical position ends the sprite list. | Old data in the sprite table shows on the screen. |
| After a reset, port B is an input and reads `FF`. The adapter then selects joystick 2, with its pin 8 high. | A program that does not set port B up reads a stick here, and nothing on the real board. |
| The PSG is read at `BASE+0`, not `BASE+1`. | A program that reads back the mixer gets `FF`. |
| A sound channel with tone and noise both off is a steady level. | A program that plays samples through the volume register is silent. |

## Limitations and deliberate departures

- **No change in the middle of a frame.** The picture is drawn from the registers and the video
  RAM at one moment. A program that changes a register partway down the screen gets one setting for
  the whole picture.
- **No access is too fast.** The real VDP can lose a byte when a program breaks the 3 µs or 8 µs
  rule. The model never does. TI does not say what the chip does.
- **No external video.** The bit is stored, and there is no input.
- **The joystick adapter is the only device for P2.** With `none` for both sticks, P2 is empty. The two PSG
  ports then read `FF` as inputs, from the pull-ups, and outputs go nowhere. With one stick set, the adapter
  is there for both connectors.
- **The direction jumpers of P2 are not modeled.** Port A is always wired as an input, and port B
  as an output.
- **No paddles.** The adapter does not time the pulse on pin 8 that an MSX paddle uses.
- **Half of full deflection is our choice.** An MSX stick has switches, and a gamepad has a range.
- **J1 is always in the 16K position.**
- **The 9918 ignores the Graphics II bit ⚠.** No source says what the original chip does with it.
- **Four points of the PSG are assumptions ⚠,** because GI does not give them. They are the noise
  circuit, the mixer logic, the value of unused bits and the restart of the envelope. The chip's
  header lists them.
- **The filter is for an 8 ohm speaker.** The corner is 40 Hz, from 500 µF and 8 ohms. A different
  load on the sound output has a different corner.
- **The colors are calculated** from TI's table of levels. A real television shows other colors.
- **Sound needs a crystal.** At `clock_hz = 0` the picture, the frame rate and the interrupt work,
  and nothing is played.

## Verification

- `tests/test_tms9918.cpp` (suite `tms9918`) and `tests/test_ay38910.cpp` (suite `ay38910`): the
  two chips, against their reference files.
- `tests/test_eda_cvs.cpp` (suite `edacvs`): the decode, the driver examples of the manual on an
  8080, the frame rate at 2 MHz, 4 MHz and flat out, the interrupt, `HLT`, the wait state, reset,
  snapshots, a 440 Hz tone and the filter. A stub stick tests each direction and trigger, the select, pin
  8, the trigger gates, the threshold, and that `none` never polls.
- By hand, with 8080 programs written for the purpose: the light blue and dark yellow screens of
  the manual's checkout, a screen for each mode, sprites, a rising tone and a chord. A second program
  takes the interrupt through the 88-VI at VI2. It counts 300 interrupts in 5.007 s, at 2 MHz and
  flat out.
- **No real joystick or gamepad has been tested with this board.**
- **Two programs that came with the schematic**, `TONE` and `KAL`, run unchanged at 2 MHz. `TONE` counts
  register 0 of the PSG from `FF` to 0 and starts again. Its tone rises from 220 Hz to about 430 Hz in 3
  seconds. `KAL` draws a Multicolor pattern with four mirrored quarters. A key changes the pattern, and `Q`
  stops the program. `KAL` calls the CP/M BIOS of its own computer, so the test machine has three console
  routines at `E606`, `E609` and `E60C`.

## References

- `docs/sources.md`, for where each manual came from
- `docs/boards/paia-ss100.md`, for another board with a sound chip
