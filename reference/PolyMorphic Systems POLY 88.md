# PolyMorphic Systems POLY 88 — the 1976 machine: chassis, backplane, power supply and boards

Source: [System_Volume_I_1976.pdf](#), from deramp.com

PolyMorphic Systems (Interactive Products Corporation, Goleta, California) sold the POLY 88 as a kit
or assembled. The source is *POLY 88 Microcomputer System, Volume I: Assembly, Test, and Theory of
Hardware*, © 1976 IPC, 72 PDF pages. It covers the whole machine: the cabinet, the backplane, the
power supply, the processor board and the video board. This file keeps the facts about the machine,
and the facts about the **first** processor board. It omits the assembly steps, the parts lists, the
video fault-finding section and the chip pinouts.

**Emulated** as the `poly88` machine (`machines/poly88.toml`). It has the VTI, as the `polyvti` board, and
the Rev C processor board, as the `polycpu` board. It also has 56K of RAM. The `poly8813` machine adds the single-density
disk controller, as the `polysd` board. Neither machine has the first processor board, the cassette
and printer interface boards, or the bus request pins. Each board has its own file, and those files have the registers
and the ports:

- [PolyMorphic Systems 8080 CPU](PolyMorphic%20Systems%208080%20CPU.md), from 1977 documents
- [PolyMorphic Systems Video Terminal Interface](PolyMorphic%20Systems%20Video%20Terminal%20Interface.md)
  ("VTI")
- [PolyMorphic Systems Cassette Interface](PolyMorphic%20Systems%20Cassette%20Interface.md), which is not emulated

Page numbers are the printed ones. A page with no number is given as a PDF page. Conflicts are marked ⚠.

**The scan is not complete:**

- ⚠ Printed pp. 45–52 are missing. They held the video theory and the processor block diagram.
- ⚠ Erratum 8 is missing. Page E-2 ends at 7 and page E-3 starts at 9.
- The software is in Volume II: see
  [PolyMorphic Systems POLY 88 Volume II](PolyMorphic%20Systems%20POLY%2088%20Volume%20II.md).

---

## 1. Quick reference for emulation

| Item | Value |
|------|-------|
| Bus | S-100, 5 slots |
| Boards supplied | processor board and VTI |
| Processor clock | 16.5888 MHz ÷ 9 = 1.8432 MHz |
| Processor board memory | 0000h–0FFFh: ROM at 0000h, RAM at 0C00h |
| Processor board ports | 00h–0Fh |
| ROM supplied | one 2708 (1K), the monitor. The other two sockets are empty. |
| Video RAM | F800h |
| Keyboard port | F8h, interrupt on VI2 |
| Serial port | **an option**: the 8251, the rate generator and their parts come in a separate bag |
| Line clock | 50/60 Hz on bus pin 55, **from the power supply** |
| Front panel | a power switch and a reset button. No address or data switches. |
| Halt lamp | the lamp in the reset button, lit while the processor is halted |
| After reset | the screen clears, and a prompt appears at the top left |

The manual names no memory board. The RAM in this machine is 512 bytes on the processor board and
up to 1K on the VTI. A later ROM, [Polex](Polex.md), lets this machine run CP/M with a 64K RAM board.
That file has the memory map.

---

## 2. Backplane and power supply (Figure A1; drawing 90021, PDF p. 58)

The backplane has five positions, J1 to J5. The kit supplies two connectors, and more are an option
(pp. 2–3, 9). Pads along one edge take a connector that joins the bus to a second chassis (p. 13).

| Pin | Signal | Source | No-load test value (p. 14) |
|---|---|---|---|
| 1, 51 | +8 V | 17,000 µF | +8 to +10 V |
| 2 | +16 V | 2,000 µF | +18 to +22 V |
| 52 | −16 V | 1,000 µF | −18 to −22 V |
| 50, 100 | ground | | |
| 55 | `RTC` | transformer (§3) | |
| 48 | `SHLTA` | from the processor board; drives the lamp (§4) | |
| 75 | `PRESET` | reset button (§4) | |

The drawing prints the names `+VCC`, `+VDD` and `−VBB` for the supplies. The values +8, +16 and −16
on it are handwritten. The processor board schematic prints the same values for these pins.

The drawing is dated 10/19/76. It gives one transformer wiring for 105–130 V and one for 210–260 V,
both at 50–60 Hz.

---

## 3. Line clock, bus pin 55

**The POLY 88 power supply drives pin 55.** The circuit on drawing 90021 is:

1. One end of the +8 V transformer winding, ahead of the rectifier diode D1, feeds R5 (100 ohms).
2. R4 (100 ohms) to ground makes a divider with R5.
3. D7 removes the negative half of the sine wave. C4 (0.1 µF) filters it.

The result is one positive pulse in each cycle of the AC line. On the processor board, the end of
the pulse sets the interrupt latch. The rate is 60 interrupts a second, or 50 on a 50 Hz line.

- The latch circuit is the same as on the 1977 Rev C sheet. The **falling** edge of pin 55 sets it.
  ⚠ P. 56 says that the positive-going edge does.
- ⚠ P. 56 says that the latch output at pad A "may be tied" to the interrupt lines, and the
  schematic draws no connection. The 1977 manual has a factory jumper from pad A to VI1.
- **Erratum 6: the clock runs too fast on some machines.** The fix is a 0.1 µF capacitor from pin 9
  to pin 7 of IC20. Pin 9 is the clock input and pin 7 is ground. The manual gives no cause. An
  emulated clock does not need the fix.

The Rev 1.2 VTI schematic in this manual has no connection to pin 55. In a 1976 POLY 88, the power
supply is therefore the only source. VTI board F does drive pin 55, and no source says how the two
were used together.

---

## 4. Reset button and halt lamp (drawing 90021)

- The button connects `PRESET` (pin 75) to ground. On the processor board a resistor and a capacitor
  also hold pin 75 low for a moment at power-on (p. 53).
- The lamp is in the same button. Transistor Q1 lights it while `SHLTA` (pin 48) is high. The
  processor board drives `SHLTA` from the 8080 halt status.

---

## 5. Settings as supplied

| Board | Setting | Value | Page |
|---|---|---|---|
| Processor | base address, pad J | 0000h, as drawn | PDF 59 |
| Processor | jumper F | **installed by the builder**. It connects φ2 to bus pin 24. | 18 |
| VTI | address switch | five switches nearest the bus connector OFF, the other two ON: F800h | 25 |
| VTI | line length, `JMP4` | 64 characters | 24 |
| VTI | interrupt, `JMP2` | VI2 | 24 |
| VTI | strobe, `JMP7` | `−` pad, for a strobe that is normally low | 28 |
| VTI | J1 pin 14, `JMP8` | +5 V | 27 |

- The VTI takes its sweep clock from bus pin 49, which the processor board drives with φ2
  (1.8432 MHz). With no clock on pin 49 there is no display (p. 29).
- Four of the eight video RAM chips, IC23 to IC26, are the memory option. The screen RAM is ½K or 1K
  (pp. 7, 23, 24).
- Jumpers 1, 2, 3, 5 and 6 are for use of the VTI in other machines (p. 23).

### Keyboard status (pp. 27–28)

The VTI gives two ways to find a key: the interrupt, and the status port. In the status port, bit 0
is the interrupt request latch and bit 7 is the strobe. The VTI file has the polarity and the port
number.

### Keyboard connector at the rear of the chassis (erratum 7)

| 25-pin connector | VTI socket J1 | Signal |
|---|---|---|
| 1–8 | 1–8 | data 0 to data 7 |
| 9 | 9 | strobe |
| 10–13 | none | |
| 14–22 | 10, 11, 12 | ground |
| 23 | 13 | optional negative supply |
| 25 | 14 | +5 V |

The table in the manual does not list pin 24.

---

## 6. The 1976 processor board against Rev C

The schematic on PDF p. 59 is drawing 90014 with no revision letter, approved June 25, 1976. The
processor board file uses Rev C of the same drawing, from December 1977.

### The same on both

- The memory map, the port map and the repeat of the RAM at + 200h.
- 8251 C/D̄ is A0: data at port 0, control at port 1.
- Baud latch bits D0–D5, and its clear at reset.
- The single-step count, and the mask of VI0–VI7 while it is armed.
- The memory disable needs a change from trace HH to pad H.
- The grounded HOLD input.
- A connection is drawn between the bus and the encoder **at VI2 only**. VI2 is the keyboard.

### Different in 1976

| Item | 1976 sheet | Rev C |
|---|---|---|
| Pad for base 8000h | **T** | R |
| Pad for base E000h | S | S |
| 8251 interrupt gate | TxRDY, RxRDY, SYNDET **and TxEMPTY** | no TxEMPTY |
| Pin 44, `SM1` | not driven | driven |
| Pin 27, `WAIT` | not driven | through jumpers |
| Pin 96, `SINTA` | always driven | jumper option |
| Pin 97, `SWO` | driven | driven |

- The pad names explain a conflict in the 1977 manual. Its table on pp. 32–33 gives T for 8000h,
  which is the 1976 name.
- With TxEMPTY in the gate, VI3 is also low while both transmit registers of the 8251 are empty.

### Errors in the text of the theory section

- ⚠ P. 56 names both `D5` and `D6` as the single-step input. The schematic connects **D5**, which is
  the 8080 M1 status bit.
- ⚠ P. 53 and the schematic call the status latch IC12. The parts list (p. 16) and the board layout
  (Figure A-3) give **IC17**. IC12 is the 74LS04.
- ⚠ P. 55 says that IC2 decodes A8 for the RAM. The schematic uses an inverter, a 74LS04. IC2 is the
  interrupt encoder.

---

## 7. Video timing in this manual

⚠ **Pp. 38–42 give sweep numbers for a 2 MHz machine**, although the pages are marked Rev 1.2. They
give 58½ µs for a sweep and 277 sweeps for a frame (16.205 ms).

| Case | Sweep |
|---|---|
| 2 MHz ÷ 117 | 58.5 µs, the number in the text |
| 1.8432 MHz ÷ 117 | **63.5 µs, the real POLY 88** |

The VTI file has the frame count for a Rev 1.2 board. Do not use 277 for this machine.

---

## Quirks worth carrying

- The power supply makes the line clock on pin 55. The 1976 video board does not.
- The reset button lamp is a halt lamp.
- The serial port is an option. A basic machine has no 8251.
- A basic machine has one 1K ROM. The other two sockets are empty.
- ⚠ The 1976 board also puts TxEMPTY on the serial interrupt.
- ⚠ Pad T is 8000h on the 1976 board. Pad R is 8000h on Rev C.
- ⚠ The sweep times on pp. 38–42 are for a 2 MHz clock.
- ⚠ Printed pp. 45–52 and erratum 8 are not in the scan.
