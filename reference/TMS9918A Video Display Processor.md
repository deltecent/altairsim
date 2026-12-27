# Texas Instruments TMS9918A — Video Display Processor (and the original TMS9918)

Source: [TMS9918A Video Display Processor.pdf](#)

Texas Instruments, *TMS9918A/TMS9928A/TMS9929A Video Display Processors* data manual, © 1982,
104 PDF pages. The Video Display Processor (VDP) makes a 256 × 192 color picture from tables in
its own video RAM (VRAM). It has 32 sprites and a 60 Hz interrupt. A processor reaches the VRAM only
through the VDP. This file covers the TMS9918A (NTSC composite video) and what is known of the
original TMS9918. It omits the electrical tables, the TMS9900 circuits and the worksheets.

**Emulated** as the chip on the `edacvs` board. The
[EDA Color Video and Sound Generator](EDA_Video_Sound.md) uses it.

Other sources, named where a fact comes from them:

| Name here | Source |
|---|---|
| **Data manual** | The 1982 manual above. Page numbers without a name are its printed ones |
| **Guide** | TI, *Video Display Processors Programmer's Guide*, © 1984, 72 pages |
| **1980 paper** | Karl Guttag (TI), *The TMS 9918 Video Display Processor*, 1980 Arizona Technical Symposium draft. The only TI source here on the **original TMS9918** |
| **Young** | Sean Young, *TMS9918A VDP*, version 0.4.2, 2002. Not a period source. A fact that rests on it alone has a ⚠ |

⚠ **Bit numbers.** TI calls the most significant bit **bit 0**. This file calls it **bit 7**, as an
8080 programmer does. A name such as "TI bit 6" is TI's own number.

⚠ **An altered copy of the data manual is in circulation.** The console5 copy has retyped bit
numbers and added notes about the Coleco. Its Table 2-1 is wrong for a VRAM read (see Quirks).

---

## 1. Quick reference for emulation

| Item | Value |
|------|-------|
| Host interface | Two locations, chosen by the MODE pin: 0 = VRAM data, 1 = registers, addresses and status |
| Registers | 8 write-only (R0–R7), 1 read-only status register |
| VRAM | 16 KB (or 4 KB), with a 14-bit address that increments after each access |
| Picture | 256 × 192 pixels, or 240 × 192 in Text mode, inside a border |
| Modes | Graphics I, Graphics II (TMS9918A only), Multicolor, Text |
| Sprites | 32, at most 4 on a line, none in Text mode |
| Colors | 15 and transparent |
| Crystal | 10.738635 MHz |
| Frame | 342 pixel clocks × 262 lines = **59.92 Hz**, 16.688 ms |
| Interrupt | `INT` is low while status F = 1 **and** R1 bit 5 = 1. A status read clears F |
| Reset | R0 = R1 = 0 (display blank, interrupt off). Status flags cleared |

## 2. Host interface (pp. 2-1 to 2-4)

| MODE | Write | Read |
|---|---|---|
| 0 | VRAM data | VRAM data |
| 1 | First or second setup byte | Status register |

### Setup: two bytes with MODE = 1 (Table 2-1, checked on the page image)

| Operation | First byte | Second byte |
|---|---|---|
| Write a register | the data | `1 0 0 0 0 r r r`, r = register number |
| Set an address to **write** VRAM | address bits 7–0 | `0 1` + address bits 13–8 |
| Set an address to **read** VRAM | address bits 7–0 | `0 0` + address bits 13–8 |

- The address increments after each data byte. It is 14 bits, so `3FFFH` is followed by `0000H`.
- **Reads come from a buffer.** Setting a read address starts a VRAM read at once (p. 2-4). After
  the processor takes a byte, the VDP reads the next one (1980 paper). A model therefore does this:

  | Event | Buffer | Address |
  |---|---|---|
  | Set a read address | loaded from the address | + 1 |
  | Read data | given to the processor, then loaded from the address | + 1 |
  | Set a write address | not changed | set |
  | Write data | ⚠ also takes the written byte (Young) | + 1 |

- ⚠ **First or second byte.** The VDP keeps a flag that tells the first setup byte from the second.
  A status read, a data read or a data write sets it back to "first" (Young). TI's manuals do not
  describe the flag. An interrupt routine that reads the status between the two bytes breaks the pair.
- ⚠ Bits 6–3 of the second byte of a register write are "don't care" (Young). TI says they must be 0.

### Access time (pp. 2-4, 5-4)

| Rule | Time |
|---|---|
| Chip select high before an access that needs VRAM | 8 µs |
| Chip select high before any other access | 2 µs |
| Worst VRAM wait, Graphics I and II | 2 µs + up to 6 µs |
| Worst VRAM wait, Text | 2 µs + up to 1.1 µs |
| Worst VRAM wait, Multicolor | 2 µs + up to 1.5 µs |
| Display blank, or the 4.3 ms after the interrupt | 2 µs |

TI does not say what happens when a program breaks a rule.

## 3. Registers (pp. 2-5 to 2-11)

| Register | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|---|---|---|---|---|---|---|---|---|
| R0 | 0 | 0 | 0 | 0 | 0 | 0 | **M3** | **EV** |
| R1 | **4/16K** | **BLANK** | **IE** | **M1** | **M2** | 0 | **SIZE** | **MAG** |
| R2 | 0 | 0 | 0 | 0 | name table, address bits 13–10 | | | |
| R3 | color table, address bits 13–6 | | | | | | | |
| R4 | 0 | 0 | 0 | 0 | 0 | pattern generator, bits 13–11 | | |
| R5 | 0 | sprite attribute table, address bits 13–7 | | | | | | |
| R6 | 0 | 0 | 0 | 0 | 0 | sprite generator, bits 13–11 | | |
| R7 | text color 1 | | | | text color 0, and backdrop | | | |
| Status | **F** | **5S** | **C** | fifth sprite number | | | | |

| Bit | 0 | 1 |
|---|---|---|
| EV | No external video | External video shows where every plane is transparent |
| 4/16K | 4 KB RAM (4027) | 16 KB RAM (4108, 4116) |
| BLANK | **Display off**: only the backdrop color shows | Display on |
| IE | `INT` off | `INT` on |
| SIZE | 8 × 8 sprites | 16 × 16 sprites |
| MAG | Sprites at normal size | Each sprite pixel covers 2 × 2 pixels |

| Register | Table start | Largest value for 4 KB |
|---|---|---|
| R2 | R2 × `400H` | `03H` |
| R3 | R3 × `40H` | `3FH` |
| R4 | R4 × `800H` | `01H` |
| R5 | R5 × `80H` | `1FH` |
| R6 | R6 × `800H` | `01H` |

R3 and R4 work differently in Graphics II. See section 6.

⚠ In 4 KB mode the VDP sends the address bits to the RAM in another order. On a board with 16 KB
chips, data written in one mode is at a different address in the other (Young, measured on a
TMS9929A).

| RAM address pin | 4 KB mode | 16 KB mode |
|---|---|---|
| Column 0–5 | bits 0–5 | bits 0–5 |
| Column 6 | bit 12 | bit 6 |
| Row 0–5 | bits 6–11 | bits 7–12 |
| Row 6 | bit 13 | bit 13 |

The numbers are VDP address bits, with bit 0 as the lowest. All 16 KB can be reached in both modes.

### Mode bits (p. 2-5)

| M1 | M2 | M3 | Mode |
|---|---|---|---|
| 0 | 0 | 0 | Graphics I |
| 0 | 0 | 1 | Graphics II |
| 0 | 1 | 0 | Multicolor |
| 1 | 0 | 0 | Text |

TI does not define the other four combinations. ⚠ Young describes them from tests: M1 + M3 is Text
with the three pattern tables of Graphics II, and M2 + M3 is Multicolor with them. M1 + M2, with
or without M3, shows vertical bars of 4 pixels in text color 1 and 2 pixels of backdrop.
In Young's document "M2" is TI's M3, and "M3" is TI's M2.

## 4. Status register and interrupt (pp. 2-5, 2-11)

| Flag | Set | Cleared |
|---|---|---|
| F | At the end of the last line of the active display, in every frame | Status read, or reset |
| 5S | When a line has five or more sprites, and F = 0 | Status read, or reset |
| C | When two sprites have a 1 bit at the same pixel | Status read, or reset |

- `INT` is a level: F **and** IE. If a program sets IE while F = 1, `INT` goes low at once.
- F is set whether or not IE is on. A program can poll it.
- The manual warns that a read near the end of the display can clear F before the program sees it.
  It says to read the status only when an interrupt is pending.
- The fifth sprite number is valid only while 5S = 1. ⚠ With 5S = 0, the field holds the number of
  the last sprite that the VDP looked at. Young says that this is not fully checked.
- The data manual (pp. 2-11, 2-26) and p. 9-1 of the Guide put the **fifth** sprite on the line in
  the field. Page 5-6 of the Guide says the lowest-priority sprite on the line.
  The fifth sprite wins, three statements to one.

## 5. Planes and colors (pp. 2-12 to 2-17)

From front to back: sprite 0 to sprite 31, the pattern plane, the backdrop, external video. A
transparent pixel shows the next plane. If every plane is transparent and EV = 0, the pixel is black.

Table 2-3 gives levels, where 0 is black and 1.00 is white. The color difference columns are for the
TMS9928A and TMS9929A, and .47 is their neutral level.

| Code | Color | Luminance, 9918A | Y | R−Y | B−Y | RGB (calculated) |
|---|---|---|---|---|---|---|
| 0 | Transparent | 0.00 | | | | |
| 1 | Black | 0.00 | 0.00 | .47 | .47 | `000000` |
| 2 | Medium green | .53 | .53 | .07 | .20 | `21C842` |
| 3 | Light green | .67 | .67 | .17 | .27 | `5EDC78` |
| 4 | Dark blue | .40 | .40 | .40 | 1.00 | `5455ED` |
| 5 | Light blue | .53 | .53 | .43 | .93 | `7D76FC` |
| 6 | Dark red | .47 | .47 | .83 | .30 | `D4524D` |
| 7 | Cyan | .67 | .73 | 0.00 | .70 | `42ECF5` |
| 8 | Medium red | .53 | .53 | .93 | .27 | `FC5554` |
| 9 | Light red | .67 | .67 | .93 | .27 | `FF7978` (red clipped) |
| A | Dark yellow | .73 | .73 | .57 | .07 | `D4C154` |
| B | Light yellow | .80 | .80 | .57 | .17 | `E6CE80` |
| C | Dark green | .46 | .47 | .13 | .23 | `21B03B` |
| D | Magenta | .53 | .53 | .73 | .67 | `C95BBA` |
| E | Gray | .80 | .80 | .47 | .47 | `CCCCCC` |
| F | White | 1.00 | 1.00 | .47 | .47 | `FFFFFF` |

The RGB column is **not in the manual**. It is arithmetic on the Y, R−Y and B−Y columns:
R = Y + (R−Y) − .47, B = Y + (B−Y) − .47, G = (Y − .299 R − .114 B) ÷ .587. ⚠ The 9918A sends
composite video, and the manual gives no color phase for it. The RGB values are therefore an
approximation of its picture. The manual says that the gray levels of the two types differ slightly.

## 6. Pattern modes (pp. 2-17 to 2-25, Table 3-2)

A 1 bit shows color 1, a 0 bit shows color 0. Bit 7 is the left pixel. Row 0 is the top. In
the table below, `line` is the pixel line 0–191, `row` is line ÷ 8 and `y` is line mod 8.

| Mode | Name address | Pattern address | Colors |
|---|---|---|---|
| Graphics I | R2 × `400H` + row × 32 + column | R4 × `800H` + name × 8 + y | Byte at R3 × `40H` + name ÷ 8. High half = color 1, low half = color 0 |
| Graphics II | the same | (R4 bit 2) × `2000H` + third × `800H` + name × 8 + y | Byte at (R3 bit 7) × `2000H` + third × `800H` + name × 8 + y, same halves |
| Multicolor | the same | R4 × `800H` + name × 8 + (row mod 4) × 2 + (y ÷ 4) | The byte **is** the colors: high half = left 4 × 4 square, low half = right |
| Text | R2 × `400H` + row × 40 + column | R4 × `800H` + name × 8 + y | R7: high half = color 1, low half = color 0 |

- **Graphics II.** `third` is line ÷ 64: 0, 1 or 2. Each third of the screen has its own 256
  patterns and its own 2048 color bytes, one color byte for each pattern byte. The low bits of R3
  and R4 **must be 1** (Guide, pp. 5-3, 5-4). The only correct values are `7FH` and `FFH` for R3, and
  `03H` and `07H` for R4.
- ⚠ With other values, the low bits of R3 and R4 act as an AND mask on the pattern number (Young).
  With R4 bit 0 = 0 the middle third uses the first 256 patterns, and with bit 1 = 0 the bottom
  third does.
- **Text.** 40 × 24 characters of 6 × 8 pixels. Bits 1 and 0 of a pattern byte are not shown.
- ⚠ Young has the halves of a Multicolor byte the other way round, and says that Text ignores the
  two *highest* bits. TI's manuals agree with each other on both points (pp. 2-21, 2-24, and the
  Guide, pp. 7-4, 8-12), and TI wins.

| Table sizes, bytes | Name | Pattern | Color | Total |
|---|---|---|---|---|
| Graphics I | 768 | 2048 | 32 | 2848 |
| Graphics II | 768 | 6144 | 6144 | 13056 |
| Multicolor | 768 | 1536 | 0 | 2304 |
| Text | 960 | 2048 | 0 | 3008 |

The manual prints 1728 for Multicolor. The sum of its own two numbers is 2304.

## 7. Sprites (pp. 2-25 to 2-28)

The attribute table starts at R5 × `80H` and has 4 bytes for each sprite:

| Byte | Content |
|---|---|
| 0 | Vertical position. `FFH` puts the top row of the sprite on line 0, and `00H` puts it on line 1 |
| 1 | Horizontal position of the left edge, 0 to 255 |
| 2 | Name |
| 3 | Bit 7 = early clock (EC). Bits 6–4 = 0. Bits 3–0 = color |

- **Vertical wrap.** `E1H` to `FFH` are −31 to −1, for a sprite that enters from the top. Pixel row
  of the sprite = (line − vertical − 1) mod 256, shown when it is less than the sprite height.
- **`D0H` (208) in byte 0 ends the table.** That sprite and all later ones are not processed.
- **EC = 1** moves the sprite 32 pixels to the left.
- The part of a sprite outside the 256 × 192 area is hidden. It does not wrap to the other side.
- **SIZE = 0**: pattern at R6 × `800H` + name × 8 + row.
- **SIZE = 1**: 32 bytes at R6 × `800H` + (name AND `FCH`) × 8. Bytes 0–15 are the left half from top
  to bottom, and bytes 16–31 are the right half (Figure 2-21).
- **MAG = 1** doubles the width and height, so sprites are 16 × 16 or 32 × 32 pixels.
- **Four on a line.** The four lowest-numbered sprites on a line are shown. The others are
  transparent on that line, and the fifth sets 5S and its number.
- **Coincidence** counts sprites of the transparent color, and sprites off the screen (p. 2-11). It
  does not count sprites after `D0H`, or sprites that the four-on-a-line rule removes
  (p. 2-16: "only those sprites that are active").
- ⚠ A sprite counts toward the four even if it is transparent or off the left or right side (Young).
- Text mode has no sprites. ⚠ With BLANK = 0 the sprite system is off, so C and 5S do not
  change (Young). F is still set in every frame.

## 8. Timing (pp. 3-8, 5-12, 5-13)

| Clock | Value |
|---|---|
| Pixel clock | crystal ÷ 2 = 5.3693175 MHz |
| `CPUCLK`, pin 38 | crystal ÷ 3 = 3.579545 MHz |
| `GROMCLK`, pin 37 | crystal ÷ 24 = 447.443 kHz |

| Horizontal, pixel clocks | Graphics, Multicolor | Text |
|---|---|---|
| Left border | 13 | 19 |
| **Active display** | **256** | **240** |
| Right border | 15 | 25 |
| Blanking, sync and burst | 58 | 58 |
| Total | 342 | 342 |

| Vertical | Lines |
|---|---|
| Top border | 27 |
| **Active display** | **192** |
| Bottom border | 24 |
| Bottom blanking, sync, top blanking | 3, 3, 13 |
| Total | 262 |

- One line is 63.695 µs. One frame is 89604 pixel clocks, or 59736 cycles of `CPUCLK`.
- The visible area, with the border, is 284 × 243 pixels in every mode.
- Text starts 6 pixels to the right of the left edge of the graphics modes and ends 10 pixels before
  their right edge. Young gives 8 and 8. TI's table wins, because its columns add up to 342.
- F is set 70 lines (4.46 ms) before the next active line. The manual says 4.3 ms.

⚠ **The EDA manual's divisor.** The [EDA manual](EDA_Video_Sound.md) divides 3.579545 MHz by 60192
and gets 59.47 Hz. A line is 228 cycles of that clock, and 60192 = 228 × **264**. EDA therefore
counted 264 lines. TI gives 262 in Table 3-3, Figure 5-9 and the text of pp. 3-4 and 3-8. Use
**262 lines, 59736 cycles, 59.92 Hz**. No source here gives a line count for the original TMS9918.

## 9. Reset (p. 2-5)

`RESET` low for 3 µs or more clears R0 and R1. It sets the horizontal and vertical counters to known
states. It also clears F, 5S and C (p. 2-11). The display is blank and `INT` is off. The manual does not
give the state of R2–R7, the address or the VRAM. The same pin above 9 V is the sync input for
external video.

## 10. TMS9918 and TMS9918A

| | TMS9918 | TMS9918A | Source |
|---|---|---|---|
| Graphics I, Text, Multicolor, sprites | yes | yes | 1980 paper, data manual |
| **Graphics II** | **no** | **yes** | The 1980 paper lists every mode and has no Graphics II |
| RAM timing | needs delayed `R/W` and `CAS` on the EDA board | direct | [EDA manual](EDA_Video_Sound.md), jumpers J2 and J3 |
| Pins | | plug-in replacement | EDA manual, p. 1-2 |

⚠ **Not settled: what the TMS9918 does when a program sets M3.** The 1980 paper has no register
table. The assumption is that the TMS9918 ignores the bit, so M3 = 1 gives the mode that M1 and M2
select. The other registers are assumed to be the same in both, because the parts are plug-in
replacements.

The TMS9928A and TMS9929A are the same as the TMS9918A for a program. They have color difference
outputs, and the TMS9929A has 313 lines at about 50 frames per second.

## 11. Example register values (Guide, pp. 6-2 to 6-5)

All have 16 KB, display on, interrupt off.

| Mode | R0 | R1 | R2 | R3 | R4 | R5 | R6 | R7 |
|---|---|---|---|---|---|---|---|---|
| Graphics I | `00` | `C0` | `05` | `80` | `01` | `20` | `00` | `01` |
| Graphics II, 16 × 16 sprites | `02` | `C2` | `0E` | `FF` | `03` | `76` | `03` | `0F` |
| Multicolor, 16 × 16 sprites, MAG | `00` | `CB` | `05` | any | `01` | `20` | `00` | `04` |
| Text | `00` | `D0` | `02` | any | `00` | any | any | `F5` |

## Quirks worth carrying

- **A read address has `00` in the top two bits, a write address has `01`.** ⚠ The console5 copy of
  the data manual prints `0 1` for both in Table 2-1. The unaltered scan, the text on p. 2-4 and the
  Guide (Table 4-4) all give `0 0` for a read.
- ⚠ The same copy also reverses the address bit names, so its first byte seems to hold the high
  address bits. The **first byte is the low byte** (Guide, p. 4-2, and EDA's examples).
- **BLANK = 1 means display on.** The name reads the other way.
- **Vertical position is one line off.** `00H` is the second line. `FFH` is the first.
- **A status read clears three flags together** and turns the interrupt off.
- **`208` ends the sprite list** and is also a position below the screen.
- Table 3-2 gives the sprite generator base as "VDP REG4". It is R6 (p. 2-7).
- The manual says "lines 0 to 192" for the fifth sprite rule. The active lines are 0 to 191.
