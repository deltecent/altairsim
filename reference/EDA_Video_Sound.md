# EDA Color Video and Sound Generator — TMS9918 video and AY-3-8910 sound on one S-100 board

Source: [EDA_Video_Sound.pdf](#), [EDA_Video_Sound Schematic.pdf](#)

Electronic Design Associates (EDA), Houston, Texas, *Color Video and Sound Generator User's
Manual*, dated 11/80, 30 PDF pages. The board holds a Texas Instruments **TMS9918** Video Display
Processor (VDP) with 16 KB of its own RAM. It also holds a General Instrument **AY-3-8910**
Programmable Sound Generator (PSG). The board decodes four consecutive I/O ports and no memory
addresses. This file omits the assembly steps and the warranty.

**Emulated as `edacvs`** (`docs/boards/eda-cvs.md`).

Other sources, named where a fact comes from them:

| Name here | Source |
|---|---|
| **Schematic** | EDA, *Color Video & Sound Generator, PN 1002*, 2 pages. Page 2 has the date 9-1-80 |
| **Board photos** | Scans of both sides of a board with no parts: `EDA_Video_Sound Board Top.jpg` and `EDA_Video_Sound Board Bottom.jpg` |
| **Advertisement** | EDA, in *BYTE*, June 1981, p. 94: `EDA_Video_Sound Ad BYTE 1981-06.jpg` |
| **TONE, KAL** | Two 8080 source files for the board: `EDA_Video_Sound TONE.ASM` and `EDA_Video_Sound KAL.ASM`. See section 16 |

⚠ **The scan of the manual is incomplete.** Its contents page lists a schematic and Appendices A to F, and
the PDF has none of them. The schematic came later, as a separate scan. The appendices are the video
test program (A), the sound test program (B), the user programs (C), the TMS9918 data manual (D),
the AY-3-8910 data manual (E) and the warranty registration (F). TONE and KAL are possibly from
Appendices B and C. The registers inside the two chips are **not in this file**.
For the video chip, see [TMS9918A Video Display Processor](TMS9918A%20Video%20Display%20Processor.md).
For the AY-3-8910, see
[AY-3-8910 Programmable Sound Generator](AY-3-8910%20Programmable%20Sound%20Generator.md).

Page numbers are the printed ones of the manual, such as "p. 3-8". Section 3 starts at PDF page 16. Section 4
starts at PDF page 25.

---

## 1. Quick reference for emulation

| Item | Value |
|------|-------|
| Address space | I/O only, **4 consecutive ports**, base = any multiple of 4 (`00H`–`FCH`) |
| Base in the manual's examples and checkout | **`80H`** |
| BASE+0 | OUT: latch the PSG register number. IN: read the selected PSG register |
| BASE+1 | OUT: write the selected PSG register. IN: undefined |
| BASE+2 | OUT: write video RAM. IN: read video RAM |
| BASE+3 | OUT: VDP register writes and video RAM addresses. IN: VDP status register |
| Video RAM | 16 KB, on the board, reached only through the VDP |
| Master crystal | 10.738635 MHz |
| PSG clock | 1.789772 MHz (crystal ÷ 6) |
| Interrupt | VDP `NINT`, about 60 Hz, jumpered (J4) to one of VI0–VI7 (pins 4–11), or to none |
| Sound output | LM386 through 500 µF. With an 8 ohm speaker, a high-pass filter at about 40 Hz |
| Wait states | none, or one for each access to the board (J5, J6) |
| Reset | `NPOC` (pin 99) resets both chips |

## 2. Ports (p. 3-8)

| Port | A1 A0 | OUT | IN |
|------|-------|-----|-----|
| BASE+0 | 0 0 | Latch register number in PSG | Read data from PSG |
| BASE+1 | 0 1 | Write data into PSG | Undefined |
| BASE+2 | 1 0 | Write data to video RAM | Read data from video RAM |
| BASE+3 | 1 1 | Write VDP registers and video RAM addresses | Read VDP status register |

**A1 selects the chip**: 1 for the VDP, 0 for the PSG (p. 4-1).

### PSG select logic (p. 4-1)

The board makes the two bus-control lines of the PSG from `A0`, `NPWR` and `PDBIN`:

| BC1 | BDIR | A0 | NPWR | PDBIN | Operation |
|---|---|---|---|---|---|
| 1 | 1 | 0 | 0 | 0 | Output register number to PSG |
| 1 | 0 | 0 | 1 | 1 | Input data from PSG |
| 0 | 1 | 1 | 0 | 0 | Output data to PSG |
| 0 | 0 | 1 | 1 | 1 | Inactive |
| 0 | 0 | 0 | 1 | 0 | Inactive |
| 0 | 0 | 1 | 1 | 0 | Inactive |

An `IN` from BASE+1 leaves the PSG inactive. The bus drivers U21 and U25 are still on, because
the board select and `PDBIN` alone turn them on (p. 4-1). The board therefore drives the data bus
with a value that the manual does not define. The schematic agrees with the table and with this result
(section 15). ⚠ **This is a conclusion:** the value is probably `FF`. No chip drives the inputs of U21 and
U25 then, and an open input of a standard TTL part such as the 74367A reads as 1.

## 3. Board address (pp. 3-1, 3-2, 4-1)

U12, a DM8131 6-bit comparator, compares A2–A7 with the DIP switch at U11. The board is selected
only when the cycle is an input (`SINP`, pin 46) or an output (`SOUT`, pin 45). U11 has eight
positions and the address uses six of them.

**A switch that is ON is a 0 bit. A switch that is OFF is a 1 bit.** The base address is the sum
of the switches that are OFF:

| Switch | A2 | A3 | A4 | A5 | A6 | A7 |
|---|---|---|---|---|---|---|
| Value when OFF | `04H` | `08H` | `10H` | `20H` | `40H` | `80H` |

Example: only A7 OFF gives `80H`, the setting in the checkout procedure (p. 2-8).

## 4. VDP access (pp. 3-8, 3-9)

The VDP takes two bytes at BASE+3 for each register write or address. The top two bits of the
**second** byte give the operation:

| Operation | First byte to BASE+3 | Second byte to BASE+3 | Data |
|---|---|---|---|
| Write a VDP register | the data | `80H` OR register number | none |
| Set an address for writing | address, low byte | `40H` OR address, high byte | OUT BASE+2 |
| Set an address for reading | address, low byte | address, high byte | IN BASE+2 |
| Read the status register | none | none | IN BASE+3 |

The address increments after each read or write of video RAM (p. 3-9).

The manual's examples, with the base at `80H`:

```
; write C3H to VDP register 1        ; write 5AH to video RAM at 301CH
  MVI  A,0C3H                          MVI  A,1CH
  OUT  83H                             OUT  83H
  MVI  A,1                             MVI  A,30H
  ORI  80H                             ORI  40H
  OUT  83H                             OUT  83H
                                       MVI  A,5AH
                                       OUT  82H
```

### Timing rules for the programmer (p. 3-9)

1. Two VDP accesses must be at least **3 µs** apart.
2. At least **8 µs** without VDP activity must come before a video RAM access. The manual says
   that this rule prevents the use of the Z80 block I/O instructions at 4 MHz.

The manual does not say what the VDP does when a program breaks a rule.

### Display features the manual names (pp. 1-1, 1-2)

The manual names three modes: Pattern, Text (40 × 24 characters) and Multicolor. It also names 16
colors, which include black and transparent, and 32 sprites, each on its own display plane. A
status bit shows when sprites overlap. The register and table layouts are in
[TMS9918A Video Display Processor](TMS9918A%20Video%20Display%20Processor.md).

### Graphics II, with a TMS9918A only

The board has a fourth mode, 256 × 192 with two colors for each 8 pixels, when U13 is a
**TMS9918A**. The original TMS9918 does not have the mode. The evidence:

- **Printed, p. 1-2**: the 9918A "will have an additional extended graphics mode" that uses "13k
  bytes" of the video RAM for a "256 X 192 X 16 color display". TI's tables for Graphics II take
  13056 bytes. The page also calls the 9918A a plug-in replacement for the 9918.
- **Printed, pp. 3-2, 3-3**: J2 and J3 each have a position "Installed for 9918A".
- **Printed, p. 2-2**: the parts list gives U13 as TMS9918A.
- **Handwritten, pp. 3-2, 3-3**: a previous owner's check marks put J2 and J3 in the 9918A positions.

The manual has no program for the mode, and says that TI was still working on the 9918A.

## 5. PSG access (p. 3-9)

1. Write the register number to BASE+0.
2. Write the data to BASE+1, or read the data from BASE+0.

The register number stays latched. It applies to every later data access until the program writes
another one.

```
; write B3H to PSG register 0BH      ; read PSG register 6
  MVI  A,0BH                           MVI  A,6
  OUT  80H                             OUT  80H
  MVI  A,0B3H                          IN   80H
  OUT  81H
```

## 6. Clocks (p. 4-2)

| Clock | Frequency | Source |
|---|---|---|
| VDP crystal | 10.738635 MHz | XTAL1 and U31, trimmed by C37 |
| VDP color clock, pin 38 | 3.579545 MHz | crystal ÷ 3, inside the VDP |
| PSG clock | 1.789772 MHz | color clock ÷ 2, by U15 |

These are the board's own clocks. They do not depend on the clock of the processor.

## 7. Interrupt (pp. 1-2, 3-3, 4-2)

The VDP output `NINT` (pin 16) is a real-time interrupt at about 1/60 second. It goes through one gate of
U30, a 7407 open-collector buffer (schematic). J4 connects the output of U30 to one vectored interrupt line.
The typical setup leaves J4 open, and the board then never interrupts
(p. 3-4).

The manual says that the VDP divides 3.579545 MHz by **60192** to make `NINT`. That gives 59.47 Hz
and a period of 16.816 ms, which agrees with the "16.8ms" on p. 3-3. ⚠ **Do not use the divisor.**
A line is 228 cycles of that clock, so 60192 is a frame of 264 lines. TI's data manual for the
TMS9918A gives **262 lines**, which is 59736 cycles and 59.92 Hz.

The manual does not say how a program enables or clears the interrupt. VDP register 1 bit 5 enables
it, and a read of the status register (`IN` BASE+3) clears it. See
[TMS9918A Video Display Processor](TMS9918A%20Video%20Display%20Processor.md).

## 8. Wait state (pp. 1-1, 3-3, 4-2)

U15 clocks `PSYNC` (pin 76) with phase 1 or phase 2 to make one wait state. U21 sends the result
to a ready line, and only while the board is selected. The manual says that the board may need the
wait state at 4 MHz. With J5 and J6 open, the board makes no wait state.

## 9. Reset (p. 4-2)

`NPOC` (pin 99) resets the VDP and the PSG. It goes through U25 to PSG pin 23, and through J11 to VDP pin 34
(schematic). The manual and the schematic have no other reset source. With J11
removed, an external circuit drives the VDP `NRESET/SYNC` pin.

## 10. Jumpers (pp. 3-2 to 3-4)

Install at most one jumper in each group. "Typical" is the manual's table on p. 3-4, for the
TMS9918 without the "A".

| Jumper | Position | Function | Typical |
|---|---|---|---|
| J1 | C-A | Grounds RAM address line A6, for 4K × 1 RAMs | |
| | C-B | Connects A6 to the address bus, for 16K × 1 RAMs | ● |
| J2 | C-A | Delayed `R/NW`, for the 9918 | ● |
| | C-B | Direct `R/NW`, for the 9918A | |
| J3 | C-A | Direct `NCAS`, for the 9918A | |
| | C-B | Delayed `NCAS`, for the 9918 | ● |
| J4 | C-A, C-B, C-D, C-E, C-F, C-G, C-H, C-I | `NINT` to VI0, VI1, VI2, VI3, VI4, VI5, VI6, VI7 (pins 4 to 11), in that order | open |
| J5 | C-A | Ready signal to `XRDY` (pin 3) | with wait state |
| | C-B | Ready signal to `PRDY` (pin 72) | |
| J6 | C-A | Phase 2 (pin 24) clocks the wait state | ⚠ see Quirks |
| | C-B | Phase 1 (pin 25) clocks the wait state | ⚠ see Quirks |
| J7 | installed | Clock from the board. Removed: external clock | ● |
| J8 | wire | External clock not terminated. A resistor here terminates it | ● |
| J9, J10 | wire | Board clock not terminated. A resistor here terminates it | ● |
| J11 | installed | `NRESET/SYNC` from the board. Removed: from outside | ● |

**Marginalia.** A previous owner marked the setup of one real board: J1 C-B, J2 C-B, J3 C-A, J4
"N/A", J5 C-B, J6 C-A, and J7 to J11 installed. J2 and J3 are the 9918A positions. That board
therefore had a **TMS9918A**.

## 11. PSG I/O ports A and B (pp. 3-4, 3-5)

Each AY-3-8910 I/O port goes to connector P2 through two IC positions: U28 and U29 for port A,
U24 and U27 for port B.

| Installed in the two positions | Port can do |
|---|---|
| Wire jumpers, one for each bit | Input, or output without a buffer |
| 74LS04 inverters | Output only. The data at P2 is **inverted** |

The jumpers for each port, as pin pairs of the empty IC positions:

| Port | Jumpers |
|---|---|
| A | U28: 8–9, 10–11. U29: 1–2, 3–4, 5–6, 8–9, 10–11, 12–13 |
| B | U24: 1–2, 3–4, 5–6, 8–9, 10–11, 12–13. U27: 1–2, 12–13 |

The introduction says that the ports can "easily be used to interface keyboards, joysticks, displays
or other external devices" (PDF page 5). The manual gives no circuit and no program for a joystick. For a circuit
that fits these ports, see [MSX joystick interface](MSX%20Joystick%20Interface.md).

The printed text calls the 74LS04 option "Buffered Output" and does not mention the inversion.
The same owner wrote "output only (inverted)" beside port A. The 74LS04 is an inverter, which
agrees with that note. That owner's board had inverters on port A and jumpers on port B.

## 12. Connectors (pp. 3-6, 3-7)

**P1**, 8 pins:

| Pin | Signal |
|---|---|
| 1 | Ground for video output |
| 2 | Composite video output |
| 3 | `NRESET/SYNC`, 9918A sync input for external video |
| 4 | `CPUCLK`, 9918A color clock output |
| 5 | Amplified sound output |
| 6 | 9918A external video input |
| 7 | Ground for external clock |
| 8 | External 10.7 MHz clock input |

**P2**, 26 pins. The manual does not list pins 1, 4, 12, 25 and 26.

| Data bit | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| Port A pin | 23 | 10 | 9 | 24 | 11 | 22 | 7 | 20 |
| Port B pin | 3 | 5 | 17 | 19 | 21 | 18 | 6 | 8 |

| Pin | Signal |
|---|---|
| 2 | +5 V for external circuits, 100 mA maximum |
| 13 | Digital ground |
| 14 | Sound ground |
| 15 | PSG output, not amplified |
| 16 | Amplified sound output |

The PSG has three voices. The board gives **one** sound signal, amplified by an LM386 (U23) with a
gain of 20 (p. 4-2).

### Audio output (pp. 2-2, 4-2)

The schematic shows two 250 µF capacitors, C33 and C34, **in parallel** between the LM386 and the sound
output. Together they are **500 µF**. The theory section says that the amplifier drives an 8 ohm speaker.
500 µF and 8 ohms make a high-pass filter at 39.8 Hz, with a time constant of 4 ms. The filter removes the
steady level that the PSG gives when a channel has tone and noise both off.

The path before the amplifier is in section 15. The parts list gives 4 V for the two capacitors, and the
schematic gives 6 V.

## 13. Main parts (p. 2-2)

| Position | Part | Use |
|---|---|---|
| U1–U8 | 4116 | 16K × 1 dynamic RAM, the 16 KB of video RAM |
| U9 | 74LS373 | Latch for a VDP before the "A" revision |
| U10 | 74LS04 | Delay circuit for a VDP before the "A" revision |
| U11, U12 | DIP switch, DM8131 | Board address |
| U13 | TMS9918 or TMS9918A | VDP |
| U15 | 74LS74 | Wait state, PSG clock divider |
| U16, U19 | 74LS10 | Select logic |
| U17, U18 | 74LS02 | Select logic |
| U20 | AY-3-8910 | PSG |
| U21, U25 | 74367A | Data drivers, board to processor |
| U22, U26 | 74LS367A | Data drivers, processor to board |
| U14 | 2.2K resistor pack | Pull-ups for the address switches |
| U23 | LM386-1 | Sound amplifier |
| U30 | 7407 | Open-collector buffer for the interrupt. One gate is used |
| U31 | 74LS04 | Clock oscillator |

## 14. Checkout programs (p. 2-8)

The two test programs are in the missing appendices. The checkout text says what they do:

- The video test loads at `100H`. It shows an empty light blue screen, then an empty dark yellow
  screen, and repeats.
- The sound test loads at `200H`. It plays a tone that rises in frequency, and repeats.

## 15. Schematic

The schematic agrees with the manual on the ports, the clocks, P1 and P2, and J1 to J11. This section has what
the manual does not say.

### Select logic

| Signal | Is active when |
|---|---|
| Board select | U12 matches A2–A7, and `SINP` or `SOUT` is 1 |
| VDP `CSR` | Board select, A1 = 1, `PDBIN` = 1 |
| VDP `CSW` | Board select, A1 = 1, `PWR` active |
| VDP `MODE` | A0 = 1 |
| PSG `BC1` | Board select, A1 = 0, A0 = 0, and `PDBIN` = 1 or `PWR` active |
| PSG `BDIR` | Board select, A1 = 0, `PDBIN` = 0, `PWR` active |
| U21 and U25, board to processor | Board select, `PDBIN` = 1 |
| U22 and U26, processor to board | Board select, `SOUT` = 1 |

`BC2` and A8 of the PSG are at +5 V, and A9 is at ground. The PSG is therefore always selected, and `BC1` and
`BDIR` alone give the operation.

TI numbers bit 0 of the VDP as the most significant bit. The board connects `CD0` to bus data bit 7 and `CD7`
to bus data bit 0, so a program sees the usual bit order.

### Sound path

| Part | Connection |
|---|---|
| PSG pins 4, 3 and 38 | Channels A, B and C, **tied together** into one signal |
| R5, 1K | That signal to ground. The signal is also P2 pin 15 |
| R4, 4.7K, and R3, 2.2K | A divider. The amplifier gets 0.32 of the signal |
| C26, 330 pF | Across R3 |
| C28, 2.2 µF | Into LM386 pin 3 |
| R6, 22 ohms, and C30, 0.1 µF | LM386 output to ground |
| C33 and C34, 250 µF each | In parallel, from the LM386 output to P1 pin 5 and P2 pin 16 |

C26 with R3 and R4 is a low-pass filter at about 300 kHz, far above any sound.

### Video output

`COMVID` (VDP pin 36) goes to the base of Q4, a 2N4401 that drives the video output from its emitter. R2 (1K)
is on the base and R1 (150 ohms) is on the emitter. The external video input goes through C22 to `EXTV` (VDP
pin 35), with R9 and R10 for the bias.

## 16. Programs: TONE and KAL

Two 8080 source files came with the schematic. Both use the ports of the manual's examples, with the base at
`80H`, and both start at `100H`. ⚠ The files do not name their author. The comment at the top of TONE says
that it tests the PSG chip.

**TONE** sets register 7 to `FE` (tone on channel A only) and register 8 to `0F` (full volume). It sets
registers 9 and `0A` to 0, and register 1 to 1. It then counts register 0 down from `FF` to 0 and repeats, with a
delay after each step. The tone rises from 219 Hz to 437 Hz, then starts again. This is what the checkout says of the
sound test in Appendix B, but the checkout gives the address `200H`.

**KAL** draws a kaleidoscope in Multicolor mode, which has 64 × 48 blocks. It divides the screen into four
quarters, and draws each block four times, one time in each quarter. The quarters are mirror images.

| VDP register | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| Value | `00` | `E8` | `01` | `1E` | `01` | `0E` | `00` | `11` |

Register 1 also enables the VDP interrupt. KAL has no interrupt routine, so J4 must be open.

KAL has three fixed console addresses: `E606` (status), `E609` (input) and `E60C` (output, never called).
These are the entries of a CP/M BIOS at `E600`. A key changes the pattern, and `Q` jumps to 0. Until the first
key, KAL draws only one block in each quarter, because its pattern value (register D) starts at 0.

## 17. Advertisement (*BYTE*, June 1981, p. 94)

- The complete kit was $350, and the video kit was $320. An assembled board was $100 more.
- **The standard kit had a TMS9918.** The TMS9918A was $25 more.
- "Extended Graphics II Mode" and "Video over Video" are for the TMS9918A.
- The sound range is given as 27 Hz to 111 kHz. This agrees with the PSG clock of 1.789772 MHz.
- The manual had 120 pages. Our scan has 30.

## Quirks worth carrying

- ⚠ **9918 or 9918A.** The parts list says TMS9918A (p. 2-2). The checkout says TMS9918 (p. 2-7).
  The introduction says that Texas Instruments was "currently working on" the 9918A (p. 1-2). The
  text and the typical jumpers fit the 9918, and the marginalia fit a 9918A. The board accepts
  both. The introduction says the 9918A adds a graphics mode, so the choice is visible to a
  program. By June 1981, EDA sold the board with a 9918, and with a 9918A for $25 more (section 17).
- ⚠ **The J4 table has the wrong pin numbers.** It prints VI0 to VI7 as bus pins 3 to 10. The schematic
  gives pins 4 to 11, and pin 3 to `XRDY`. The
  [Altair 8800 Theory of Operation](Altair%208800%20Theory%20of%20Operation.md) agrees with the schematic.
- ⚠ **The typical position of J6 is not settled.** The schematic and the jumper table (p. 3-3) agree that C-A is
  phase 2 and C-B is phase 1. The typical table says C-B and calls it phase 2 (p. 3-4). The assembly text
  says C to B, then says that some processors need C to B (p. 2-6), so one of those is a misprint. The
  owner's board had C-A. The choice moves only the clock edge of the wait state.
- ⚠ **The manual names the wrong interrupt buffer.** The theory section says U31 (p. 4-2). The schematic shows
  U30, a 7407. U31 is a 74LS04 inverter, and all its gates are in the clock circuit.
- **`IN` from BASE+1 is not the PSG data register.** Read the PSG at BASE+0.
- **DIP switches are inverted.** ON is 0.
- **Two part numbers.** The layout shows PN 1002 in the title and PN 1001A in the copper, and so does the board
  photo. The parts list gives PN 1001A to the bare circuit board (p. 2-3).
- The parts list calls the 74LS02 a "triple 3 input NOR gate". The 74LS02 is a quad 2-input NOR.
