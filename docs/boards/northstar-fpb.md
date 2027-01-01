# North Star FPB-A floating point board

**Status:** done. Board type `fpb`. The manual's own divide program and power-on program run on
an 8080 and on a Z80 and give the right bytes. The `FPBASIC` of North Star DOS runs with
`base = EFF0`. What is not modeled is in
[Limitations](#limitations-and-deliberate-departures).

## The real hardware

The **North Star FPB-A** (1977) is an S-100 board that adds, subtracts, multiplies and divides
**decimal** floating point values of 2 to 14 digits. North Star BASIC has a version for it,
`FPBASIC`. The board is a microprogrammed 4-bit processor of TTL and bipolar PROMs, with an
8 MHz crystal. It has no math chip.

**The board decodes memory, not I/O ports.** It decodes the 16 bytes `xFF0`–`xFFF`. Four
jumpers set `x`, which is A15–A12. The standard setting is `D`, for the block `DFF0`–`DFFF`.
A jumper to G is a 1 bit, and a jumper to H is a 0 bit. The manual gives RESTART as `xFF2`
and DATAIN as `xFF1`.

**RESTART and DATAIN are each at four addresses.** The manual's own check-out (§9) runs the
factory `FPBASIC`. Every copy found reads RESTART at `EFFE` and DATAIN at `EFFD`, and no
jumper setting moves `xFF2` and `xFF1` there. The copies are on North Star DOS 5.0, 5.1 and
5.2 disks, including D. Dunfield's collection of North Star disks at deramp.com (NSDOS50D,
51Q, 51S, 52Q, INSUA211, HD221IRD). `E` and `2` differ only in A3 and A2, and so do `D` and
`1`. The schematic in the Rev 5 manual shows that the board does not decode A3 and A2. A read
with A1 set is RESTART, and a read with A0 set is DATAIN. RESTART is `+2`, `+6`, `+A` and `+E`,
and DATAIN is `+1`, `+5`, `+9` and `+D`. Both the manual's programs and `FPBASIC` run on one
board.

`EFF0` is the address that `FPBASIC` expects. The North Star CP/M system generator names an
"MDS Controller/FPB/PROM Reserved area" with "E800h" as its standard start. `EFF0` is in that
area, above the 56K of RAM of a Horizon.

**The board takes its operands from the bus.** After a read of RESTART, it takes the byte of
each memory read that is not an opcode fetch and not a DMA cycle. A memory board drives those
bytes, and the FPB reads them as they go by. The program reads the result from DATAIN.

## Sources

| Source | Path | Authority |
|---|---|---|
| North Star *Hardware Floating Point Board FPB-A Manual*, © 1977–1980 | [`reference/NorthStar FPB-A Manual.md`](../../reference/NorthStar%20FPB-A%20Manual.md) | Everything here: the address jumpers (§2), the protocol and the two programs (§3), the formats (§4), the signals (§5), the arithmetic steps (§7), the check-out (§9). |
| North Star *Floating Point Board FPB-A*, Revision 5, © 1978 | [`reference/NorthStar FPB-A Manual.md`](../../reference/NorthStar%20FPB-A%20Manual.md), "Schematics (Rev 5)" | The address decode: A1 is RESTART, A0 is DATAIN, and A3 and A2 are not decoded (PDF p. 25). The data drivers: a busy DATAIN drives only DI7 (PDF p. 24). |
| North Star *BASIC Version 5* manual | [`reference/North Star BASIC Version 5.md`](../../reference/North%20Star%20BASIC%20Version%205.md) | Version 5-FPB, and the note that other FPB addresses need a changed BASIC (p. 15). |
| The `FPBASIC` code on the NS DOS disks | (the guest) | The aliases: `LDA EFFE`, the command, the right operand, the left operand, then a poll of `EFFD`. Seen with `BREAK` and `HISTORY BUS` in a running guest. |

The microcode PROM listing is not transcribed. Where the manual's text and its programs both
say something, they agree.

## Register reference

All addresses are offsets from `base` (default `DFF0`). Reads only. The board decodes no writes.

| Offset | Read |
|---|---|
| `+1`, `+5`, `+9`, `+D` | **DATAIN.** `7F` while the board is busy. After that, the status byte, the N result bytes, and `7F` again |
| `+2`, `+6`, `+A`, `+E` | **RESTART.** Starts a new operation. The board drives nothing, so the bus gives `FF` |
| `+3`, `+7`, `+B`, `+F` | **Both.** Returns the DATAIN byte, then starts a new operation |
| `+0`, `+4`, `+8`, `+C` | The board drives nothing and starts nothing. The bus gives `FF` |

**One operation** (§3.1):

1. Read RESTART.
2. The next data read is the **command byte**. The high nibble is PREC, the number of digits
   (2, 4 … 14). The low nibble is OPER: 1 add, 2 subtract, 3 multiply, 4 divide.
3. The next N data reads are the **right** operand, and the N after them are the **left**
   operand. N = 1 + PREC/2. The result is left OP right.
4. Read DATAIN until bit 7 (RD) is 1. That byte is the status.
5. Read DATAIN N more times for the result.

**A data read** is a memory read that is not an opcode fetch (SM1) and not a DMA cycle
(pHLDA). The operand bytes of an instruction are data reads. For example, `MVI A,64H` sends the
command byte 64, and `LDA 0` sends three bytes.

**The status byte** (§4.2):

| 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|---|---|---|---|---|---|---|---|
| RD | 0 | 0 | 0 | OF overflow | UF underflow | DZ divide by zero | 0 |

**A value** (§4.3) is N bytes in bus order. Byte 0 is the sign (bit 7) and the excess-64
decimal exponent (bits 6–0). The other bytes are packed BCD, the least significant pair first.
The value is 0.D1D2…Dp × 10^(EXP−64). A byte 0 with EXP = 0 is zero. For example, 1 is
`41 00 00 10` in 6 digits. In memory, the manual's program keeps the bytes in the other order,
with the exponent last, and reads them from the top down.

## How it is simulated

- **Source.** `src/boards/northstar-fpb.{h,cpp}` is the bus side. The arithmetic is
  `src/boards/northstar-fpb-math.{h,cpp}`, with no bus in it.
- **Decode.** `decodes()` is true for a memory read of `base`–`base+F` with A0 set, because only
  A0 turns on the data drivers of the real board. The other addresses give different answers in
  one page, so `decodeIsPageUniform()` returns false, as the Tarbell and the Turnkey Module do.
- **The memory map.** `memMap()` gives the block as one range with `whole` set. `SHOW BUS MAP`
  prints one row for it, and `WHO` tells you which addresses the board drives.
- **Snoop.** `wantsSnoop()` is true. `snoop()` sees each cycle after it ends, with the byte
  filled in. A read of RESTART starts the intake in any state. A read of another address in the
  block is not an operand (see [Limitations](#limitations-and-deliberate-departures)). Any other
  memory read is the next byte, if `status & StM1` is clear and `Bus::hlda()` is false. pHLDA
  (pin 26) is set by the DMA grant loop (`DESIGN.md` §4.5).
- **The answer is ready at once.** After the N-th left byte, `fpbOperate()` runs, and the next
  DATAIN read gives RD = 1. Data reads after that are not taken until the next RESTART.
- **The arithmetic** follows the manual's routines (§7), one decimal digit at a time. Each
  register has P + 2 digits: one overflow digit and one rounding digit. Rounding is half up on
  the rounding digit. An error returns zero with OF, UF or DZ set.
- **`peek()` is false**, because a DATAIN read takes a result byte. `DISASM` shows `FF` for the
  block. `DUMP` runs real read cycles, so a `DUMP` of the block starts a new operation.
- **No interrupt, no DMA, no wait states.** The board does not stop the processor (§6).
- **An interrupt during the operands corrupts the operation.** The board takes every data read
  after RESTART, and the interrupt routine's data reads are data reads too. The model does the
  same as the real board. Disable interrupts from RESTART to the last left byte.
- **Properties:** `base`, a hex address that must end in `FF0`. RESTART and DATAIN are
  `isRestart()` (A1) and `isDatain()` (A0). A3 and A2 are not decoded.

### Reset

- `Reset::PowerOn` (POC*, cold): the board goes idle. DATAIN reads `7F`, and data reads are not
  taken until the first RESTART.
- `Reset::Bus` (RESET*, warm): **nothing.** The manual's list of S-100 signals (§5) has no
  RESET* and no POC*. An operation continues across a bus reset.

## Quirks reproduced

| Quirk | If you get it wrong |
|---|---|
| The operand bytes of instructions are data reads, and the board takes them. | Both of the manual's programs (§3.2, §3.3) send the command byte as the operand of `MVI`. A board that counts instructions does not see the command. |
| Opcode fetches (M1) are not data reads. | A one-byte `LDAX` would send its own opcode as an operand, and every result would be wrong. |
| DMA cycles (pHLDA) are not data reads. | A DMA board in the machine would put its bytes into an operand. |
| Bytes after the last left byte are not taken. | The `LXI D,DATAIN` and `JP` after the operands in the manual's divide program would start a new operation. |
| DATAIN reads `7F` while busy. The board pulls DI7 (RD) low and drives no other line. | FPBASIC waits for RD. A busy DATAIN that read `FF` would look like a done operation with every error bit set. |

## Limitations and deliberate departures

- **No busy time.** The real board takes some microseconds for an operation, and a program polls
  DATAIN until RD = 1. Here RD is 1 on the first poll. A program that reads the status only
  once, with no poll, works here and could fail on the real board.
- **The 10 µs gap is not checked.** The manual says to wait 10 µs after the last result byte
  before the next RESTART. Here a RESTART at any time starts over.
- **A short result read does not fail.** The manual says the next operation does not work if a
  program does not read all N result bytes. It does not say how it fails. Here a RESTART starts
  a good operation in any state.
- **The microcode is not run.** The arithmetic is a model of the manual's routines (§7), not of
  the PROMs. The choices where the manual says nothing:
  - **Multiply step 3.** The step says to shift left if the overflow digit is zero. That reads
    correctly only if the last multiplier digit is added and not shifted out. That is the
    reading here, so a product below 0.1 keeps its rounding digit. For example,
    .11 × .123457 = .0135803 gives `3F 03 58 13`.
  - **OPER 0 and 5–F** are not defined. They return zero with no flag, so the power-on
    program (OPER 0) does no harm.
  - **An odd PREC** uses one digit fewer. **PREC 0** returns zero with no flag.
  - **Zero** is any value with EXP = 0, whatever its sign bit.
  - **A digit that is not BCD** (A–F) is not checked.
- **The manual's text gives only `+2` and `+1`.** The schematic gives the aliases (Rev 5,
  PDF p. 25).
- **A read of the block is never an operand here.** The real board may take the byte of a DATAIN
  read, or of a `+0`, `+4`, `+8` or `+C` read, during the operands. The signal that latches an
  operand (ARGS-AV, PDF p. 25) has no address input. The schematic alone does not settle it (issue
  #1108).
- **The power-on dummy operation is not needed here.** Power leaves the board idle. The manual's
  dummy operation runs, and does no harm.
- **The RAM rule.** The `memory` board decodes whole pages of 256 bytes, so a RAM region that
  reaches into `xF00`–`xFFF` decodes `xFF0`–`xFFF` too. Both boards then drive a DATAIN read, and
  the guest gets wrong results. With RAM to `DFF0`, the manual's divide program does not
  finish. For the standard `DFF0`, RAM must end at `DEFF`. The real board needed only
  `xFF0`–`xFFF` free, so a period memory board with a finer decode could use more of that page.

## Verification

`tests/test_fpb.cpp` (`./build/altair_tests fpb`):

- **The arithmetic.** The value examples of §4.3, and 2 ÷ 3 in 8 digits = `.66666667`, the
  check-out answer of §9. Also add, subtract, multiply and divide, rounding, the rounding carry,
  each error flag, and the cases that are not defined.
- **The manual's programs.** The divide program (§3.2) and the power-on program (§3.3) run
  byte for byte. On an 8080 they give 1 ÷ 3, and 1 ÷ 0 goes to the error path. On a Z80 they
  give 2 ÷ 3.
- **The bus.** The block, DATAIN and the status byte. M1, pHLDA and the board's own reads are not
  taken. The tests also cover:
  - the reads that the board does not drive, and a RESTART read that RAM answers
  - the one row in `SHOW BUS MAP`
  - a RESTART in the middle of an operation
  - a bus reset
  - a move of `base`, and the `base` check
  - each RESTART and DATAIN alias, with the bytes that FPBASIC sends for `PRINT 2/3`
  - the `+3`, `+7`, `+B`, `+F` reads, which give the DATAIN byte and restart, busy and done
  - the `+0`, `+4`, `+8`, `+C` reads, which do nothing and are not taken as operands
  - a snapshot in the middle of the operands, and in the middle of the result

The tests were broken on purpose, and each of these changes made them fail:

- no M1 test
- no pHLDA test
- the board's own reads taken as operands
- the page called uniform
- rounding on a digit above 5
- a multiply that keeps one digit fewer
- A2 decoded again
- RESTART and DATAIN decoded as the low two bits together, not as A1 and A0
- all 16 addresses driven by the board
- a busy byte of `00`
- `whole` ignored by `SHOW BUS MAP`

The check-out in FPBASIC (§9) was run with NS DOS 5.0, 5.1 and 5.2 over `--mcp`, with
`base = EFF0`. `PRINT 2/3` prints ` .66666667`, and 1/3, 1.5\*4, 10-0.25, 2+2 and 3\*7 are
right. `PRINT 1/0` and an overflow print `NUMERIC OV ERROR`. With no board, or with
the board at `DFF0`, `PRINT 2/3` prints `NUMERIC OV ERROR`.

## References

- [`reference/NorthStar FPB-A Manual.md`](../../reference/NorthStar%20FPB-A%20Manual.md)
- [`reference/North Star BASIC Version 5.md`](../../reference/North%20Star%20BASIC%20Version%205.md)
- [`docs/boards/northstar-mds.md`](northstar-mds.md), the disk controller of the same machines.
  It also decodes memory, not I/O ports.
