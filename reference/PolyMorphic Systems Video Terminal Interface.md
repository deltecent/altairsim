# PolyMorphic Systems Video Terminal Interface (VTI) — the video and keyboard board of the POLY 88 and System 88

Sources, all from deramp.com:

- [Video_Terminal_Interface_Theory_of_Operation.pdf](#): *Video Operation*, part 810115 Revision F, © 1977 Interactive Products Corporation, 45 PDF pages. "Theory" below.
- [Video Schematic Rev C (Board Rev G+).pdf](#): drawing 104461 Rev C, 1-25-78. "Rev C sheet" below.
- [Video Schematic Rev B (Board Rev F).pdf](#): drawing 90011 Rev B, 6-28-77. "Rev B sheet" below.
- [Video_Terminal_Interface_1977.pdf](#): the Rev 1.2 board manual with errata of March 1, 1977, 66 PDF pages. "1977" below. Its schematic is drawing 90011 Rev A, 11/3/76: "Rev A sheet".
- [Video Terminal_Interface_1976.pdf](#): *Video Terminal Interface Manual*, Rev 0.0, © 1976 IPC, 75 PDF pages. "1976" below. Its schematic has no revision letter.
- [Keyboard Strobe.txt](#): a modern note on `JMP7` and `JMP8`, with no author and no date. "Strobe note" below.
- [VTI Vertical Sync Mod.pdf](#): a modern modification of the vertical sync, 3 PDF pages, with no author and no date.

PolyMorphic Systems (Interactive Products Corporation, Goleta and later Santa Barbara, California)
made this S-100 board. It shows 16 lines of 64 characters from its own 1K of RAM, and it holds
the keyboard port. This file keeps what an emulator needs. It omits assembly, troubleshooting and
the full program listings.

**Emulated** as the `polyvti` board (`docs/boards/polymorphic-vti.md`), as board 1.2 or later with the
status port. The processor board is the `polycpu` board. It is in
[PolyMorphic Systems 8080 CPU](PolyMorphic%20Systems%208080%20CPU.md).
The chassis and the power supply are in
[PolyMorphic Systems POLY 88](PolyMorphic%20Systems%20POLY%2088.md).

A case where the sources disagree is marked ⚠. Page numbers are the printed ones.

---

## 1. Quick reference for emulation

| Item | Value |
|------|-------|
| Screen | 16 lines × 64 characters (32 is an option) |
| Screen RAM | 1K, read and write, on any 1K boundary |
| Usual address | **F800h** in a POLY 88, **1800h** in a System 88, **8800h** in other machines |
| Cell address | base + 64 × line + column. The base is the top left corner. |
| Bit 7 = 1 | character: bits 6–0 select the symbol |
| Bit 7 = 0 | graphics: bits 5–0 are six blocks, and **0 is bright** |
| Graphics grid | 128 × 48 blocks |
| Blank cell | **3Fh or 7Fh**. 00h is a full bright cell. |
| Cursor | none in hardware. Software writes FFh, a solid 7 × 9 block. |
| Scroll | none in hardware. Software moves the RAM. |
| Keyboard data | input port = high byte of the RAM address (F8h, 18h or 88h) |
| Keyboard status | data port + 1. **Not on factory-assembled boards.** |
| Keyboard interrupt | **VI2** (pin 6), cleared by a read of the data port |
| Output ports | none |
| Wait states | none |
| Frame rate | 60 Hz, or 50 Hz with another crystal and three jumpers |

---

## 2. Address decode (all schematics)

A comparator (IC6) compares A15–A10 with six switches. An open switch is 1. A closed (ON) switch
is 0. The comparator takes the address during `SYNC` and holds it for the rest of the cycle.

| Address | A15 | A14 | A13 | A12 | A11 | A10 |
|---|---|---|---|---|---|---|
| F800h | off | off | off | off | off | **on** |
| 1800h | **on** | **on** | **on** | off | off | **on** |
| 8800h | off | **on** | **on** | **on** | off | **on** |

- The order on the 7-position switch is: 1 not used, 2 = A10, 3 = A11, up to 7 = A15.
- An 8080 puts the port number on A15–A8 as well as on A7–A0. The same switches therefore select
  the ports: port bits 7–2 must match A15–A10.
- A memory write needs `MWRITE` (pin 68). A memory read needs `SMEMR` (pin 47). An input needs
  `SINP` (pin 46).
- No schematic connects `SOUT` (pin 45), so an `OUT` to these ports does nothing.
- No schematic connects a ready line or a phantom line. The board adds no waits, and another board
  cannot switch it off.

---

## 3. Screen RAM

Address bits 9–6 are the line, and bits 5–0 are the column. The processor can read and write each
byte at any time.

**Processor access blanks the picture.** The processor has priority. An access takes the RAM
address away from the display, and a flip-flop blanks the dots until the next end-of-character
pulse (Theory p. 4). An emulator can ignore this.

Reset does not clear the RAM. At power-on it holds random data (1976 p. 3-4).

### 32-character option

| Board | Effect |
|---|---|
| 1976 | Jumpers scan the RAM in lines of 32. The board needs 512 bytes, and four of the eight RAM chips are left out (1976 pp. 1-5, 1-11). |
| Rev 1.2 | `JMP4` blanks the line after 32 characters. A line still takes 64 bytes, and the second 32 are not displayed (1977 p. 30). |

The sheets for boards F and G+ still show the `JMP4` pads. The Theory does not describe the option.

---

## 4. Character cells

A cell is 10 dots wide and 15 sweeps high. Bit 7 of the byte selects one of two sources.

### Bit 7 = 1: characters

| Dots or sweeps | Content |
|---|---|
| Dots 1–3 (left) | always dark |
| Dots 4–10 | ROM outputs D6 to D0, D6 on the left |
| Sweeps 0–14 | the sweep number goes to the ROM row inputs RS0–RS3 |

The ROM is a Motorola **MCM6571A**. The 1976 parts list also permits MCM6574, 6575 and 6576.

- The font is 7 × 9 dots. The chart shows rows R0 to R8 for most symbols.
- A few symbols, such as `g`, `p`, `q`, `y` and the comma, are **shifted down three rows**. They use
  rows R3 to R11. The chart marks each one with a black corner.
- Codes 80h–9Fh show Greek letters and special symbols. 80h is alpha.
- Codes A0h–FEh show ASCII 20h–7Eh. FFh is the solid block.
- ⚠ The ASCII table in all three manuals prints `§` for code 5Dh. The ROM chart shows `]`.

**The dots are in the manuals as a chart only.** There is no ROM dump. The chart has been read dot by
dot, and the result is in `src/boards/polymorphic-vti-font.h`.

| Copy of the chart | Resolution | Use |
|---|---|---|
| 1977 Appendix B, PDF p. 55 | 600 dpi | the reading in the font file. 47h, 57h and 58h are worn. |
| 1976 Appendix B, PDF p. 62 | 300 dpi | agrees on 115 of 128 cells, and confirms the three worn ones |
| Theory p. 15, PDF p. 18 | 200 dpi | settles the other 13, where the 1976 copy has holes in filled dots |

All three copies mark the same 13 shifted symbols: 01h, 02h, 06h, 0Bh, 10h, 16h, 2Ch, 3Bh, 67h, 6Ah,
70h, 71h and 79h (the codes without bit 7).

### Bit 7 = 0: graphics

Bit 6 has no effect. Each of bits 5–0 controls one block, 5 dots wide and 5 sweeps high. The blocks
fill the whole cell, with no gap to the next cell.

| | Left (dots 1–5) | Right (dots 6–10) |
|---|---|---|
| Top (sweeps 0–4) | bit 5 | bit 2 |
| Middle (sweeps 5–9) | bit 4 | bit 1 |
| Bottom (sweeps 10–14) | bit 3 | bit 0 |

**A 0 bit is bright and a 1 bit is dark.** 00h is all bright, and 3Fh is all dark.

⚠ Theory p. 13 draws the example 6Ah as a mirror image, with the bright blocks at top left, middle
right and bottom left. The other two manuals draw top right, middle left and bottom right. They are
correct: they agree with the block numbers and with the chart of 64 graphics in the Theory itself.

⚠ The charts print `2A` twice. The second one, between 39h and 3Bh, is 3Ah.

---

## 5. Keyboard

The keyboard is a parallel ASCII device. An 8212 (IC41) latches its eight data lines.

### Ports

Port bits 7–2 match the switches. Bit 1 is not decoded, so each port appears twice.

| Port (POLY 88) | Port (System 88) | Port (base 8800h) | Read |
|---|---|---|---|
| F8h, FAh | 18h, 1Ah | 88h, 8Ah | keyboard data. **The read clears the interrupt.** |
| F9h, FBh | 19h, 1Bh | 89h, 8Bh | keyboard status, if the board has it |

Status port:

| Bit | Meaning |
|---|---|
| 0 | `INT-` from the 8212: **0 = a key is waiting**, 1 = no key |
| 6–1 | not driven by the board |
| 7 | the strobe, after the polarity jumper `JMP7` |

- The test programs (1977 pp. 28–29) prove bit 0. They loop while `IN 0F9H` / `ANI 1` is not zero,
  then read port F8h.
- A status read does not select the 8212, so it does not clear the interrupt.
- ⚠ Factory-assembled boards do not have the status port (Theory, note before the contents). The
  sources do not say what a read of port base + 1 gives on those boards. All three later sheets
  draw the status circuit.
- The Theory (p. 8) limits status reads to 1000 each second, because each one disturbs the picture.
- The 1976 board has no status port. All four addresses read the data. A jumper can put the strobe
  on data bit 7.

### Interrupt

1. The keyboard pulses its strobe line. The 8212 takes the data.
2. The falling edge at the 8212 `STB` pin sets the service request. `INT-` goes low.
3. An open-collector buffer (IC31) pulls down the bus line that `JMP2` selects.
4. The processor reads the data port. `INT-` goes high.

`JMP2` connects to **VI2, pin 6**, on boards F and G+. On the POLY 88 processor board, VI2 gives
RST 5 (**28h**). `JMP2` also has pads for the other VI lines and for `PINT` (pin 73). The sample
programs at 38h are for the `PINT` connection or another machine without vectors.

`POC` (pin 99) clears the latch and the request on the Rev 1.2 and later boards. The 1976 board has no
reset connection.

The edge in step 2 is the behavior of the 8212 in its own data sheet. The manuals do not state it.

### Strobe polarity (`JMP7`)

| Type | Strobe |
|---|---|
| 1 | low, high while the key is down |
| 2 | high, low while the key is down |
| 3 | low, with a short high pulse |
| 4 | high, with a short low pulse |

PolyMorphic keyboards 009010 and 009012 are type 1 (Theory p. 8).

⚠ The meaning of the pads changed between revisions, and the documents disagree on the factory
setting:

| Source | `−` pad | `+` pad | Drawn connection |
|---|---|---|---|
| Rev A sheet (board 1.2) | inverted strobe | direct strobe | `−` |
| Rev B sheet (board F) | inverted strobe | direct strobe | `+` |
| Rev C sheet (board G+) | direct strobe | inverted strobe | `+` |
| 1977 errata | for types 1 and 3 | for types 2 and 4 | `−` |
| Theory p. 8 | for types 2 and 3 | for types 1 and 4 | `−` |

A type 1 keyboard needs the **inverted** strobe. With it, the interrupt comes when the key goes
down. With the direct strobe, the interrupt comes when the key goes up. The Rev A and Rev C sheets
both draw the inverted strobe. An emulator can interrupt at the key press.

The strobe note agrees with the sheets. It says that PolyMorphic keyboards give a positive strobe,
and it gives the setting for them:

| Board | Pad for a positive strobe | Factory trace |
|---|---|---|
| F and earlier | `−` | on `+`, so the trace must be cut |
| G and later | `+` | on `+` |

⚠ The note gives `+` as the factory setting for every board up to F. The Rev A sheet of board 1.2
draws `−`.

With the inverted strobe, status bit 7 is 0 while a type 1 key is down. This comes from the
schematics, not from the manuals.

### Connector J1 (14-pin DIP socket)

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 1 | data 0 | 14 | +5 V, or +8 V unregulated (`JMP8`) |
| 2 | data 1 | 13 | optional negative supply |
| 3 | data 2 | 12 | ground |
| 4 | data 3 | 11 | ground |
| 5 | data 4 | 10 | ground |
| 6 | data 5 | 9 | strobe |
| 7 | data 6 | 8 | data 7 |

Keyboard 009010 needs +5 V and moves the cursor with ESC and the letters U, D, R and L. Keyboard
009012 has arrow keys and needs +8 V (Theory pp. 6–7). The sources do not give the codes of the
arrow keys.

---

## 6. Raster timing

A sweep is one horizontal scan. The display is 240 sweeps (16 × 15). The sweep rate and the blanked
sweeps give the frame rate.

| Board | Clock | Divide | Sweep rate | Sweeps | Frame rate |
|---|---|---|---|---|---|
| F and later, 60 Hz | 3.28224 MHz crystal | 16 × 13 | 15,780 Hz | 240 + 23 = 263 | **60.00 Hz** |
| F and later, 50 Hz | 3.27600 MHz crystal | 16 × 13 | 15,750 Hz | 240 + 75 = 315 | **50.00 Hz** |
| 1.2 in a POLY 88 | 1.8432 MHz, bus pin 49 | 9 × 13 | 15,754 Hz | 263 | 59.90 Hz |
| 1.2 with a 2 MHz bus | 2 MHz, bus pin 49 | 9 × 14 | 15,873 Hz | 263 | 60.35 Hz |
| 1976 | 2 MHz, bus pin 49 | 9 × 13 | 17,094 Hz | 277 | 61.71 Hz |

- Vertical sync is sweeps 0–7 of the blanked part at 60 Hz, and sweeps 23–29 at 50 Hz.
- Eight sweeps of sync is longer than the RS-170 standard, and some monitors distort the top of the
  picture. The modern modification makes it four sweeps, with spare gates of IC42 wired in at `JMP3`.
  The sync then starts four sweeps later. The first version of the board has no IC42.
- `JMP3`, `JMP5` and `JMP6` select 50 or 60 Hz on board F and later.
- The dot clock is a free-running 74S124 with no crystal. The WIDTH control (R27) sets its rate, and
  the POS control (R28) sets the left edge. There is no exact dot rate.

⚠ **50 Hz frame.** Theory p. 4 says that blanking ends on the 83rd blanked sweep and that a frame
has 323 sweeps. The sheets decode line 5, sweep 0, which is blanked sweep 75. That makes 315
sweeps, and the crystal then gives 50.00 Hz. With 323 the rate is 48.76 Hz. Use 315.

⚠ **Rev 1.2 frame.** 1977 p. 49 repeats the 1976 text (37 blanked sweeps). The Rev A sheet draws the
23-sweep connection, and only that gives about 60 Hz. The table uses the sheet.

⚠ **1976 frame.** 277 is the number in the manual (p. 4-1). It also makes the recommended 1.9445 MHz
crystal give 60.00 Hz.

### Line clock on bus pin 55

The vertical-blanking flip-flop (IC4 pin 9) makes a signal named `LCLK+`. It is high during vertical
blanking.

| Board | `LCLK+` to pin 55 |
|---|---|
| 1976, 1.2 | not drawn |
| F | connected |
| G+ | through `JMP1`, **drawn open** |

The processor board takes its real-time clock from pin 55, and the falling edge sets its latch.
With a board F, the clock interrupt therefore comes once in each frame, at the end of blanking.

⚠ The POLY 88 power supply also drives pin 55, on drawing 90021 of 1976
([PolyMorphic Systems POLY 88](PolyMorphic%20Systems%20POLY%2088.md) §3). With a 1976
or 1.2 board, the power supply is the only source. The sources do not say which of the two a POLY 88
with board F used, or what a System 88 used.

---

## 7. Bus pins

| Pin | Signal | Note |
|---|---|---|
| 1, 51 | +8 V | |
| 2 | +16 V | regulated to +12 V for the ROM |
| 52 | −16 V | regulated to −3 V for the ROM |
| 4–11 | VI0–VI7 | outputs, one of them by `JMP2` |
| 73 | `PINT` | option of `JMP2` |
| 24 | φ2 | Rev C sheet only, strobes the address |
| 25 | φ1 | 1976, 1.2 and F, strobes the address |
| 49 | 2 MHz clock | 1976 and 1.2 only |
| 55 | `LCLK+` | F, and G+ by jumper |
| 46, 47, 68, 76 | `SINP`, `SMEMR`, `MWRITE`, `PSYNC` | |
| 99 | `POC` | not on the 1976 board |
| address, DI, DO | | standard pins |

The change from φ1 to φ2 does not change the decode. It changes only the moment in `SYNC` when the
comparator takes the address.

---

## 8. Board revisions and jumpers

| Board | Document | Differences |
|---|---|---|
| 1976 (0.0, 0.1) | 1976 manual | Clock from bus pin 49. No status port. Other IC numbers: each is often one lower. A pad can send the retrace signal to an interrupt line. |
| 1.2 | 1977 manual, Rev A sheet | `JMP1` sets the clock divider and `JMP5` the clock source. Status port added. Two artwork errors need wires (errata 4 and 5). |
| F | Rev B sheet, Theory | Own crystal (IC45). 50 Hz jumpers. `LCLK+` on pin 55. |
| G and later | Rev C sheet | φ2 in place of φ1. 2111AL-2 RAM. `JMP1` is now the pin 55 connection. |

⚠ `JMP1` and `JMP5` each have two meanings. The table below gives both for `JMP5`.
For `JMP1`, the board decides. On the 1.2 board it selects ÷13 (POLY 88) or ÷14 (2 MHz machines). On
G+ it connects pin 55. The 1977 manual (p. 17) reverses its two `JMP1` drawings, and the errata
correct them.

| Jumper | Function |
|---|---|
| `JMP2` | interrupt line. Factory: VI2. |
| `JMP3`, `JMP5`, `JMP6` | 60 or 50 Hz, on board F and later |
| `JMP5` on the 1.2 board | clock source: bus pin 49 (as drawn) or an optional onboard oscillator |
| `JMP4` | 64 or 32 characters |
| `JMP7` | strobe polarity |
| `JMP8` | +5 V (left pair) or +8 V (right pair) at J1 pin 14. The factory setting is +5 V up to board F, and +8 V from board G. The text, the Rev A and Rev C sheets and the strobe note agree on this. ⚠ For +5 V on board G, the note calls the trace to cut "right pair (5v)". The right pair is +8 V. |

---

## 9. Shipped software

The listings show how programs used the board. They are in the 1976 manual (pp. 4-3 to 4-13), the
1977 manual (from p. 56) and the Theory (pp. 16–38).

| Fact | Listing |
|---|---|
| `ORI 80H` makes a typed key a character before the write to the screen | each typewriter routine |
| The blank is 3Fh. The screen-clear routine of LIFE writes 7Fh. | each |
| The cursor is FFh. The program saves the byte under it and puts it back. | each |
| Scroll copies 960 bytes up by 64 and fills the last line | typewriter |
| LIFE complements each screen byte, because 0 is bright | LIFE |
| Keyboard codes: `Ctrl-H` home, `Ctrl-R` right, `Ctrl-L` left, `Ctrl-U` up, `Ctrl-D` down, `Ctrl-E` erase, `Ctrl-X` delete | typewriter, long version |

The versions for the 4.0 monitor ROM (Theory pp. 21 and 28) call **0C20h** to get a key, and LIFE
names **0C0Ch** as the keyboard input buffer. Both are in the RAM of the processor board. The
monitor ROM has its own video driver (Theory p. 10).

---

## Quirks worth carrying

- A cleared screen is 3Fh or 7Fh. RAM full of 00h is a solid bright screen.
- Bit 7 set means a character. Plain ASCII without bit 7 shows as graphics.
- Graphics bits are inverted, and bit 5 is the top left block.
- ⚠ The example drawing for 6Ah on Theory p. 13 is a mirror image (§4).
- The port address comes from the memory address. A System 88 has the keyboard at 18h, not F8h.
- A read of the data port clears the interrupt. A read of the status port does not.
- Status bit 0 is active low.
- ⚠ Factory-assembled boards have no status port. Software for them must use the interrupt.
- The keyboard interrupt is VI2, which is RST 5 (28h) on the POLY 88 processor board.
- ⚠ The `+` and `−` pads of `JMP7` changed places on the G+ sheet (§5).
- ⚠ The 50 Hz frame is 315 sweeps, not 323 (§6).
- ⚠ Pin 55 can have two drivers: this board and the power supply (§6).
- ⚠ The character ROM exists only as a chart. It has been read (§4).
