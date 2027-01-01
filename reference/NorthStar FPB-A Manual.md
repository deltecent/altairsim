# North Star FPB-A — Hardware Floating Point Board

Source: [NorthStar FPB-A Manual.pdf](#)

North Star Computers, Inc. (San Leandro, CA), *Hardware Floating Point Board FPB-A Manual*,
© 1977–1980, document 241368 25015B, 24 PDF pages. The FPB-A is an S-100 board that does
**decimal** floating-point add, subtract, multiply and divide, 2 to 14 digits, for North Star
BASIC (the `FPBASIC` version). It is a microprogrammed 4-bit processor built from TTL and
bipolar PROMs, not a math chip. It sits in **memory space**, not I/O space, and it takes its
operands by **watching the bus** while the CPU reads them from ordinary memory.

This file omits the warranty, the assembly notes and most of the bill of materials. It does not
transcribe the microcode PROM listing (Appendix B), see §8. **The schematics (Appendix C) are
not in this scan.** They are in the Revision 5 (1978) manual: see "Schematics (Rev 5)" below.
Page numbers below are the manual's printed numbers (PDF page = printed page + 2).

Emulated as the `fpb` board: see [docs/boards/northstar-fpb.md](../docs/boards/northstar-fpb.md).

---

## 1. Quick reference for emulation

| Item | Value |
|------|-------|
| Address space | **Memory**, not I/O. Reads only (the manual gives no write function). |
| RESTART address | **xFF2h** (memory read starts a new operation) |
| DATAIN address | **xFF1h** (memory read returns the status byte, then the result bytes) |
| x (A15–A12) | 4 jumpers. Default **D**: RESTART **DFF2h**, DATAIN **DFF1h** |
| Block owned | **xFF0h–xFFFh**. No other memory may respond in that block of 16. |
| Command byte | High nibble **PREC** (2,4,6,8,A,C,E = digits), low nibble **OPER** (1 add, 2 sub, 3 mul, 4 div) |
| Operand size | N = 1 + P/2 bytes: sign/exponent byte, then P/2 packed-BCD bytes |
| Byte order on the bus | Exponent byte first, then the fraction **least significant pair first** |
| Operand order | Right operand first, then left. Result = left OP right. |
| Status byte | bit 7 **RD** (1 = done), bit 3 **OF**, bit 2 **UF**, bit 1 **DZ**; bits 6–4 and 0 are 0 |
| Busy | A DATAIN read with bit 7 = 0 means "still computing". Other bits are not valid. |
| How operands arrive | **Snooped**: every memory-read **data** cycle (not M1, not DMA) after RESTART is taken as the next byte |
| After the last result byte | Wait **≥ 10 µs** before the next RESTART |
| Power-on | A **dummy operation** is needed before the first real one (§3.3) |
| Clock | 8 MHz crystal; the microcycle clocks run at 4 MHz |
| CPU wait states | None documented. The FPB stalls **itself** until the CPU makes the read it expects (§6). |

---

## 2. Address selection (p. 3)

Four jumper pads, 15, 14, 13 and 12, set A15–A12. A12–A0 below that are fixed on the board.
A pad jumpered to **G** (ground) is a **1** bit; a pad jumpered to **H** (high) is a **0** bit.
This is the reverse of what the pad names suggest.

| 15 | 14 | 13 | 12 | RESTART | DATAIN |
|----|----|----|----|---------|--------|
| H | H | H | H | 0FF2 | 0FF1 |
| H | H | H | G | 1FF2 | 1FF1 |
| H | H | G | H | 2FF2 | 2FF1 |
| H | H | G | G | 3FF2 | 3FF1 |
| H | G | H | H | 4FF2 | 4FF1 |
| H | G | H | G | 5FF2 | 5FF1 |
| H | G | G | H | 6FF2 | 6FF1 |
| H | G | G | G | 7FF2 | 7FF1 |
| G | H | H | H | 8FF2 | 8FF1 |
| G | H | H | G | 9FF2 | 9FF1 |
| G | H | G | H | AFF2 | AFF1 |
| G | H | G | G | BFF2 | BFF1 |
| G | G | H | H | CFF2 | CFF1 |
| G | G | H | G | **DFF2** | **DFF1** |
| G | G | G | H | EFF2 | EFF1 |
| G | G | G | G | FFF2 | FFF1 |

The standard setting, for BASIC version 5-FPB, is **DFF2 / DFF1**. The manual says the FPB
"requires full use" of the 16 addresses xFF0–xFFF. It does not say what the other 14 addresses
do (⚠ Quirks).

---

## 3. Programming protocol (pp. 4–5)

### 3.1 The sequence

1. **RESTART**: a memory read of the RESTART address.
2. **Command byte**: the first *data* byte read after RESTART. A data byte is any memory read
   that is not the first byte of an instruction (not M1). The manual's own example sends it
   as the immediate byte of `MVI A,cmd`: the MVI loads nothing that matters into A, but the
   FPB sees the byte go by.
3. **Right operand**: the next N data bytes. "No other data bytes may be read during the
   transmission of arguments."
4. **Left operand**: the next N data bytes. The operation starts after the N-th byte.
5. **Status**: read DATAIN until bit 7 = 1. That byte is the status byte.
6. **Result**: the next N reads **of DATAIN** give the N result bytes. Read them all, even
   after an error, "or else the next operation will not perform correctly". Then wait at
   least 10 µs before the next RESTART.

Operands are taken from *any* data read (the FPB "peeks" at the bus). Results come only from
reads of DATAIN, where the FPB drives the bus.

### 3.2 Sample: 6-digit divide (p. 5)

The manual's program, checked on the page image. In memory, each value is stored with the
most significant digit pair at the lowest address and the exponent byte last. The pointers
address the exponent byte and count down, so the bytes go out in bus order.

```
FDIV   LDA  RSTRT        ;"WAKE UP" FPB
       MVI  A,6*16+DIVOP ;SPECIFY PRECISION AND OPERATION CODE
       LDAX D            ;EXPONENT+SIGN BYTE OF RIGHT ARG
       DCX  D
       LDAX D            ;LEAST SIGNIFICANT DIGITS OF RIGHT ARG
       DCX  D
       LDAX D
       DCX  D
       LDAX D            ;MOST SIGNIFICANT DIGITS OF RIGHT ARG
       LDAX B            ;EXPONENT+SIGN BYTE OF LEFT ARG
       DCX  B
       LDAX B            ;LEAST SIGNIFICANT DIGITS OF LEFT ARG
       DCX  B
       LDAX B
       DCX  B
       LDAX B            ;MOST SIGNIFICANT DIGITS OF LEFT ARG
;NOW THE FLOATING POINT BOARD IS PERFORMING THE OPERATION
       LXI  D,DATAIN
FDIV1  LDAX D            ;WAIT LOOP FOR COMPLETION SIGNAL
       ORA  A            ;SIGN BIT "1" MEANS FPB IS DONE
       JP   FDIV1
       ANI  EBITS        ;CHECK FOR ERROR, TESTED AT END
       LDAX D            ;EXPONENT+SIGN OF RESULT
       MOV  M,A
       DCX  H
       LDAX D            ;LEAST SIGNIFICANT DIGITS OF RESULT
       MOV  M,A
       DCX  H
       LDAX D
       MOV  M,A
       DCX  H
       LDAX D            ;MOST SIGNIFICANT DIGITS OF RESULT
       MOV  M,A
       RZ                ;RETURN IF NO ERROR WAS DETECTED
       JMP  ERROR
```

BC points at the left operand, DE at the right, HL at the result. `DIVOP` (4) and `EBITS` are
not defined in the scan. From the status format, `EBITS` would be 0Eh (OF, UF, DZ). The `RZ`
works because `LDAX`, `MOV` and `DCX` do not change the flags that `ANI` set.

The operand loads are all one-byte `LDAX` instructions, so each one is exactly one data read.
After the left operand, the `LXI D,DATAIN` and `JP FDIV1` instructions also make data reads (of
their operand bytes). The FPB is computing by then and takes no more bytes.

### 3.3 Power-on dummy operation (p. 4)

"After power-on, a dummy operation must be performed to initialize the FPB." The manual's
program, checked on the page image:

```
       LDA  RESTART
       MVI  A,2*16
       LDA  0
       LDA  0
       LDA  0
```

The command is 20h: 2 digits (N = 2), OPER **0**, which is not in the operation table. Each
`LDA 0` makes **three** data reads (the two address bytes and the byte at 0000h), so the three
give 9 data reads, more than the 4 operand bytes. The program reads no status and no result.
Why this works is not explained (⚠ Quirks).

---

## 4. Formats (pp. 6–7)

### 4.1 Command byte

| Bits 7–4 | Bits 3–0 |
|----------|----------|
| PREC | OPER |

| Digits of precision | PREC |
|---|---|
| 2 | 2 |
| 4 | 4 |
| 6 | 6 |
| 8 | 8 |
| 10 | A |
| 12 | C |
| 14 | E |

| Operation | OPER |
|---|---|
| Add | 1 |
| Subtract | 2 |
| Multiply | 3 |
| Divide | 4 |

Example: 6-digit divide = `6*16+4` = **64h**.

### 4.2 Status byte

| 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|---|---|---|---|---|---|---|---|
| RD | 0 | 0 | 0 | OF | UF | DZ | 0 |

- **RD** = 1: the operation is done, and the next N DATAIN reads are the result. The other
  bits are valid only when RD = 1.
- **OF** = 1: overflow. The result is too large to represent.
- **UF** = 1: underflow. The result is too small to represent.
- **DZ** = 1: divide by zero.

### 4.3 Floating-point value

Byte order as the bytes cross the bus:

| Byte | Contents |
|---|---|
| 0 | bit 7 **S** (0 = positive, 1 = negative), bits 6–0 **EXP** |
| 1 | D2 (high nibble), D1 (low nibble): the **least** significant digits |
| … | |
| P/2 | Dp (high nibble), Dp-1 (low nibble): the **most** significant digits |

- EXP is a power of **ten**, in **excess 64**: 01h = −63, 3Fh = −1, 40h = 0, 41h = 1,
  4Ah = 10, 7Fh = 63.
- The decimal point is to the left of Dp. The value is 0.DpDp-1…D1 × 10^(EXP−64).
- **Zero** is a first byte of 00h (S = 0, EXP = 0).
- Every argument must be normalized (Dp ≠ 0). The FPB always returns a normalized value.

Examples, 6 digits (bus order, checked on the page image):

| Value | Bytes |
|---|---|
| 0 | 00 00 00 00 |
| 1 | 41 00 00 10 |
| .123456 × 10^8 | 48 56 34 12 |
| −.987654 × 10^−9 | B7 54 76 98 |

---

## 5. S-100 signals used (p. 8)

All are positive (high-true) TTL levels.

| Signal | Use |
|---|---|
| DI0–DI7 | The FPB reads operand bytes from these lines, and drives result bytes onto them. |
| A0–A15 | Decoded for RESTART and DATAIN. |
| SMEMR | The cycle is a memory read. |
| SM1 | Tells an instruction fetch (first byte) from a data read. |
| PDBIN | Strobes result bytes onto DI, and marks when a memory board has put an operand on DI. |
| PSYNC | The start of a memory cycle. |
| PRDY · XRDY | The AND of the two means the read data on DI is stable. Used when taking operands. |
| PHLDA | The cycle is DMA. The FPB ignores DMA cycles while taking operands. |

The FPB **reads** PRDY and XRDY. The manual does not say that it drives either one.

---

## 6. Theory of operation (pp. 9–12)

- A microprogrammed processor of medium- and small-scale TTL and bipolar PROM. All data paths
  are **4 bits** wide, one decimal digit at a time.
- Buses A, B and F. A and B are latched at mid-cycle and feed a 74LS181 ALU. The ALU output
  (F-bus) is written to a RAM or a counter at the end of the microcycle.
- **L-RAM** and **R-RAM** hold the left and right fractions. **D-RAM** holds the result.
  **C-RAM** holds the exponents, constants and temporary values. Each is a 74S189 (16 × 4).
- Counters **L-PTR** and **R-PTR** address the L-, R- and D-RAMs. **CNT** counts loop passes.
- The F-bus and the T-LATCH together drive an 8-bit result byte onto DI. Two input latches
  catch operand bytes from DI.
- **Clock**: an 8 MHz crystal. LCLK/ runs free at 8 MHz. DST-CLK and WRT-T run at 4 MHz and
  stop while the microprocessor waits for a bus cycle.
- **GO** (from a RESTART read) forces the microprogram counter to zero.
- **Bus synchronization**: when the microprogram needs an operand byte (condition SELA8) or
  has a result byte for the CPU (RES8), and that read has not yet happened on the bus, the FPB
  **hangs itself** in the first half of a microcycle until it does. The CPU is not stopped.
  While it computes, a DATAIN read gets the "busy response" (status with RD = 0); when done,
  the "done response".
- **Microprogram**: 256 words, in PROMs of 256 × 4. The manual says "ten" PROMs and lists ten
  (BAMP, BALP, BCSP, MSCP, CONP, ASRP, ACSP, STOP, BSRP, CADP). An eleventh PROM, the
  condition PROM **CCOP**, gives the P-CON signal that decides if the microprogram counter
  increments. The bill of materials and the listing both have eleven.

---

## 7. Arithmetic (pp. 13–15)

The microprogram starts at address 0 on RESTART: take the command, take the right operand
into R-RAM, take the left into L-RAM, then dispatch on OPER.

**Add**

1. If the left argument is zero, return the right. If the right is zero, return the left.
2. If the exponent difference is greater than the precision, return the argument with the
   larger exponent. Otherwise shift the smaller one right by the difference. One extra digit
   is kept below the last one.
3. Same signs: add the fractions, P + 2 digits (one rounding digit below, one overflow digit
   above). Different signs: subtract the right fraction from the left, with the extra low
   digit. If the right fraction is larger, complement the result.
4. Normalize: after an add that overflowed, shift right one digit. After a subtract, shift left
   once for each leading zero digit. An all-zero result returns zero.
5. Round: if the extra low digit is 5 or more, add one. If that overflows, shift right one
   digit.
6. If the exponent is out of range, return **zero** with OF or UF set. Otherwise return the
   result with no error.

**Subtract**: complement the sign of the right argument, then do Add.

**Multiply** (right = multiplicand, left = multiplier)

1. If either argument is zero, return zero.
2. Clear the result. For each multiplier digit, from least to most significant, add the
   multiplicand that digit's number of times (P + 2 digits), then shift the result right.
3. If the overflow digit is zero, shift left one digit.
4. If the rounding digit is 5 or more, add one.
5. The result exponent is the sum of the two exponents.
6. Test and return as for Add.

**Divide** (left ÷ right)

1. If the right argument is zero, return zero with **DZ** set. Else if the left is zero,
   return zero.
2. For each digit, most significant first: subtract the divisor from the dividend until it goes
   negative, add the divisor back once, and the count of subtractions is the next result digit.
   Then shift the dividend left.
3. If the first result digit is zero, shift left one digit.
4. If the rounding digit is 5 or more, add one to the fraction.
5. The result exponent is the left exponent minus the right exponent.
6. Test and return as for Add.

Rounding is **round half up** on one extra low digit. The manual describes no other guard or
sticky digit.

---

## 8. Hardware and parts (Appendix A, B)

| Part | What |
|---|---|
| 8 MHz crystal | Item 11 |
| 74S189 × 4 | LRAM, RRAM, CRAM, DRAM. "If TI74S189 is used, use ICs with date code of 7920 and newer." |
| 74LS181 | ALU |
| 74LS161 × 2 | PCL, PCM: two 4-bit counters, 8 bits for the 256-word microprogram (the counter, by the names) |
| 74LS169 × 3 | LP, RP, CNT |
| 74LS151 | BMX: the branch multiplexer |
| 74LS157 | "Use National, TI, or ITT only" |
| 7805 × 2 | VR1, VR2 |
| PROMs | ACSP-3, ASRP-3, BALP-3, BAMP-3, BCSP-3, BSRP-3, **CADP-3A**, CCOP-3, CONP-3, MSCP-3, STOP-3 |

Appendix B (printed B-1) is a hex listing of all eleven PROMs. It is **not transcribed
here**: the OCR of that page is poor, and a model that does the arithmetic of §7 does not need
the microcode. To run the real microcode, transcribe it from the page image, and check each
PROM against the others.

---

## 9. Check-out (pp. 16–17)

- On a North Star system, boot DOS from the factory master diskette, type `GO FPBASIC`, then
  `PRINT 2/3`. A working FPB prints **`66666667`** (FPBASIC works in 8 digits). With no FPB, or
  a board at the wrong address, BASIC prints **`NUMERIC OV ERROR`**.
- Speed: `10 FOR I=1 TO 1234` / `20 LET R=1/I` / `30 NEXT I` takes about **12.5 s** in 8-digit
  BASIC and about **4 s** in 8-digit FPBASIC, on a North Star HORIZON.
- Scope check of the address jumpers, with an endless loop at 4000h from the monitor:
  `3A F2 DF` (`LDA DFF2`) / `C3 00 40` gives low-true GO pulses at IC MN pin 8. `3A F1 DF`
  (`LDA DFF1`) gives low-true DATAIN pulses at IC MN pin 6.

---

## Schematics (Rev 5)

Source: `North_Star_Floating_Point_Board_FPB-A_Rev_5_1978.pdf`, North Star Computers, Inc.
(Berkeley, CA), *Floating Point Board FPB-A*, © 1978, Revision 5, 27 PDF pages. Appendix C is
on PDF pp. 24–26, and p. 27 is the example listing (`FPGO EQU 0DFF2H`). Only the address
decode on p. 25 and the DI drivers on p. 24 were read. The rest of the schematics is not
transcribed.

**Address decode (p. 25):**

- **MATCH** decodes A15–A4 only. A15–A12 go through four XOR gates (XR) with the jumpers. A11–A4
  go to an 8-input NAND (8N). **A3 and A2 go nowhere.**
- The board select is gate 3A pin 8: MATCH with PDBIN and SMEMR. A memory write is not decoded.
- The select goes to two NAND gates (MN):
  - with **A0** (pin 5): turns on the NR gates that drive BUSY RESPONSE and DONE RESPONSE onto
    the data bus. This is **DATAIN**.
  - with **A1** (pin 9): makes **/GO**. This is **RESTART**.

| A1 A0 | Offsets | Function |
|---|---|---|
| 0 1 | +1, +5, +9, +D | DATAIN |
| 1 0 | +2, +6, +A, +E | RESTART. The board drives nothing |
| 1 1 | +3, +7, +B, +F | Both: DATAIN drives the bus, and GO restarts the board |
| 0 0 | +0, +4, +8, +C | Nothing. The board drives nothing |

**DI drivers (p. 24):**

- **BUSY RESPONSE** goes to one open-collector inverter (OC, 7405, pin 5 in and pin 6 out). Its
  output is on **DI7** (pin 43). It pulls DI7 low, which is RD = 0. Nothing drives DI6–DI0, so a
  bus that floats high gives **7F**. That is why the other bits are not valid while busy (§4.2).
- **DONE RESPONSE** makes /DRIVE-DI, which turns on the eight 74367 drivers (LD and RD). LD puts
  F3–F0 on DI7–DI4, and RD puts T3–T0 on DI3–DI0.

**Operand snoop.** ARGS-AV is gate 3A pin 6. Its three inputs are PDBIN with SMEMR, XRDY with
PRDY, and a gate on PHLDA and SM1 (3A pin 12, through an RC delay). **MATCH is not an input**, so
the schematic does not show that a read of the board's own block is left out. The handshake with
the microprogram (SELA8, SY, DS) was not traced. The board takes no operand from an M1 cycle or
a DMA cycle. An
interrupt routine's data reads during intake are taken as operands, so a program must disable
interrupts until the last operand byte.

---

## Quirks worth carrying

- ⚠ **The NS DOS `FPBASIC` reads other addresses.** Every copy found reads RESTART at
  **EFFE** and DATAIN at **EFFD**, which no jumper setting in §2 gives. The check-out in §9
  runs the factory FPBASIC on this board, and xFFE/xFFD differ from xFF2/xFF1 only in A3 and
  A2. The Rev 5 schematic shows that A3 and A2 are not decoded: RESTART is +2/6/A/E and DATAIN
  is +1/5/9/D (see "Schematics (Rev 5)").

- ⚠ **The operands are snooped, so instruction operand bytes count.** Every non-M1, non-DMA
  memory read after RESTART is the next byte, wherever it is in memory. The immediate byte of
  `MVI`, the two address bytes of `LDA`, `LXI` or `JMP`: all are data reads. A model must count
  bus cycles, not instructions. The manual's sample uses one-byte `LDAX` loads for that reason.
- ⚠ **A 1 bit is jumpered to ground.** In §2, G = 1 and H = 0.
- ⚠ **The rest of the 16-byte block is not described in the text.** The FPB "requires full
  use" of xFF0–xFFF. The Rev 5 schematic settles it: A1 A0 = 11 is both RESTART and DATAIN,
  and A1 A0 = 00 does nothing. The RESTART read drives nothing onto DI.
- ⚠ **The power-on dummy operation does not match the protocol.** It sends OPER 0 (not a
  defined operation) and 9 data reads where 4 operand bytes are expected, and it reads no
  result. The manual does not say why this initializes the board. Without the schematics or the
  microcode decoded, a model should accept it and treat it as harmless.
- ⚠ **Result bytes must all be read**, even after an error, or the next operation fails. The
  manual does not say how it fails.
- ⚠ **The CPU never waits.** The FPB stalls itself, not the CPU (§6). A program that reads
  DATAIN too early gets RD = 0, not a wait state.
- ⚠ **Errors return zero.** Overflow and underflow return the value zero with OF or UF set.
  Divide by zero returns zero with DZ set.
- ⚠ **The scan is incomplete without saying so.** The contents list "Appendix C – Schematics",
  but the last PDF page is the back cover. The Rev 5 (1978) manual has them. The first caution says to correct the document from
  its addenda; no addenda are in the scan.
- ⚠ **A wording slip in Multiply step 4** (p. 15): "one is added to get the result exponent".
  Step 5 computes the exponent, so step 4 adds one to the fraction, as Divide step 4 says.
- ⚠ **"Ten" PROMs, but eleven parts.** §6: the condition PROM CCOP is the eleventh.
