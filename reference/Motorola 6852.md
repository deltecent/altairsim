# Motorola MC6852 SSDA — synchronous serial data adapter

Source: [Motorola 6852.pdf](#)

Motorola data sheet DS9494-R3, © 1980, 14 numbered pages, then package drawings and one errata sheet
(17 PDF pages). PDF page numbers and printed page numbers are the same. The MC6852 runs at 1.0 MHz,
the MC68A52 at 1.5 MHz and the MC68B52 at 2.0 MHz. This file holds the programmer's model. It leaves
out the electrical tables and the packages. The errata sheet corrects only the power dissipation table.

**Emulated** as `Mc6852` (`src/chips/mc6852.h`), with sync on whole characters. No board has it yet. The
real chip is on the
[PolyMorphic single density disk controller](PolyMorphic%20Systems%20Single%20Density%20Disk%20Controller.md).

---

## 1. Quick reference for emulation

| Item | Value | Page |
|---|---|---|
| Bus addresses | Two, selected by RS | 7 |
| Registers | Seven: two read only, five write only | 7 |
| FIFOs | Three bytes for transmit, three for receive | 7, 13 |
| Bit order on the line | Least significant bit first | 7 |
| Word | 7, 8 or 9 bits, with the parity bit in the count | 11 |
| Receive sample | Rising edge of the receive clock | 9 |
| Transmit shift | Falling edge of the transmit clock | 9 |
| Clock factor | ×1 only. There is no divider | 9 |
| Sync modes | One sync character, two sync characters, or external | 8 |
| After RESET* | Both sections stay in reset until software clears C1 bits 0 and 1 | 9 |

---

## 2. Registers (Table 1, p. 10)

| RS | R/W* | AC2 | AC1 | Register |
|---|---|---|---|---|
| 0 | read | x | x | Status |
| 0 | write | x | x | Control 1 (C1) |
| 1 | read | x | x | Receive Data FIFO |
| 1 | write | 0 | 0 | Control 2 (C2) |
| 1 | write | 0 | 1 | Control 3 (C3) |
| 1 | write | 1 | 0 | Sync Code |
| 1 | write | 1 | 1 | Transmit Data FIFO |

AC2 and AC1 are bits 7 and 6 of C1. They select the register for a write at RS = 1, and nothing else.

### Control 1

| Bit | Name | When 1 |
|---|---|---|
| 7, 6 | AC2, AC1 | Register address, as above |
| 5 | RIE | RDA raises IRQ |
| 4 | TIE | TDRA raises IRQ |
| 3 | Clear Sync | Clears character sync, and stops the search for it, in all modes |
| 2 | Strip Sync | Removes each received character that matches the Sync Code |
| 1 | Tx Rs | Resets the transmitter and holds it in reset |
| 0 | Rx Rs | Resets the receiver and holds it in reset |

These bits are levels. Software must write a 0 to end a reset or a Clear Sync.

### Control 2

| Bit | Name | Function |
|---|---|---|
| 7 | EIE | 1 lets PE, Rx Ovrn, TUF, CTS* and DCD* raise IRQ |
| 6 | Tx Sync | On underflow: 1 sends the Sync Code and enables TUF, 0 sends all ones |
| 5–3 | WS3–WS1 | Word length, below |
| 2 | 1-Byte/2-Byte | 1 is one-byte transfer, 0 is two-byte transfer |
| 1, 0 | PC2, PC1 | SM/DTR* output, below |

| WS3–WS1 | Word | WS3–WS1 | Word |
|---|---|---|---|
| 000 | 6 bits + even parity | 100 | 7 bits + even parity |
| 001 | 6 bits + odd parity | 101 | 7 bits + odd parity |
| 010 | 7 bits | 110 | 8 bits + even parity |
| 011 | 8 bits | 111 | 8 bits + odd parity |

| PC2, PC1 | SM/DTR* (pin 5) |
|---|---|
| 00 | 1 |
| 01 | High for one bit time on each sync match |
| 10 | 0 |
| 11 | 0, and sync match is off |

### Control 3

| Bit | Name | Function |
|---|---|---|
| 7–4 | | Not used |
| 3 | CTUF | 1 clears TUF. The bit clears itself |
| 2 | Clear CTS* | 1 clears the stored CTS* status. The bit clears itself |
| 1 | 1 Sync/2 Sync | 1 is one sync character, 0 is two |
| 0 | E/I Sync | 1 is external sync, 0 is internal |

### Status

A read of the status changes no status bit by itself (p. 13).

| Bit | Name | Set when | Cleared by |
|---|---|---|---|
| 7 | IRQ | An enabled source is active | The source clears |
| 6 | PE | The character at the FIFO output has a parity error | A read of the FIFO, or Rx Rs |
| 5 | Rx Ovrn | A character arrived at a full FIFO | Status read, then FIFO read, or Rx Rs |
| 4 | TUF | The transmitter had no data, with Tx Sync = 1 | CTUF, or Tx Rs |
| 3 | CTS* | The CTS* pin went high | Clear CTS*, or Tx Rs. The bit then follows the pin |
| 2 | DCD* | The DCD* pin went high | Status read, then FIFO read, or Rx Rs. The bit then follows the pin |
| 1 | TDRA | The transmit FIFO can take data | Writes to the FIFO |
| 0 | RDA | The receive FIFO has data | Reads of the FIFO |

---

## 3. FIFOs and the two transfer modes (p. 7, 8, 13)

Register 1 of each FIFO is the input and register 3 is the output. A byte moves to the next empty
register on each pulse of E. One E pulse must come between two accesses.

| Mode | RDA = 1 | TDRA = 1 |
|---|---|---|
| One byte | Register 3 is full | Register 1 is empty |
| Two bytes | Registers 2 and 3 are full | Registers 1 and 2 are empty |

In two-byte mode, software moves two bytes for each status read. A single byte in the receive FIFO
does not set RDA.

- **Overrun.** The new character replaces the byte in register 1. The two older bytes stay.
- **Unused bits.** The receive FIFO gives 0 in the unused high bits and in the parity bit position.
  The transmitter ignores the unused bits.
- **Parity in two-byte mode.** Read the status before the second byte, because a read clears PE.

---

## 4. Receiver (p. 8, 12)

| Mode | Sync is reached |
|---|---|
| One sync character | After one match with the Sync Code |
| Two sync characters | After two matches in a row. If the second one fails, the search starts again |
| External | DCD* goes low. The first bit is on the first full clock cycle after that |

- The search compares the shift register at each bit, so a match can start at any bit.
- The sync characters that establish sync do not go into the FIFO. Their parity is not checked.
- After sync, each character goes into the FIFO. A later sync character is data, unless Strip Sync is 1.
- Sync stays until Clear Sync, Rx Rs or DCD* high.
- **DCD* high** resets and stops the receiver. The receive FIFO, RDA and its interrupt do not change.
- **Rx Rs** clears the sync logic, the FIFO, PE, Rx Ovrn and the stored DCD*. It sets the shift register
  to ones, as RESET* does.
- The Sync Code can change between the first and the second match. This gives a 16-bit sync pattern.

---

## 5. Transmitter (p. 7, 9, 11, 12)

- A character moves from the FIFO to the shift register in the last half of the last bit of the
  character before it.
- With an empty FIFO, the transmitter sends an underflow character: the Sync Code or all ones.
- The transmitter adds no parity to a Sync Code on underflow, except in the two 8 bits + parity formats.
- **CTS* high** resets the shift register and stops the transmitter. It does not clear the FIFO.
  It holds TDRA at 0 in the two internal sync modes. It has no effect on TDRA in external sync mode.
- **Tx Rs** clears the FIFO, TUF and the stored CTS*. It holds TDRA at 0 in the internal sync modes.
  One E pulse later, the FIFO can take up to three bytes, so software can load it before the release.
- After Tx Rs ends or CTS* goes low, the first full high half of the transmit clock starts the cycle.

---

## 6. Reset and setup (p. 7, 9)

RESET* low does this:

1. Sets Rx Rs and Tx Rs.
2. Clears PC1 and PC2, so SM/DTR* is high.
3. Clears EIE.
4. Selects internal sync.
5. Clears TDRA.
6. Sets the receive shift register to ones.

The sheet says to program the Sync Code, C2 and C3 first, and to clear Tx Rs and Rx Rs after that. It
gives no reset value for the other control bits.

---

## Quirks worth carrying

- **⚠ Q1. The status bits for CTS* and DCD* have the level of the pin.** A 1 means that the pin is high,
  so clear to send or carrier is *not* present.
- **⚠ Q2. TDRA = 0 can mean CTS* high.** The FIFO can be empty and TDRA still 0. Software that waits for
  TDRA also waits for CTS*.
- **⚠ Q3. Two-byte mode hides an odd byte.** RDA stays 0 with one byte in the receive FIFO.
- **⚠ Q4. Underflow is silent with Tx Sync = 0.** The transmitter sends ones and TUF stays 0.
- **⚠ Q5. Clear Sync and the two reset bits do not clear themselves.** CTUF and Clear CTS* do.
- **⚠ Q6. The chip does not divide its clocks.** The board supplies one clock cycle for each bit.
- **⚠ Q7. No detail for the RIE, TIE and AC bits after RESET*.** The sheet lists only the bits in §6.
