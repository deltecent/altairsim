# PolyMorphic disk ROM 8.1, the half at 0800 (`builtin:polydisk81-1`)

The second half of the two disk ROMs of the PolyMorphic Systems System 88, version 8.1, part 035115.
It is 1K of 8080 code for the third ROM socket of the
[processor board](../../docs/boards/polymorphic-cpu.md). The other half is
[`polydisk81-2`](../POLYDISK81-2/README.md), which says what the two ROMs need.

- **Load address:** `0800h`.
- **Image:** `0800`–`0BFF`, 1024 bytes, CRC32 `797EF415`.

## What it does

It holds the disk routine. Drives 4 to 7 use the 8" double-density controller, with its control
registers at `1FE0`–`1FEF` and its data at `1000`. Drives 1 to 3 use the 5.25" controller at
`1C00`–`1DFF`.

**The set boots Exec from the 5.25" controller, `polydd`**, in the built-in `poly8813dd` machine. altairsim does not
emulate the 8" controller.

## Source

`source/V81035115.BIN` is a copy of `v81035115.BIN` from the *PROMs Ver 8.1* folder for the 8813 on
deramp.com. `V81035115.ASM` was made here by disassembling it. The names of the 8" code come from Mike
Douglas's source for the 8.2 ROMs. The names of the 5.25" code come from PolyMorphic's disk driver
source `doesio`.

The source is for PolyMorphic's MACRO-88 assembler. Macro-88 5.1, under Exec 96 on the `poly8813`
machine, makes the same 1024 bytes from it. `V81035115.PRN` was made with Digital Research's `ASM`,
which also makes the same bytes. `ASM` has no `IDNT`, so the listing does not have that line.
