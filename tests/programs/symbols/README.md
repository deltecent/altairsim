# Symbol-file fixtures — ground truth for `core/symbols`

These are real files from the CP/M toolchain that ships in this repo's disk images,
generated **inside the machine** rather than written by hand — the same rule the Host
Bridge utilities follow, so the format cannot drift from what a guest actually produces.

## Provenance

Generated 2026-07-17 by booting `cpm22b23-56k.dsk` (now `tests/media/cpm/`)
(which carries `M80.COM`, `L80.COM`, `MAC.COM`) in the `default` machine, assembling and
linking the sources through the Host Bridge:

| File | Tool | Command | What it is |
|------|------|---------|------------|
| `MTEST.MAC` | — | source | Microsoft M80 syntax (`.8080`, `ASEG`, `ORG 0100H`) |
| `ATEST.ASM` | — | source | Digital Research ASM/MAC syntax, absolute `ORG 0100H` |
| `ATEST.SYM` | `MAC ATEST` | `MAC ATEST` | the ground-truth CP/M **`.SYM`** |
| `ATEST.PRN` | `MAC ATEST` | `MAC ATEST` | a MAC assembler **`.PRN`** listing |
| `CASES.ASM` | — | source | ASM and MAC cases: labels, `EQU`, `SET`, `DS` |
| `CASESASM.PRN` | `ASM CASES` | `ASM CASES` | `CASES.ASM` listed by ASM |
| `CASESMAC.PRN` | `MAC CASES` | `MAC CASES` | `CASES.ASM` listed by MAC |
| `ALONE.ASM` | — | source | labels alone on a line, near `IF`, `ORG`, `DS` and a long `DB` |
| `ALONEASM.PRN` | `ASM ALONE` | `ASM ALONE` | `ALONE.ASM` listed by ASM |
| `ALONEMAC.PRN`, `.SYM` | `MAC ALONE` | `MAC ALONE` | `ALONE.ASM` listed by MAC, and the value of each symbol |
| `MACROS.ASM`, `.PRN`, `.SYM` | `MAC MACROS` | `MAC MACROS` | labels near macros, `REPT` and `ELSE` |
| `M80ABS.MAC`, `.PRN` | `M80` | `M80 ,M80ABS=M80ABS` | absolute M80: `TITLE`, `ASEG`, `EQU`, `SET`, `DEFL`, `ASET`, `::` |
| `M80REL.MAC`, `.PRN` | `M80` | `M80 ,M80REL=M80REL` | relocatable M80 |

## What they establish

- **`MAC`/`RMAC` write a `.SYM`; L80 writes one only with `/N/Y`.** `ATEST.SYM` is from `MAC`,
  and `SID` reads it. The L80 manual says that `FOO/N/Y/E` writes `FOO.COM` and `FOO.SYM`, with
  the globals only; its `/M` map goes to the console.
- **`.SYM` format:** tab-stop-aligned `HHHH NAME` records, several per line, `\t`-separated,
  lines end CRLF, file `^Z`-padded, symbols alphabetical, values 4-hex, **absolute** from
  `MAC`. It has **no EQU-vs-label distinction** — `BDOS`/`CR` (EQUs) sit beside `START`/`LOOP`
  (labels).
- **`.PRN` has two geometries.** ASM and MAC: address cols 2-5, source col 17, constant
  mark in col 7 (`=` for `EQU`, `#` for a MAC `SET`). M80: a `MACRO-80` page header (a
  `TITLE` comes before it), address cols 3-6, relocation mark col 7, source col 33, and no
  constant mark. An `ASEG` line prints `0000'` in an absolute M80 listing.

- **ASM and MAC print no address on a line that holds only a label**, on an `IF` or `ENDIF` line,
  or on any line of a block that is skipped. A MAC macro call has none either.
- **A line shows five object bytes at most.** A longer `DB` or `DW` does not show its length.

`core/symbols.cpp` is written to these bytes; `tests/test_symbols.cpp` embeds the `ATEST.SYM`
records, and reads `ATEST.SYM` and the `CASES`, `ALONE`, `MACROS` and `M80` files from this directory.
