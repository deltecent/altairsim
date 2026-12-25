# PolyMorphic Systems Video Terminal Interface (VTI)

**Type:** `polyvti`

**Status:** done for the screen, the keyboard port, the status port and the key interrupt. The line clock on bus pin 55 is not driven (see *Limitations*).

## The real hardware

The **Video Terminal Interface** is an S-100 board by PolyMorphic Systems (Interactive Products Corporation, Goleta, California), from 1976. It is the screen and the keyboard port of the POLY 88 and the System 88. PolyMorphic also sold it for other S-100 machines. It shows 16 lines of 64 characters from 1K of RAM on the board. The processor reads and writes that RAM as ordinary memory.

Each byte of the screen is a character or a set of six graphics blocks. Bit 7 selects which. The characters come from a Motorola MCM6571A ROM, 7 by 9 dots.

A parallel ASCII keyboard connects to the board through an 8212 latch. Six switches set the address of the RAM, and the same six switches set the ports of the keyboard. The processor is an 8080, which puts the port number on A15 to A8 as well as on A7 to A0. The one comparator on the board therefore sees both.

| Machine | RAM | Keyboard data | Status |
|---|---|---|---|
| POLY 88 | `F800` | `F8` | `F9` |
| System 88 | `1800` | `18` | `19` |
| Other machines | `8800` | `88` | `89` |

## Sources

| Source | Path | Authority |
|---|---|---|
| Distilled emulation reference | `reference/PolyMorphic Systems Video Terminal Interface.md` | The address decode, the ports, the cells, the jumpers, the revisions and the conflicts |
| *Video Operation*, part 810115 Rev F (1977) | `Video_Terminal_Interface_Theory_of_Operation.pdf` | The three usual addresses, the graphics blocks and the typewriter listing |
| Board 1.2 manual (1977) | `Video_Terminal_Interface_1977.pdf` | The test programs that show the status port, `JMP4`, and the best copy of the character chart |
| First manual (1976) | `Video Terminal_Interface_1976.pdf` | The second copy of the character chart |
| Schematics for boards F and G+ | `Video Schematic Rev B (Board Rev F).pdf`, `Video Schematic Rev C (Board Rev G+).pdf` | The port decode, the VI2 connection, the reset wire and the absence of wait states |

The Theory draws the graphics example `6A` as a mirror image. The other two manuals draw it the other way round. They won, because they agree with the block numbers and with the Theory's own chart of 64 graphics. The reference file lists each conflict and what settled it.

## Register reference

The addresses below are for the default `base` of `F800`.

| Addr | OUT (write) | IN (read) |
|---|---|---|
| `F8`, `FA` | Not decoded | **Key.** All eight bits of the latch. The read clears the request |
| `F9`, `FB` | Not decoded | **Status.** Bit 0 = 0 when a key waits. Bits 1 to 7 read 1 |

The status byte is `FF` with no key and `FE` with a key.

The video RAM is 1K at `base`, read and write. The address of a cell is `base` + 64 × line + column.

| Bit 7 | The cell shows |
|---|---|
| 1 | The character that bits 0 to 6 select. `80` to `9F` are Greek letters and symbols, `A0` to `FE` are ASCII, and `FF` is a solid block |
| 0 | Six graphics blocks, two across and three down. **A 0 bit is bright.** Bit 6 has no effect |

| Block | Left | Right |
|---|---|---|
| Top | bit 5 | bit 2 |
| Middle | bit 4 | bit 1 |
| Bottom | bit 3 | bit 0 |

`3F` and `7F` are blank cells. `00` is a full bright cell.

## How it is simulated

- **Decodes** a memory read or write in the 1K block at `base`. It decodes an `IN` when bits 2 to 7 of the port match the high byte of `base`. It decodes nothing else, and it does not look at `PHANTOM*`.
- **`write()`** stores the byte. The board marks the picture changed only when a byte that shows has changed.
- **`pump()`** is the host turn. It takes one key from the `keyboard` unit when the latch is empty. After that, it paints the picture into the injected `Display`, but only when there is a change to show. The board never touches SDL. A headless build paints into a `NullDisplay`.
- **Picture.** 640 by 480 pixels. A cell is 10 dots wide and 15 sweeps high. The board draws each of the 240 sweeps twice, to give the shape of a 4:3 tube. A character has 3 dark dots at the left and then the 7 dots of the ROM. The color is the VDM-1's green, because the manuals name no color.
- **Interrupts.** A waiting key holds one line low until the guest reads the data port. `interrupt` selects the line, as jumper `JMP2` does. The board has no vector. On `int`, nothing answers the acknowledge, so the bus reads `FF` and an 8080 runs `RST 7`.
- **Idle.** A status read with no key counts as a poll of an empty line (`Board::emptyPolls`). While a guest waits for a key, the machine stands down only if the guest reads the status port in a loop. The processor must also run at full speed (`clock_hz = 0`), with `idle` on, which is the default. A guest that takes keys by interrupt, such as monitor 4.0, is not seen as idle. The `poly88` machine runs that monitor, and it also sets a crystal.
- **DMA:** none.
- **`peek()`** reads the video RAM without effect, so the debugger and `DUMP` do not disturb the board.

Properties:

| Property | Default | Meaning |
|---|---|---|
| `base` | `F800` | The address of the video RAM, a multiple of 1K. The ports follow it |
| `interrupt` | `vi2` | The interrupt line (`JMP2`): `none`, `int` or `vi0` to `vi7` |
| `columns` | `64` | `32` makes the second half of each line dark (`JMP4`). A line is still 64 bytes of RAM |
| `fill` | `random` | The video RAM at power-on, `zero` or `random` |
| `seed` | `1` | The seed for `fill = random` |
| `width` | `auto` | The window width in pixels |

There is no `port` property, because the board has no switches for the ports.

The unit `keyboard` takes `connect`. A machine file connects it to `console`, so the keys of the video window reach the guest.

### Reset

- `Reset::PowerOn` (POC*, cold): clears the 8212 latch and its request. Power also fills the video RAM by `fill`.
- `Reset::Bus` (RESET*, warm): changes nothing. The board has no `RESET*` wire. The screen and a waiting key stay.

## Quirks reproduced

| Quirk | If you get it wrong |
|---|---|
| The ports follow the address of the RAM | A guest for `8800` reads port `88` and gets no key |
| A byte without bit 7 is graphics | Plain ASCII shows as blocks. Each PolyMorphic program sets bit 7 with `ORI 80H` before it stores a character |
| A 0 bit is a bright block | The picture is a negative, and a screen cleared with `3F` is solid green |
| Status bit 0 is 0 for a key | The test programs in the 1977 manual wait forever |
| A read of the data port clears the request, and a read of the status port does not | The interrupt never ends, or a guest that polls twice loses its key |
| All eight bits of the key pass through | Monitor 4.0 of the POLY 88 passes bit 7 of a key to the program |
| The ports are input only | An `OUT` to `F8` must reach nothing |
| There is no hardware cursor and no hardware scroll | A guest writes `FF` for its cursor and moves the RAM to scroll. A board with a cursor of its own shows two |

## Limitations and deliberate departures

- **The board is revision 1.2 or later, with the status port.** The 1976 board has no status port, and all four of its addresses read the key. Factory-assembled boards also have no status port. Neither one is modeled.
- **Status bit 7 always reads 1.** On the real board it follows the strobe wire of the keyboard, so it shows that a key is down. The host line reports a key, but not its release. No listing that we have reads this bit.
- **A new key waits for the old one.** The real latch takes a new key over an old key. Here the host line holds the new key back until the guest reads the old one, so text sent ahead of the guest is not lost (`DESIGN.md` §7.1). A guest that ignored the keyboard therefore gets the first key, and the real board gives it the last one.
- **A guest can still lose keys from a fast paste.** Monitor 4.0 of the POLY 88 and Polex keep one key in their own RAM. Such a guest reads each key from the board at once. It can write a new key over one that its program has not read.
- **The line clock on bus pin 55 is not driven.** Board F sends its vertical blanking to that pin, for the real-time clock of the POLY 88 processor board. The `polycpu` board makes that clock itself, from its `line_hz` property.
- **A processor access does not blank the picture.** On the real board, an access to the RAM darkens the rest of the current character. A guest cannot read this effect.
- **50 Hz is not offered.** The guest cannot read the position of the raster on this board, so the setting would change nothing.
- **The character set comes from the printed chart.** There is no dump of the MCM6571A. A program read the dots from three scans of the chart, and each difference was settled by eye. `src/boards/polymorphic-vti-font.h` lists them.
- **The other character ROMs are not offered.** The 1976 parts list also permits the MCM6574, 6575 and 6576.
- **`base = FC00` puts the ports at `FC` to `FF`.** The sense switches of the Altair front panel are also at `FF`. The real switches have this setting, so the board accepts it. With both boards in a machine, an `IN` from `FF` reports contention.

## Verification

`tests/test_vti.cpp` drives real bus cycles. It checks these facts:

- The RAM and the ports at each of the 64 addresses, the 1K edges, and an `OUT` that reaches nothing.
- The two status bytes, the eight key bits, and the read that clears the request.
- The level on each interrupt line, both resets, power, the snapshot round trip and the property checks.
- The dots of a character, a symbol that is shifted down, and the graphics bytes `00`, `3F`, `7F` and `6A`.
- 32 columns, and a frame only when a byte that shows has changed.

The last section runs PolyMorphic's own *Video Typewriter Routine* (Theory pp. 16 to 20) on an 8080, with `base = 8800` and `interrupt = int`. It types at the program and reads the screen RAM after text, cursor moves, a return, a line feed, a scroll and an erase. The test uses the printed opcodes. At `003E` and `0042`, a hand correction in the scan changes the mnemonics to register C, but the opcodes are for register B. The program gives the same result with both.

## References

- `reference/PolyMorphic Systems Video Terminal Interface.md`, the distilled emulation reference.
- `reference/PolyMorphic Systems POLY 88.md` and `reference/PolyMorphic Systems 8080 CPU.md`, the machine around it.
- `machines/poly88.toml` and `machines/poly8813.toml`, the machines, and `docs/boards/polymorphic-cpu.md`, its processor board.
- `docs/boards/vector-fwii.md` and `docs/boards/proctech-vdm1.md`, the nearest boards.
