# North Star BASIC Version 5 — the paper-tape BASIC, and Version 5-FPB

Source: [North Star BASIC Version 5.pdf](#)

North Star Computers, Inc., *North Star BASIC Version 5*, © 1977, Revision 1. The scan has 21
pages, and each printed page number is the same as the PDF page number. The manual describes
BASIC as it came on paper tape, before North Star DOS: the language, how to load it, the entry
points, and a hex loader. This file keeps the facts about the machine and the FPB. It
summarizes the BASIC language in one section and leaves the sample programs out.

**Not emulated** as a program here. This is the BASIC that the FPB-A manual means by "BASIC
version 5-FPB". The `FPBASIC` on the North Star DOS disks is a later program (see §4).

## 1. Quick reference for emulation

| | |
|---|---|
| Version 5 | Software arithmetic, 8 digits. Origin **8192 (2000h)**. Code and temporaries end at about cell 17088 (⚠ OCR; "see Appendix 2 for the exact value") |
| Version 5-FPB | "Specially assembled for use with the North Star Floating Point Board." Code is read-only at **8192–16383 (2000h–3FFFh)**, so it fits an 8K ROM. Temporaries start at **16384 (4000h)** and end at about 16580 (⚠ OCR) |
| FPB addresses | "BASIC assumes that you use the suggested values for the two jumpered FPB addresses." Other values need "certain BASIC memory cells" changed: "Consult the factory" (p. 15). The manual does not give the values. The FPB-A manual gives DFF2/DFF1 as the standard setting for this version |
| Precision | 8 digits as shipped. 2, 4, 6, 10, 12 or 14 digits by special order. Other origins by special order (p. 2) |
| Number range | .1E-63 to .99999999E+63. Numbers are kept in binary-coded decimal (p. 6). This matches the FPB's excess-64 decimal exponent |
| Entry points | ORIGIN+0: continue (keeps the program). ORIGIN+4: start with no program (p. 15) |
| Console | Four jump slots at 200Eh (CIN), 2011h (COUT), 2014h (CONTC), 2017h (TINIT). The user fills them in (Appendix 2) |
| Memory for programs | Set by the two `LXI` at the entry point: HL = first byte after the temporaries, DE = last byte to use (p. 16) |
| Loader | A hex checksum loader for paper tape at 4C00h (ORG 16384+3072) (Appendix 3) |

## 2. Loading and the entry points (pp. 15–16, Appendix 2)

The tape assumes one contiguous 12K region of memory from 8192, with BASIC's programs and data
directly after its temporaries. To use other memory, change the two `LXI` instructions at the
entry point.

Appendix 2, read from the OCR. The labels and comments are clear, but much of the hex is not:

| Address | Label | Instruction | Note |
|---|---|---|---|
| 2000h | EP0 | `STC` | Continue entry point |
| 2001h | | `JMP EP11` | |
| 2004h | EP1 | `XRA A` | Initialization entry point |
| 2005h | EP11 | `LXI H,ENDBAS` | First memory byte after the temporaries |
| 2008h | | `LXI D,ENDMEM` | Last memory byte that BASIC may use |
| 200Bh | | `JMP START` | |
| 200Eh | CIN | `JMP 0` | Read a character into A, trimmed to 7 bits. All registers may change |
| 2011h | COUT | `JMP 0` | Write the character in B. Return it in A too. No other register may change |
| 2014h | CONTC | `JMP 0` | Return with Z set if a Ctrl-C has been typed. All registers may change |
| 2017h | TINIT | `JMP 0` | Terminal set-up at start. All registers may change |

Each slot holds `JMP 0` until the user patches it, and each user routine must end with `RET`.
The carry flag tells the start code which entry was used: `STC` at 2000h, and `XRA A` clears it
at 2004h.

## 3. The hex loader (Appendix 3)

A paper-tape loader at 4C00h, with a 6-byte stack below `START` at 4C06h. Its record format:

- a `:` character
- the byte count, two hex characters
- the load address, four hex characters
- a record type, two hex characters, which the loader ignores
- the data, two hex characters for each byte
- a checksum: the record bytes plus the checksum must sum to 0

A record with a count of 0 ends the tape. On a checksum error, the loader loops on itself at
`ERR`. Its sample `CIN` reads status port 0, waits for bit 0, and reads data from port 1.

## 4. FPBASIC on the North Star DOS disks

This manual is not about the disk `FPBASIC`, but it explains one fact about it. Every
`FPBASIC` on the North Star DOS 5.0, 5.1 and 5.2 disks reads the FPB at RESTART **EFFE** and
DATAIN **EFFD**. The code does `LDA EFFE`, sends the command, the right operand and the left
operand, and polls `EFFD`. The FPB-A jumpers set only A15–A12, so they cannot give those addresses. The FPB-A
manual's own check-out runs this `FPBASIC`, and the two pairs differ only in A3 and A2. The
`fpb` board therefore takes the board not to decode A3 and A2, which makes xFFE and xFFD
aliases of xFF2 and xFF1. The schematics are missing, so that is inferred. Those disks load
BASIC at 0E00h, not at 2000h.

## 5. The language, in short (pp. 3–14)

- Line numbers 0 to 65535. `\` separates the statements of one line. `@` deletes the line being
  typed, and left-arrow (underline) deletes one character.
- `[`, `]`, `:` and `;` become `(`, `)`, `\` and `,`, except inside quotes.
- Commands: `RUN`, `LIST`, `SCR`, `REN` (default 10, step 10), `CLEAR`, `CONT`, `LINE`
  (default 72, maximum 132), `NULL`.
- Names are one letter, or one letter and one digit. Arrays start at element 0, and an array
  used with no `DIM` has 10 elements. Strings are `DIM`ensioned, and their default size is 10.
- `FILL addr,value` writes a byte. `EXAM(addr)` reads one. `OUT port,value` does an 8080 `OUT`.
  `CALL` runs a machine-language routine.
- Ctrl-C stops a `LIST` at the end of the line and a `RUN` at the end of the statement.
- The manual says that Version 6 will add disk files for the North Star MICRO-DISK SYSTEM.

## Quirks worth carrying

- ⚠ **The FPB addresses of Version 5-FPB are not printed here.** The manual says only "the
  suggested values". The FPB-A manual gives DFF2/DFF1.
- ⚠ **Other FPB addresses need a patched BASIC.** The disk `FPBASIC` uses EFFE/EFFD, which
  the FPB-A manual does not list. They are taken to be aliases of EFF2/EFF1 (§4).
- ⚠ **The OCR of the hex is poor.** In Appendix 2 and 3, many `0` digits read as `8`, `@` or
  `B`. The addresses in §2 come from the labels, the `ORG` and the instruction lengths, not from
  the hex. "17088" (p. 15) and "16580" are OCR readings that no other number confirms.
