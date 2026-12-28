# General Instrument AY-3-8910 — Programmable Sound Generator

Source: [AY-3-8910 Programmable Sound Generator.pdf](#)

General Instrument, *AY-3-8910 / AY-3-8912 / AY-3-8913 Programmable Sound Generator* data sheet,
printed pages 5-18 to 5-25 of a GI catalog, 8 PDF pages, no date on the scan. The Programmable Sound
Generator (PSG) has three square-wave tone generators, one noise generator, one envelope generator,
three analog outputs and two 8-bit I/O ports. A processor sets 16 registers, and the chip then plays
without more help. This file covers the AY-3-8910. It omits the pinouts of the other two parts.

**Emulated** as the chip on the `edacvs` board. The
[EDA Color Video and Sound Generator](EDA_Video_Sound.md) uses it.

Other sources, named where a fact comes from them:

| Name here | Source |
|---|---|
| **Data sheet** | The 8 pages above. Page numbers without a name are its printed ones |
| **Data manual** | GI, *AY-3-8910/8912 Programmable Sound Generator Data Manual*, 62 PDF pages. Chapter 3 describes the registers. Section 4.9 is an S-100 interface with 8080 routines |
| **S-100 reprint** | The data manual again, 55 PDF pages with a text layer, from a seller that the PDF does not name. It leaves out pp. 3-4, 30, 31 and 60-64. A note at the front recommends 1 MHz, the 2 MHz clock of the S-100 bus divided by 2, for lower noise. It adds nothing on the open questions below |
| **SuperSprite** | Synetix, *SuperSprite Owner's Manual*, an Apple II board with an AY-3-8912. Used as a second reading of the register order |

⚠ **Register numbers are octal in the GI papers.** GI writes R0 to R7, then **R10 to R17**. This file
gives the number that a program sends, in hexadecimal, with GI's name beside it.

---

## 1. Quick reference for emulation

| Item | Value |
|------|-------|
| Host interface | Latch a register number, then read or write that register |
| Registers | 16, all readable and writable |
| Clock input | 1 to 2 MHz for the AY-3-8910 (p. 5-23) |
| Tone | Clock ÷ 16 ÷ a 12-bit period, for each of three channels |
| Noise | Clock ÷ 16 ÷ a 5-bit period, one generator for all channels |
| Envelope | Clock ÷ 256 ÷ a 16-bit period, one generator for all channels |
| Amplitude | 16 levels, 3 dB apart, level 0 is silent |
| Reset | Sets all registers to 0 |
| Interrupt | None |

## 2. Register map (p. 5-20)

| Number | GI name | Bits used | Function |
|---|---|---|---|
| `00H` | R0 | 7–0 | Channel A tone period, fine (low 8 bits) |
| `01H` | R1 | 3–0 | Channel A tone period, coarse (high 4 bits) |
| `02H` | R2 | 7–0 | Channel B tone period, fine |
| `03H` | R3 | 3–0 | Channel B tone period, coarse |
| `04H` | R4 | 7–0 | Channel C tone period, fine |
| `05H` | R5 | 3–0 | Channel C tone period, coarse |
| `06H` | R6 | 4–0 | Noise period |
| `07H` | R7 | 7–0 | Mixer and I/O port direction |
| `08H` | R10 | 4–0 | Channel A amplitude |
| `09H` | R11 | 4–0 | Channel B amplitude |
| `0AH` | R12 | 4–0 | Channel C amplitude |
| `0BH` | R13 | 7–0 | Envelope period, fine (low 8 bits) |
| `0CH` | R14 | 7–0 | Envelope period, coarse (high 8 bits) |
| `0DH` | R15 | 3–0 | Envelope shape |
| `0EH` | R16 | 7–0 | I/O port A data |
| `0FH` | R17 | 7–0 | I/O port B data |

The unused bits are marked "not used". ⚠ No source here says what they return on a read.

## 3. Register access (pp. 5-18, 5-19)

Three signals choose the bus function. The data sheet lists all eight codes:

| BDIR | BC2 | BC1 | Function |
|---|---|---|---|
| 0 | 0 | 0 | Inactive |
| 0 | 0 | 1 | Latch address |
| 0 | 1 | 0 | Inactive |
| 0 | 1 | 1 | Read from PSG |
| 1 | 0 | 0 | Latch address |
| 1 | 0 | 1 | Inactive |
| 1 | 1 | 0 | Write to PSG |
| 1 | 1 | 1 | Latch address |

- With BC2 tied high, BDIR and BC1 give the four functions that a processor needs.
- A latched register number stays valid until the next latch. Repeated reads and writes go to the
  same register.
- **The number does not increment.**

**The high four bits of the number are a chip select.** The low four bits choose the register. The
high four bits must be `0000`, unless GI made the part with another code. The pins A8 and A9 must
also be at their active levels, and the chip pulls them there when they are not connected. When the
high bits are wrong, the data buffers go to high impedance. A program that latches `1BH` therefore
does not select register `0BH`.

The data manual (p. 7) says that "a valid high order address latches the register address". It also
says that wrong high bits force the data buffers to high impedance. After a latch with wrong high
bits, reads and writes do not reach the chip until the next valid latch.

## 4. Tone generators (p. 5-21)

    tone frequency = clock / (16 × TP)        TP = coarse × 256 + fine, 12 bits

| | Frequency at 1.789772 MHz |
|---|---|
| TP = 1 | 111861 Hz |
| TP = 4095 | 27.3 Hz |

The output is a square wave. SuperSprite prints the same formula, with 440 Hz as its example.

## 5. Noise generator (pp. 5-19, 5-21)

    noise clock = clock / (16 × NP)           NP = R6 bits 4–0

At 1.789772 MHz the noise clock is 111861 Hz for NP = 1 and 3608 Hz for NP = 31.

GI describes the output as a "frequency modulated pseudo random pulse width square wave". ⚠ **No
source here gives the circuit**: not the length of the shift register, its feedback bits or its
state after reset.

## 6. Mixer and port direction, `07H` (p. 5-21)

| Bit | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|---|---|---|---|---|---|---|---|---|
| Function | Port B | Port A | Noise C | Noise B | Noise A | Tone C | Tone B | Tone A |
| 0 | input | input | on | on | on | on | on | on |
| 1 | output | output | off | off | off | off | off | off |

**The enables are active low.** GI prints a bar over "Input Enable", "Noise Enable" and "Tone
Enable". SuperSprite agrees: its value 0 enables tone on A, B and C, and 7 enables none.

**A channel with tone and noise both off is not silent.** Figure 3 (p. 5-22) shows the output with
"noise and tones are disabled", and the output follows the envelope level. The channel gives a
steady level that its amplitude register sets. To silence a channel, set its amplitude to 0.

⚠ Both GI papers say that the mixer combines tone and noise. Neither gives the logic.

## 7. Amplitude, `08H` to `0AH` (pp. 5-21, 5-22)

| Bits | Name | Function |
|---|---|---|
| 4 | M | 0 = the level is bits 3–0. 1 = the level is the envelope output, E3–E0 |
| 3–0 | L3–L0 | Fixed level |

**The D/A steps are logarithmic, with a full scale of 1 V.** Figure 3 draws the 16 levels and prints
a value for the top one only. The heights below were measured on the figure at 600 dpi. They fit one
rule: **each level is the next higher level divided by √2** (3 dB), and level 0 is zero.

| Level | Measured | Rule | Level | Measured | Rule |
|---|---|---|---|---|---|
| 15 | 1.000 | 1.000 | 7 | 0.062 | 0.0625 |
| 14 | 0.702 | 0.707 | 6 | 0.043 | 0.044 |
| 13 | 0.502 | 0.500 | 5 | 0.031 | 0.031 |
| 12 | 0.352 | 0.354 | 4 | 0.021 | 0.022 |
| 11 | 0.251 | 0.250 | 3 | 0.015 | 0.016 |
| 10 | 0.175 | 0.177 | 2 | too small | 0.011 |
| 9 | 0.124 | 0.125 | 1 | too small | 0.0078 |
| 8 | 0.087 | 0.088 | 0 | 0 | 0 |

The rule is a conclusion from the drawing. GI does not print it in these pages.

## 8. Envelope generator (pp. 5-21, 5-22)

    envelope frequency = clock / (256 × EP)   EP = R14 × 256 + R13, 16 bits
    one step           = 16 × EP clocks       16 steps in one cycle

At 1.789772 MHz one cycle takes 143 µs for EP = 1 and 9.37 s for EP = 65535.

**Shape, `0DH`.** "Cycle" below is one envelope period, 16 steps.

| Bit | Name |
|---|---|
| 3 | Continue |
| 2 | Attack |
| 1 | Alternate |
| 0 | Hold |

| Value | First cycle | After the first cycle |
|---|---|---|
| `0`–`3` | 15 down to 0 | stays at 0 |
| `4`–`7` | 0 up to 15 | stays at 0 |
| `8` | 15 down to 0 | repeats 15 down to 0 |
| `9` | 15 down to 0 | stays at 0 |
| `A` | 15 down to 0 | up, then down, and repeats |
| `B` | 15 down to 0 | stays at **15** |
| `C` | 0 up to 15 | repeats 0 up to 15 |
| `D` | 0 up to 15 | stays at 15 |
| `E` | 0 up to 15 | down, then up, and repeats |
| `F` | 0 up to 15 | stays at **0** |

In shapes `A` and `E`, the level at each turn lasts for two steps. Figure 2 draws `0 0` at the bottom.

⚠ Neither GI paper says that a write to `0DH` starts the envelope again. The gunshot and explosion
examples (data manual p. 54) use a one-cycle shape, and they do not show how to play the sound twice.

## 9. I/O ports (pp. 5-19, 5-22)

- `0EH` is port A (pins IOA7–IOA0) and `0FH` is port B (IOB7–IOB0). Bits 6 and 7 of `07H` set their
  directions.
- Each pin has a pull-up resistor in the chip. **An input with nothing connected reads 1.**
- Port transfers have no effect on the sound.

The data manual (p. 28) adds these rules:

- To send data, a program sets the direction first and then writes the port register.
- In output mode, the data stays on the pins until a new write, a reset, or a change to input mode.
- In input mode, the port register follows the pins. A value written earlier is therefore lost.

## 10. Reset (p. 5-19)

A low level on `RESET` sets all registers to 0. By the tables above, the state after reset is:

- all three amplitudes are 0, and the chip is silent
- all tones and noise are enabled in the mixer
- both I/O ports are inputs
- all periods are 0

## 11. Bus timing for the AY-3-8910 (p. 5-23)

| Item | Minimum | Maximum |
|---|---|---|
| Address setup | 400 ns | |
| Address hold | 100 ns | |
| Write data pulse | 500 ns | 10 µs |
| Write data setup | 50 ns | |
| Write data hold | 100 ns | |
| Read access | | 500 ns |
| Reset pulse | 500 ns | |

The AY-3-8913 has different limits, on p. 5-24.

## Quirks worth carrying

- ⚠ **Octal register names.** R10 is register `08H`, and R17 is register `0FH`.
- ⚠ **The envelope text can be read two ways.** The text divides the clock by 256 and by EP, then says
  that the generator "further counts down the envelope frequency by 16". Read literally, one cycle
  would take 4096 × EP clocks. Figures 1, 2 and 3 settle it: they mark one cycle of 16 steps as EP,
  the envelope period, and as 1/f<sub>E</sub>. One cycle takes 256 × EP clocks.
- ⚠ **A period of 0 is not described directly**, for tone, noise or envelope. All periods are 0 after
  reset. The data manual (pp. 18, 20, 24) says that the lowest period value is 1, "divide by 1". For
  tone, it gives the design of the period counter as the reason. The natural reading is that 0 acts
  as 1.
- ⚠ **The explosion example reads a noise period of 0 the other way** (data manual p. 54, Figure 29).
  It prints 000 for R6, and says "Set Noise period to max. value". Page 20 gives 1 as the lowest
  period, and the maximum is 37 octal (31). This file follows page 20, so 0 acts as 1, the minimum.
  No source here settles the conflict. A program that needs the deepest noise must write 37 octal.
- ⚠ **The block diagram swaps the port pins** (p. 5-20). It draws IOB7–IOB0 below port A and IOA7–IOA0
  below port B. The text, the pin list and the register table agree that port A is IOA.
- **Tone off and noise off is a steady level, not silence** (section 6).
- **Shapes `B` and `F` end at the level where their first cycle began**, not where it ended.
- ⚠ **SuperSprite calls register `0EH` a "filter number"** and says that the mixer register controls
  filtering. That board connects filters to the I/O port. The PSG has no filter.

### Still open

The data sheet and the complete data manual do not answer these questions. The last column is what the
simulated chip does. ⚠ **Each one is an assumption**, not a fact from GI.

| Question | Section | Assumption |
|---|---|---|
| Noise circuit | 5 | A 17-bit shift register. Bit 0 XOR bit 3 goes in at the top, the output is bit 0, and the register starts at 1 |
| Mixer logic when tone and noise are both on | 6 | The channel is high when both are high. A source that is off counts as high |
| Unused bits on a read | 2 | They read 0 |
| Write to `0DH` | 8 | Every write starts the envelope again, also with the same value |
| Period of 0 | Quirks | It acts as 1. Figure 29 of the data manual reads noise period 0 as the maximum |
| New period while a count is in progress | 4, 5, 8 | It takes effect at once. A count that has already passed the new period ends on the next tick |
| Register number after a reset | 10 | Register `00H` is selected |
