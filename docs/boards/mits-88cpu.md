# `8080` — the MITS 88-CPU

The processor card. An 8080A at 2 MHz, and in a real Altair it *was* a card —
people pulled it out and put a Z80 in its place, which is why it lives in
`boards/` with everything else and gets `properties()`, both resets, and a line in
`BOARDS` with no special cases anywhere.

**Sources:** Intel *8080 Assembly Language Programming Manual* (1975) and the
*8080 Microcomputer Systems User's Manual*, for the opcodes, the T-states and the
flag rules. MITS *Altair 8800 Operator's Manual* for the card. Nothing was taken
from another emulator (DESIGN.md §0.1).

## It decodes nothing

    altairsim> BOARDS
      cpu0     8080     mem:-                        io:-

That is not a gap in the table. **Boards respond to bus cycles; a bus master
originates them** — and a plain 88-CPU has nothing on it that a bus cycle can
reach. `WHO 0100` will tell you honestly that the CPU is not there.

The payoff is DMA, and it is already paid for: a disk controller that steals the
bus is a `Board` that *becomes* a `BusMaster` and drives the same cycles through
the same interface. Nothing in the bus has to learn about it.

*(A CPU card with an onboard serial port or a boot PROM — and those were ordinary
products — would decode those, and only those. It would still be this same core.
The chip, the instruction set, and the card are three separate things: DESIGN.md
§3.0.2.)*

## Properties

| Property | Default | Runtime? | What it is |
|---|---|---|---|
| `clock_hz` | `0` | yes | The crystal, **which is on this card** — that is why the clock is the board's property and not the machine's. **`0` runs flat out, and that is the default.** `SET cpu0 clock_hz=2000000` buys back the real 88-CPU's 2 MHz *and the real waiting that goes with it* — a 3,200-byte cassette then takes its full 110 seconds, because that is how long it took. Emulated time is identical either way (the ACR still spends 66,666 T-states on a 300-baud byte), so only the **sleeping** differs and the guest cannot tell. A backplane with no CPU in it has no clock rate to speak of. |
| `idle` | `on` | yes | **Stand down when the guest has nothing to do but wait for a key.** Every prompt ever written — `A0>`, `OK`, `.` — is a two-instruction spin on a UART status bit, and running it flat out pinned a host core at 100% to no purpose: 8 MB CP/M sitting at `A0>` cost a whole CPU. With `idle` on it costs about 3%. It is a **host** policy, exactly like the sleeping `clock_hz` decides — emulated time, the 6850's registers and every board's behaviour are untouched, and **the guest cannot tell**. The nap is taken **only flat out** (`clock_hz = 0`): with a crystal set, the run loop already sleeps to keep the crystal's time. The two are still set separately, and setting one never changes the other. `SET cpu0 idle=off` gets the spin back, which is what you want if you are measuring the host and nothing else. |
| `achieved_hz` | — | **read-only** | What the machine **actually** ran at, measured in the run loop over the last stretch of execution. It is a *report*, not a setting, and it is the honest answer to "how fast is this going" — `clock_hz` tells you the policy you asked for, which on the default free-running machine is `0` and tells you nothing about the speed. |

### What `idle` will *not* do

It will not nap on a machine that is **working**, and the distinction is sharper than it
looks. A guest receiving XMODEM **down the console line** polls an empty keyboard
hundreds of times per slice — at 76,800 bps the next byte is 130 µs away — and prints
nothing at all for a whole 128-byte block. By the obvious measures it is
indistinguishable from a prompt, and a transfer napped 4 ms at a time would fall from
7.7 kB/s to 250 B/s.

So the run loop does not ask "is it polling?". It asks three things, and all must hold:
the guest **said** nothing, **received** nothing, and polled an empty keyboard at least
once every 32 instructions — and even then, only after the machine has been that way for
20 ms without interruption. A byte arriving resets it. A transfer never gets near it.

## Units

| Unit | Kind | |
|---|---|---|
| `8080` | `cpu` | The core. **Soldered on** — neither mounted nor connected, and `MOUNT cpu0:8080 x.dsk` is told so in a sentence. |

A card carrying an 8080 *and* an 8085, switching between them when the guest does
an `OUT`, is a real product, and it would list two units with one active
(DESIGN.md §3.0.1). That needs no new bus concept at all: the card decodes the
`OUT` and sets its own latch, exactly as a memory card switches banks. **The bus
arbitrates nothing, here as everywhere.**

## Reset

Both resets do the same short thing, and it is short on purpose:

- **`RESET` (RESET\*, the front-panel button)** — `PC ← 0000`, interrupts off, out
  of `HLT`.
- **`POWER` (POC\*, pin 76)** — identical. The 8080's reset does not distinguish
  them.

**Neither clears the registers**, because the 8080's reset does not clear them.
Neither touches memory, and a core is the tidiest possible proof of that rule: it
has no memory to touch.

`RESET CPU` resets the processor and *not* the other boards. It is a **debugging
convenience and not a real signal** — no wire on the backplane does that — and
the monitor says so when you use it.

## Interrupts

The card raises no interrupt of its own; it *responds* to `pINT` (pin 73), which
the bus carries as the wire-OR of every board asserting it.

At an instruction boundary, if `INTE` is set and the line is down, the 8080 runs
an **`IntAck` cycle and executes whatever the bus drives** — fetching each byte of
that instruction with another `IntAck`, so a device driving a 3-byte `CALL` works.
The PC does not move during the fetch, so the pushed return address is the
interrupted instruction.

**With no vector-interrupt board in the machine, nobody drives the acknowledge
cycle, the data bus floats to `0xFF`, and `0xFF` is `RST 7`.** That is not a
fallback hack — it is the real Altair, and we get it free from the same rule that
makes an unmapped read return `FF`. `tests/test_debug.cpp` builds a card that
drives the acknowledge and gets `RST 2` instead, on an unmodified bus, which is
the 88-VI's entire mechanism proved before the 88-VI exists.

`EI` takes effect **after the following instruction**. That one instruction of
grace is why `EI / RET` at the end of a handler is safe.

`HLT` parks the processor but **time keeps passing**, because the board that will
wake it is clocked by those very T-states. `RUN` stops on a `HLT` only when nothing
can end it: interrupts are off, or nothing is pulling `pINT` and no board has an
event scheduled. A halted machine with a live interrupt source is *waiting*, not
finished, and it says so. After `DI`, only RESET ends a `HLT`.

## T-states are load-bearing

They drive the clock throttle, the baud rate and disk rotation, so they are
counted per instruction with the conditional fixups: a taken `CALL` is 17 and an
untaken one 11, a taken `RET` 11 and an untaken one 5 — while a **conditional jump
is 10 either way**, because the address has already been fetched by the time the
8080 decides.

The check that this is right is not an opinion. Running the DBL boot PROM's
self-relocation loop from the default machine gives **1413 instructions and 9192
T-states**, and the datasheet predicts exactly that: three setup instructions (27)
plus 235 iterations of a six-instruction, 39-T-state loop (9165).

## The flags, and where a plausible-looking core goes wrong

`S Z 0 AC 0 P 1 CY`. Bit 1 always reads back as 1, bits 3 and 5 as 0.

Three rules are worth stating because they are invisible in ordinary code and each
one is a week of debugging when it is wrong:

- **`ANA`/`ANI` set AC from `(A | operand) & 0x08`** — not zero, and not the AND
  of the results. This is a documented 8080 quirk and it is one of the classic
  8080-vs-8085 divergences (the 8085 clears AC here).
- **Subtraction is `A + ~operand + 1` through the one adder the chip has.** `CY` is
  the *inverted* carry-out, and `AC` is the carry out of bit 3 of *that same
  addition*. Write `a - b` and invent a borrow rule that looks reasonable and you
  get an AC that is wrong on exactly the operands nobody tries by hand.
- **`P` is EVEN parity over all 8 bits** — not the low bit, and not odd.

`INR`/`DCR` touch every flag *but* carry, and that exception is the point of them:
it lets a loop counter be decremented inside a multi-byte add without destroying
the carry being propagated.

`DAA` always **adds** — the 8080 has no `N` flag, so it cannot tell an add from a
subtract and does not try. (The Z80 added `N` precisely because of this. Decimal
subtraction on an 8080 is done by adding the ten's complement.)

## The twelve undocumented opcodes

`08 10 18 20 28 30 38` are `NOP`, `CB` is `JMP`, `D9` is `RET`, and `DD ED FD` are
`CALL` — seven plus five, twelve in all. **Real silicon runs them, so the CPU runs
them.**

`DISASM` is a different story from the CPU. It cannot know a byte is code — it may
be data, or an operand we mis-started on — so it does what real DDT and SID do:
prints each as `?\?= <byte>  *MNEMONIC` and advances **one byte**. The `?\?=<byte>`
is DDT's own marker for a byte outside the published set; the bare `*JMP`/`*CALL`
names what the byte *would* do if executed, but reads no operand and claims no
length — decoding `CB` as a 3-byte `JMP` would invent an address from whatever
bytes came next. A *run* of these almost always means you are looking at data or a
Z80 binary, and seeing that at a glance is the point of the mark. (Note the split:
the **CPU** really does execute `CB` as a 3-byte `JMP`; only the **disassembler**
treats it as one opaque byte.)

## The gate is passed (2026-07-11)

**TST8080, 8080PRE, CPUTEST and 8080EXM all pass** (DESIGN.md §3.2). The suites
live in `tests/cpu/`, the harness is `tests/cputest.cpp`, and `ctest` runs the
first three on every build; 8080EXM is labelled `slow` and is run with
`ctest -L slow`.

| Suite | Result | Cost |
|---|---|---|
| TST8080 (Microcosm, 1980) | CPU IS OPERATIONAL | 1,217 instructions |
| 8080PRE (Bartholomew & Cringle) | tests complete | 1,254 instructions |
| CPUTEST (SuperSoft Diagnostics II, 1981) | CPU TESTS OK | 34.0M instructions |
| **8080EXM** | **all 25 CRC groups PASS** | 2.92B instructions, 23.8B T-states |

**8080EXM is the one that counts.** It runs every instruction against every
interesting operand pair and CRCs the result *including all five flags*, then
compares against CRCs captured from real silicon. It does not care how confident
anybody was. Of its 25 groups, the two worth naming here are `aluop
<b,c,d,e,h,l,m,a>` — which is what proves the `ANA` half-carry rule and the
inverted borrow described above, and which would have failed for a single wrong
operand pair — and `<daa,cma,stc,cmc>`, which is precisely the instruction the
Python prototype's own notes admitted was "complex, not fully tested".

**The T-states are corroborated independently of the CRCs.** SuperSoft's own
documentation says CPUTEST's timing section takes about two minutes on a 2 MHz
8080. Our run of it costs 255,660,114 T-states, which at 2 MHz is **127.8
seconds** of simulated time. Nothing in the CRC checks constrains that number —
it comes out right because the cycle counts are right, and it is the only
evidence we have that they are.

## Open questions

- **The interrupt-acknowledge T-state.** The 8080's `INTA` machine cycle is longer
  than a normal opcode fetch, so an interrupt-driven `RST` should cost slightly
  more than the 11 T-states we charge it. The exact figure is not stated in the
  manuals to hand. **We charge the instruction's ordinary T-states and no more**,
  rather than invent a number — it is a fraction of a percent, and it is written
  down here instead of being guessed at.
