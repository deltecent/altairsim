# Bootmod 1.2 (`builtin:bootmod`)

A disk boot module for [Polex](../POLEX311/README.md) on the PolyMorphic Systems POLY 88, by Mike
Douglas. It is 1K of 8080 code for the third ROM socket of the
[processor board](../../docs/boards/polymorphic-cpu.md). Bootmod is a modern ROM, from February 2018.
PolyMorphic did not make it.

- **Load address:** `0800h`. Polex calls it there when Polex starts.
- **Image:** `0800`–`0BF2`, 1011 bytes, CRC32 `19E0D262`.
- **RAM:** `F000`–`F3FF`, on a memory board. Bootmod copies itself to `F000` and runs there.

## What it needs

- `builtin:polex311` in the second socket, and everything that Polex needs.
- A disk controller, and a boot disk that was made for the POLY 88.

## What it does

Bootmod adds the command `BO` to Polex. With no parameter, `BO` looks for a controller in the order of
this table and boots from the first one. With a parameter, `BO` boots from that controller.

| Parameter | Controller | Where it must be | altairsim board |
|---|---|---|---|
| `M` | Micropolis | memory at `FC00` | `vgmdc` |
| `ND` | North Star double density | memory at `E800` | `mdsad` |
| `NS` | North Star single density | memory at `E800`, with its boot PROM at `E900` | `mdsa` |
| `P` | PolyMorphic single density | ports `20`–`2B` | `polysd` |
| `T` | Tarbell single density | ports `E8`–`EC` | `tarbell` |
| `A` | Altair 88-DCDD | ports `80`–`82` | `dcdd` |

The PROM of the single-density North Star board also answers at `E800`. `BO` with no parameter therefore
prints `Booting North Star DD...` for this board. The disk boots.

The detection, the boot sectors and the PolyMorphic controller are in
[`reference/Polex.md`](../../reference/Polex.md), section 11.

## Source

`source/BOOTMOD.ASM` and `source/BOOTMOD.HEX` are copies from the
[Polex folder](https://deramp.com/downloads/polymorphic/poly-88/software/Polex/) on deramp.com.
`source/BOOTMOD.PRN` was made here from that source, with Digital Research's `ASM`. The HEX file of the
same assembly is identical to the one from deramp.com.

The addresses in that HEX file are `F000`–`F3F2`, where the code runs. The ROM is at `0800`. `BOOTMOD.HEX`
in this folder has the same 1011 bytes at `0800`–`0BF2`. Only the addresses of the records and their
checksums are different. See [`docs/roms.md`](../../docs/roms.md).
