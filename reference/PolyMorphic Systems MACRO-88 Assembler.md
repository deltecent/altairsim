# PolyMorphic Systems MACRO-88 Assembler — the 8080 assembler of System 88

Source: [PolyMorphic Systems MACRO-88 Assembler.pdf](#), from deramp.com (`Macro Assembler.pdf` there)

*MACRO 88 Assembler User's Guide*, PolyMorphic Systems part 810146, © 1978 Interactive Products
Corporation, 62 PDF pages. Roger L. Deran wrote the assembler. It runs under Exec, the disk system of the
System 88, and comes on the System 88 System Disk (parts 000386, 000389, 000502 and 000503). It is a
two-pass assembler for the 8080 with Intel mnemonics, macros, conditional assembly and symbol library files.

**What this file is for.** It gives the syntax that a source file for MACRO-88 must follow. The ROM sources
for the PolyMorphic disk ROMs version 8.1 are written to it. altairsim does not emulate the assembler; it is
a guest program. `tests/media/polymorphic/EXEC961.PM` holds a copy as `Asmb.GO`, and that copy prints
`Macro-88 version 5.1: 06/10/81`. The manual is the 1978 edition, so the two can differ. ⚠ No part of this
file was checked against version 5.1.

Page numbers are the printed ones (PDF page = printed page + 2). The file omits the 8080 opcode tables of
Appendix C, because they are the standard Intel codes. For those, see
[Intel 8080/8085 Assembly Language Programming](Intel%208080-8085%20Assembly%20Language%20Programming.md).

**The scan is incomplete.** Appendices B and D are not in it. Pp. 34, 44 and 50 have only a page header.

## 1. Quick reference

| Item | MACRO-88 |
|---|---|
| Command | `Asmb <drive>source.TX,<drive>object.GO` at the Exec `$` prompt (p. 35) |
| Source file | a `.TX` text file. Exec ends each line with CR and ends the file with NUL. |
| Object file | a `.GO` file: the bytes from the first byte of code to the last. Its load and start addresses come from `IDNT`. |
| Listing | to the printer vector ("wormhole") or to the screen, chosen at the start |
| Fields | label, opcode, operand, `;` comment. A label starts in column 1. The colon after a label is optional and ignored. |
| Symbols | letters, digits, `?` and `@`. The first character is not a digit. Any length. |
| Numbers | start with a digit. Suffix `H`, `D`, `Q` or `B`; no suffix is decimal. |
| Current address | `$` |
| Strings | `'...'`. A doubled `''` is one quote. |
| Directives | `ORG`, `EQU`, `SET`, `DS`, `DB`, `DW`, `END`, `IDNT`, `IF`, `ELSEIF`, `ELSE`, `ENDIF`, `MACRO`, `ENDM`, `MACLIST`, `LIST`, `PAGE`, `PRBASE`, `REFS`, `REF`, `DEFS`, `DEF` |
| Functions | `LEN[...]`, `NULL[...]` |
| Default listing base | 16 (hexadecimal) |

## 2. Running the assembler (pp. 35–37)

Type the command at the Exec `$` prompt:

```
$Asmb <2>SOURCE-ASSEMBLY-FILE,<3>OBJECT-ASSEMBLY-FILE
```

- The object file must not exist. If it exists, the assembler prints `Output file already exists!` and
  returns to Exec.
- The source file must exist. If it does not, the assembler prints `Input file does not exist!`.
- With only one file name, the assembler makes no object file. This is not an error.

A file name has the form `<drive>Name.EX` (pp. 17–18). The drive is one digit, from 1 to the highest drive.
The name has up to 31 characters, and the extension has two. With no drive, the name refers to the system
drive, and the angle brackets are left out.

The assembler then asks three questions. `Y` or `y` means yes. `N`, `n` or only Return means no. Each answer
ends with Return.

```
MACRO-88 Version vvv: mo/day/yr.
Hardcopy? (default is video display) (Y or N):Y
Full listing? (else errors only) (Y or N):Y
Symbol table printout? (Y or N):Y
Pass one.
Pass two. (listing is being printed)
Error total = 0
$
```

- **Hardcopy** `Y` sends the listing to the printer vector. Load a printer driver first, for example
  `Printer Terminet`. `N` shows the listing on the screen. The screen stops every 14 lines, prints a period
  and waits for a key.
- **Full listing** `N` prints only the lines that have an error, with the error summary and the symbol table.
- **Symbol table printout** prints the symbol tables at the end (§8).

**Continuation files.** If the source has no `END`, the assembler asks
`No 'END' found. Continuation file =`. Type the name of the next file. To end the source there, press only
Return; the effect is the same as an `END`. In pass two, it asks `Re-specify original input file please:`
for the first file again. A wrong name gets `That file does not exist.` and the question again (p. 37).

## 3. Statements (pp. 5–7)

A line has three fields and a comment. A space or a tab separates the fields.

- **Label field.** A symbol that starts in the first column. If the line starts with a space, a tab or any
  character that cannot start a symbol, the label field is blank. A colon after the label is ignored.
- **Opcode field.** An instruction mnemonic, a directive (the manual says "pseudo-op" or "pop") or a macro
  name. It is blank if the line has nothing after the label, or only a comment.
- **Operand field.** Operands separated by commas. A space after a comma is allowed.
- **Comment.** A `;` starts a comment, which ends at the end of the line. A `;` can be in any blank field.

These lines are all correct (p. 7):

```
HELLO   NOP     ;Comment text after the semicolon.
        NOP     ;Comment text can go after the opcode.
HELLO           ;Or after the label.
; This is comment text.
 NOP;A space before the opcode, no space before the comment.
HELLO:  NOP     ;The optional colon after the label.
```

## 4. Expressions (pp. 7–16)

All values are 16 bits.

### 4.1 Numbers

A number starts with a digit. The last character can be a base letter.

| Example | Value |
|---|---|
| `123`, `123D` | 123 decimal |
| `200H` | 200 hexadecimal |
| `0AC6FH` | AC6F hexadecimal. A hex number that starts with a letter needs a `0` in front. |
| `377Q` | 377 octal |
| `1101101B` | 1101101 binary (6D hex) |

A value over 65535 gives error `0D04`.

### 4.2 Symbols

A symbol has letters, digits, `?` and `@`. The first character is not a digit. A symbol can have any length
(p. 9). Examples in the manual: `HELLO`, `Label`, `VeryLongSymbolName`, `?questionmarks?`, `@@@?@?134`.
The characters `$`, `_` and `.` cannot be in a symbol.

- An undefined symbol has the value 0 and gives error `1101`.
- A symbol that is defined twice keeps its first value and gives error `1302`.
- ⚠ The manual does not say if upper case and lower case are different in a symbol. Its examples use
  lower-case macro names (`bizzarre`, `flap`, `many`) and upper-case mnemonics only.

### 4.3 `$` and short strings

`$` is the address of the start of the statement. `JMP $` jumps to itself.

A string of one or two characters can be an expression. `'A'` is 41H. `'HI'` is 4849H: the first character
is the high byte. In a longer string, only the first two characters are used. A string that is too long
for an expression gives error `0203`.

A quote in a string is written twice: `'I don''t know'`. `''''` is one quote, and `''` is the empty string.

### 4.4 Operators

The table goes from the lowest precedence to the highest (p. 13). Operators in the same group have the
same precedence and are done from left to right. Parentheses change the order, to a depth of 5 (error
`0801` at a greater depth, `0201` for parentheses that do not pair).

| Group | Operators | Notes |
|---|---|---|
| 1 | `OR`, `XOR` | bitwise, 16 bits |
| 2 | `AND` | bitwise |
| 3 | `NOT` | bitwise complement, one operand |
| 4 | `=`, `>`, `<`, `>=`, `<=`, `!=` | unsigned compare. TRUE is 0FFFFH, FALSE is 0. Two in a row (`A > B > C`) is an error. |
| 5 | `+`, `-` | an add over 65535 gives error `0D04` |
| 6 | `*`, `/`, `MOD`, `SHL`, `SHR` | `*` keeps the low 16 bits. Division by 0 gives error `0101`. `SHR` fills with zeros. |
| 7 | `-` (unary) | two's complement. `-1` is 0FFFFH. |

Example: `5+4*6` is 29.

### 4.5 Functions (pp. 10–11)

The `[` is part of the function name, so no space goes before it.

- `LEN[list]` is the number of bytes that `DB list` would make. `DB LEN['Hi there!']+2,'Hi there!',CR,LF`
  makes the byte 11, then 11 more bytes.
- `NULL[x]` is TRUE (0FFFFH) if `x` holds no parameter, and FALSE (0) if it holds one. It is for optional
  macro parameters.

## 5. Operands of instructions (pp. 18–19)

- A register is one of `A B C D E H L M`, and a register pair one of `B D H PSW SP`. A register name is not
  an expression. ⚠ The list on p. 19 is `A B C D E H L PSW SP`, without `M`. Appendix C has `MOV M,A`,
  `INR M` and the others, so `M` is a register name.
- An 8-bit operand (for `MVI`, `ADI`, `IN`, `OUT` and the others) can be any expression. A value that is
  too large gives error `1203` and only the low 8 bits are used. A value "fits" when its high byte is 00H or
  FFH. Because of this rule, `-1` and `0FFFFH` fit in a byte.
- A 16-bit operand (an address, or the data of `LXI`) follows the register pair, if there is one.
- The mnemonics are the Intel 8080 mnemonics (Appendix C). The table marks the 12 unused codes (`08`, `10`,
  `18`, `20`, `28`, `30`, `38`, `CB`, `D9`, `DD`, `ED`, `FD`) as `---`. To put one of them in the code, use
  `DB`.

## 6. Directives (pp. 19–33)

| Directive | Form | What it does |
|---|---|---|
| `EQU` | `name EQU expr` | Defines a symbol. A second definition is error `1302`. |
| `SET` | `name SET expr` | Defines a SET variable, which can change. A label cannot become a SET variable (`1303`), and a SET variable cannot become a label (`1304`). |
| `ORG` | `[label] ORG expr` | Sets the address. ⚠ The object file gets zeros from the last byte to the new address. An address below the current one is error `1001` and is ignored, except before the first byte of code: there it only sets the address. |
| `DS` | `[label] DS expr` | Skips `expr` bytes. ⚠ The object file gets zeros, except before the first byte of code. |
| `DB` | `[label] DB list` | Bytes: expressions and strings, separated by commas. |
| `DW` | `[label] DW list` | Words, low byte first. A string longer than two characters is an error in `DW`. |
| `END` | `[label] END` | The end of the source. A statement after `END` is error `1601`. `END` has no start address. |
| `IDNT` | `[label] IDNT la,sa` | Sets the load address and the start address in the directory entry of the `.GO` file. The last `IDNT` wins. A file that does not run has 0 in both. |
| `IF` | `[label] IF expr` | Assembles the next lines if `expr` is not 0. Depth 256. |
| `ELSEIF` | `ELSEIF expr` | As `ELSE`, with a test. |
| `ELSE` | `ELSE` | Assembles the other part. A second `ELSE` in the same `IF` is ignored. |
| `ENDIF` | `ENDIF` | Ends an `IF`. A lone `ENDIF`, `ELSE` or `ELSEIF` is error `1501`. An `IF` with no `ENDIF` is no error. |
| `MACRO` | `name MACRO` | Starts a macro definition (§7). |
| `ENDM` | `ENDM` | Ends it. A lone `ENDM` is error `0F01`. |
| `LIST` | `[label] LIST expr` | 0 stops the listing. Not 0 starts it again. The default is `LIST 1`. |
| `MACLIST` | `MACLIST expr` | As `LIST`, for macro expansions only. |
| `PAGE` | `PAGE` | Starts a new page on the printer. It is not in the listing. On the screen it does nothing. |
| `PRBASE` | `[label] PRBASE expr` | The number base of the listing and the symbol table, 2 to 36 (error `0D02`). The default is 16. |
| `REFS` | `REFS file` | Opens a library file (`.SY`) to read. |
| `REF` | `REF name` | Copies the symbol `name` from the library file. `REF` with no `REFS` is error `1702`. A missing symbol is `1704`. |
| `DEFS` | `DEFS file` | Makes a new library file. With no extension, it is `.SY`. The file must not exist. |
| `DEF` | `DEF name` | Writes the symbol `name` to the library file. `DEF` with no `DEFS` is error `1804`. |

The usual start of a program for user memory (p. 33):

```
        ORG     3200H   ;Start of user space in memory.
        IDNT    $,START ;La=3200H, Sa=START.
        JMP     START   ;Redundant for START command.
        JMP     WARM    ;For REENTER command.
        REFS    SYSTEM.SY ;Open the system library.
```

The library `SYSTEM.SY` holds the symbols of the System 88 root, Exec (p. 30).

## 7. Macros (pp. 21–23 and Appendix E)

A definition is the lines between `name MACRO` and `ENDM`. The assembler stores the lines and does not check
them. A macro name is used as an opcode. The stored lines replace it. Definitions can nest, so a macro can
define a macro. A macro can call itself.

In the stored lines, `#` marks a parameter (Appendix E, p. 53):

| Mark | Is replaced by |
|---|---|
| `#1`, `#2`, … | the parameters in the operand field of the call |
| `#A` | all the parameters, with their commas |
| `#L` | the label on the line of the call |
| `#0` | the name of the macro, as the call wrote it |
| `##` | one `#` |

A parameter ends at a comma, a `]` or a `;`, and spaces at its two ends are removed. Inside a quoted string,
these characters do not end it. A parameter in brackets, such as `[A,B,C]`, can hold commas. The outer
brackets are removed. Any other character after `#` is error `2201`. A call nested too deep gives error
`2001` (`MSTACK overflow - Sorry!`). In the example on pp. 54–55, the ninth level fails.

## 8. Listing (pp. 3–4, 37–40)

A line of the listing has the address, the object code and the source line. The end of a long source line is
cut off. A `DB` that makes more than 4 bytes continues on the next lines, 4 bytes on each line.

```
3367 3AD34C   SCNPT   LDA     BSAVE   ;Is there any more t
336A B7               ORA     A
```

Each statement can have two error messages. The first does not stop the statement, and the second does.
An error line looks like this:

```
** ERROR 1101: Undefined symbol reference **
```

At the end, the listing has `Error total = n`, then these tables, if they are not empty: the macros, the
undefined symbols, the symbols defined twice, the SET variables and the labels. A table has four entries on
each line, with 11 characters of each name.

## 9. Error codes (Appendix A, pp. 41–43)

The overlay `Amsg.OV` holds the texts. A text in capital letters is an internal error of the assembler.

| Code | Message |
|---|---|
| 0101 | Division by zero |
| 0201 | Expression has unbalanced parenthesis |
| 0203 | String is too long for a double-word |
| 0204 | Invalid operand - I can't figure it out |
| 0301 | Opcode field - symbol undefined as a macro |
| 0302 | !! OPCODE FIELD NON-OPCODE FOUND !! |
| 0303 | Opcode field is not a valid symbol name |
| 0304 | !! BAD OPCODE SUBTYPE !! |
| 0305 | Opcode field has symbol of illegal type |
| 0401 | String too long - Sorry! |
| 0501 | Expression too complex - Sorry! |
| 0701 | Number has a bad base specifier |
| 0702 | !! NUMBER HAS NON-NUMERIC FIRST CHAR !! |
| 0801 | Expression nested too deep - Sorry! |
| 0B01 | Missing comma |
| 0B02 | Register pair specification - value illegal |
| 0B03 | Register specification - value illegal |
| 0B04 | B/D register specification - value illegal |
| 0C01 | Symbol table full - Sorry! |
| 0C02–0C05 | internal errors of the symbol table |
| 0D01 | Number has illegal digit |
| 0D02 | Base is out of range - must be 2 ->36 |
| 0D03 | !! PRINT FIELD ERROR IN @NUM !! |
| 0D04 | Number has value > 65535 |
| 0E01 | LABEL HAS NO ENTRY IN PASS 2 |
| 0F01 | ENDM without previous MACRO |
| 0F02 | !! PSEUDO-OP HAS ILLEGAL SUBTYPE CODE !! |
| 1001 | Cannot ORG backwards. ORG ignored |
| 1101 | Undefined symbol reference |
| 1102 | Illegal symbol type reference |
| 1203 | Value > 255 - truncated to eight bits |
| 1301 | Cannot redefine system symbol |
| 1302 | Doubly defined symbol |
| 1303 | Cannot SET a previously defined LABEL |
| 1304 | Cannot use a SET VARIABLE as a LABEL |
| 1306 | Phase error - sym. val. changed in pass 2 |
| 1501 | ENDIF/ELSE/ELSEIF without IF |
| 1601 | Statements found after END |
| 1701 | Double definition by REF |
| 1702 | REF without previous REFS |
| 1703 | !! REF LOST DEF BETWEEN PASSES !! |
| 1704 | Symbol not found in REF file |
| 1801 | !! DEF CAN'T FIND SYMBOL !! |
| 1802 | DEF given an undefined symbol |
| 1803 | DEF given a doubly defined symbol |
| 1804 | DEF without previous DEFS |
| 1805 | REF/DEF without symbol name |
| 1901 | Parm. list - unmatched brackets. |
| 1902 | Parm. list - unmatched quotes. |
| 2001 | MSTACK overflow - Sorry! |
| 2002 | !! MPEEK BUFFER SHORT !! |
| 2003 | !! MACPOP ON DE=0 !! |
| 2201 | Illegal character after '#' |
| 0000 | !!!! No message for this error !!!! |

A code that is not in the table gives the message of code 0000.

## 10. Differences from Digital Research ASM

These differences matter when a source for `ASM` is changed for MACRO-88. The DRI column is not from this
manual. It is how `ASM` 2.2 behaves, the assembler that built the other PolyMorphic ROM sources here.

| Item | DRI `ASM` | MACRO-88 |
|---|---|---|
| Characters in a symbol | letters, digits, `$` (ignored) | letters, digits, `?`, `@`. No `$`. |
| `ELSE` | no | yes, and `ELSEIF` |
| `ORG` forward | the gap is not in the HEX file | ⚠ the gap is zeros in the `.GO` file |
| `ORG` backward | allowed | ⚠ error `1001`, except before the first byte of code |
| `DS` | no bytes in the HEX file | ⚠ zeros in the `.GO` file, except before the first byte of code |
| Load address of the output | from the HEX records | from `IDNT la,sa` |
| `END start` | the operand is the start address | no operand. Use `IDNT`. |
| `#` in a macro line | an ordinary character | a parameter mark. Write `##` for one `#`. |
| Byte operand `0FFFFH` or `-1` | error (the note at the top of `roms/POLYMON40/POLYMON40.ASM`) | allowed, because the high byte is FFH |

## Quirks worth carrying

- ⚠ **`ORG` and `DS` write zeros.** The `.GO` file is one block from the first byte to the last. Between
  them, an `ORG` forward or a `DS` adds zeros to the file. Before the first byte of code, both only move the
  address.
- ⚠ **`ORG` cannot go back** after code starts (error `1001`).
- ⚠ **The register list on p. 19 has no `M`.** Appendix C uses `M` in every form, so it is a register.
- ⚠ **No `$`, `_` or `.` in a symbol.** A DRI source that writes `CON$IN` must change it.
- ⚠ **`#` is special in a macro definition.** Write `##` for a `#` there.
- ⚠ **The scan has no Appendix B or D**, and the manual is for an earlier version than the 5.1 on
  `EXEC961.PM`.
