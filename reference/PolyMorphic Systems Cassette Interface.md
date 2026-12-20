# PolyMorphic Systems Cassette Interface — Byte standard and Polyphase tape board

Source: [Cassette_Interface_1977.pdf](#)

PolyMorphic Systems, *Cassette Interface: Assembly, Checkout, and Theory*, © 1977 Interactive Products Corporation, 49 PDF pages.
The schematic is drawing 100-045-312 C, © 1976. This is the small board at the rear of a POLY 88. It changes the serial signals of the
processor board to audio for a cassette recorder, and audio back to serial signals. It also switches the recorder motor. It has no port
address and no processor bus connection. This file omits the kit assembly, the parts lists and the cable drawings.

**Not emulated.** The `cassette` unit of the `polycpu` board carries the bytes that this board gives to the 8251. A tape is a file of those
bytes, with no audio. Related files:

- [8080 CPU](PolyMorphic%20Systems%208080%20CPU.md): the 8251, the rate latch at port 04h and the serial sockets
- [POLY 88 Volume II](PolyMorphic%20Systems%20POLY%2088%20Volume%20II.md): the tape records, the loader and the SMD dump program
- [Intel 8251 USART](Intel%208251%20USART.md): the registers of the chip

Page numbers are the printed ones. A page with no number is given as a PDF page. Conflicts are marked ⚠.

---

## 1. Quick reference for emulation

| | Byte standard | Polyphase |
|---|---|---|
| Rate | 300 baud | 2400 baud |
| 8251 mode | asynchronous, ×16 | synchronous, ×1 |
| Transmit clock TXC− from the processor board | 4800 Hz | 2400 Hz |
| Receive clock RXC− | made by this board | made by this board |
| One | 8 cycles of 2400 Hz | one cycle in phase with the clock |
| Zero | 4 cycles of 1200 Hz | one cycle 180° out of phase |
| Character | start bit, 8 data bits, 2 or more stop bits | 8 data bits, after a run of E6h bytes |
| Mode select line | low | high |
| 1024 bytes in monitor 4.0 records (p. 6) | 52 s | about 6½ s |

| Signal | Level | Meaning |
|---|---|---|
| DS+ | low | selects this board, with the ADD jumper in place |
| CTS−, DSR− | low | always, while the board is selected (⚠ DSR− changes in §7) |
| RTS− | low | write motor on |
| DTR− | low | read motor on |

The board drives RXD+, RXC−, CTS− and DSR− from a 74LS257. Those four outputs are off while the board is not selected.

---

## 2. Byte standard (pp. 18–23)

This is the Provisional Audio Cassette Data Interchange Standard of *Byte*, February 1976, pp. 72–73. Ones fill the time between
characters.

**Write.** Two 4027 flip-flops (IC6) divide TXC−. A one divides 4800 Hz by 2, and a zero divides it by 4. R14 and R19 bring the output
down to about 500 mV for the AUX input.

**Read:**

1. IC1, an 8T20 two-way one-shot, gives a short pulse at each zero crossing of the audio.
2. IC2, a 96L02 one-shot that can be triggered again, runs for 312 µs.
3. Ones have a crossing each 208 µs, so IC2 never ends. Zeros have a crossing each 416 µs, so it ends each time.
4. IC3, a 4013 flip-flop, samples IC2 at each pulse. Its output is RXD+.

**Receive clock.** The 8251 needs 16 clocks for each bit. A one has 16 zero crossings. A zero has only 8, so the board adds a pulse at
each of the 8 IC2 time-outs. These 16 clocks are not evenly spaced. Each pulse is about 1 µs.

- ⚠ P. 20 gives 700 µs for the IC1 pulse. That is longer than the 208 µs between crossings, so it cannot be right. R11 and C1 (2.2K and
  0.05 µF) have a time constant of 110 µs. The value is probably 70 µs.
- ⚠ P. 20 calls 312 µs "3/4 of the period" of 1200 Hz. It is 3/4 of **half** a period (416 µs).

Monitor 4.0 sets mode byte CEh, which is 8 bits, no parity, 2 stop bits and ×16. That agrees with p. 18.

---

## 3. Polyphase (pp. 26–29)

Polyphase is the PolyMorphic name for phase encoding, also called biphase or Manchester. It needs a better recorder than the Byte
standard does.

**Write.** One exclusive OR gate (IC5) combines the data and TXC−.

**Read:**

1. IC1 runs for 312 µs, which is 3/4 of a bit cell.
2. The end of that time clocks the 8251, which samples the polarity of the audio.
3. A transition in the middle of a bit cell comes while IC1 runs, so IC1 ignores it.

**Lock.** In a run of ones or zeros, IC1 can start on the wrong transition, in the middle of a cell. A change from 1 to 0 has no transition
in the middle of the cell, so IC1 then locks to the edges. Each record starts with E6h bytes, which have that change.

**Polarity.** A recorder that inverts the audio inverts the data. JMP2 and JMP3 correct this (§5). The Byte standard counts zero
crossings, so its data does not depend on polarity.

---

## 4. Connectors (schematic, p. 30)

**J1, a 14-pin plug to a serial socket of the processor board:**

| Pin | Signal | Direction at this board |
|---|---|---|
| 1 | TXD+ | in |
| 2 | RXD+ | out |
| 3 | RTS− | in |
| 4 | CTS− | out |
| 5 | DTR− | in |
| 6 | DSR−. **Mode select in, after the change in §7.** | out |
| 7 | TXC− | in |
| 8 | RXC− | out |
| 9 | DS+ | in |
| 10 | ground | |
| 11 | −5 V | in |
| 14 | +5 V | in |

**Recorder side:**

| Pin | Signal | Use |
|---|---|---|
| 1 | MON | audio from the recorder, nominal 2 V p-p |
| 3 | WRBYTE | Byte audio to the recorder |
| 5 | WRBIPH | Polyphase audio to the recorder |
| 7 | SW | mode select: ground it for Byte |
| 9 | WMC− | write motor control |
| 11 | RMC− | read motor control |
| 14, 16, 18, 20, 22, 24 | ground | |

The two write outputs are separate pins. The change in §7 joins them.

---

## 5. Jumpers

| Jumper | As supplied | Effect |
|---|---|---|
| ADD | connected by a trace | Connected: the board is device 0. Cut: device 1. |
| JMP1 | connected by a trace | Connected: Byte standard. Open: Polyphase. A switch can replace it. |
| JMP2 | center to + | Polarity of Polyphase read. Use − for a recorder that inverts on playback. |
| JMP3 | center to + | Polarity of Polyphase write. Use − for a recorder that inverts when it records. |

The monitor loads tapes from device 0 (p. 23). Device select is bit D4 of the latch at port 04h on the processor board. A second cassette
board can be device 1.

⚠ P. 25 names the multiplexer IC5 in its first sentence. The schematic and the rest of p. 25 give **IC4**, a 74LS257. IC5 is the 74LS86.

---

## 6. Motor control (pp. 24, A1–A2)

IC7, a 75453, has two open-collector outputs. Each one connects to ground when the board is selected and its 8251 output is low. The limits
are 330 mA and 30 V DC.

| 8251 command bit | Line | Output |
|---|---|---|
| D5, RTS | RTS− | WMC−, write motor |
| D1, DTR | DTR− | RMC−, read motor |

The direct connection is only for a recorder with a positive motor supply and the remote jack between the motor and ground (type A). Types
B, C and D need a transistor or a relay. A wrong connection destroys IC7.

---

## 7. Drawing 105251: change for boards up to revision 1.2 (PDF pp. 46–49)

**The purpose is not written on the drawing. The connections show it: software selects the tape standard.** This table follows the steps on
the schematic:

| Steps | Result |
|---|---|
| 5, 9 | J1 pin 6 no longer carries DSR−. It drives the mode select input, IC4 pin 1. |
| 1, 3, 4, 6, 7, 10, 11, 12 | One section of IC4 now selects the Byte or the Polyphase write signal, for one audio output. |
| 2 | R18 changes from 100K to 82K, ¼ W. |
| 8 | IC4 pin 13 goes to pin 8 (ground), because step 4 cuts its earlier connection. |
| 13 | Cuts jumper 1, so that J1 pin 6 has control. |
| 14 | Cuts jumper 2. See below. |

[Drawing 105252](PolyMorphic%20Systems%20POLY%2088%20Volume%20II.md) is the change to the processor board that matches it. It connects pin
6 of the cassette socket to the rate latch. On the Rev C processor board, bit D0 of the rate code is the speed select:
code 06h (300 baud) has D0 = 0 for Byte, and 05h (2400 baud) has D0 = 1 for Polyphase. The levels agree with IC4 pin 1.

- With this change, the cassette socket has no DSR signal. Software cannot use DSR to find the cassette board.
- ⚠ Step 14 is not settled. The drawing shows a link of two pads, but JMP2 on the schematic has three. The scan does not say which link it is.
- ⚠ The first sheet of the drawing is not in the scan. The list of steps is page 2.

---

## 8. Setup (pp. 15–17)

| Adjustment | Sets | Measure at | Correct value |
|---|---|---|---|
| R27 (100K) | Byte: IC2 time, 312 µs | TP1 | 3/4 of the voltage for a constant high, with IC5 pin 9 grounded (zeros) |
| R26 (20K) | Polyphase: IC1 time, 312 µs | TP3 | 1/4 of the voltage with IC1 removed |

In Byte mode, Q1 connects across R26 and removes it from the circuit. The last adjustment is to read data, find the two settings where errors
start, and set the control to the center.

The Polyphase setup uses this program, for monitor 4.0. It sends 55h continuously:

| Address | Bytes | Code |
|---|---|---|
| 0D00 | `21 18 0D` | `LXI H,TISR` |
| 0D03 | `22 16 0C` | `SHLD SRA4` |
| 0D06 | `CD AD 02` | `CALL SETUP` |
| 0D09 | `05 AA 40 0C E6 E6 00` | rate code, false sync, reset, mode, two sync characters, end |
| 0D10 | `3E 21` | `MVI A,21H` (RTS and transmitter on) |
| 0D12 | `D3 01` | `OUT 1` |
| 0D14 | `76` | `LOOP: HLT` |
| 0D15 | `C3 14 0D` | `JMP LOOP` |
| 0D18 | `3E 55` | `TISR: MVI A,55H` |
| 0D1A | `D3 00` | `OUT 0` |
| 0D1C | `C3 64 00` | `JMP IORET` |

`SETUP`, `SRA4`, `IORET` and the seven setup bytes agree with the listing in `roms/POLYMON40/`.

---

## 9. Recorder (pp. 6, B1)

- Set one tone control to full treble. Set two or three tone controls to the center.
- Set the volume for 2 V p-p. Without an oscilloscope, use the middle of the range that reads with no errors.
- PolyMorphic recommended only the Superscope C103 and C104 for Polyphase.

Appendix E has SMD, the Small Dumper for monitor 4.0. Its documentation (12/30/76) and its listing (12/29/76) have the same dates as the ones in
[Volume II](PolyMorphic%20Systems%20POLY%2088%20Volume%20II.md) §9. The scan is not clear enough to compare every byte as text.

---

## Quirks worth carrying

- The **receive clock comes from the tape**. With no tape signal, the 8251 gets no receive clock.
- In the Byte standard, the 16 receive clocks of a zero are not evenly spaced.
- CTS− is always low while the board is selected. It gives no information about the recorder.
- DSR− is low on an unchanged board. After drawing 105251, the same pin is the mode select **input**.
- An unchanged board selects the standard with a jumper or a switch. The rate code from software does not change it.
- RTS is the write motor and DTR is the read motor. The 8251 uses neither one for a handshake here.
- ⚠ The 700 µs pulse on p. 20 cannot be right.
- ⚠ Step 14 of drawing 105251 is not settled.
