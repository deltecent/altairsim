# PolyMorphic Systems 8080 CPU — the processor board of the POLY 88 and System 88

Sources, all from deramp.com:

- [CPU_Theory_of_Operation.pdf](#): *Central Processor Unit Theory of Operation*, part 810112, © 1977 Interactive Products Corporation, 52 PDF pages. "Theory" below.
- [CPU Schematic Rev C.pdf](#): drawing 90014 Rev C, 12-7-77, one sheet. "Schematic" below.
- [Differences_Between_POLY_88_Bus_and_Altair_Bus.pdf](#): 5 pages. "Bus sheet" below.
- [CPU Board Mod 2 SM1_Wait.pdf](#): drawing 104933, 10-11-77.
- [CPU Interrupt Mod.pdf](#): drawing 130527 Rev E, 8-13-80.
- [CPU Rev F Note.txt](#): a modern repair note for a Rev F board.
- [MemoryIntsUarts.pdf](#): *Memory Addressing, Vectored Interrupt, and Serial I/O*, 29 pages, last
  sheet dated 10-19-76. "1976 note" below.
- [Memory_Functions_of_the_Poly_88_CPU.pdf](#): *Memory Functions of the Poly 88 CPU*, undated,
  6 pages. "Memory note" below. Theory pp. 38–40 use most of its text again.

PolyMorphic Systems (Interactive Products Corporation, Santa Barbara, California) made this
S-100 board for the POLY 88 and System 88. It holds an 8080A, 512 bytes of RAM, three ROM
sockets, an 8251 USART, a line-frequency clock, a single-step circuit and a vectored interrupt
encoder. This file keeps what an emulator needs. It omits the 8080 tutorial, the instruction
tables and the soldering steps. The contents of the ROMs are not in these sources.

**Emulated** as the `polycpu` board (`docs/boards/polymorphic-cpu.md`), as a Rev C board. The `poly88`
machine has it, with monitor 4.0 (`roms/POLYMON40/`). The video and keyboard board is in
[PolyMorphic Systems Video Terminal Interface](PolyMorphic%20Systems%20Video%20Terminal%20Interface.md).
The chassis, the power supply and the first (1976) version of this board are in
[PolyMorphic Systems POLY 88](PolyMorphic%20Systems%20POLY%2088.md). [Polex](Polex.md) is a modern ROM for
this board, and its source code adds three facts here: latch bit D6 (§4), an 8251 read (§5) and pad J
(§8).

Where the sources disagree, the Schematic decides. Each such case is marked ⚠. Page numbers are
the printed ones. In the Theory PDF, PDF page = printed page + 3. The 1976 note has no printed page
numbers, so its page numbers are PDF pages.

---

## 1. Quick reference for emulation

| Item | Value |
|------|-------|
| Processor | 8080A with an 8224 clock generator |
| Clock | 16.5888 MHz crystal ÷ 9 = **1.8432 MHz**, 542.5 ns per state (Theory p. 2: about 540 ns) |
| Onboard block | 4K of memory and 16 I/O ports, moved together by one jumper |
| Factory base | memory **0000h**, ports **00h** |
| ROM | three 1K sockets (2708 or 2308) at base + 000h, 400h, 800h |
| RAM | 512 bytes at base + C00h, **repeated at base + E00h** |
| Serial | one 8251: **data at port 0, control and status at port 1**, shared by two devices |
| Baud latch | port 4, write only, cleared by reset |
| Line clock | 50/60 Hz interrupt, cleared by a write to port 8 |
| Single step | armed by a write to port 0Ch |
| Interrupts | 8 lines, active low. **VI7 is highest. VI*n* gives RST (7 − *n*).** |
| Reset | the processor starts at 0000h, in ROM 1. There is no power-on jump. |
| Wait states | none for an onboard access |

⚠ **The interrupt order is the reverse of the [MITS 88-VI](88-VI-RTC.md)**, where VI0 is highest
and VI*n* gives RST *n*.

---

## 2. Memory map (Theory p. 41, Schematic IC35 and IC36)

| Base 0000h | Base 8000h | Base E000h | Function |
|---|---|---|---|
| 0000–03FF | 8000–83FF | E000–E3FF | ROM 1 (IC27) |
| 0400–07FF | 8400–87FF | E400–E7FF | ROM 2 (IC26) |
| 0800–0BFF | 8800–8BFF | E800–EBFF | ROM 3 (IC25) |
| 0C00–0DFF | 8C00–8DFF | EC00–EDFF | RAM, 512 bytes |
| 0E00–0FFF | 8E00–8FFF | EE00–EFFF | the same RAM again (A9 is not decoded) |

- The PolyMorphic monitor ROM works only at base 0000h (Theory p. 40).
- **Reads:** an onboard address reads onboard memory. The board ignores the bus data.
- **Writes:** the bus write strobe (`MWRITE`, pin 68) is not blocked for an onboard address. A
  write to onboard RAM or ROM **also writes to a memory board at the same address** (Theory
  p. 39 and Schematic). A write does not change a ROM.
- An empty ROM socket reads FFh. Pull-up resistors R24–R31 hold the internal data bus high.
  This is from the Schematic. The Theory does not say it.
- An interrupt acknowledge cycle does not read onboard memory. The onboard decoder (IC36) is off
  while `INTA` is high (Memory note p. 2).

### Base address jumper

| Base | Pad | Evidence |
|---|---|---|
| 0000h | J (factory trace) | all sources |
| 8000h | **R** | IC35 pin 14, output 1. IC35 input A0 is A15. |
| E000h | **S** | IC35 pin 7, output 7 |

⚠ The Theory names these pads three ways. P. 40 gives R = 8000h and S = E000h, and the Schematic
agrees. The table on pp. 32–33 gives T = 8000h and S = E000h. Figure 14 on p. 41 gives S = 8000h
and R = E000h, which is wrong. The 1976 schematic has T = 8000h and S = E000h, so `T` is the older
name ([PolyMorphic Systems POLY 88](PolyMorphic%20Systems%20POLY%2088.md) §6). The 1976 note has the
same conflict: p. 19 gives T = 8000h and S = E000h, and Figure 1 on p. 5 has them reversed. The Memory
note (p. 4) explains the two names: pad R on the board is IC35 pin 14, and the schematic of that time
labels it `T`.

⚠ The 1976 note says on p. 2 that address bit 8 is not decoded for the RAM. Its Figure 1 says bit 9.
Bit 9 is right: the example on p. 2 is that D7Fh and F7Fh are the same byte.

---

## 3. I/O map (Schematic IC36)

The 8080 puts the port number on A0–A7 and on A8–A15. The board decodes the upper copy for the
base and the function. The ports therefore move with the memory base: 00h, 80h or E0h.

| Base 00h | Base 80h | Base E0h | Read | Write |
|---|---|---|---|---|
| 0, 2 | 80, 82 | E0, E2 | 8251 received data | 8251 transmit data |
| 1, 3 | 81, 83 | E1, E3 | 8251 status | 8251 mode or command |
| 4–7 | 84–87 | E4–E7 | unused | baud latch (§4) |
| 8–B | 88–8B | E8–EB | unused | clear the line clock (§6) |
| C–F | 8C–8F | EC–EF | unused | arm single step (§7) |

⚠ **Figure 14 (p. 41) has the 8251 ports the wrong way round.** It gives status at 0 and data at 1.
Pp. 28 and 32 give data at 0 and status at 1. The Schematic decides: the 8251 C/D̄ pin (pin 12)
connects to A0, and C/D̄ high selects control. Figure 1 of the 1976 note (p. 5) has the same error, and
pp. 16 and 19 of that note give data at 0 and status at 1.

An unused port reads FFh on the Schematic, because the onboard decode blocks the bus and the
pull-ups hold the internal bus high. The clock and single-step ports ignore the data byte.

---

## 4. Baud latch, port 4 (IC30, Theory pp. 33–35, 39)

A write-only 6-bit latch (74LS174). Power-on and the reset button set it to 0.

| Bit | Function |
|---|---|
| D7, D6 | unused on Rev C. ⚠ On a **Rev F** board, D6 does the work of D5. |
| D5 | 1 = disable the onboard **memory**. **No effect without a jumper change** (§8). |
| D4 | serial device: 0 = cassette, 1 = printer (RS-232 or current loop) |
| D3–D0 | baud rate code |

The rate generator is an MM5307AA. Its clock is φ2 ÷ 2 = 921.6 kHz (Schematic IC38). The 8251
mode word sets the ×1, ×16 or ×64 factor.

| Code | ×1 | ×16 | ×64 |
|---|---|---|---|
| 0 | off | off | off |
| 1 | 800 | 50 | 12.5 |
| 2 | 1200 | 75 | 18.75 |
| 3 | 1760 | 110 | 27.5 |
| 4 | 2152 | 134.5 | 33.62 |
| 5 | 2400 | 150 | 37.5 |
| 6 | 4800 | 300 | 75 |
| 7 | 9600 | 600 | 150 |
| 8 | 14400 | 900 | 225 |
| 9 | 19200 | 1200 | 300 |
| A | 28800 | 1800 | 450 |
| B | 38400 | 2400 | 600 |
| C | 57600 | 3600 | 900 |
| D | — | 4800 | 1200 |
| E | — | 7200 | 1800 |
| F | — | 9600 | 2400 |

Synchronous mode always uses the ×1 column.

⚠ The Rev F use of D6 comes from the [Polex](Polex.md) source (2014), which writes 1 to both D5 and D6. It
also says that a 1 in D7 hangs Polex on a Rev F board, for an unknown reason. No Rev F schematic is in
hand.

The rate generator also runs for codes D, E and F. Its output is 76.8, 115.2 and 153.6 kHz (Memory note
p. 6). The table has no ×1 rate for these codes, because the limit at ×1 is 56,000 Hz (Theory p. 45).

---

## 5. Serial port

The registers of the chip are in [Intel 8251 USART](Intel%208251%20USART.md). This section covers
the board wiring only.

- One 8251 serves two 14-pin sockets. Each socket goes to a small interface board at the rear of
  the chassis. Those boards do not connect to the S-100 bus.
- Latch bit D4 selects the device. The selected board drives the receive data, receive clock, CTS
  and DSR lines. The sockets are not decoded: D4 goes to both on pin 9, and each interface board
  decides whether it is selected (Theory pp. 35–36). The interface board also gates TXD, TXC, RTS and
  DTR with the device select, so the other device gets none of them (Theory p. 35, 1976 note p. 20).
- The transmit clock comes from the rate generator. **The receive clock comes from the interface
  board**, not from the rate generator.
- The POC signal resets the 8251. The 8251 clock input is φ2.

| Pin | Signal | Direction at the CPU board |
|---|---|---|
| 1 | TXD | out |
| 2 | RXD | in |
| 3 | RTS | out |
| 4 | CTS | in |
| 5 | DTR | out |
| 6 | DSR on the printer socket. **Speed select on the cassette socket.** | in; out |
| 7 | TXC | out |
| 8 | RXC | in |
| 9 | device select (latch D4) | out |
| 10 | ground | |
| 11–14 | −5 V, −12 V, +12 V, +5 V | out |

Cassette speed select is **latch bit D0**, the low bit of the baud code (Schematic net `BR0`). The
value 0 selects the Byte standard and 1 selects PolyPhase (Theory p. 44). The Byte interface is
isosynchronous: asynchronous characters on the clock of the interface board. PolyPhase is
synchronous at 2400 baud (Theory pp. 23–25). For example, code 5 is 2400 baud at ×1 and is odd.
Code 6 is 300 baud at ×16 and is even. The board itself is in
[PolyMorphic Systems Cassette Interface](PolyMorphic%20Systems%20Cassette%20Interface.md). Boards up to revision 1.2 need drawing
105251 before they respond to the speed select.
⚠ The 1976 note (p. 7) lists a "1200 baud bi-phase" cassette interface in place of the 2400 baud
PolyPhase. The sources do not say if it is an earlier board or an error.

**Interrupt:** TxRDY, RxRDY and SYNDET are ORed, and drive VI3 through jumper K.
TxEMPTY is not in the OR. On the 1976 schematic it is, but the 1976 note (p. 18) lists only the other
three.

⚠ **The correct state of jumper K depends on the version of the monitor ROM** (1976 note p. 18):

| Monitor | Jumper K |
|---|---|
| 2.0, 2.2 | **cut**: the 8251 does not interrupt |
| 3.0 | **connected** |
| 4.0 | **connected** ([Volume II](PolyMorphic%20Systems%20POLY%2088%20Volume%20II.md) p. 74). Its vector for VI3 reads the 8251. |

The Theory (p. 35) says only that the monitor ROM needs jumper K, and gives no version. In the 1976
note, K is a trace that the owner cuts. In the Theory, K is a jumper that the owner adds.

⚠ The [Polex](Polex.md) source says that a program can read the 8251 only while the onboard memory is on.
On the Schematic a read works in both states (§8). This is not settled.

**Programming the 8251** (1976 note pp. 16, 18, 22):

- Command bit RxE masks RxRDY only. The receiver always runs, so it can hold one or two old
  characters. After a program sets RxE, it reads the data port and discards the result.
- Transmit data and commands share one input register. A command written while TxRDY is low
  overwrites a character that waits in that register.
- If the state of the 8251 is unknown, write 00h to the control port three times, then write the
  internal reset command. Without the three writes, the 8251 can take the reset command as a SYN
  character.

⚠ Two misprints in the 8251 text. P. 28 says that command bit 2 sets DTR. Figure 10 gives **D1**,
which agrees with the Intel data sheet. P. 31 gives "D1 D0 = 00" for asynchronous mode. The value
00 is synchronous mode.

---

## 6. Line-frequency clock (Theory pp. 36–37, 41)

- Bus pin 55 (`RTC`) carries a half-wave rectified or TTL 50/60 Hz signal from the power supply.
  The POLY 88 circuit is in [PolyMorphic Systems POLY 88](PolyMorphic%20Systems%20POLY%2088.md) §3.
- Each cycle sets a latch, and the latch pulls its interrupt line low. The latch stays set until a
  program writes any value to port 8.
- The output goes to **VI1 (address 30h)** through a factory jumper from pad A. PolyMorphic
  software needs this jumper.
- Reset does not clear the latch. Its state at power-on is not defined (Schematic IC10).
- ⚠ The Theory says that the positive-going edge sets the latch. On the Schematic an inverting
  Schmitt gate (IC20) is ahead of the latch, so the **falling** edge of pin 55 sets it. The rate is
  one interrupt per cycle with either reading.

The sample service routine (Theory p. 37) does `OUT 8` first, then counts, and does `EI` and `RET`
last.

---

## 7. Single step (Theory p. 36, Schematic IC38 and IC41)

1. A write to port 0Ch arms the circuit. The priority encoder is disabled, which masks VI0–VI7.
2. The circuit counts two instruction fetches (M1 cycles) after the write. The first is normally
   the `RET` to the program under test. The second is one instruction of that program.
3. The second fetch raises the 8080 interrupt request. The 8080 takes it at the end of that
   instruction.
4. The disabled encoder reads as RST 7. The processor goes to **0038h**.
5. The end of the interrupt acknowledge disarms the circuit, and VI0–VI7 can request again.
   Interrupts stay disabled in the 8080 until an `EI`.

- Reset disarms the circuit.
- The Theory says that single step uses VI0. On the Schematic it does not drive the VI0 line. It
  shares the VI0 vector, because a disabled encoder and an active VI0 both give RST 7.
- If interrupts are disabled in the 8080, the request and the mask stay until an `EI` or a reset.
  This follows from the Schematic. The Theory does not say it.

---

## 8. Onboard memory disable and phantom (Theory pp. 38–39, Schematic IC11, IC12, IC35)

**On an unmodified board, latch bit D5 does nothing.** Trace HH grounds the enable of the onboard
decoder. To use D5, cut trace HH and connect its ungrounded pad to pad H.

After that change:

- D5 = 1 removes all onboard memory, ROM and RAM. Bus memory answers at those addresses.
- **The onboard I/O ports still work.** Gate IC11 blocks the disable during `IN` and `OUT`. A
  program can therefore write port 4 again to return the onboard memory.
- D5 = 0 or a reset returns the onboard memory. After a reset, the monitor ROM writes its own value to
  the latch (Theory p. 39).
- The monitor ROM is off while D5 = 1. A program must have its own keyboard, video and cassette
  routines in bus memory.

This code disables the onboard memory (Theory p. 39). It also sets the baud code and the device select
to 0, because all six bits are in one latch:

```
MVI  A,20H
OUT  4
```

⚠ The Memory note (p. 3) has the level of IC11 pin 13 reversed. It says that the pin goes low when
D5 = 1 and no `IN` or `OUT` runs, and that a low level enables the decoder. That would turn the memory
on. On the Schematic, IC11 is a NOR gate and inverter IC12 drives one input, so the pin goes **high**
and turns the decoder off. Figure 1 of the Memory note (p. 6) agrees with the Schematic.

For a memory board with a phantom input, the Theory adds a wire from IC12 pin 6 to bus pin 67. It
stops a write to onboard RAM from also reaching that board. Without the wire, each stack write by the
monitor also changes that board. The memory boards that PolyMorphic made have this input (Memory note
p. 1).
⚠ That wire is **high** when the onboard memory is on, and the Theory (p. 39) assumes a memory
board that pin 67 disables when **high**. Both pin lists call the signal `PHANTOM-`, which is
active low. **[Polex](Polex.md) corrects the wire: it goes from pin 67 to pad J.** On the Schematic, pad J is
`ONBD-`, which is low only while the processor addresses the onboard block. That gives the active-low
signal that the pin lists name, and it needs no special memory board.
⚠ The Bus sheet says pin 67 disables "RAM and I/O addressing". The Theory (p. 43) says RAM only,
and marks it as a jumper option. The CPU board has no circuit that obeys pin 67 in either case.

---

## 9. Vectored interrupts (IC2, 74148; Theory pp. 36–37)

| Line | Bus pin | Priority | RST | Address | Use |
|---|---|---|---|---|---|
| VI7 | 11 | highest | 0 | 00h | same address as reset, so normally not used |
| VI6 | 10 | | 1 | 08h | |
| VI5 | 9 | | 2 | 10h | |
| VI4 | 8 | | 3 | 18h | |
| VI3 | 7 | | 4 | 20h | 8251, jumper K |
| VI2 | 6 | | 5 | 28h | |
| VI1 | 5 | | 6 | 30h | line clock, factory jumper |
| VI0 | 4 | lowest | 7 | 38h | same address as single step |

- Each VI line has a 2200 Ω pull-up, so an unused line is inactive (1976 note p. 24).
- The monitor ROM finds its service routines through a table of addresses in RAM (Theory p. 38, 1976
  note p. 3). A program changes an entry to add its own routine.
- The VI6 vector at 08h leaves 8 bytes for the start of the cold-start code. The 1976 note (p. 4) puts
  code at 0–4 and a jump at 5–7.
- A request is a level. The device holds its line low until the program clears the device. The
  program must do that before `EI`.
- The board has no mask for a single line, and no in-service logic. It does not hold back a lower
  line during a service routine. Only the 8080 interrupt flag does that.
- The vector is read at the acknowledge cycle, not at the request. If VI1, VI3 and VI6 are all low,
  the processor goes to 08h.
- If the request has gone by the acknowledge cycle, the encoder gives RST 7 (38h).
- ⚠ The Schematic shows a pair of pads between each bus VI line and the encoder, and draws a
  connection at VI2 only. Modification 130527 adds a jumper at VI6. On a real board, check which
  lines have a connection.

**External controller option (Theory p. 38):** a change at pad R connects `PINT` (pin 73) to the
8080 in place of the encoder. PolyMorphic software does not work after that change.

---

## 10. Ready, reset and bus requests (Schematic)

- `PRDY` (72) and `XRDY` (3) stop the processor only for an offboard access. An onboard access is
  always ready.
- `PRESET` (75) low resets the processor, the baud latch, the 8251 and the single-step circuit, and
  drives `POC` (99). At power-on the board makes this reset itself, for about ½ second (1976 note
  p. 4).
- The HOLD input of the 8080 is grounded. The board does not use the Altair hold sequence.
- An offboard cycle raises a bus request, and the board waits for a bus grant. Pads C select the
  request pin (74 or 63–67). Pads D select the grant pin (26 or 13–17). Pins 66 and 67 are hard to
  read on the Schematic. With no controller a pull-up holds the grant on. Without the grant,
  the bus drivers are off and an offboard access waits. Onboard execution continues. A separate
  DMA and multiprocessing controller arbitrates (Bus sheet).

---

## 11. Bus differences from the Altair 8800

| Pin | Altair signal | This board |
|---|---|---|
| 18, 19, 22, 23 | driver disables | do not disable the drivers; reserved for the bus controller |
| 26, 74 | `PHLDA`, `PHOLD` | no hold function; optional bus grant and bus request pads (§10) |
| 28 | `PINTE` | test point only |
| 21, 53, 54, 56, 57, 69, 70, 71 | front-panel signals | not used |
| 55 | | **`RTC`, the 50/60 Hz input** |
| 98 | `SSTACK` | not generated |

Four pins changed between board revisions:

| Pin | Bus sheet | Theory pp. 42–43 | Schematic Rev C |
|---|---|---|---|
| 12 | `XRDY2`, external ready 2 | unused | not shown |
| 27 | unused | `WAIT` | `WAIT`, through jumpers W and Z |
| 44 | unused, M1 is internal | `SM1` | `SM1`, always driven |
| 97 | `SWO` | unused | `SWO` |

`SINTA` (96) is a jumper option on Rev C. It replaces `WAIT`, because both use one driver (Theory
p. 38). The 1976 note (pp. 24, 29) has `SINTA` and `SWO` as normal outputs, with no jumper.

`SHLTA` (48) is an open-collector output with a 1000 Ω pull-up. It is the one status line that is not
tri-state (1976 note p. 25).

---

## 12. Revisions and modifications

| Change | Boards | Effect |
|---|---|---|
| 105252 | up to Rev 0.3 | Separates pin 6 of the two serial sockets and connects the cassette one to IC30 pin 5. See [Volume II](PolyMorphic%20Systems%20POLY%2088%20Volume%20II.md) §10. |
| 104933, "Mod 2" | up to Rev D | Adds `SM1` (44) and `WAIT` (27). Removes `SWO` (97). Keeps `SHLTA` and `SINTA`, for Extensys memory boards. |
| 130527 Rev E, interrupt synchronizer | P/N 001062, all through Rev G | Replaces the 74148 with a plug-in board, P/N 005282. Stops a wrong vector when a new request arrives as the vector is read. |

⚠ **The interrupt synchronizer breaks the onboard memory disable.** It takes the inverter at IC12
pins 5 and 6. That inverter is in the path from latch bit D5 (§8), and Polex needs that path. The
Rev F note restores the path with the unused inverter at IC12 pins 12 and 13. Wire pin 12 to IC11
pin 11. Wire pin 13 to the net of IC30 pin 7.

An emulated board reads the encoder at one instant. It does not have the fault that the synchronizer
corrects, so it needs no setting for it.

---

## Quirks worth carrying

- ⚠ VI7 is the highest priority and goes to 00h. VI0 is the lowest and goes to 38h. The 88-VI is the
  reverse.
- ⚠ 8251 data is at the **even** port. Figure 14 is wrong.
- ⚠ Pad R is 8000h and pad S is E000h. Figure 14 is wrong here too.
- ⚠ Latch bit D5 needs a jumper change, and it removes memory only. The ports stay.
- ⚠ For a standard active-low phantom, wire pin 67 to pad J, not to IC12 pin 6.
- ⚠ The clock is 1.8432 MHz, not 2 MHz.
- A write to an onboard address also goes to the bus.
- RAM repeats at + E00h, and each port function repeats through its block of four.
- ⚠ Monitor 2.0 and 2.2 need jumper K cut. Monitor 3.0 needs it connected.
- The cassette speed select is the low bit of the baud code.
- Single step masks all eight VI lines while it is armed.
- Theory Figure 12 gives 57,600 baud for code C at ×1. P. 45 limits the serial clock to 56,000 Hz.
