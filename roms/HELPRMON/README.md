# POLY 88 Helper Monitor 1.2 (`builtin:helprmon`)

A command monitor for the PolyMorphic Systems POLY 88, by Mike Douglas. It is 1K of 8080 code for the
second ROM socket of the [processor board](../../docs/boards/polymorphic-cpu.md). It is based on the
2.0C monitor of Vector Graphic. Version 1.2 is from November 2026. PolyMorphic did not make it.

- **Load address:** `0400h`. [Monitor 4.0](../POLYMON40/README.md) calls it there after a reset.
- **Image:** `0400`–`07F9`, 1018 bytes, CRC32 `6F6DE9F7`.
- **RAM:** the onboard RAM at `0C00`–`0FFF`.
- **Interrupts:** the keyboard on VI2, and the 8251 on VI3 for `H` and `L`.

The banner of this ROM is `POLYMON 1.2`. `builtin:polymon40` is a different ROM: PolyMorphic's monitor
4.0.

## What it needs

- `builtin:polymon40` in the first socket. The Helper Monitor calls routines in version 4.0.
- The default settings of the `polycpu` board. It does not need `memory_disable` or `phantom`.

[Polex](../POLEX311/README.md) uses the same socket. A machine can have one of the two.

## What it does

The prompt is `*`. Press one letter, and the monitor prints the name of the command. Type the hex digits
with no spaces. The command runs after the last digit, without Return. `ESC` stops a command.

| Command | What it does |
|---|---|
| `B` | Goes back to monitor 4.0. Only a reset returns to the Helper Monitor. |
| `C ssss ffff cccc` | Compares two blocks. |
| `D ssss ffff` | Shows memory in hex and ASCII. |
| `E ssss ffff dddd` | Exchanges two blocks. |
| `F ssss ffff dd dd` | Finds two bytes. |
| `G ssss`, `J ssss` | Runs the program at an address. |
| `H` | Loads Intel hex from the `printer` unit, at 9600 baud. |
| `I pp` | Reads a port. |
| `K ssss ffff dd` | Fills memory. |
| `L` | Loads a tape image from the `printer` unit, at 2400 baud. |
| `M ssss ffff dddd` | Moves a block. |
| `N`, `R` | Finds the end of RAM. |
| `O pp dd` | Writes a port. |
| `P ssss` | Changes memory. Space goes to the next byte. |
| `Q ssss ffff` | Adds the bytes of a block. |
| `S ssss ffff dd` | Finds one byte. |
| `T ssss ffff` | Tests memory until you press `ESC`. |

`ssss` is the first address and `ffff` is the last. `dddd` is the destination, `cccc` is the second
block, `dd` is a byte and `pp` is a port.

## Source

`HELPRMON.ASM`, `HELPRMON.HEX` and `HELPRMON.PRN` are copies from the
[Helper Monitor folder](https://deramp.com/downloads/polymorphic/poly-88/software/Helper%20Monitor/) on
deramp.com. Digital Research's `ASM` makes the same HEX and PRN files from the source, byte for byte. See
[`docs/roms.md`](../../docs/roms.md).
