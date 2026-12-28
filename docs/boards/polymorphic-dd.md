# PolyMorphic Systems 5.25" double-density disk controller

**Type:** `polydd`

**Status:** done for reads, writes, the disk size and three drives. The board is a model of the commands of its own program, ROM 035095. It does not run a Z80 (see *Limitations*).

## The real hardware

This is the later 5.25" disk controller of the System 88, for the 8813 and the 8810. PolyMorphic Systems made it between 1978 and 1981. The version 8.1 ROMs of the processor board use it. They have no code for the single-density controller, `polysd`.

The board has its own processor and memory. These are its main parts:

- A Z80A at 2 MHz, with ROM 035095 in a 2716.
- Dynamic RAM. The host sees 768 bytes of it at `1C00` to `1EFF`. The rest holds the Z80's variables and a track buffer.
- A Signetics 2652, which changes bytes to bits, finds the sync character and checks the CRC.

It connects to three 5.25" drives. A two-sided disk has 35 cylinders, 2 sides and 10 hard sectors on each track. Each sector holds two logical sectors of 256 bytes, so the disk has 1400 sectors. Three straps on IC50 set the board for other drives (see *Straps*).

The host does not see the Z80, the 2652 or the drives. It writes a command into the shared RAM, and the Z80 writes the answer there.

PolyMorphic also made an 8" double-density controller, with its registers at `1FE0` to `1FEF`. It is a different board with a different ROM, and it is not modeled.

## Sources

| Source | Path | Authority |
|---|---|---|
| Distilled emulation reference | `reference/PolyMorphic Systems Double Density Disk Controllers.md` | §7: the host interface. §13: what ROM 035095 does |
| Controller ROM 035095, disassembled by Mike Douglas | §13 of the reference | The answer to each command, the error codes and the values at power-on |
| Disk ROM 8.1 035115, source and listing | `roms/POLYDISK81-1/source/` | What a host does with the board: the DIO routine |
| *User Manual* of the controller, by Mike Douglas, 2026 | §§2, 13 of the reference | The wires and straps that make a 5.25" board from the 8" board |
| Schematic of the 8" board | `Double Density FDC Schematics.pdf` | The clock, the Z80 memory and the 2652 |
| Signetics 2652 data sheet | `reference/Signetics 2652 MPCC.md` | The serial chip |

**Two sources disagree about `1C06` to `1C08`.** The equates put the bad byte at `1C08`. ROM 035095 puts it at `1C06`, the read tries at `1C07` and the seek tries at `1C08`, as the Confidence Manual says. The ROM won, because it ran on the board.

## Register reference

The board decodes memory only, at `1C00` to `1EFF`. It decodes no I/O port.

| Address | Name | Use |
|---|---|---|
| `1C00`–`1C01` | `DiskAdd` | The first sector, low byte first. After `FA`, the number of sectors |
| `1C02` | `Unit` | The drive, 1 to 3 |
| `1C03` | `Pages` | The number of sectors |
| `1C04` | `Status` | The command, the state or the error |
| `1C05` | `PageSwitch` | `00` = page 0, any other value = page 1 |
| `1C06` | | The bad bits of the RAM test. Always `00` |
| `1C07` | | Read tries. `0A` at power-on. The board tries a bad sector two times this number |
| `1C08` | | Seek tries. `02` at power-on |
| `1C09`–`1C0C` | | Counts of soft errors: header, CRC, verify, seek |
| `1C0D`–`1C12` | | The drive table of the ROM. The straps select it (see *Straps*) |
| `1CFE`–`1DFE` | Page 0 | 256 data bytes and a checksum |
| `1DFF`–`1EFF` | Page 1 | 256 data bytes and a checksum |

The checksum is the complement of the 8-bit sum of the 256 data bytes.

**Commands.** The host writes them to `1C04`. The board owns the byte while its value is `D0` or more.

| Value | Command | Answer |
|---|---|---|
| `FA` | Disk size | `DiskAdd` = the number of sectors on a disk, and `00` |
| `F9` | Start a read | `00`, or an error |
| `F8` | Start a write | `00`, or an error |
| `FC` | Read the next page | `CF`, or `00` after the last page, or an error |
| `FB` | Write this page | `CF`, or `00` after the last page, or an error |
| `FE` | The host saw the error | `00` |
| `F7` | Run code at `1D00` | Error `0A` |
| Other `D0`–`FF` | | Error `01` if the request is bad, else error `CE` |

**Errors.** Exec shows an error from this board as `01xx`, where `xx` is the code.

| Code | Meaning |
|---|---|
| `01` | Bad request: unit 0 or more than 3, no pages, or past the end of the disk |
| `02` | No header: the sector was never written, or a fault |
| `03` | Bad CRC |
| `05` | The disk is write protected |
| `06` | No disk in the drive |
| `0A` | `F7`, which the model cannot do |
| `CE` | An unknown command |

## How it is simulated

- **Decodes** a memory read or write at `1C00` to `1EFF`. Nothing at `1FE0` to `1FEF`, where the 8.1 ROM looks for the 8" board.
- **The board works when the host writes `1C04`.** It finishes before the next bus cycle. The host never sees `CF` while a page moves, and the board needs no clock event.
- **Sector numbers.** A logical sector `n` is on track `n / 20`. With the default straps, tracks 0 to 34 are side 0, and tracks 35 to 69 are side 1, cylinders 0 to 34. With `tracks=77`, side 1 starts at track 77. The physical sector is `(n mod 20) / 2`.
- **Reads.** At the first page of each track, the board checks the sectors that the transfer reads on that track, as the ROM does. After the check, it gives the pages, with the checksum that it makes.
- **Writes.** At the last page of each track, the board writes the pages to the image, as ROM 035095 does at `0427`. No data waits in a buffer, so the image is complete after each command.
- **Media.** Hard-sectored. A `DiskImage` with 256-byte sectors, `startSector` 0, and 20 sectors on a track, in sector order. The straps set the number of tracks and the size of the file (see *Straps*). An empty file is a blank disk, and it grows as the guest writes. A shorter file of whole 256-byte sectors also mounts. Its missing sectors have no header, so a read gives error `02`. Any other size is refused.
- **Interrupt:** none. **DMA:** none.
- **Faults.** The address is `<cylinder>/<side>/<sector>`, with the physical sector 0 to 9. A `data` fault gives error `03`. An `id` or a `missing` fault gives error `02`. A `write` fault is refused. A hit counts at each try, and a fault with a count smaller than the tries lets the read continue.
- **Debug flags:** `command` and `fault`.
- **Properties:** `sides`, `tracks` and `timing` (see *Straps*).

The units are `drive0` to `drive2`. The guest calls them 1 to 3.

### Straps

The real board has three straps on IC50. They apply to all three drives.

| Property | IC50 pin | Pin grounded | Pin open | Default |
|---|---|---|---|---|
| `sides` | 15 | `1` | `2` | `2` |
| `tracks` | 13 | `77` | `35` | `35` |
| `timing` | 4 | `slow` | `fast` | `slow` |

**The default is a board with pin 4 grounded.** A real board with no straps has two sides, 35 tracks and fast timing. For that board, set `timing=fast`.

| Straps | Drive table at `1C0D` | Sectors | Image, in bytes |
|---|---|---|---|
| `sides=2 tracks=35 timing=slow` | `19 32 0F 23 E8 03` | 1400 | 358,400 |
| `sides=2 tracks=35 timing=fast` | `05 23 0F 23 FA 00` | 1400 | 358,400 |
| `sides=1 tracks=35` | `19 4B 0A 23 E8 03` | 700 | 179,200 |
| `sides=1 tracks=77` | `1E 4B 0A 4D DC 05` | 1540 | 394,240 |
| `sides=2 tracks=77` | `1E 4B 0A 4D DC 05` | 3080 | 788,480 |

- **`timing` has an effect only with two sides and 35 tracks.** It changes the table and nothing else, because each command finishes at once.
- **`sides` changes the size at once.** The ROM reads this strap each time it needs the size.
- **The table and `tracks` change at the next power-on.** The ROM reads the straps for them only then. Type `POWER` after `SET`. A machine file needs no `POWER`.
- **`sides` and `tracks` do not change while a disk is in a drive.** `SET` gives an error and names the drive.
- **A one-sided disk needs `sides=1`.** With `sides=2`, its image mounts as a two-sided disk that is not full. A guest can then write past sector 699, and the file grows.
- `tracks=77` is for the Micropolis 1015 MOD II, a one-sided drive. The *User Manual* of the controller reports this strap as not tested on a real board.

### Reset

- `Reset::PowerOn` (POC*, cold): reads the straps, sets the RAM to the values after the ROM's self test, as in the register table, and stops a transfer. `1C04` is `00`, so the board is ready at once.
- `Reset::Bus` (RESET*, warm): changes nothing. The disk ROM writes the control area again when it starts.

## Quirks reproduced

| Quirk | If you get it wrong |
|---|---|
| Nothing answers at `1FE0`–`1FEF` | The 8.1 ROM finds an 8" board that is not there |
| An empty drive gives `06` at the first page, not at `F9` | The ROM's error with no disk changes from `(Error 0306)` |
| A sector that was never written gives `02` | A blank disk reads as a good disk of zeros |
| A write of half a physical sector reads the other half first | A write of one sector damages the sector next to it |
| Write protect gives `05` at the last page of the track | The host gets the error before it sends the pages |
| `1C07` and `1C08` hold the tries, not the bad byte | A host that sets the tries changes the wrong byte |

## Limitations and deliberate departures

- **The Z80 is not run.** The board is a model of what ROM 035095 does with the shared RAM. Its answers come from the ROM, but timing does not: each command finishes at once.
- **`F7` gives error `0A`.** On the real board, the Z80 runs host code at `1D00`. A host program that loads its own Z80 code, such as a format program, does not work.
- **No self test.** The board is ready at power-on. On the real board, `1C04` is `FD` while the test runs.
- **The image holds only the data.** The board makes the checksum on a read. A page that a guest writes with a wrong checksum keeps its 256 data bytes. The monitor prints a message one time for each disk.
- **No track buffer and no write-back.** The ROM keeps a track in its own RAM. Here each read comes from the image.
- **No format command.** The ROM has none either. In altairsim, a file of the full size is a formatted disk.
- **The soft-error counts show only fault tries.** A real disk also gets them from noise.
- **The 8" double-density controller is not modeled.**

## Verification

`tests/test_polydd.cpp` drives real bus cycles. It checks these facts:

- The window: the board answers at `1C00` to `1EFF`, and not at `1BFF`, `1F00` or `1FEF`. The values at power-on.
- Each command and its answer, each error code, and a read and a write through both pages.
- Logical sector 700 is cylinder 0 on side 1, write protect, each kind of fault, and a snapshot in the middle of a transfer.
- Each strap setting: the drive table, the size, the last sector, error `01` past the end, and the sizes of image that mount. `SET` during a transfer, a machine file with straps, and `CONFIG SAVE`.

The SD2DD sections run the version 7.5 ROMs with a `polysd` board and this board. They boot `EXEC961.PM`, run SD2DD, and check that the double-density image has the same sectors 0 to 349, with zeros after them.

The boot sections run the version 8.1 ROMs on the `poly8813dd` machine. With no disk, the screen shows `(Error 0306)`. With the copy of `EXEC961.PM`, Exec starts, `RENAME` changes only the directory, and `LIST` shows `347 sectors in use, 5 deleted, 1053 sectors free`. With `sides=1` and a one-sided disk, Exec starts and `LIST` shows `353 sectors free`. No guest ran with `tracks=77`.

By hand, over `--mcp`, the same disk booted on `poly8813dd` and `LIST` showed the files.

Nothing here was compared with a real System 88. The Z80 clock of 2 MHz comes from Mike Douglas's trace of two real boards. The ROM's timing loops agree with it.

## References

- `reference/PolyMorphic Systems Double Density Disk Controllers.md`, the distilled emulation reference.
- `reference/Signetics 2652 MPCC.md`, the serial chip.
- `machines/poly8813dd.toml`, the machine.
- `disks/polymorphic-dd/exec/README.md`, SD2DD, which makes a double-density disk.
- `roms/POLYDISK81-2/README.md` and `roms/POLYDISK81-1/README.md`, the disk ROMs.
- `docs/boards/polymorphic-sd.md`, the single-density controller.
- `docs/boards/polymorphic-cpu.md` and `docs/boards/polymorphic-vti.md`, the other boards of the machine.
- `docs/boards/jade-doubled.md`, a board with its own Z80, which altairsim runs.
