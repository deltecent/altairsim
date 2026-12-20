# Polex 3.11 — monitor extension ROM for the POLY 88, with the Micmod and Bootmod disk modules

Sources, all from deramp.com:

- [Polex Users Manual Complete.pdf](#): *Polex Users Manual*, 27 February 2024, Martin Eberhard, 50 PDF
  pages. It includes the assembly listing of Polex 3.11. "Manual" below.
- [POLEX311.ASM](#) and [POLEX311.HEX](#): Polex 3.11, November 2019, Martin Eberhard and Mike Douglas.
- [Micmod Users Manual.doc](#): *Micropolis Extension Module Users Manual*, 19 December 2013, Eberhard.
- [MICMOD.ASM](#) and [MICMOD.HEX](#): Micropolis module 2.00, December 2013, Eberhard.
- [BOOTMOD.ASM](#) and [BOOTMOD.HEX](#): Disk Boot Module 1.2, February 2018, Douglas.
- [Memory Map.txt](#): a short text note with no author and no date.

Polex is a modern 1K ROM for the second ROM socket of a PolyMorphic Systems POLY 88. It copies itself to
F400h, turns the onboard memory off, and gives programs a console and a serial port with fixed entry
points. CP/M can then run, because RAM takes the place of the ROM at address 0. An extension module in
the third socket adds disk commands. This file keeps the addresses, the entry points and the hardware
that the code needs. It omits the listings.

**Polex is in altairsim** as `builtin:polex311` ([`roms/POLEX311/`](../roms/POLEX311/README.md)), for the
`polycpu` board. **Bootmod is also in altairsim**, as `builtin:bootmod`
([`roms/BOOTMOD/`](../roms/BOOTMOD/README.md)). Micmod is not. The hardware is in these files:

- [PolyMorphic Systems 8080 CPU](PolyMorphic%20Systems%208080%20CPU.md), the processor board
- [PolyMorphic Systems Video Terminal Interface](PolyMorphic%20Systems%20Video%20Terminal%20Interface.md)
  ("VTI"), the video and keyboard board
- [PolyMorphic Systems POLY 88](PolyMorphic%20Systems%20POLY%2088.md), the chassis and power supply

Where a manual and its code disagree, the code decides. Each such case is marked ⚠. Page numbers are
the printed ones of the Manual. PDF page = printed page + 4.

---

## 1. Quick reference for emulation

| Item | Value |
|---|---|
| ROM socket 1, 0000h | POLY 88 monitor, **version 4.0** |
| ROM socket 2, 0400h | Polex, 1022 bytes |
| ROM socket 3, 0800h | an extension module, or empty (reads FFh) |
| RAM needed | 0000–0FFF with phantom, and F400–F7FF. A module also needs F000–F3FF. |
| Screen | VTI at F800h, keyboard data at port F8h |
| Processor board ports | 8251 at 00h and 01h, latch at 04h, line clock clear at 08h |
| Interrupts needed | VI3 (8251), VI2 (keyboard), VI1 (line clock) |
| Console | VTI screen and keyboard only |
| Serial default | 9600 baud, 8 bits, no parity, 1 stop bit, printer device |
| Banner | `Polex 3.11`, then the prompt `>` |

The Manual numbers the sockets 0, 1 and 2. This file numbers them 1, 2 and 3, as the processor board
file does.

**Start-up sequence:**

1. Reset starts the POLY 88 monitor at 0000h. After its own set-up, it looks for a ROM at 0400h and
   calls it.
2. Polex puts its keyboard and 8251 routines in the monitor's RAM table (§7).
3. Polex copies 370h bytes to F400h and jumps there.
4. Polex sets the latch and the 8251 (§8). The latch value is **7Fh**, which turns the onboard memory off.
5. Polex writes eight 8-byte vectors to 0000–003F in RAM.
6. Polex clears the screen and prints the banner.
7. Polex turns the onboard memory on and reads 0800h. If the byte is not FFh, it calls 0800h (§9).
8. Polex turns the onboard memory off and prints the prompt.

---

## 2. Changes to the processor board (p. 4)

Polex needs these three changes:

1. Cut trace HH.
2. Connect the right side of HH to pad H. Latch bit D5 then controls the onboard memory.
3. Connect bus pin 67 (`PHANTOM`) to **pad J**.

- ⚠ Step 3 corrects the PolyMorphic manual, which uses IC12 pin 6. On the Rev C schematic, pad J is
  `ONBD-`. It is low while the processor addresses the onboard block, so pin 67 is an active-low
  `PHANTOM-`.
- **The phantom input of the RAM board must stop writes as well as reads** (p. 2). The onboard RAM is at
  0C00–0FFF. The monitor and the Polex interrupt stack write there while CP/M has its own data at the
  same addresses in the RAM board.
- **A Rev F board uses latch bit D6 in place of D5.** Polex writes 1 to both bits. A 1 in bit D7 hangs
  Polex on a Rev F board. The reason is not known (p. 3).
- The 8251 must drive VI3 (jumper K on the processor board).
- The cassette interface must be device 0, and the printer interface must be device 1.

---

## 3. Memory map

| Address | Use |
|---|---|
| 0000–003F | interrupt vectors |
| 0040–0FFF | RAM. The processor board's ROM and RAM cover it while the onboard memory is on. |
| 1000–EFFF | RAM |
| F000–F3FF | extension module, or free RAM |
| F400–F7FF | Polex |
| F800–FBFF | VTI screen RAM |
| FC00–FFFF | optional disk controller |

The disk controllers are not at the same address:

| Controller | Address | RAM lost below F800h |
|---|---|---|
| [Micropolis](Vector%20Graphic%20Micropolis%20Controller.md) | FC00h. Its usual F800h is the screen. | none |
| [North Star](North%20Star%20MDS%20Floppy%20Controllers.md) | E800h | E800–EFFF |

⚠ The Manual (p. 2) says that a North Star controller can be at FC00h. `Memory Map.txt` and Bootmod both
have it at E800h, and Bootmod looks for it only there.

### Polex work area

| Address | Use |
|---|---|
| F764 | 8251 transmitter state: FFh = disabled, 0 = enabled |
| F765, F766 | number of bytes in the transmit queue, in the receive queue |
| F767–F76E | queue pointers |
| F76F | the one keyboard character. 0 = none. |
| F780–F79F | receive queue, 32 bytes |
| F7A0–F7A3 | transmit queue, 4 bytes |
| F7A4–F7C1 | stack for screen output, 30 bytes |
| F7C2–F7F6 | main stack, down from F7F7 |
| F7F7–F7F8 | address of the module command processor. High byte 0 = none. |
| F7F9 | copy of the latch value |
| F7FA–F7FF | timer (§5) |

### RAM board settings (Memory Map.txt)

The note gives these settings for a CompuPro RAM 17, as an example of a RAM board:

| Setting | Position | Purpose |
|---|---|---|
| S2-GL, U5 | on, removed | 64K, no extended addressing |
| S1-W (`MWRITE`) | off | machine with no front panel |
| S1-S (`SOUT`) | on | machine with no front panel |
| S2-PH | on | phantom |
| S1-E8 | off | no RAM at E800–EFFF, for North Star |
| S1-F8 | off | no RAM at F800–FFFF, for Micropolis |

- ⚠ The note gives S1-F8 for Micropolis only. The screen RAM is in the same 2K block. With S1-F8 on,
  the RAM board and the VTI both decode F800–FBFF, with either disk controller. The Manual (p. 2)
  also turns off the RAM at F800–FFFF.
- ⚠ The note ends three ranges one byte too far, at E800, F800 and FC00.
- ⚠ The note and the Manual give 1K of RAM on the processor board. It is 512 bytes that repeat.

---

## 4. Commands (pp. 5–6)

A command is two letters. Numbers are hexadecimal. Lower case works. `RUB OUT` or backspace deletes a
character. `ESC` or `ALT MODE` (7Dh) stops a command. An error prints `?`.

| Command | Function |
|---|---|
| `DU <addr> [<end>]` | Display memory. Space pauses it at the end of a line. |
| `EN <addr>` | Enter bytes. An empty line ends the command. |
| `EX [<addr>]` | Jump to an address. The default is 0000h. |
| `FI <addr> [<end> [<val>]]` | Fill memory. The default value is 00. |
| `HL [0\|1]` | Load Intel hex from the serial port. 1 = echo. The default prints one `.` for each record. |
| `PO` | Go back to the POLY 88 monitor. Only a reset returns to Polex. |
| `SB <rate>` | Set the baud rate and the device (§8) |
| `TE` | Terminal mode: keyboard to serial port, serial port to screen |

`HL` stops at the first record with no data bytes, and prints the number of records. It ignores the
record type. It checks the checksum.

⚠ The Manual says that `HL` gives an error for data that would overwrite Polex. Version 3.11 has no such
check. It also does not check that the characters are hex digits.

---

## 5. Entry points (pp. 7–10)

| Address | Name | Function | Returns | Changes |
|---|---|---|---|---|
| F400 | `PXINIT` | restart Polex | does not return | |
| F403 | `PXCSTA` | keyboard status | A = FFh and Z clear if a key waits, or A = 0 and Z set | A, flags |
| F406 | `PXCIN` | wait for a key | A = character, bit 7 = 0 | A, flags |
| F409 | `PXCOUT` | print C on the screen | A = C | A, flags |
| F40C | `PXSSTA` | serial receive status | as `PXCSTA` | A, flags |
| F40F | `PXSIN` | wait for a serial byte | A = byte, all 8 bits | A, flags |
| F412 | `PXSOUT` | put C in the transmit queue, wait if it is full | | A, flags |
| F415 | `PXSOST` | serial transmit status | A = FFh and Z clear if the queue has room | A, flags |
| F418 | `PXBAUD` | set the baud rate and the device from A (§8) | onboard memory off | A, flags |
| F41B | `PXIHEX` | read a hex number at DE | HL = value, DE = next character, **carry set if there is none** | A, flags |
| F41E | `PXOHEX` | print A as two hex digits | | **A**, flags |
| F421 | `PXWARM` | go to the prompt | does not return | |
| F424 | `PXCIN2` | read a key if one waits | A = key in upper case, or A = 0 and Z set | A, flags |
| F427 | `PXOFBD` | onboard memory off | | none |
| F42A | `PXONBD` | onboard memory on | | none |

- All the status, input and output calls turn interrupts **on**.
- `PXCIN2` does not return for `ESC` or `ALT MODE`. It goes to the prompt. It also changes backspace
  to DEL (7Fh).
- `PXCOUT` changes backspace to DEL on the screen.
- Do not call `PXOFBD`, `PXONBD` or `PXOHEX` with the stack below 1000h. The stack disappears when the
  onboard memory turns on. `PXCOUT` has its own stack, so it does not have this limit.
- `PXIHEX` goes to the prompt if a character is not a hex digit. A space or FFh ends the number.

⚠ The Manual is wrong about three of these calls:

| Call | Manual | Code |
|---|---|---|
| `PXIHEX` | Z set and carry **clear** only if there is no value | Z is set with and without a value. Carry is **set** if there is no value. |
| `PXOHEX` | keeps all registers | changes A |
| `PXWARM` | sets 9600 baud | does not change the baud rate. `PXINIT` sets 9600 baud. |

### The 60 Hz timer

| Address | Name | Function |
|---|---|---|
| F7FA–F7FC | `PTMRISR` | called when the timer overflows. Polex puts a `RET` here. A program can write a `JMP`. |
| F7FD–F7FE | `PXTIME` | 16-bit count, low byte first. It goes up by 1 at each line clock interrupt. |
| F7FF | `PXOVFL` | not 0 after an overflow. The program clears it. |

- For a 10-second time, write FDA8h (0 − 600) to `PXTIME` and 0 to `PXOVFL`. The time is over
  when `PXOVFL` is not 0.
- The timer misses an interrupt that comes while the onboard memory is on.
- A routine at `PTMRISR` runs with interrupts off and the onboard memory **on**. It must be at 1000h or
  above, and it must end with `RET`.
- ⚠ The Manual says that this routine can use all registers. The interrupt code saves only A, the flags
  and HL. The routine must save BC and DE itself.
- The count follows the power line, so it is 50 Hz on a 50 Hz supply.

---

## 6. Interrupts

| Vector | Line | Polex routine |
|---|---|---|
| 0020h | VI3 | 8251, receive and transmit |
| 0028h | VI2 | keyboard |
| 0030h | VI1 | line clock |
| the other five | | go back to the POLY 88 monitor, as `PO` does |

Each routine runs from the Polex ROM at 0400h. The vector code saves A, the flags and HL, turns the
onboard memory on, and changes to a stack in onboard RAM at 0FF8h. The exit code restores all of this,
and does `EI` and `RET`.

- **Serial output depends on the line clock.** `PXSOUT` only puts a byte in the queue. The line clock
  routine turns the 8251 transmitter on, and then the 8251 interrupt sends the queue. With no line
  clock, nothing is sent, and `PXSOUT` stops when the queue has four bytes.
- A byte can wait up to 16.7 ms before it is sent. While the queue is not empty, the 8251 interrupt
  sends the next byte at once.
- When the queue is empty, the interrupt routine waits for TxEMPTY with interrupts off. It then turns the
  transmitter off.
- The receive queue discards a new byte when 32 bytes wait.
- The keyboard has no queue. A new key replaces one that the program has not read.
- A program needs 10 free bytes on its stack for a call and an interrupt (p. 11).
- The front-panel mode of the monitor is off. `Ctrl-Z` is a normal character.

**How long a program can keep interrupts off (p. 11):** about 1 ms during serial input at 9600 baud, and
16.6 ms for the timer. A Micropolis sector needs about 12.5 ms.

**9600 baud with echo on:** the sender must use 2 stop bits or wait 5 ms after each line. The monitor is
slow to scroll the screen (p. 6).

⚠ **Not settled: reading the 8251 while the onboard memory is off.** The Polex source says that the 8251
can be read only while the onboard memory is on. It can be written at any time. On the Rev C
schematic, gate IC11 enables the onboard decoder for each `IN` and `OUT`, so a read works in both
states. The Polex code does not decide it, because each Polex read of the 8251 has the onboard memory
on. A board that follows the schematic runs Polex.

---

## 7. What Polex uses in the POLY 88 monitor

These addresses are for monitor version 4.0, from the equates in the source:

| Address | Function |
|---|---|
| 0054h | 8251 interrupt service |
| 0064h | common interrupt exit: restores the registers, `EI`, `RET` |
| 007Fh | `DSPLY`: prints A on the screen, and turns interrupts on |
| 010Dh | keyboard interrupt service |
| 0C00h | 4-byte line clock counter |
| 0C0Eh | cursor position, a screen address |
| 0C16h | address of the 8251 interrupt routine |
| 0C18h | address of the keyboard interrupt routine |
| 0FFEh | stack value for the return to the monitor |

- The monitor reads the two routine addresses from RAM, so Polex can replace them. There is no such entry
  for the line clock.
- Control codes for `DSPLY`: 0Bh cursor home, 0Ch clear screen, 0Dh new line, 18h clear line, 7Fh delete.
- The monitor does not set the cursor position before it calls Polex. Polex sets it to a safe address
  first.
- After `PO`, `B` or `P` loads a cassette tape, and `Ctrl-Z` starts the front-panel mode (p. 5).

---

## 8. Serial port and cassette

`SB` and `PXBAUD` use bits 0–4 of the value:

| Bits | Function |
|---|---|
| 0–3 | baud code, ×16 column of the table in the processor board file §4. For example, 6 = 300, F = 9600. |
| 4 | 0 = cassette, 1 = printer |
| 5–7 | ignored. Polex writes 1 to bits 5 and 6, and 0 to bit 7. |

Polex then writes **AAh, 40h, 4Eh, 26h** to the 8251 control port. These are a filler byte, the internal
reset, the mode (8 bits, no parity, 1 stop bit, ×16) and the command (receiver on, transmitter off). The
command 27h turns the transmitter on.

**Cassette (pp. 11–12):**

| Format | Steps |
|---|---|
| Byte, 300 baud | Call `PXBAUD` with A = 06h. |
| Poly, 2400 baud, synchronous | Call `PXBAUD` with A = 05h. After that, write AAh, 40h, 0Ch, E6h, E6h, 00h to port 01h. |

Code 5 is 150 baud at ×16. The Poly sequence changes the 8251 to synchronous mode, where the same code
gives 2400 baud.

---

## 9. Extension module interface (p. 10)

| Step | Register or address | Value |
|---|---|---|
| Polex tests for a module | 0800h | FFh = no ROM |
| Polex calls the module once | 0800h | onboard memory on. The module copies itself to RAM. |
| The module returns | HL | address of its command processor, at 1000h or above. H = 0 = none. |
| Polex calls the command processor for each line | DE | address of the line, after the leading spaces |
| The command processor returns | Z flag | set = not a module command. Polex then looks in its own list. |

- The line is in the screen RAM. Each character has bit 7 = 1, and the cursor character FFh ends the
  line.
- A module can also end with a jump to `PXWARM`. The Manual calls it `PXMAIN`, which is not in the code.
- ⚠ The header of the Polex source says that HL holds the line address. The code has it in DE, and the
  Manual and both modules agree.

---

## 10. Micmod 2.00 — the Micropolis module

Micmod copies itself to F000h. The controller is at **FC00h**: command and sector register FE00h, status
FE01h, data FE02h. The registers are in
[Vector Graphic Micropolis Controller](Vector%20Graphic%20Micropolis%20Controller.md).

| Command | Function |
|---|---|
| `BO` | Jump to the controller's boot ROM at FC00h |
| `DM <model>` | Set the drive model |
| `SU <unit>` | Select unit 0–3 for all commands |
| `FC [<start> [<end>]]` | Format for CP/M: 10 bytes of 00, then 256 bytes of E5h |
| `FM [<start> [<end>]]` | Format for Micropolis: 266 bytes of 00 |
| `LH <head>` | Load the head and keep it loaded, for alignment. Any key stops it. |
| `RE [<track>]` | Restore to track 0, then seek |
| `SK <track>` | Seek |
| `RC`, `WC <sector> <addr>` | Read, write the 256 CP/M bytes of a sector |
| `RM`, `WM <sector> <addr>` | Read, write all 266 bytes of a sector |

- Bit 4 of the sector number is the side.
- A format with no track numbers covers the whole disk. Micmod asks first, and only an upper-case `Y`
  starts it.
- `WC` and `WM` need a known track. Use `RE` first after a start or an `SU`.
- ⚠ The Micmod manual omits `SU`.
- The delay loops are for a 1850 kHz processor clock. A step takes 30 ms.

| Model | Drive | Tracks | Sides |
|---|---|---|---|
| 1 (default) | Mod I | 35 | 1 |
| 2 | Mod II | 77 | 1 |
| 3 | not a real model | 77 | 2 |
| 4 | Mod IV | 77 | 2 |
| 5 | Mod V | 80 | 1 |
| 6 | Mod VI | 80 | 2 |

⚠ The header of the source gives one side for model 3. The table in the code and the Micmod manual give
two.

**Sector format, 270 bytes:**

| Byte | Content |
|---|---|
| 0 | sync, FFh |
| 1 | track |
| 2 | sector, 00h–0Fh. The side is not in the header. |
| 3–268 | 266 data bytes |
| 269 | checksum of bytes 1–268, added with carry (`ADC`) |

---

## 11. Bootmod 1.2 — the disk boot module

Bootmod copies itself to F000h. It has one command, `BO`. With no parameter, it looks for a controller
in this order:

| Order | Parameter | Controller | Test for presence | Boot |
|---|---|---|---|---|
| 1 | `M` | Micropolis | ROM at FC00h | jump to FC00h |
| 2 | `ND` | North Star double density | ROM at E800h | jump to E800h |
| 3 | `NS` | North Star single density | ROM at E900h | jump to E900h |
| 4 | `P` | PolyMorphic single density | port 20h is not FFh | loads one sector at 0100h |
| 5 | `T` | Tarbell single density | port E8h is not FFh | loads one sector at 0100h |
| 6 | `A` | Altair (88-DCDD) | none, it is the last choice | loads two sectors at 0100h |

- ⚠ The header of the source puts Tarbell before PolyMorphic. The code tests PolyMorphic first.
- **An absent board must read FFh**, at its ports and in memory. If it does not, Bootmod boots from the
  wrong controller.
- The ROM test writes to the address and reads it back. A value that changes is RAM, so RAM at FC00h or
  E800h is not a controller. The test changes that byte of RAM.
- Bootmod loads at 0100h, and not at 0, to keep the Polex vectors at 0000–003F. The boot sector of the
  disk must therefore be made for 0100h.
- Interrupts are off when the boot code starts.
- ⚠ At each start, Bootmod writes to ports 2Bh, 28h and 2Ah to stop the motor of a PolyMorphic
  controller. It does this with no test, so another board at those ports gets the bytes.

**Two controllers are at non-standard ports:**

| Controller | Ports | Reason |
|---|---|---|
| Altair | **80h–82h**, not 08h–0Ah | port 08h clears the line clock |
| Tarbell | **E8h–ECh**, not F8h–FCh | port F8h is the keyboard |

**Altair boot:** reads sectors 0 and 2 of track 0, with 128 data bytes each, through a buffer at 0200h.
It tries each sector 16 times. It does not use the length in the sector header.

**Tarbell boot:** restores drive 0, then reads sector 1 until the controller ends the read.

### PolyMorphic single density controller, as Bootmod uses it

| Port | Device | Function |
|---|---|---|
| 20h | 6852 | status (read), control register 1 (write) |
| 21h | 6852 | data, and the other control registers |
| 28h | 8255 port A, output | drive select, bits 0–1. **0 = no drive, so the first drive is 1.** |
| 29h | 8255 port B, input | bits 0–3 sector, bit 4 = track 0, bit 5 = write protect |
| 2Ah | 8255 port C | bit 0 sector interrupt, 1 sector pulse, 2 sector interrupt enable, 3 motor on, 4 write, 5 read, 6 step direction (1 = in), 7 step |
| 2Bh | 8255 control | 86h sets the modes. Values 04h–0Fh set or clear one bit of port C. |

- The disk has 10 sectors. Bootmod takes the pulse after sector 9 as sector 0. Its comment gives 35
  tracks.
- A read of port 29h clears the sector pulse.
- The 6852 looks for two sync bytes of E6h. After them come 80h for sector 0, the track number, 256 data
  bytes and a 16-bit checksum, low byte first.
- The data is added as 16-bit words, low byte first. The checksum on the disk is the complement of the
  sum, so sum + checksum + 1 = 0.
- Bootmod waits 1 second for the motor, and needs more than 8 sector pulses in that time. A step takes
  40 ms.
- The motor wait uses the Polex timer, so it also needs the line clock.

---

## Quirks worth carrying

- ⚠ Serial output needs the line clock interrupt. Without it, `PXSOUT` stops after four bytes.
- ⚠ Polex needs monitor 4.0, and jumper K connected.
- ⚠ The memory disable is latch bit D5, or D6 on a Rev F board. Polex writes both. Bit D7 must be 0.
- ⚠ Pin 67 goes to pad J, and the phantom input must stop writes too.
- ⚠ Programs must not change 0000–003F, except the vectors that Polex does not use. CP/M uses 0000–0007,
  which holds the vector for VI7.
- ⚠ An `EX` with no address jumps to 0000h. Before CP/M is loaded, that returns to the POLY 88 monitor.
- ⚠ The `PTMRISR` routine must save BC and DE.
- Micmod and Bootmod name F427h `PXGLIN`, an input call from an older Polex. In 3.11 it is `PXOFBD`.
  Neither module calls it.
- An empty ROM socket must read FFh, or Polex calls 0800h.
