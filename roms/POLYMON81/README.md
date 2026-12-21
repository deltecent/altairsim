# PolyMorphic monitor 8.1 (`builtin:polymon81`)

The monitor ROM of the PolyMorphic Systems System 88, version 8.1, part 035113. It is 1K of 8080 code
for the first ROM socket of the [processor board](../../docs/boards/polymorphic-cpu.md). It goes with
the disk ROMs [`polydisk81-2`](../POLYDISK81-2/README.md) and [`polydisk81-1`](../POLYDISK81-1/README.md).

- **Load address:** `0000h`.
- **Image:** `0000`–`03FF`, 1024 bytes, CRC32 `F32B2C00`.

## What it is

Monitor 8.1 is [monitor 4.0](../POLYMON40/README.md) without the cassette tape loader. The bytes of the
loader are zeros. It adds an interrupt routine for a clock on VI6 that reads ports `F4`, `F8` and `FC`.
The bytes of each 8.1 PROM add to `FF` (an 8-bit sum). The last byte adjusts the sum.

**The set boots Exec from the 5.25" double-density controller, `polydd`.** The built-in `poly8813dd`
machine has this set and that board. altairsim does not emulate the 8" double-density controller.

## Source

`source/V81035113.BIN` is a copy of `v81035113.BIN` from the *PROMs Ver 8.1* folder for the 8813 on
deramp.com. `V81035113.ASM` was made here by disassembling it. The labels and comments come from the
4.0 monitor source where the bytes are the same.

The source is for PolyMorphic's MACRO-88 assembler. Macro-88 5.1, under Exec 96 on the `poly8813`
machine, makes the same 1024 bytes from it. `V81035113.PRN` was made with Digital Research's `ASM`,
which also makes the same bytes. `ASM` has no `IDNT`, so the listing does not have that line.
