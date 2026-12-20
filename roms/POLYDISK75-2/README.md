# PolyMorphic disk ROM 7.5, the half at 0400 (`builtin:polydisk75-2`)

The first half of the two disk ROMs of the PolyMorphic Systems System 88, version 7.5, part 035025B.
It is 1K of 8080 code for the second ROM socket of the
[processor board](../../docs/boards/polymorphic-cpu.md). The other half is
[`polydisk75-1`](../POLYDISK75-1/README.md). Each half needs the other one.

- **Load address:** `0400h`. [Monitor 4.0](../POLYMON40/README.md) calls it there after a reset.
- **Image:** `0400`–`07FF`, 1024 bytes, CRC32 `7011F3A3`.
- **RAM:** the 512 bytes on the processor board, and RAM from `2000`.

## What it needs

- `builtin:polymon40` in the first socket, and `builtin:polydisk75-1` in the third.
- The [video board](../../docs/boards/polymorphic-vti.md) at `1800`, so its keyboard is at port `18`.
- The single-density disk controller, `polysd`.

The built-in machine `poly8813` has all of these.

## What it does

The ROM starts the program `Exec` from the disk in drive 1. With no disk it prints `(Error 0306)`. The
*System 88 User's Manual* gives this meaning for the code: "I can't read the directory-no disk or door
open".

## Source

The files in `source/` are for both halves. `DISK75.ASM` and `DISK75.HEX` are copies from the *Original
ROMs* folder for the 8813 on deramp.com. Martin Eberhard disassembled two 2708 EPROMs in 2016. Their
labels were `35025B v.75` at `0400` and `35030B v.75` at `0800`.

`DISK75.PRN` was made here from that source, with Digital Research's `ASM`. The HEX file of the same
assembly is identical to the one from deramp.com, and so is the listing.

A ROM socket holds 1K, and `DISK75.HEX` is 2K. `POLYDISK75-2.HEX` has its records below `0800`, and
`POLYDISK75-1.HEX` has the others. No record is changed. The number in each name is the number of the ROM
socket in a table of ROMs from the same folder: ROM 2 is at `0400`, and ROM 1 is at `0800`.
