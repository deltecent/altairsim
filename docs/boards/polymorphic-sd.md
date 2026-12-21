# PolyMorphic Systems single-density disk controller

**Type:** `polysd`

**Status:** done for reads, writes, the sector interrupt and three drives. The board makes the sector header and the checksum, because a disk image holds only the data (see *Limitations*).

## The real hardware

This is the first 5.25" disk controller of the POLY 88 and the System 88. PolyMorphic Systems (Interactive Products Corporation, Goleta and later Santa Barbara, California) made it. The schematic is from June 1977. The 8810 and the 8813 have the same boards.

The board has no processor, no ROM and no controller chip. The 8080 moves every byte. These are its main parts:

- A Motorola 6852, which changes bytes to bits and finds the sync characters.
- An Intel 8255, which holds the control lines and reads the sector number.
- A counter for the sector holes, and two gates, one for read and one for write.

It connects to three Shugart SA400 drives. A disk has 35 tracks of 10 hard sectors on one side, in FM at 125 kHz. The board has no jumpers and no switches.

PolyMorphic later made two double-density controllers with a Z80A. They are different boards. The 5.25" one is `polydd` (`docs/boards/polymorphic-dd.md`). The 8" one is not modeled.

## Sources

| Source | Path | Authority |
|---|---|---|
| Distilled emulation reference | `reference/PolyMorphic Systems Single Density Disk Controller.md` | The ports, the lines of both chips, the sector counter, the gates and the format of a sector |
| Schematic 104011 Rev E (1977) | `Single Density FDC Schematic.pdf` | The decode, the interrupt line, the reset and the two gates |
| Disk ROMs 7.5, source and listing | `roms/POLYDISK75-2/source/` | What a guest does with the board, and the format of a sector |
| Bootmod 1.2, source and listing | `roms/BOOTMOD/` | A second program that reads the same format |
| Motorola 6852 data sheet | `reference/Motorola 6852.md` | The serial chip |
| Intel 8255A data sheet | `reference/Intel 8255.md` | The parallel chip, with mode 1 |
| *System 88 User's Manual* | `System 88 Users Manual.pdf` | The error codes |

No PolyMorphic manual for the board is in hand. The format of a sector comes from the ROM code.

## Register reference

The ports are fixed.

| Addr | OUT (write) | IN (read) |
|---|---|---|
| `20`, `22`, `24`, `26` | 6852 control 1 | 6852 status |
| `21`, `23`, `25`, `27` | 6852 control 2, control 3, sync code or data | 6852 data |
| `28`, `2C` | 8255 port A: the drive in bits 1 and 0 | The same byte |
| `29`, `2D` | 8255 port B, with no effect | Sector and drive signals (below). The read clears the interrupt |
| `2A`, `2E` | 8255 port C: the control lines (below) | The lines and the status of port B |
| `2B`, `2F` | 8255 mode word, or set and reset of one bit of port C | Not used |

**Port A.** The drive number is binary: 1, 2 or 3. Number 0 is no drive.

**Port B**, as it was at the last sector pulse:

| Bit | Meaning |
|---|---|
| 3-0 | Sector number, 0 to 9 |
| 4 | 1 = the head is at track 0 |
| 5 | 1 = the disk is write protected |
| 7, 6 | Always 0 |

**Port C:**

| Bit | Signal | Function |
|---|---|---|
| 0 | INT | The sector interrupt, to VI5 |
| 1 | IBF | 1 = a sector number waits in port B |
| 2 | INTE | A set or reset of this bit turns the interrupt on or off |
| 3 | MTRON | 1 = motor on |
| 4 | WCMD | 1 = write, from the next sector pulse |
| 5 | RCMD | 1 = read, from the next sector pulse |
| 6 | Direction | 1 = toward the higher tracks |
| 7 | STEP | A change from 0 to 1 moves the head one track |

**A sector on the track:**

| Bytes | Contents |
|---|---|
| 10 | `00` |
| 2 | `E6`, the sync characters |
| 1 | Sector number, with bit 7 = 1 |
| 1 | Track number |
| 256 | Data |
| 2 | Checksum, low byte first: the complement of the sum of the data as 16-bit words |

## How it is simulated

- **Decodes** an `IN` or an `OUT` at `20` to `2F`. Bit 3 of the port selects the chip. It decodes no memory.
- **The sector pulse is the one clock event.** It latches port B, makes the interrupt and opens the gates. It comes 50 times a second, and only while a selected drive turns a disk. With the motor off, the board queues nothing, so the machine can stand down.
- **The v7.5 disk ROMs boot at 1.8432 MHz or flat out, and at no faster crystal.** The read at `0B50` gives the sync 64 passes of a 42 T-state loop. That is 1.46 ms at 1.8432 MHz. Paced at 4 MHz the loop ends first, and the ROM prints `(Error 0302)`. Flat out, the disk and the processor use the same T-states, and the ROM boots. A faster real processor fails in the same way, so the board keeps this behavior.
- **Characters.** One passes the head each 64 µs. The board works them out at each port access, from the time since the pulse, and gives them to the 6852. There is no event for each byte.
- **Gates.** The read gate opens at a pulse and closes at once when RCMD goes to 0. The write gate opens and closes only at a pulse.
- **Media.** Hard-sectored. A `DiskImage` with 256-byte sectors, `startSector` 0, 10 sectors on a track, 35 tracks, one side. The file has 89,600 bytes. An empty file is a blank disk, and it grows as the guest writes. A shorter file of whole 256-byte sectors also mounts, because a guest that wrote part of a blank disk leaves such a file. Its missing sectors have no sync. Any other size is refused.
- **Interrupt:** VI5, fixed, for as long as the 8255 holds its request.
- **DMA:** none.
- **Faults.** The address is `<track>/0/<sector>`. A `data` fault inverts the checksum, and an `id` fault inverts the track number. A `missing` fault removes the sync, and a `write` fault keeps the old bytes. A hit counts when the 6852 takes the bad character.
- **Debug flags:** `sector`, `seek` and `fault`.
- **Properties:** none, because the real board has no jumpers.

The units are `drive0` to `drive2`. The guest calls them 1 to 3.

### Reset

- `Reset::PowerOn` (POC*, cold): resets both chips, closes both gates and stops the motor. The heads stay where they are.
- `Reset::Bus` (RESET*, warm): changes nothing. The board does not connect `RESET*`. The disk ROM sets up the board again when it starts.

## Quirks reproduced

| Quirk | If you get it wrong |
|---|---|
| RESET does not reach the board | A motor that was on stops too early |
| Track 0 and write protect are latched at the sector pulse | A guest that steps and reads at once gets an answer that the real board cannot give |
| The index hole makes no interrupt | The guest counts 11 sectors in a turn |
| The write gate closes only at a pulse | The end of a sector is cut off, or a write of two consecutive sectors fails |
| The ports repeat | Another board can be put at `22` or `2C`, which the real machine does not permit |
| Drive 0 is no drive | The ROM selects number 0 to turn all drives off |
| The interrupt of the 6852 is not connected | A guest gets an interrupt that the real board never makes |

## Limitations and deliberate departures

- **The image holds only the data.** The board makes the sync, the header and the checksum on each read. A disk with a special header, or with a bad checksum, cannot be stored.
- **A write with a different header or checksum keeps its 256 data bytes.** The monitor says this one time for each disk. A later read gives the standard header and checksum.
- **An incomplete write stores nothing.** If the guest sends no sync, or fewer than 256 data bytes, the old sector stays. The monitor says this one time for each disk. On the real disk, the sector is damaged.
- **The sector pulse has no width.** On the real board, the gates open at the end of the pulse.
- **The motor is at speed at once.** On a real drive, the disk needs time to reach its speed.
- **The sector number is correct from the first pulse.** The real counter is wrong until the first index hole.
- **With port A set as an input, no drive is selected.** This is the state after power-on. The real lines are then open, and their level is not known.
- **The bits are not modeled.** The 6852 compares whole characters. A guest cannot find the sync in the middle of a character.
- **`SHOW BUS IRQ` does not name the board.** The `STRAPPED` column lists interrupt properties, and this board has none. The `NOW` column shows the line correctly.
- **The double-density controllers are other boards.** The 5.25" one is `polydd`. The 8" one is not modeled.

## Verification

`tests/test_polysd.cpp` drives real bus cycles. It checks these facts:

- The port copies, the setup of the disk ROM, 10 interrupts in a turn, the sector numbers and the two latched signals.
- Stepping, both gates, a whole sector read, one write, two consecutive writes, and a write with a different header or checksum.
- Write protect, each kind of fault, both resets, a snapshot in the middle of a sector, and no queued event with the motor off.

The last sections run real ROMs. With the version 7.5 disk ROMs, they check the error with no disk, the start of Exec, `LIST`, and a `RENAME` that changes the disk. Bootmod boots a made-up sector with `BO P`.

By hand, on the `poly8813` machine, BASIC loaded from the same disk and gave the correct answer to `PRINT 6*7`. A hard fault on the first sector of the directory, `0/0/0`, gave 20 hits. Exec then printed `(Error 0303)` for `data`, and `(Error 0302)` for `id` and `missing`. A `data` fault with `count=2` gave 2 hits, and Exec started.

Nothing here was compared with a real System 88. One system disk was tried, `EXEC961.PM`.

## References

- `reference/PolyMorphic Systems Single Density Disk Controller.md`, the distilled emulation reference.
- `reference/PolyMorphic Systems Double Density Disk Controllers.md`, the later controllers.
- `machines/poly8813.toml`, the machine.
- `roms/POLYDISK75-2/README.md` and `roms/POLYDISK75-1/README.md`, the disk ROMs.
- `docs/boards/polymorphic-cpu.md` and `docs/boards/polymorphic-vti.md`, the other boards of the machine.
- `docs/boards/vector-micropolis.md` and `docs/boards/northstar-mds.md`, the nearest boards.
