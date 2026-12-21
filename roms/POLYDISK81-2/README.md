# PolyMorphic disk ROM 8.1, the half at 0400 (`builtin:polydisk81-2`)

The first half of the two disk ROMs of the PolyMorphic Systems System 88, version 8.1, part 035114.
It is 1K of 8080 code for the second ROM socket of the
[processor board](../../docs/boards/polymorphic-cpu.md). The other half is
[`polydisk81-1`](../POLYDISK81-1/README.md). Each half needs the other one.

- **Load address:** `0400h`. [Monitor 8.1](../POLYMON81/README.md) calls it there after a reset.
- **Image:** `0400`–`07FF`, 1024 bytes, CRC32 `60C4C0FA`.

## What it needs

- `builtin:polymon81` in the first socket, and `builtin:polydisk81-1` in the third.
- The [video board](../../docs/boards/polymorphic-vti.md) at `1800`.
- A double-density disk controller: the 5.25" controller for drives 1 to 3, or the 8" controller for
  drives 4 to 7. Version 8.1 does not support the single-density controller, `polysd`.

**The set boots Exec from the 5.25" controller, `polydd`**, in the built-in `poly8813dd` machine. altairsim does not
emulate the 8" controller.

## What it does

The ROM starts `Exec` from 5.25" drive 1. If that fails, it tries 8" drive 4. Its disk calls go through
a jump in RAM at `0C44`, which the ROM sets to call the disk routine in the other half.

## Source

`source/V81035114.BIN` is a copy of `v81035114.BIN` from the *PROMs Ver 8.1* folder for the 8813 on
deramp.com. `V81035114.ASM` was made here by disassembling it. The labels and comments come from
the 7.5 disk ROM source and from Mike Douglas's source for the 8.2 ROMs, where the bytes are the same.

The source is for PolyMorphic's MACRO-88 assembler. Macro-88 5.1, under Exec 96 on the `poly8813`
machine, makes the same 1024 bytes from it. `V81035114.PRN` was made with Digital Research's `ASM`,
which also makes the same bytes. `ASM` has no `IDNT`, so the listing does not have that line.
