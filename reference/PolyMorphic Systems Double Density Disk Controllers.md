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
- [035095 (5.25in).hex](#): a dump of the **5.25"** controller ROM, with Mike Douglas's disassembly and his
  notes on it ([Interface Notes.md](#), [Disk Organization.txt](#)), 2026. Section 13.
- [Double Density FDC User's Manual.pdf](#): *Polymorphic Double Density Floppy Disk Controller User Manual*
  by Mike Douglas, December 2026, 37 pages. It covers both boards. "FDC Manual" below, with its page numbers.
- [035035 (8in DD-MS).hex, 035035 (8in Dwight).bin](#): two versions of the **8"** controller ROM. Section 14.
- [Signetics 2652 MPCC](Signetics%202652%20MPCC.md): the data sheet of IC43.

The PolyMorphic System 88 had two double density disk controllers. Both are S-100 boards with their own
Z80A processor, 2K ROM and dynamic RAM. The host does not control the drive. It puts a command and data
in the board's RAM, and the Z80 does the work. The **88/MS** controller runs 8" drives. The **DSDD**
controller runs the 5.25" drives of the double density 8813 and 8810.

**The 5.25" board is emulated as `polydd`**, as a model of what ROM 035095 does with each command. The Z80 is not run. The 8" board is not emulated. The 5.25" ROM (035095) is read in section 13: its clock, ports, track format and
self-test. The 8" ROM (035035, two versions) is read only in part (§14). Section 12 lists what is still missing.

**The FDC Manual is not a PolyMorphic document.** Its author wrote it from the ROMs, the Schematic,
PolyMorphic's source files and work on real boards. He traced two converted 5.25" boards. The FDC Manual
(p. 4) says what was tested on hardware by December 2026:

| Item | Tested |
|---|---|
| 5.25" board, one side, with the 8.1 PROMs | yes. It boots Exec/96. |
| Copy of a one-sided disk to and from a PC | yes |
| 5.25" board, two sides | no |
| Slow timing strap, 77-track strap, changed ROM | no |
| 8" board | no |
| Test ROMs and loop back plugs | no |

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
| Disk size in 256-byte sectors | 2464 one side, 4928 two sides | 700 one side, 1400 two sides |
| Bit rate | 500,000 a second | 250,000 a second |
| Order of the sides | they alternate on each track (§9) | all of side 0, then all of side 1 (§13.5) |
| New disk | must be formatted, command 2 | no format. Each write makes new headers. |
| Z80 clock | 4 MHz (Schematic) | **2 MHz**: 4 MHz divided by 2 in IC39 (§2, §13.2) |
| Controller ROM | 035035 (§14) | 035095 Rev F (§13) |
| Host PROMs | 8.1 or 8.2 | 8.1 only |
| I/O ports on the bus | none | none |
| Interrupts to the host | none | none |

Both boards can be in one machine. Their addresses do not overlap. The FDC Manual (p. 5) says that this was
not tested.

With the 8.1 PROMs, the machine starts from unit 1. It tries unit 4 if unit 1 gives error 0107 (no
controller) or 0106 (no disk) (FDC Manual p. 8).

## 2. Which board is which

The two boards are versions of one design.

- SPG p. 233 says that the 8" controller could run the 5.25" drives "with a few minor alterations".
- The 5.25" assembly drawing has the same IC numbers and types as the Schematic in each place that can be
  read: IC32 Z80A, IC33 2716, IC36 74LS138, IC43 2652, RAM in IC15–IC22. Note 3 of the drawing says to
  modify the board by three other drawings. One is 130521. The other two numbers are not clear in the
  scan (13046x and 13045x).
- The Schematic is the 8" board. Its address decode gives 1000–17FF and 1FE0–1FEF (§5), and its bit
  clock is 500 kHz (§9).

⚠ The 5.25" board is therefore **more than the 8" board with a different ROM**. It is the same printed
circuit board with cut traces, added wires and changed parts. The three modification drawings are not in the
archive. The FDC Manual (pp. 24–26) has the list, traced from two converted Rev D boards:

| No. | Modification | How |
|---|---|---|
| 1 | Z80 clock 2 MHz. All data rates come from this clock. | IC54 pin 10 goes to the free half of IC39 (pin 11), which divides by 2. IC39 pin 8 drives IC47 pin 3. |
| 2 | The host address is 1C00–1EFF only | IC7 loses A4–A7 and gets the output of IC28 pin 8, the NAND of A8 and A9. IC7 pin 8 goes through an inverter (IC29) to IC36 pin 6. |
| 3 | Latch bit 5 no longer turns the drives off | IC49 pin 15 is cut from IC42 pin 13. IC42 pin 13 goes to IC43 pin 33, so only a reset turns off the decoder. |
| 4 | Latch bit 5 starts the sector timing | IC49 pin 15 to IC27 pin 2. IC3 pin 3 is cut from it. |
| 5 | The **motor bit** selects the loop path of the self-test | IC40 pin 14 moves from IC49 pin 15 (latch bit 5) to IC49 pin 5 (latch bit 1). |
| 6 | Motor on, in place of drive select 4 | IC48 pin 12 moves from J1 pin 8 to J1 pin 22. IC42 pin 4 is cut from J1 pin 22. |
| 7 | Side select on its own pin, **only on a two-sided board** | IC48 pin 10 to J1 pin 38. The same output still drives J1 pin 24, the direction. |
| 8 | Read clock oscillator at 500 kHz, not 1 MHz | C9 and C10 (about 260–270 pF in all) become one 470 pF |
| 9 | Longer read pulse | C2 changes from 22 pF to a part marked 100K, probably 100 pF |
| 10 | One-sided strap | IC50 pin 15 to ground (§13.5) |
| 11 | A short pulse from IC27B clocks the data window | wires between IC40, IC27, IC28, IC39 and IC41 |
| 12 | No read pulse during a reset | IC29 pin 8 to IC38 pin 3 |

- Sections 3 to 5 describe the 8" board. They are also true of the 5.25" board, except for this table.
- All boards found have the date 1978. A Rev D board has its revision marked. An older board has no
  revision mark, and its test points have other numbers (§15).
- An 035095 in a board without the modifications should always give error 8Ah (FDC Manual p. 13).
- ⚠ With two sides selected but no wire for modification 7, a write to side 1 goes to side 0, with no error.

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
- All eight RAM chips must be of one type, and jumper post C must match (FDC Manual p. 5): C to L for a 2108
  or 2109 marked A6L, C to H for one marked A6H, C to 16 for a 2116 or 2117.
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

With 8K chips, RAM is 1000–2FFF (FDC Manual p. 17, and the 8" ROMs at 0046h–0061h, which find the size). With 16K chips, RAM is continuous from 1000h to 4FFFh, and 5000–7FFF repeats 1000–3FFF. The cache code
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
| 7 | `RXA` | none: "receiver active" from the 2652, 1 = active. The FDC Manual (p. 18) calls it "receive data available". |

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

The ports are the 2652's registers in byte mode ([Signetics 2652 MPCC](Signetics%202652%20MPCC.md) §2):

| Port | Register | Use by the 5.25" ROM (§13) |
|---|---|---|
| 0 | RDSRL | received byte (waits for `RXDA`) |
| 1 | RDSRH | receiver status. Bit 7 (RERR) = 1: the CRC-16 was good. |
| 2 | TDSRL | byte to send (waits for `TXBE`) |
| 3 | TDSRH | 01h = TSOM (send SYNCs), 00h = send data, 02h = TEOM (send the CRC) |
| 4 | PCSARL | the SYNC character: 0Bh |
| 5 | PCSARH | 43h: BCP, CRC-16 preset to 0, no SYNC strip |
| 6 | PCRL | not used (the register does not exist) |
| 7 | PCRH | 00h: 8-bit characters |

Both ROMs write ports 7, 4 and 5 with these values at power-up. The Confidence Manual calls the chip
"SDLC", but the ROMs use BCP mode.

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
| 1FE8 | none | "was RAW" (read after write). Its use depends on the ROM version (§14). |
| 1FE9 | `TRIES` | attempts before an error, set to 10 |
| 1FEA | `TRIES1` | attempts left. `TRIES` − `TRIES1` = attempts used |
| 1FEB–1FED | | counts of soft errors 2, 3 and 4 (`DISK-TEST.TX`) |
| 1FEE | `DTYPE`, or `SSIDE` | after any command: 00h = two sides, 40h = one side |
| 1FEF | | free byte. The host uses it to find the board. |

### Commands

| `COMMAND` | Action |
|---|---|
| 0 | Write |
| 1 | Read |
| 2 | Initialize the disk: write a preamble on all sectors, then write and verify a pattern |
| 3 | Read, and keep the sectors in the cache. The ROM by itself does the same as for command 1 (FDC Manual p. 22). |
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
`DISK-TEST.TX` agrees with the equates on the three counts that follow it.
**ROM 035095 settles it for that ROM, and it agrees with the Confidence Manual:** it puts the bad RAM bits
in **1C06h** (0051h), sets **1C07h = 0Ah** as the read retries and **1C08h = 02h** as the seek retries
(00DAh–00E1h). The equates in the table above are one byte off for 1C06h–1C08h. They may be for another
ROM version. The ROM also uses 1C0Dh–1C12h and 1C13h–1C1Ch (§13.3).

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
| F6 | | host: restart the ROM. It works only after a failed self-test (§13.4). |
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
| Sides | 1 or 2 | 1 or 2 |
| Host sectors on a track | 32 | 20 |
| Physical sectors on a track | 32, of 256 bytes each | 10, of 512 bytes each |
| Capacity | 630,784 bytes a side | 179,200 bytes a side |
| Bit rate | 500,000 | 250,000 |

- The Schematic gives the 8" bit rate: 4 MHz ÷ 8 = 500 kHz. The *User's Manual* (p. 165) gives the
  5.25" values.
- Both rates are those of MFM. The write circuit (IC13, IC14) puts in a clock pulse only between two 0
  bits, as MFM does.
- The disks are **hard-sectored**. The board has a `SECTOR-` input, and the bit clock restarts at each
  pulse.
- A 5.25" physical sector holds two host sectors. To write one, the board must have the other. The
  *User's Manual* says that this controller "buffers tracks".
- ⚠ The *User's Manual* gives three capacities for the 5.25" disk: 357,400, 358,400 and 358,600 bytes.
  1400 sectors × 256 = 358,400, and the FDC Manual (p. 4) agrees.
- For the 5.25" disk, the order of the sectors and sides, the sync, the header and the CRC are in §13.5.

### The 8" track

From the FDC Manual (p. 16). The track, side and header rows were also checked in the "Dwight" ROM (§14).

| | Two sides | One side |
|---|---|---|
| Track | LSN ÷ 64 | LSN ÷ 32 |
| Side | bit 5 of the LSN | 0 |
| Sector | LSN mod 32 | LSN mod 32 |

For example, LSN 1000 is on track 15, side 1, sector 8 of a two-sided disk. It is on track 31, sector 8 of a
one-sided disk.

| Part of a physical sector | Bytes |
|---|---|
| header | track, NOT track, sector, NOT sector |
| data | 256. There is no checksum byte from the host. |

- The sector number in the header is 0–31 on side 0 and **32–63 on side 1**. A read from the wrong side gives
  error 02h.
- There is one physical sector after each of the 32 holes, in order, with no interleave.
- The ROM finds a sector by the header of the sector **before** it. A new disk therefore has to be formatted
  first. Command 2 writes all headers with zeros as data, then checks each track.
- The header order is the reverse of the 5.25" header, which has the sector first (§13.5).

## 10. Drive connector J1

J1 has 40 pins. The 8" column is from the Schematic, and the 5.25" column is from the FDC Manual (p. 34). For
5.25" drives, pin 1 of a 34-pin cable goes on J1 pin 7. **The cable pin is the J1 pin minus 6.** All signals
are active low.

| J1 | Cable | 8" board | 5.25" board |
|---|---|---|---|
| 2 | | `DISK CHANGE-` | 77-track strap, IC50 pin 13 |
| 4 | | +8 V through 470 ohms | |
| 6 | | `TWO SIDED-` | one-sided strap, IC50 pin 15 |
| 8 | 2 | `HEAD LOAD-` | not used |
| 10 | 4 | `INDEX-` | slow timing strap, IC50 pin 4 |
| 12 | 6 | `READY-` | not used by the ROM |
| 14 | 8 | `SECTOR-` | index and sector holes |
| 16 | 10 | `DRIVE SELECT 1-` | drive select 1 |
| 18 | 12 | `DRIVE SELECT 2-` | drive select 2 |
| 20 | 14 | `DRIVE SELECT 3-` | drive select 3 |
| 22 | 16 | `DRIVE SELECT 4-` | motor on |
| 24 | 18 | `DIRECTION SEL-` / `SIDE SELECT-` | direction |
| 26 | 20 | `STEP-` | step |
| 28 | 22 | `WRITE DATA-` | write data |
| 30 | 24 | `WRITE GATE-` | write gate |
| 32 | 26 | `TRACK 00-` | track 0 |
| 34 | 28 | `WRITE PROTECT-` | write protect |
| 36 | 30 | `READ DATA-` | read data |
| 38 | 32 | not used | side select, with modification 7 (§2) |

## 11. Error messages

The system shows a disk error as 01*nn*. The Confidence Manual (pp. 30–32) shows the errors at power-on
as 03*nn*, with the same *nn*.

| *nn* | 8" | 5.25" |
|---|---|---|
| 01–06 | as in §6 | the same names |
| 07 | no controller (from the host) | no controller (from the host) |
| 08 | | page checksum error |
| 09 | | track 0 not found ⚠ |
| 0A | | controller error (SPG) |
| 0B | | seek error: the header has the wrong track |
| 0C | | internal error of the ROM |
| 0D | | side 1 was wanted, and side 0 was found |
| 0E | | side 0 was wanted, and side 1 was found |
| 80 | ROM (IC33) | ROM (IC33) |
| 81 | 2652 (IC43) | |
| 82–89 | RAM, bit 0 to bit 7 | 82 only, with the bad bits in `Badbyte` |
| 8A | data loop | read clock (phase-locked loop) |

⚠ For error 09, SPG says "no such drive" and the Confidence Manual says "bad track 0 switch". ROM 035095
settles it: 06B6h gives 09h when the track 0 signal does not change after the steps. The FDC Manual (p. 14)
agrees with the ROM.

**A write does not find a side select fault.** The ROM writes side 1 data on side 0 and verifies it with no
error. The fault shows as error 0Eh when LSN 0–699 are read later (FDC Manual p. 14).

⚠ For RAM bits 0 to 7, the Confidence Manual gives IC22 to **IC29** on the 8" board. It gives IC22 to
**IC15** on the 5.25" board. The Schematic has RAM in IC22 to IC15 and logic chips in IC23 to IC29. The 8" list
is wrong.

## 12. What is missing

1. A disk image of either size. No original 5.25" double density disk is known to exist.
2. The *Theory of Operation* manuals of the two controllers. SPG p. 123 names them. FDC Manual chapter 7 is
   a new text on the same subject.
3. The three PolyMorphic drawings for the 5.25" modification. The list in §2 was traced from boards.
4. A test on hardware of a two-sided 5.25" board, and of the 8" board.
5. A full reading of the 8" ROM 035035 (§14).

## 13. The 5.25" controller program (ROM 035095)

Addresses in this section are in the ROM, from Mike Douglas's disassembly. Each fact was checked in the
listing here unless it is credited to his notes.

### 13.1 The ROM

| Item | Value |
|---|---|
| Part | 035095, 2K at Z80 0000h–07FFh |
| Check | 8-bit sum of the 2048 bytes = FFh. The ROM tests this at power-up (0019h–002Eh); error 80h if not. |
| CRC32 of the 2048 bytes | 4E806F68 |
| Host interface | §7. The host side is the 8.1 PROM 035115 (units 1–3). |

### 13.2 The Z80 clock is 2 MHz

The Schematic (drawing 106271, sheet 3) is the 8" board: Y1 4 MHz → IC54 (74S124) → IC47 → φ, with no divider.
On the 5.25" board, half of IC39 divides the 4 MHz by 2 (§2, modification 1). Two converted boards were traced
to find this. Three timing loops in the ROM agree with 2 MHz:

| Loop | T-states | At 2 MHz | At 4 MHz |
|---|---|---|---|
| 0775h, "HL milliseconds": 124 × 16 + 28 a pass | 2012 | **1.006 ms** | 0.503 ms |
| 05BFh/0580h: a gap shorter than 570 passes of the 52-T-state loop at 0586h is the index | 29,640 | **14.8 ms** | 7.4 ms |
| 05BFh: no pulse in 950 passes = error 06h (no disk) | 49,400 | 24.7 ms | 12.4 ms |

A 5.25" hard-sectored disk at 300 rpm has a hole each 20 ms, and the index hole half-way between two
sector holes, 10 ms from each. The index test must fall between 10 and 20 ms, and the no-disk limit must
be longer than 20 ms. Only 1.48–2.47 MHz meets both, and 4 MHz ÷ 2 is the simple value in that range. The
motor-on delays in the drive tables (03E8h = 1000, 00FAh = 250) are counts of the 0775h loop, and they are
round numbers of milliseconds at 2 MHz.

| Clock (FDC Manual p. 19) | 5.25" | 8" |
|---|---|---|
| Z80 | 2 MHz | 4 MHz |
| read clock reference, Z80 clock ÷ 4 | 500 kHz | 1 MHz |
| write bit rate, Z80 clock ÷ 8 | 250 kbps | 500 kbps |

One byte takes 64 Z80 clocks on both boards: 32 µs on the 5.25" board and 16 µs on the 8" board.

### 13.3 Memory

| Z80 address | Use |
|---|---|
| 0000–07FF | ROM |
| 0800 | control latch (§13.6). The ROM keeps a copy at 1B12h. |
| 0C00 | status port (§13.5) |
| 1B00–1B12 | variables: retry counts, track, sectors, unit, the latch copy |
| below 1C00 | stack (SP = 1C00h) |
| 1C00–1C12 | control area, shared with the host (§7). 1C0D–1C12 = the drive table (§13.5). |
| 1C13–1C1C | state of the 10 physical sectors in the track buffer: 00 empty, 0F changed, FF valid |
| 1CFE–1EFF | the two host pages (§7) |
| 1D00 | command F7h jumps here: code that the host put in the pages |
| 1F00–3313 | track buffer: 10 × 514 bytes, physical sector *p* at 1F00h + *p* × 514 |

The power-up RAM test (0031h–0063h) writes and reads 1FFFh bytes from 1C05h, to 3C03h, in two passes
with opposite patterns. That is 8191 bytes. With 8K chips, addresses 3000h–3C03h repeat 1000h–1C03h, so the
test covers all of the RAM except the status byte, 1C04h. Therefore 8K chips are enough. The bad bits go to
1C06h, and the error is 82h.

### 13.4 Power-up and the main loop

1. 1C04h ← FDh. Latch ← DFh. SP ← 1C00h. 2652: port 7 ← 00h, port 4 ← 0Bh, port 5 ← 43h.
2. ROM sum (error 80h), RAM test (error 82h), loop test (error 8Ah, §13.7).
3. Retries 1C07h ← 0Ah, seek retries 1C08h ← 02h, soft error counts cleared. The drive table is chosen by
   the status port (§13.5) and copied to 1C0Dh. 1C04h ← 00h.
4. **Main loop (0107h):** look at 1C04h. FEh becomes 00h. A value of D0h or more is a command (0137h). Else
   wait 1 ms and count down from 5000. At zero (about **5 s** with no command), 0630h runs if the motor is
   on: it calls 034Bh, which sets the 10 entries of 1C13h–1C1Ch to 00h (empty). It writes nothing: a write
   command writes each track before it answers (0427h is called inside the transfer, 025Ah). Mike Douglas's
   notes call 034Bh a write-back; the listing does not agree. When status bit 6 = 1 it
   then steps the head of each of units 1–3 **in**, to cylinder tracks-per-side + 1 (**36**, the 37th cylinder).
   Last, latch bits 7, 6 and 1 ← 1: no unit (drive select 4) and motor off. 0780h steps the heads back out
   when the motor next turns on. ⚠ A drive must therefore have at least **37 cylinders** on a two-sided board.
   (064Ch loads tracks-per-side, and 065Dh stops only when it is less than the cylinder. FDC Manual pp. 5 and
   10 agree.)
5. **After a power-up error (009Bh):** 1C04h holds the error code. The Z80 looks only for F6h (restart at
   0000h) and F7h (call 1D00h, then loop with the code 00h in 1C04h). In the main loop, F6h is not a restart.
   It is taken as a read or write request, and usually gives error 01h.

| Command (0137h) | Action |
|---|---|
| F7h | jump to 1D00h |
| FAh | 1C00h–1C01h ← the disk size (056Eh): tracks × 20, × 2 when status bit 6 = 1. 1C04h ← 00h. |
| F8h, F9h | write, read. Error 01h if the unit is 0 or 4 or more, if the count is 0, or if the request runs past the end of the disk. |

### 13.5 The disk, the drive table and the status port

**Sector order (055Dh, 06E7h, 0357h), as Mike Douglas's notes give it:** logical track *T* = LSN ÷ 20,
logical sector *s* = LSN mod 20. If *T* < tracks-per-side (1C10h), the cylinder is *T* and latch bit 2 = 1
(side 0). Else the cylinder is *T* − tracks-per-side and bit 2 = 0 (side 1). Physical sector *p* = *s* ÷ 2,
the *p*-th hole after the index. *s* even is the first 257 bytes of the 514, *s* odd the second.

**One physical sector, written at 048Ch:**

| Part | Bytes |
|---|---|
| SYNC characters (from TSOM) | 0Bh, two or more |
| header | *p*, NOT *p*, *T*, NOT *T* |
| gap | 00h, 00h, 00h |
| data | 514: two records of 256 bytes + the host's checksum byte |
| CRC-16, preset 0 | 2 bytes, over the header, gap and data (made by TEOM) |
| then | SYNC fill until the write gate goes off |

*T* in the header is the logical track, 0–69, not the cylinder. A sector read from the wrong side fails
the track check. Writes go to the sectors in hole order (1:1).

**Read (03A6h, 03D0h):** port 4 ← 0Bh, wait for the next hole, latch bit 4 ← 0. Wait up to 255 polls
for status bit 7 (RxA). Read the 4 header bytes: *p* < 0Ah, NOT *p* and NOT *T* must match, else error 02h.
*T* must equal the wanted track, else the result is 0Bh (0423h), and 06C1h can change it (below). Read and
ignore the 3 gap bytes. Read 514 bytes with `INIR` into the track buffer, then port 1: **bit 7 = 0 is error 03h** (CRC). Any header that comes is
taken; the order does not matter.

**A wrong track (06C1h).** The ROM adds 1 to the seek error count, 1C0Ch, and compares *T* with the wanted track:

| *T* in the header | Error | Meaning |
|---|---|---|
| wanted track − tracks-per-side | 0Dh | side 1 was wanted, and side 0 was found |
| wanted track + tracks-per-side | 0Eh | side 0 was wanted, and side 1 was found |
| any other | 0Bh | wrong track |

The ROM returns to track 0, seeks again and retries. It reports the error when the seek tries are used up.

**Drive tables (00E4h–0105h), 6 bytes, copied to 1C0Dh:**

| ROM address | Name | Chosen when (status port) | Bytes | Step | Spin-up | Seek settle | Unit settle | Tracks a side |
|---|---|---|---|---|---|---|---|---|
| 07ECh | 77 tracks | bit 5 = 0 | 1E 4B 0A 4D DC 05 | 30 ms | 1500 ms | 10 ms | 75 ms | 77 |
| 07DAh | one side | bit 5 = 1, bit 6 = 0 | 19 4B 0A 23 E8 03 | 25 ms | 1000 ms | 10 ms | 75 ms | 35 |
| 07E0h | two sides, slow | bit 5 = 1, bit 6 = 1, bit 1 = 0 | 19 32 0F 23 E8 03 | 25 ms | 1000 ms | 15 ms | not used | 35 |
| 07E6h | two sides, fast | bit 5 = 1, bit 6 = 1, bit 1 = 1 | 05 23 0F 23 FA 00 | 5 ms | 250 ms | 15 ms | not used | 35 |

The bytes go to 1C0Dh (step), 1C0Eh (unit settle), 1C0Fh (seek settle), 1C10h (tracks a side) and
1C11h–1C12h (spin-up, low byte first). A host can change them there until the next reset. The unit settle
delay runs only when status bit 6 = 0 (0763h).

**The straps on IC50** select the table (FDC Manual pp. 6 and 10). The ROM chooses the table only at power-up
or restart. It reads bit 6 again each time it uses it.

| IC50 pin | Status bit | Grounded | Open |
|---|---|---|---|
| 13 | 5 | 77 tracks | 35 tracks |
| 15 | 6 | one side, 700 sectors | two sides, 1400 sectors |
| 4 | 1 | slow | fast (two sides only) |

- **With no strap, the board is two-sided and fast.** The fast table fits the Tandon TM100-2. The TEAC
  FD-55BV needs a 6 ms step and 400 ms spin-up, so the fast table is too fast for it.
- The 77-track table fits the Micropolis 1015 MOD II, a one-sided drive. Pins 13 and 15 must both be grounded.
  The size is then 1540 sectors. With pin 15 open the board reports 3080.
- The strap settings apply to all three drives.
- ⚠ **Spin-up = 36 × step makes the ROM wait about 66 s** on a two-sided board. 07D4h subtracts the time of
  the steps out from the spin-up time, and 0775h counts a zero as 65,536. The four tables do not do this.
- To change a table in the ROM, change the byte at 07FFh (ECh) also. The sum of the ROM must stay FFh.

**The status port as 035095 reads it** (compare §4, the 8" table):

| Bit | 035095 use | 8" Schematic |
|---|---|---|
| 0 | 0 = at track 0 (0693h, 06A9h) | `TRACK 00-` |
| 1 | drive table choice only: 0 = slow, 1 = fast | `INDEX-` |
| 2 | not read | `READY-` |
| 3 | the holes: sector and index pulses on one line (0586h) | `SECTOR-` |
| 4 | 0 = write protected, error 05h (0427h) | `WRITE PROTECT-` |
| 5 | 0 = 77-track table, 1 = 35-track tables | `DISK CHANGE-` |
| 6 | **1 = two sides**: size × 2 (0578h); also 0639h, 0763h, 0791h | `TWO SIDED-`, 1 = one side |
| 7 | RxA, before a header (03E7h) and in the loop test | `RXA` |

⚠ Bit 6 has the opposite sense from the 8" table. On the 5.25" board, bits 1, 5 and 6 are straps and not drive
signals. Each input has a pull-up of 150 ohms, so an open pin reads 1.

### 13.6 The control latch as 035095 writes it

| Bit | Use | Where |
|---|---|---|
| 0 | write gate, 0 = write | 060Eh, 0615h |
| 1 | motor, 0 = on. 0780h waits the motor-on delay when it turns the motor on. | 0780h, 0763h |
| 2 | side and step direction: 1 = side 0 and step out | 0622h, 0629h |
| 3 | step: 0 then 1 is one pulse | 05FDh, 0604h |
| 4 | `MM`, set to 0 before each read and write | 05ECh, 05F6h |
| 5 | pulsed 1 then 0 each time a hole is found | 05DDh |
| 6–7 | unit − 1, bit 6 = the low bit | 0756h |

Power-up value DFh. ⚠ Bit 5 is `DRVEN-` on the 8" board. On the 5.25" board, the pulse starts the sector timing
(§2, modifications 3 and 4). The index hole comes on the same line as the sector holes, in the middle of the
last sector. The ROM finds the index hole by its spacing and gives no pulse for it, so the timing does not
restart there (FDC Manual pp. 19 and 25).

### 13.7 The loop test at power-up (0065h–0099h)

Latch ← CEh (write gate on, `MM` = 0, bit 5 = 0), pulse bit 5, wait 2 ms. TSOM on, then off with no data, so
the 2652 sends SYNC fill (IDLE = 0). Wait up to 256 polls for RxA. The next two bytes from port 0 must both
be 0Bh. Otherwise the error is 8Ah.

The 8" ROM runs the same test with latch 3Fh, which has `DRVEN-` = 1, as the 8" table needs (§4). On the 5.25"
board, the motor bit selects the source in place of `DRVEN-` (§2, modification 5):

| `MM` (bit 4) | Motor (bit 1) | Source of the read data |
|---|---|---|
| 0 | 0 = on | the drive |
| 0 | 1 = off | the board's own write data |
| 1 | either | the 500 kHz reference, for the read clock circuit |

Latch CEh has the motor off, so the receiver hears the transmitter. ⚠ An earlier version of this file inferred
that the **write gate** selects the loop. The traced wire (IC40 pin 14 to IC49 pin 5) shows that it is the motor
bit.

## 14. The two 8" ROMs (035035)

Two versions of the 8" controller ROM are known. Neither has a version byte. The FDC Manual (p. 23) names them
after the source of each dump, and says that "Dwight" is probably the later one. The rows marked † were checked
in the dumps here. The rest is from the FDC Manual.

| | "Dwight" | "DD-MS" |
|---|---|---|
| CRC32 of the 2048 bytes † | 45FBD241 | 122402A5 |
| 8-bit sum of the 2048 bytes † | 00h | 00h |
| Last byte (07FFh) † | 75h | 26h |
| 1FE8h after power-up † | 12h | FFh |
| Use of 1FE8h † | head settle count | verify after a write: 0 = no verify |
| Verify after a write | always | unless 1FE8h is 0 |
| Head settle count | 18, set by 1FE8h | 11, fixed |
| Self-test codes † | 8Ah | 81h and 8Ah |
| Two steps in before the search for track 0 | only if the position is not known | each time |
| Settle time at track 0 | yes | no |

The disk layout, the step time and the commands are the same in both. The step time is 3 ms on a two-sided disk
and 10.75 ms on a one-sided disk. The host PROMs do not use 1FE8h. ⚠ The sum of these ROMs is 00h, but the sum
of 035095 is FFh.

## 15. Test ROMs and adjustment

From FDC Manual chapter 10 and Appendix B, which adapt PolyMorphic's own 8" test procedure. The FDC Manual has
the full steps and the loop back plugs. The test ROMs were not read here.

| | Controller ROM (IC33) | Host PROM, 0400h | Host PROM, 0800h |
|---|---|---|---|
| 5.25" board | 035103 | 035104 | 035105 |
| 8" board | 035106 | 035107 | 035108 |

They are PolyMorphic's v2.1 test ROMs. The host also needs the 4.0 monitor PROM at 0000h.

| Rev D | Older board | Signal |
|---|---|---|
| TP6 | TP2 | control voltage of the read clock, 4.0 to 4.2 V |
| TP7 | TP3 | frequency of the read clock: 500 kHz (5.25") or 1 MHz (8"). C8 sets it. |
| TP21 | TP1 | holds off the read clock input, IC38 pin 3 |
| R7 | R3 | the 20K pot that sets the width of the read pulse |

- ⚠ On a 5.25" board, do not ground TP21. Modification 12 makes it a driven output. The 8" procedure grounds it.
- ⚠ On a Rev D board, do not ground TP1. It is a driven output, not the TP1 of the older board.
- ⚠ A Rev D board has two posts marked 16 and two marked 21. The post 16 near IC47 is the Z80 clock, not the
  RAM jumper. The correct TP21 is next to TPG, near J1.

## Quirks worth carrying

- ⚠ **Two boards, two protocols.** The 8" board uses 1FE0–1FEF. The 5.25" board uses 1C00–1EFF. The 8.2
  PROMs have no code for the 5.25" board.
- ⚠ **Two boards, two disk layouts.** The 8" disk alternates its sides on each track and has the track first in
  the header. The 5.25" disk uses all of side 0 first and has the sector first in the header (§9, §13.5).
- ⚠ **FFh means "busy" on the 8" board and "no board" on the 5.25" board.**
- **The status byte is ordinary RAM.** Both processors read and write it, and the host clears it.
- **`SECTS` can change during a read** when the cache is loaded (§8).
- **The Z80 must look at the status byte in a loop.** It gets no interrupt: `INT-` and `NMI-` are
  tied high. Only a reset can end a `HALT`.
- **The address 1FEEh or 1FEFh as a sector number is deliberate.** It is larger than any disk, so the
  cache cannot have it. The board selects the drive and sets `DTYPE`, and the host ignores the error.
- **Write protect is opposite on the two sizes.** A tab protects a 5.25" disk. A tab lets you write on an
  8" disk (*User's Manual* p. 202).
- **The 5.25" Z80 never stops.** When idle it runs a 1 ms delay loop and looks at 1C04h after each one
  (§13.4). After 5 s it empties its track buffer and parks the heads. No written data waits for this: each
  write reaches the disk before the board answers.
- ⚠ **Port 1 bit 7 = 1 means good.** With CRC-16 the 2652's RERR bit is set for a good CRC (§13.5).
- ⚠ **Status bit 6 is 1 for two sides on the 5.25" board**, the opposite of the 8" `TWO SIDED-` (§13.5).
- **The 5.25" header has the logical track (0–69), not the cylinder.** The side is in the track number.
