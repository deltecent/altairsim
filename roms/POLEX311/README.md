# Polex 3.11 (`builtin:polex311`)

A monitor extension for the PolyMorphic Systems POLY 88, by Martin Eberhard and Mike Douglas. It is 1K
of 8080 code for the second ROM socket of the
[processor board](../../docs/boards/polymorphic-cpu.md). Polex is a modern ROM, from November 2019.
PolyMorphic did not make it.

- **Load address:** `0400h`. [Monitor 4.0](../POLYMON40/README.md) calls it there after a reset.
- **Image:** `0400`–`07FD`, 1022 bytes, CRC32 `85E5F9C5`.
- **RAM:** `0000`–`0FFF` and `F400`–`F7FF`, on a memory board.
- **Interrupts:** the keyboard on VI2, the line clock on VI1 and the 8251 on VI3.

## What it needs

- `builtin:polymon40` in the first socket. Polex calls routines in version 4.0.
- `memory_disable = true` and `phantom = true` on the `polycpu` board.
- A memory board that obeys `PHANTOM*` for reads and for writes (`honors_phantom = "all"`).

## What it does

Polex copies itself to `F400` and turns the onboard memory off. The RAM of the memory board takes the
place of the ROM at `0000`. Polex then prints its name and the prompt `>`. It also gives programs fixed
addresses for console input and output, serial input and output, and a 60 Hz timer.

| Command | What it does |
|---|---|
| `DU <addr> [<end>]` | Shows memory. |
| `EN <addr>` | Stores the hex bytes that you type. An empty line ends the command. |
| `EX [<addr>]` | Jumps to an address. The default is `0000`. |
| `FI <addr> [<end> [<val>]]` | Fills memory. The default value is `00`. |
| `HL [0\|1]` | Loads Intel hex from the serial port. `1` shows the data. |
| `PO` | Goes back to monitor 4.0. Only a reset returns to Polex. |
| `SB <rate>` | Sets the baud rate and the serial device. |
| `TE` | Connects the keyboard and the screen to the serial port. `ESC` ends the command. |

The entry points, the work area and the interface for a third ROM are in
[`reference/Polex.md`](../../reference/Polex.md).

## Source

`POLEX311.ASM` and `POLEX311.HEX` are copies from the
[Polex folder](https://deramp.com/downloads/polymorphic/poly-88/software/Polex/) on deramp.com.
`POLEX311.PRN` was made here from that source, with Digital Research's `ASM`. The HEX file of the same
assembly is identical to the one from deramp.com. See [`docs/roms.md`](../../docs/roms.md).
