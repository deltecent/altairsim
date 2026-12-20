# PolyMorphic Systems double density disk controllers — 8" (88/MS) and 5.25" (DSDD)

Sources, all from deramp.com:

- [Double Density FDC Schematic.pdf](#): drawing 106271 rev E, 1978–79, 5 sheets, scanned twice. This is
  the **8"** board. "Schematic" below.
- [diskequates.AS](#) and [doesio.AS](#): PolyMorphic's disk equates and disk driver for the TwinSystem,
  1980–81. They drive **both** boards.
- [Cache.TX](#) and [Cache.ZO](#): source and binary of Z80 code that runs on the 8" board, v. 1.B, 4-10-80.
- [Exec.AS](#), [Dfn1.AS](#), [Main.AS](#) and [DISK-TEST.TX](#): the code that loads the cache,
  initializes a disk, makes the checksum, and tests a disk.
- [PROMS82.ASM](#): a modern reconstruction of the version 8.2 system PROMs. It drives the 8" board.
- [System 88 Confidence Manual](#): error codes, and the 5.25" assembly drawing 005272 rev B, 1979.
- [System Programmers Guide.pdf](#) ("SPG"), 1981, and [System 88 Users Manual.pdf](#).

The PolyMorphic System 88 had two double density disk controllers. Both are S-100 boards with their own
Z80A processor, 2K ROM and dynamic RAM. The host does not control the drive. It puts a command and data
in the board's RAM, and the Z80 does the work. The **88/MS** controller runs 8" drives. The **DSDD**
controller runs the 5.25" drives of the double density 8813 and 8810.

**Not emulated.** ⚠ **The ROM of each controller is missing.** This file therefore has the hardware and
the host interface. It does not have the format of a track. Section 12 lists what is needed.

---

## 1. Quick reference for emulation

| Item | 8" board (88/MS) | 5.25" board (DSDD) |
|---|---|---|
| Host data area | 1000–17FF, 8 sectors | 1CFE–1EFF, two pages of 256 bytes + checksum |
| Host control area | 1FE0–1FEF | 1C00–1C0C |
| Status byte | **1FE7h** | **1C04h** |
| Start | write FFh to the status byte | write a command, F7h–FCh, to the status byte |
| Done | 00h, or an error code | 00h, or an error code |
| Sectors in one request | 1 to 8 | up to 255. The driver uses 20. |
| Drive numbers | 4–7 | 1–3 |
| Disk size in 256-byte sectors | 2464 one side, 4928 two sides | 1400 |
| Bit rate | 500,000 a second | 250,000 a second |
| I/O ports on the bus | none | none |
| Interrupts to the host | none | none |

Both boards can be in one machine. Their addresses do not overlap.

## 2. Which board is which

The two boards are versions of one design.

- SPG p. 233 says that the 8" controller could run the 5.25" drives "with a few minor alterations".
- The 5.25" assembly drawing has the same IC numbers and types as the Schematic in each place that can be
  read: IC32 Z80A, IC33 2716, IC36 74LS138, IC43 2652, RAM in IC15–IC22. Note 3 of the drawing says to
  modify the board by three other drawings. One is 130521. The other two numbers are not clear in the
  scan (13046x and 13045x).
- The Schematic is the 8" board. Its address decode gives 1000–17FF and 1FE0–1FEF (§5), and its bit
  clock is 500 kHz (§9).

⚠ The 5.25" board is therefore **more than the 8" board with a different ROM**. It must also have:

1. a different address decode, for 1C00–1EFF
2. half the bit rate
3. different parts in the read clock circuit. The drawing has hand-marked values that the Schematic does
   not have.

The three modification drawings are not in the archive. Sections 3 to 5 describe the 8" board. They are
probably true of the 5.25" board except for those three points.

## 3. Hardware (8" board)

| IC | Part | Use |
|---|---|---|
| 32 | Z80A | processor, 4 MHz. `INT-` and `NMI-` are tied high. A15 is not connected. |
| 33 | 2716 | 2K program ROM |
| 15–22 | 8 dynamic RAMs, 8K or 16K each | IC22 is bit 0, IC15 is bit 7 |
| 43 | 2652 or 5025 | synchronous serial chip: all disk data goes through it |
| 54 | 74S124 | 4 MHz crystal oscillator, Y1 |
| 49 | 74LS273 | control latch, 0800h |
| 50 | 74LS244 | status port, 0C00h |
| 51 | 74LS151 | holds the Z80 until the 2652 is ready |
| 26 | 74LS393 | divides 4 MHz for the bit clock |
| 12 | 74S287 | small PROM that moves write pulses early or late |
| 37 | MC4024 | oscillator of the read clock |

- There is **no floppy controller chip**. The ROM does the steps, the sector search and the retries.
- Jumper X selects a 2652. Jumper Y puts +12 V on pin 1 for a 5025.
- Sheet 4 gives RAM jumpers M1, M6 and M13 for five groups of 8K and 16K chips.
- IC12 also holds data that is not in the archive. An emulation does not need it, because write
  compensation does not change the bits.

## 4. The Z80 side (8" board)

### Memory (sheet 4, IC44 and IC52)

| Z80 address | Device |
|---|---|
| 0000–07FF | ROM |
| 0800–0BFF | control latch, write only |
| 0C00–0FFF | status port, read only |
| 1000–7FFF | RAM. A14 is not decoded. |

With 16K chips, RAM is continuous from 1000h to 4FFFh, and 5000–7FFF repeats 1000–3FFF. The cache code
agrees. Its index has room for 48 blocks of 256 bytes, which fills 2000–4FFF.

The decode has no read or write term. A read of 0800–0BFF also clocks the latch. A write to 0C00–0FFF
turns on the status port, and it drives the data bus at the same time as the Z80.

Known RAM use, from `Cache.TX`:

| Address | Use |
|---|---|
| 1000–17FF | data area, shared with the host |
| 1800–1BFF | cache code and its tables, when loaded |
| 1C00 | `LCW`: copy of the last byte written to the control latch |
| 1C0F–1C10 | `MTOP`: last RAM address |
| 1FE0–1FEF | control area, shared with the host |
| 2000 up | cached sectors |

### Control latch, 0800h (sheet 3, IC49)

| Bit | Signal | Meaning |
|---|---|---|
| 0 | `WRITE GATE-` | **0 = write**. 0 also enables the transmitter of the 2652. |
| 1 | `HEAD LOAD-` | 0 = load the head |
| 2 | `DIRECTION SEL-` / `SIDE SELECT-` | one line with two uses |
| 3 | `STEP-` | 0 = step. It also triggers the sector pulse circuit. |
| 4 | `MM` | test mode of the 2652, and the read data source below |
| 5 | `DRVEN-` | **0 = select a drive** |
| 6 | drive number, low bit | |
| 7 | drive number, high bit | |

- Drive select 1 is number 0. The host's unit 4 is therefore drive select 1.
- ⚠ The Schematic names bit 6 `DSH` and bit 7 `DSL`. The pins of the 7445 decide: bit 6 goes to pin 15,
  the low input. `Cache.TX` puts bit 0 of the unit number in bit 6, which agrees with the pins.
- The latch has no reset. Its value after power-on is not defined until the ROM writes it.

Read data source (sheet 1, IC40):

| `MM` (bit 4) | `DRVEN-` (bit 5) | Source |
|---|---|---|
| 0 | 0 | the drive |
| 0 | 1 | the board's own write data. This makes the data loop test possible. |
| 1 | either | a 1 MHz clock, for the read clock circuit |

### Status port, 0C00h (sheet 3, IC50)

| Bit | Signal | Connector J1 pin |
|---|---|---|
| 0 | `TRACK 00-` | 32 |
| 1 | `INDEX-` | 10 |
| 2 | `READY-` | 12 |
| 3 | `SECTOR-` | 14 |
| 4 | `WRITE PROTECT-` | 34 |
| 5 | `DISK CHANGE-` | 2 |
| 6 | `TWO SIDED-` | 6 |
| 7 | `RXA` | none: "receiver active" from the 2652, 1 = active |

Bits 0–6 are 0 when the signal is true. A **1 in bit 6 means a one-sided disk**. `Cache.TX` reads it in
the same way.

### The 2652, I/O ports 0–7

The board decodes only A0–A2, so the eight ports repeat through all 256 addresses. The 2652 is in byte
mode, with its upper and lower data pins connected together.

| Port | Wait |
|---|---|
| 0 | The Z80 waits until the 2652 has a received byte (`RXDA`). |
| 2 | The Z80 waits until the 2652 can take a byte to transmit (`TXBE`). |
| others | no wait |

The ROM can therefore move a sector with no status loop. The wait has **no time limit** in hardware: if
no byte comes, the Z80 stops until a reset. A Z80 in a wait state does not give up its bus, so a host
access in that time also waits, with `PRDY` low.

⚠ The register names of the other ports are not in these sources. They are in the 2652 data sheet, which
was not read. The Confidence Manual calls the chip "SDLC". The mode that the ROM selects is not known.

### Sector pulse

`SECTOR-` or `STEP-` starts a short pulse (IC27). The pulse clears the bit clock divider and the write
shift register. It also starts a delay (IC38). In that delay the receiver is off and its data is held
at 0, while the read clock locks to the disk.

## 5. The host side (8" board)

**Decode (sheet 5, IC7, IC34, IC36):** A15, A14 and A13 = 0, A12 = 1, and one of:

- A11 = 0: 1000–17FF
- A11 to A5 = 1 and A4 = 0: 1FE0–1FEF

The host and the Z80 see the same RAM at the same addresses.

**One host access:**

1. At `PSYNC`, a decoded address sets a request, and the board asks the Z80 for its bus.
2. The board pulls `PRDY` (pin 72) low until the Z80 gives up the bus and the RAM cycle starts.
3. The RAM does one cycle for the host. A write uses `MWRITE` (pin 68).
4. The board ends the request after the RAM cycle, when `PDBIN` is low and `PWR-` is high.

The Z80 loses its bus for each host access, one at a time. This is different from the
[Jade Double D](Jade%20Double%20D%20Disk%20Controller%20Rev%20C%20Manual.md), where the host takes the
RAM for as long as it wants.

- **Reset:** only `POC-` (pin 99) resets the Z80 and the 2652.
- ⚠ The decode has no status signal, and an 8080 puts the port number on A8–A15 in an `IN`. By the
  Schematic, the board therefore also answers `IN` from ports 10h–17h with a byte of RAM.

## 6. The 8" host interface

### Control area

| Address | Name | Use |
|---|---|---|
| 1FE0–1FE1 | `DISKADD` | first sector, low byte first, 0000–133F |
| 1FE2–1FE3 | `MEMADD` | address in the data area. The host always uses 1000h. |
| 1FE4 | `UNIT` | drive, 4–7 |
| 1FE5 | `SECTS` | number of sectors, 1–8 |
| 1FE6 | `COMMAND` | see below |
| 1FE7 | `STATUS` | FFh = start and busy. Another value is the result. |
| 1FE8 | none | "was RAW" |
| 1FE9 | `TRIES` | attempts before an error, set to 10 |
| 1FEA | `TRIES1` | attempts left. `TRIES` − `TRIES1` = attempts used |
| 1FEB–1FED | | counts of soft errors 2, 3 and 4 (`DISK-TEST.TX`) |
| 1FEE | `DTYPE` | after any command: 00h = two sides, 40h = one side |
| 1FEF | | free byte. The host uses it to find the board. |

### Commands

| `COMMAND` | Action |
|---|---|
| 0 | Write |
| 1 | Read |
| 2 | Initialize the disk: write a preamble on all sectors, then write and verify a pattern |
| 3 | Read, and keep the sectors in the cache |
| 4 | Run the Z80 code at 1000h |

The host driver has a command 5, "disk size". The board does not get it. The host reads one sector with
command 1 and then tests bit 6 of `DTYPE`.

### Status

| Value | Meaning |
|---|---|
| 00 | done |
| 01 | bad parameters |
| 02 | bad preamble |
| 03 | CRC error |
| 04 | verify error |
| 05 | write protected |
| 06 | disk not ready |
| 80 | ROM checksum error |
| 81 | 2652 self test error |
| 82–89 | RAM error, bit 0 to bit 7 |
| 8A | data loop error |
| FF | start, or busy |

### Host sequence

1. Write 00h to 1FEFh and read it back. If it is different, there is no controller (error 0107).
2. Read `STATUS`. Wait while it is FFh. Another value that is not 00h is an error.
3. Write the parameters. For a write, also copy the data to 1000h.
4. Write FFh to `STATUS`.
5. Wait until `STATUS` is not FFh.
6. Write 00h to `STATUS`. For a read, copy the data from 1000h.

The host reports a status *nn* as error 01*nn*.

**At power-on**, the 8.2 PROMs write 1Ah to 1FEFh. If it reads back, they wait for the status byte to
change from FFh. An error there makes them start from single density drive 1. If there is no error, they
look for `Exec` on drive 4. The status byte must therefore be FFh during the self test. PolyMorphic's
source gives the self test 3 seconds.

## 7. The 5.25" host interface

### Control area

| Address | Name | Use |
|---|---|---|
| 1C00–1C01 | `DiskAdd` | first sector, low byte first. After "disk size", the number of sectors. |
| 1C02 | `Unit` | drive, 1–3 |
| 1C03 | `Pages` | number of pages (sectors) |
| 1C04 | `Status` | command, state or error |
| 1C05 | `PageSwitch` | 00h = `Page0`, not 00h = `Page1` |
| 1C06 | `Tries` | soft error retries, set by the host |
| 1C07 | `SeekTries` | seek retries |
| 1C08 | `Badbyte` | exclusive OR of the good and the bad RAM byte |
| 1C09–1C0C | | counts of soft errors: preamble, checksum, verify, seek |
| 1CFE–1DFE | `Page0` | 256 data bytes and a checksum |
| 1DFF–1EFF | `Page1` | 256 data bytes and a checksum |

The checksum is the complement of the 8-bit sum of the 256 bytes. A page of 257 zero bytes is therefore
an error.

⚠ The Confidence Manual (p. 30) says that the bad byte is at 1C06h. The equates put it at 1C08h.
`DISK-TEST.TX` agrees with the equates on the three counts that follow it, so 1C08h is the better value.

### Status byte

| Value | Name | Meaning |
|---|---|---|
| FF | | no controller. Empty memory reads as FFh. |
| FE | `ERRACK` | host: I saw the error, go back to 00h |
| FD | `BOOTING` | Z80: self test in progress |
| FC | `READ` | host: read the next page |
| FB | `WRITE` | host: write this page |
| FA | `DISKSIZE` | host: measure the disk |
| F9 | `READSTART` | host: begin a read |
| F8 | `WRITESTART` | host: begin a write |
| F7 | `EXEC1D00` | host: run code at 1D00h. The driver does not use it. |
| CF | `WORKING` | Z80: command taken, and the host can prepare the next page |
| 01–8A | | Z80: error code |
| 00 | `DONE` | Z80: idle |

The Z80 owns the byte while its value is D0h or more. The host owns it below D0h.

### Read

1. The host sets `DiskAdd`, `Unit` and `Pages`, clears `PageSwitch`, and writes `READSTART`.
2. The Z80 answers with `DONE` or an error.
3. The host writes `READ`. The Z80 fills `Page0`, then sets `WORKING`, or `DONE` after the last page.
4. The host complements `PageSwitch`. If more pages are left, it writes `READ` again at once.
5. The host copies the page that the Z80 filled before, and checks its checksum. A bad sum is error 0108.
6. Steps 4 and 5 repeat. Before it copies the last page, the host waits for `DONE`.

### Write

1. The host sets the same values and writes `WRITESTART`. The Z80 answers with `DONE` or an error.
2. The host fills `Page0` with data and the checksum, and writes `WRITE`.
3. The host waits for `WORKING` or `DONE`, complements `PageSwitch`, fills that page, and writes `WRITE`.
4. After the last page, the host waits for `DONE`.

### Other rules

- **Error:** the host writes `ERRACK` once and waits for `DONE`. The Z80 can take 1 ms.
- **Disk size:** the host writes `DISKSIZE`, waits for `DONE`, and reads the size from `DiskAdd`.
- **Initialize:** there is no such command. The host gets error 0101 from its own driver, then writes
  zeros to all sectors, 20 at a time.
- The Z80 must always finish by itself. The host can be interrupted between two pages.

## 8. Code that the host loads (8" board)

The Exec looks for the file `Cache.ZO` at start-up. It writes the file to 1000h with command 4, and the
Z80 runs it there. The code fills the index, copies itself to 1800h, and returns with A = 0.

| Address | Entry | Called by the ROM |
|---|---|---|
| 1800 | `CREAD` | at the start of each read |
| 1803 | `FIXCACH` | after a drive changes state, or an initialize. Unit number in E. |
| 1806 | `UNCACHE` | after a write |

The cache code calls the ROM at **0003h** (`DIO1`) to read the sectors that the control area describes.
How the ROM knows that the cache is there is not in these sources.

With the cache in place, a request for one sector makes the board read four, except near the end of the
disk. `SECTS` in the control area then changes from 1 to 4.

⚠ **`Cache.ZO` selects the wrong drive in that test.** It computes the drive bits in A, then does
`MOV A,B` where `MOV B,A` is needed. The binary has the same byte (78h). The latch gets what was in B.
Only the end-of-disk test uses the result. An emulation must run the code as it is.

## 9. The disk

| | 8" | 5.25" |
|---|---|---|
| Tracks | 77 | 35 |
| Sides | 1 or 2 | 2 |
| Host sectors on a track | 32 | 20 |
| Physical sectors on a track | 32 ⚠ | 10, of 512 bytes each |
| Capacity | 630,784 bytes a side | 358,400 bytes |
| Bit rate | 500,000 | 250,000 |

- The Schematic gives the 8" bit rate: 4 MHz ÷ 8 = 500 kHz. The *User's Manual* (p. 165) gives the
  5.25" values.
- Both rates are those of MFM. The write circuit (IC13, IC14) puts in a clock pulse only between two 0
  bits, as MFM does.
- The disks are **hard-sectored**. The board has a `SECTOR-` input, and the bit clock restarts at each
  pulse.
- ⚠ 32 physical sectors of 256 bytes is a conclusion, not a quotation. At 500,000 bits a second and
  360 turns a minute, 1/32 of a turn is 325 bytes. That holds 256 bytes and a preamble.
- A 5.25" physical sector holds two host sectors. To write one, the board must have the other. The
  *User's Manual* says that this controller "buffers tracks".
- ⚠ The *User's Manual* gives three capacities for the 5.25" disk: 357,400, 358,400 and 358,600 bytes.
  1400 sectors × 256 = 358,400.
- Unknown without the ROM: the order of the sectors, the order of the two sides, the preamble, the sync
  character, the CRC, and which side bit is side 0.

## 10. Drive connector J1 (8" board)

| Pin | Signal | Pin | Signal |
|---|---|---|---|
| 2 | `DISK CHANGE-` | 20 | `DRIVE SELECT 3-` |
| 4 | +8 V through 470 ohms | 22 | `DRIVE SELECT 4-` |
| 6 | `TWO SIDED-` | 24 | `DIRECTION SEL-` / `SIDE SELECT-` |
| 8 | `HEAD LOAD-` | 26 | `STEP-` |
| 10 | `INDEX-` | 28 | `WRITE DATA-` |
| 12 | `READY-` | 30 | `WRITE GATE-` |
| 14 | `SECTOR-` | 32 | `TRACK 00-` |
| 16 | `DRIVE SELECT 1-` | 34 | `WRITE PROTECT-` |
| 18 | `DRIVE SELECT 2-` | 36 | `READ DATA-` |

## 11. Error messages

The system shows a disk error as 01*nn*. The Confidence Manual (pp. 30–32) shows the errors at power-on
as 03*nn*, with the same *nn*.

| *nn* | 8" | 5.25" |
|---|---|---|
| 01–06 | as in §6 | the same names |
| 07 | no controller (from the host) | no controller (from the host) |
| 08 | | page checksum error |
| 09 | | ⚠ "no such drive" in SPG, "bad track 0 switch" in the Confidence Manual |
| 0A | | controller error |
| 0B | | seek error |
| 0C | | controller self-check error |
| 80 | ROM (IC33) | ROM (IC33) |
| 81 | 2652 (IC43) | |
| 82–89 | RAM, bit 0 to bit 7 | 82 only, with the bad bits in `Badbyte` |
| 8A | data loop | read clock (phase-locked loop) |

⚠ For RAM bits 0 to 7, the Confidence Manual gives IC22 to **IC29** on the 8" board. It gives IC22 to
**IC15** on the 5.25" board. The Schematic has RAM in IC22 to IC15 and logic chips in IC23 to IC29. The 8" list
is wrong.

## 12. What is missing

An emulation that runs the real controller program needs these:

1. A dump of each **2716 ROM** (IC33), 8" and 5.25", with the label numbers.
2. A disk image of each size, and how it was made: with or without the preamble and the CRC.
3. The three drawings that change the board for 5.25" drives, or the changes read from a real board.
4. The *Theory of Operation* manuals of the two controllers. SPG p. 123 names them.
5. The 2652 data sheet.

A simpler emulation could answer the commands of §6 and §7 with no Z80. It needs only a disk image in
host sector order. It cannot run `Cache.ZO`, and it cannot show a fault in a real board.

## Quirks worth carrying

- ⚠ **Two boards, two protocols.** The 8" board uses 1FE0–1FEF. The 5.25" board uses 1C00–1EFF. The 8.2
  PROMs have no code for the 5.25" board.
- ⚠ **FFh means "busy" on the 8" board and "no board" on the 5.25" board.**
- **The status byte is ordinary RAM.** Both processors read and write it, and the host clears it.
- **`SECTS` can change during a read** when the cache is loaded (§8).
- **The Z80 must look at the status byte in a loop.** It gets no interrupt: `INT-` and `NMI-` are
  tied high. Only a reset can end a `HALT`.
- **The address 1FEEh or 1FEFh as a sector number is deliberate.** It is larger than any disk, so the
  cache cannot have it. The board selects the drive and sets `DTYPE`, and the host ignores the error.
- **Write protect is opposite on the two sizes.** A tab protects a 5.25" disk. A tab lets you write on an
  8" disk (*User's Manual* p. 202).
