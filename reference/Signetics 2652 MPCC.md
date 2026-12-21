# Signetics 2652 MPCC — Multi-Protocol Communications Controller

Source: [1983_Signetics_MOS_Microprocessor_Data_Manual.pdf](#), the SCN2652/SCN68652 data sheet, printed
pp. 1-15 to 1-30 (January 1983). The PDF has a text layer. The register tables below were read from it.

The 2652 is a synchronous serial controller. It handles bit-oriented protocols (BOP: SDLC, HDLC) and
byte-control protocols (BCP: BISYNC and others). It makes and checks SYNC or FLAG characters, and it makes
and checks a CRC. On the [PolyMorphic double density disk controllers](PolyMorphic%20Systems%20Double%20Density%20Disk%20Controllers.md)
(IC43) it puts every disk byte into serial form and takes it back. This file keeps only what that board uses:
byte mode, BCP, and CRC-16. It leaves out BOP, the 16-bit bus, the electrical data and the timing diagrams.

**Not emulated** as a separate chip. The PolyMorphic board is the only user.

## 1. Quick reference for emulation

| Item | Value |
|---|---|
| Registers | 4 of 16 bits. In byte mode (`BYTE` = 1), A2–A0 select one byte (§2). |
| Reset | `RESET` high clears every register to 0, and the timing (p. 1-16) |
| Data-ready outputs | `RxDA` (a received byte is in RDSRL), `TxBE` (TDSRL can take a byte) |
| `RxA` | "receiver active": the first data character of a message is ready (p. 1-16) |
| `RxE` | receiver enable. Low disables the receiver and clears all receiver registers and timing (p. 1-16). |
| `MM` | maintenance mode: TxSO goes back to RxSI and TxC to RxC inside the chip (p. 1-16) |
| Modes the PolyMorphic ROM sets | PCSARH = 43h: BCP, CRC-16 preset to 0, SYNC from PCSARL, no strip. PCRH = 00h: 8-bit characters. |

## 2. Register addressing, byte mode (Table 4, p. 1-23)

| A2 A1 A0 | Register | Use |
|---|---|---|
| 0 0 0 | RDSRL | received character (`RxDB`), read only |
| 0 0 1 | RDSRH | receiver status, read only |
| 0 1 0 | TDSRL | character to transmit (`TxDB`) |
| 0 1 1 | TDSRH | transmitter command and status |
| 1 0 0 | PCSARL | SYNC character (BCP) or station address (BOP) |
| 1 0 1 | PCSARH | protocol and error control |
| 1 1 0 | PCRL | does not exist. Reads 0. |
| 1 1 1 | PCRH | character lengths |

In byte mode the high and low data pins must be tied together.

## 3. PCRH, the character lengths (Table 5, p. 1-23)

| Bits | Name | Meaning |
|---|---|---|
| 8–10 | RxCL | receive character length: 000 = 8 bits, 001–111 = 1–7 bits |
| 11 | RxCLE | must be 0 while RxCL is loaded. Reads 0. |
| 12 | TxCLE | must be 0 while TxCL is loaded. Reads 0. |
| 13–15 | TxCL | transmit character length, coded as RxCL |

PCRH = 00h gives 8-bit characters both ways.

## 4. PCSAR (Table 6, p. 1-24)

| Bits | Name | Meaning |
|---|---|---|
| 0–7 | S/AR | BCP: the SYNC character, for receive and transmit |
| 8–10 | ECM | error control: 000 CRC-CCITT preset 1s, 001 CRC-CCITT preset 0s, 011 **CRC-16 preset 0s**, 100 VRC odd, 101 VRC even, 111 none. 010 and 110 not used. |
| 11 | IDLE | BCP: 0 = initial SYNCs and underrun fill come from S/AR. 1 = initial SYNCs from TxDB, and mark (1s) on underrun. |
| 12 | SAM | BOP only |
| 13 | SS/GA | BCP: 1 = strip the SYNCs that follow the first two. 0 = give them to the processor. |
| 14 | PROTO | 0 = BOP, 1 = BCP |
| 15 | APA | BOP only |

PCSARH = 43h (0100 0011) decodes to ECM = 011 (CRC-16 preset to 0s), IDLE = 0, SAM = 0, SS/GA = 0,
PROTO = 1 (BCP), APA = 0.

CRC-16 is x¹⁶ + x¹⁵ + x² + 1, sent as two characters after the last data character (Table 2, p. 1-17).

## 5. TDSRH, the transmitter (Table 7, pp. 1-24 and 1-25)

| Bit | Name | Meaning (BCP) |
|---|---|---|
| 8 | TSOM | 1 = send SYNCs (from S/AR when IDLE = 0) while it stays 1. When it goes to 0, transmission is from TxDB and the CRC starts. |
| 9 | TEOM | 1 = send the CRC-16, then SYNCs. Set it only when a CRC is selected. |
| 10 | TABORT | BOP only |
| 11 | TGA | BOP only |
| 12–14 | | not defined |
| 15 | TERR | read only. 1 = underrun: TxDB was not loaded in time. Fill is SYNC (IDLE = 0) or mark. Cleared by setting TSOM. |

`TxBE` comes on when the first SYNC starts. After TSOM goes to 0, the processor must load TDSRL each time
`TxBE` comes on, within one character time, or an underrun starts (p. 1-21).

## 6. RDSRH, the receiver status (Table 8, p. 1-25)

| Bit | Name | Meaning |
|---|---|---|
| 8 | RSOM | BOP only |
| 9 | REOM | BOP only |
| 10 | RAB/GA | BOP only |
| 11 | ROR | overrun: a character was not read within one character time + ½ RxC. Cleared by reading RDSRH, a reset, or RxE low. |
| 12–14 | ABC | BOP only |
| 15 | RERR | BCP with CRC-16 preset 0s: **1 = CRC received correctly**, 0 = CRC error. CRC-CCITT and VRC use the opposite sense. |

## 7. BCP receive (p. 1-20)

1. The receiver looks for **two SYNC characters in a row** that match S/AR.
2. With SS/GA = 0, the next character (a SYNC or not) turns on `RxA` and starts the data path. From then on
   every character goes into RDSRL, and `RxDA` comes on.
3. The CRC covers every character after the two opening SYNCs (SS/GA = 0).
4. The chip does not know where a message ends. The processor must know which character is the last one
   before the CRC. When that character is in RDSRL with `RxDA` on, the received CRC is already inside the
   chip. The processor then reads RDSRH: **bit 15 is 1 for one character time** if the message was good.
5. `RxA` stays on until `RxE` goes low. The processor drops `RxE` after the message.

## Quirks worth carrying

- ⚠ **The sense of RERR depends on the CRC.** With CRC-16 a 1 means good. With CRC-CCITT or VRC a 1 means
  an error.
- ⚠ **RERR is good for one character time only**, after the last data character. A slow read sees the CRC
  characters go by.
- In BCP with SS/GA = 0, **SYNC characters inside a message are data**. Only the two opening SYNCs are taken
  away.
- PCRL does not exist. Port A2–A0 = 110 reads 0.
