# Theory of operation

This chapter is about what is actually going on inside the machine. It assumes you have the
source, and it names files: `src/core/bus.h`, `src/core/board.h`, `src/core/value.h`,
`src/core/machine.h`, and [`DESIGN.md`](../../DESIGN.md), which is the document all of this
was argued out in.

The next chapter builds a board — a lamp latch on port `FF`. Everything here is what that
board is standing on.

## The whole architecture, in one sentence

> **Boards respond to bus cycles. The CPU originates them.**

That is not a slogan. It is the shape of the code, and everything else in this chapter is a
consequence of it.

The two concepts are separate types, and they live together in `src/core/bus.h` rather than
with the CPU:

```cpp
class BusMaster {
public:
    virtual StepResult step(Bus&) = 0;
};
```

A CPU board is **both**: `Cpu8080Board : public Board, public BusMaster`. It is a card you can
pull out with your hand (`BOARDS REMOVE cpu0` works, and a machine with no processor in it is
a real machine — it is the one the monitor drove before the 8080 existed), and it is also the
thing that drives cycles onto the backplane.

**The payoff is DMA, and it is free.** S-100 has `pHOLD`/`pHLDA` precisely because a backplane
can have more than one master. A DMA board, such as the Tarbell double-density controller or the
CompuPro Disk 1, *has* a `BusMaster`. When the board is granted the bus, that `BusMaster` drives
the very same cycles through the very same interface the CPU uses. **DMA is never a special path
bolted onto the bus.** If you find yourself writing one, the model has already gone wrong.

It is also why `BREAK MEM W 0100` catches a DMA write. A cycle is a cycle; nothing on the
backplane records who originated it. There is deliberately **no `origin` field** on `BusCycle`,
and `src/core/bus.h` says why: a real backplane cycle carries no such tag, which is exactly why
a front-panel `DEPOSIT` is indistinguishable from a CPU write, and why a real ROM ignores both.

## The bus carries signals. It does not invent behavior.

The second rule, and the one the bus header exists to enforce:

> The bus arbitrates no overlay, vectors no interrupt, knows no bank, and has never heard of
> ROM.

It picks no winner between two cards. It does not hand the CPU an interrupt vector. It does not
route reads to one board and writes to another. Every one of those lives in a board.

When you are tempted to add `if (board is a ROM)` to `Bus`, **you have found a bug in your
board instead.** There is exactly one thing the bus does that no board does, and §4.6.1 of
DESIGN.md pins it down: it supplies `0xFF` when nobody answered. That is the entire bus/board
overlap, and it stays that size.

> **This is the Altair bus, not IEEE-696.** The `BusCycle` above carries an 8080 status
> `Cycle`, a 16-bit address, and separate in/out data — the 1975 bus, not the 1983 standard
> that folded the data lines to 16 bits, stretched the address to 24, and grounded the
> front-panel PROTECT / sense-switch pins this simulator's `fp` board relies on. That is a
> deliberate line, not a gap to close later; **DESIGN.md §4.0** argues it out, including why an
> Altair board and a 696 board cannot honestly share one backplane.

## A bus cycle, end to end

```cpp
enum class Cycle { MemRead, MemWrite, IoRead, IoWrite, IntAck };

struct BusCycle {
    Cycle type = Cycle::MemRead;
    uint16_t addr = 0;   // memory address; for I/O the port is addr & 0xFF
    uint8_t data = 0;
    bool phantom = false;
    uint8_t status = 0;  // the 8080 status word: M1, STACK, MEMR ... (Status8080)

    uint8_t port() const { return (uint8_t)(addr & 0xFF); }
    bool isWrite() const { return type == Cycle::MemWrite || type == Cycle::IoWrite; }
};
```

Five cycle types. `IntAck` is one of them, and that is load-bearing — see interrupts, below.

`data` is valid on a write. **On a read it is zero while the cycle is in flight** — nobody has
driven the bus yet when `decodes()` and `read()` are asked, so there is nothing honest to put
there — and it is **back-filled** with the byte that came back (a board's, or the floating bus's
`0xFF`) before `snoop()` and the observers see it. `Bus::settle()`.

`status` is the 8080 status word, the eight status lines of the S-100 bus. The `Status8080` enum in
`src/core/bus.h` names the bits. Two of them tell you something that `type` does not:

| Bit | The cycle is | Note |
|---|---|---|
| `StM1` | an opcode fetch | Clear on a read of an instruction's operand bytes |
| `StStack` | a stack read or write | A Z80 has no STACK output, so a Z80 never sets it |

Only the processor knows these two, so the processor sets them. `settle()` adds the bits that
follow from the cycle type, such as `StMemR`. In `read()` and `write()`, `status` holds only what
the bus master set. In `snoop()`, the word is complete.

The bus runs each cycle in three passes:

| Pass | What it does |
|---|---|
| 1 | Ask every board whether it pulls `PHANTOM*` → set `BusCycle::phantom` |
| 2 | Ask who `decodes()` this cycle. Exactly one should answer. Nobody → `0xFF`. |
| 3 | `settle()`: show the completed cycle to every board that asked to see it, and record it for `HISTORY` during a run. |

Carrying a signal, running a decode, and letting the cards watch. **No decisions.**

## The decode is cached, because on real hardware it is wired

A card's address decoder is combinational logic — a PAL, a row of gates — wired to the address
lines and to the status strobes `sMEMR`, `sINP`, `sOUT`. It does not *answer a question* once
per cycle. It **settles**, and it only changes when something latches: a bank strap, `PHANTOM*`,
a card pulled from the backplane.

So the bus asks the same questions of the same boards in slot order, and asks them **once**,
storing the answer in four tables:

```cpp
struct Slot {
    Board* who = nullptr;   // the single board that drives. null: nobody -> floats 0xFF
    bool phantom = false;   // PHANTOM* as resolved for this page and this cycle class
    bool slow = false;      // more than one driver. Contention: take the exact path.
    int16_t handle = -1;    // the board's number, for the HISTORY record
    uint8_t* mem = nullptr; // the board's flatStore(), if it has one
};

Slot memRead_[256], memWrite_[256];
Slot ioRead_[256], ioWrite_[256];
```

One entry per **256-byte page** for memory, one per **port** for I/O, per cycle class. A decode
is now a table lookup, not a walk over every board in the machine.

The board still owns the entire decision. The bus still invents nothing. It just stopped asking
sixty-five thousand times a second — and stopped asking cards questions they are not even wired
for. An I/O-only 2SIO used to be asked to decode every memory read, and its first act was to
throw the question away. **A real 2SIO has no connection to the memory read strobe. It is not
in that conversation.**

Three consequences follow, and all three are things you can get wrong.

### `decodes()` must be pure

```cpp
virtual bool assertsPhantom(const BusCycle&) const { return false; }
virtual bool decodes(const BusCycle&) const { return false; }
```

**Same board state, same cycle → same answer, and no side effects.** Both of these are
combinational. The bus calls them several times per cycle — once to resolve the signal, again
inside each board's own decode — and then it *caches the result*.

A `decodes()` with a side effect in it is a bug that will not surface for a month. It will fire
the right number of times on the day you write it and the wrong number of times forever after,
because the number of times the bus asks is an implementation detail of a cache. Latch nothing
here. The clocked half is `snoop()`.

### If your decode changes, say so

```cpp
void decodeChanged();   // "my decode just changed" -- sets a dirty flag on the bus
```

A bank strap moved. A `PHANTOM*` jumper moved. A chip came out of a socket. The board went
`enabled = false`. **Call `decodeChanged()`.** Forget, and the tables go stale and the machine
lies quietly, which is the worst failure mode there is.

You mostly get this for free: `setProperty()` — the one path by which any property is *ever*
set, from `SET`, from TOML, from `BOARDS ADD`, from MCP — calls `configChanged()` on the board
after every successful set, and the default `configChanged()` calls `decodeChanged()` and
`intChanged()`. You call it by hand for changes that do not come through a property: a guest
`OUT` that moves a bank strap, a boot ROM switching itself out.

And it is not left to trust. `Bus::setVerify(true)` re-derives the decode the slow way on every
single cycle and screams the moment it disagrees with the table. The unit suites run with it on
permanently; the 8080 validation gate runs with it over 2.9 billion instructions. **It is a
proof, not a path** — it is slower than the code it replaced, and that is fine.

### The bus routes by CYCLE TYPE, not just by address

Four tables, not one. That is not an optimization detail — it is the model:

**A card is wired to `sMEMR`, `sINP` and `sOUT` separately.** A ROM famously does not decode a
write *at all*; it does not reject the write, or ignore it, or log it — it never answers the
cycle. So "who answers here" has a **different answer for a read than for a write**, and that
falls out of the model rather than being bolted onto it.

The consequence you will use immediately: **one board can own `IN FF` while a completely
different board owns `OUT FF`, with no contention whatsoever.** That is not a trick. It is what
the Altair front panel actually does. `src/boards/mits-frontpanel.h` decodes exactly this and
nothing else:

```cpp
bool decodes(const BusCycle& c) const override {
    return enabled_ && c.type == Cycle::IoRead && c.port() == 0xFF;
}
```

Its sense-switch buffers are gated with `sINP`. There is no `sOUT` anywhere near them, so an
`OUT 0FFH` **is not the panel's** — it goes unclaimed and the backplane discards the byte,
which is precisely what the hardware does with it. Port `FF` output is therefore a free space
on a real Altair, and it is where the next chapter's lamp board lives.

### `decodeIsPageUniform()` — when a card decodes a low address line

```cpp
virtual bool decodeIsPageUniform() const { return true; }
```

Memory decode is cached one entry per 256-byte page, and that is a **contract on `decodes()`**.
Nearly every card can keep it: S-100 memory decoding comes off the *high* address lines, and a
card selected at 1K or 4K granularity answers a whole page or none of it.

A card that decodes a low address line says `false`. The Tarbell is one: its PROM and its
`PHANTOM*` are gated by **A5**, so it decodes `0000-001F` and *not* `0020-003F`. Those are two
different answers inside page 0. The Turnkey Module and the North Star FPB-A, which decodes 16 bytes
of a page, also say `false`. Say `false` and the bus probes every address of every page you
might be in, and any page whose answer is not uniform is served by the exact, uncached two-pass
path. **You lose nothing but the cache, and only on the pages you actually touch.**

### `readsOnBoard()` — a CPU board that reads its own chip

```cpp
virtual bool readsOnBoard(const BusCycle&) const { return false; }
```

A CPU board with memory or ports on it can answer its own processor's read without the bus. The
board shuts off its data-in buffers, and the processor takes the byte from the chip on the board.
Another board can drive the data-in lines in the same cycle, and nothing reads them. That is one
driver, not contention.

Say `true` for a read that the board takes this way. The bus then counts this board as the only
answer, whatever the slot order, and reports no contention. WHO, `peek()` and the verifier see the
same single answer. The bus asks only for a `MemRead` or `IoRead` that the board decodes. A write
is unchanged: it goes out to every board that decodes it. The Vector Graphic ZCB returns
`decodes(c)`, because its U3 shuts off the buffers for every on-board chip.

### `flatStore()` — a board whose memory is only bytes

```cpp
virtual uint8_t* flatStore() { return nullptr; }
```

A board that returns its 64K store here lets the bus move the byte itself. During a run, the bus
calls neither `read()` nor `write()` for a page that this board answers alone. This is most of the
speed of the simulator.

A store is a promise about **every** memory cycle that the board decodes:

- A read gives `store[addr]`, and a write puts the byte in `store[addr]`.
- Neither one has another effect: no latch, no wait state, no message.
- The store stays at the same address for the life of the board, also at POWER and at RESTORE.

`decodes()` still says which pages the board answers. The `memory` board returns its store.
`bankmem` returns null, because its address selects a different byte in each bank.

Some conditions turn the fast path off for the whole machine: a `BREAK MEM` or a `BREAK IO`, a
`TRACE`, or a board that watches every cycle. The bus then calls `read()` and `write()` as usual, so
write both functions. `DESIGN.md` §4.7 has the full list.

**To check the promise, call `bus.setVerify(true)` in the test of the board.** The bus then compares
the store with the board on each cycle, and stops the program if they are different.

### `snoop()` — the clocked half, and the only place you may latch

```cpp
virtual bool wantsSnoop() const { return false; }
virtual bool snoopsLastCycleOnly() const { return false; }
virtual void snoop(const BusCycle&) {}
```

**Every board sees every cycle. That is what a backplane IS** — the address bus is not addressed
*to* anyone, it is simply present, and any card may watch it whether or not it answers.

`snoop()` is called exactly **once per cycle, after it completes**, with `data` back-filled. It
is the **only** place a board may latch what it saw. It is opt-in via `wantsSnoop()`, because
calling a do-nothing virtual on every board on every cycle was pure ceremony.

**A board that watches every cycle turns off the fast path for the whole machine.** If your
`snoop()` only overwrites a latch, and nothing reads the latch before the run slice ends, return
true from `snoopsLastCycleOnly()`. During a run, you then get one call for each slice, with the last
cycle of the slice. Return false if a cycle in the middle can change what the board does, or if the
guest can read the latch. The comment in `src/core/board.h` has all the conditions.

The front panel says yes, and it is the clearest example of why the hook exists: **its lamps are
wired to the backplane.** `FrontPanelBoard::snoop()` is the only place `addrLeds_`, `dataLeds_`
and `status_` are written. The lamps show the last cycle that went by, and nobody can read them in
the middle of a slice. The front panel therefore returns true from `snoopsLastCycleOnly()`.

The bus is not *notifying* anyone here. The cycle was on the backplane the whole time and they
could all see it. This is only where we let them latch it.

#### Which cycle is this?

A board that watches the bus must pick the cycles that it wants. The North Star FPB-A is the
example. It takes its operands from the memory reads of the processor, but not from opcode fetches
and not from DMA cycles. This is the test in `src/boards/northstar-fpb.cpp`, without the part for
the board's own addresses:

```cpp
void NorthStarFpb::snoop(const BusCycle& c) {
    if (c.type != Cycle::MemRead) return;
    // ...
    if (c.status & StM1) return;         // an opcode fetch
    if (bus_ && bus_->hlda()) return;    // a DMA cycle
    take(c.data);                        // the byte that some other board drove
}
```

- **`c.type`** gives the kind of cycle: memory or I/O, read or write, or `IntAck`.
- **`c.status & StM1`** is an opcode fetch. The operand bytes of an instruction are plain reads. The
  immediate byte of `MVI` and the two address bytes of `LDA` are examples.
- **`bus_->hlda()`** is pHLDA, pin 26. It is high while a DMA board has the bus. It is a wire that
  every board can read, so `BusCycle` still has no `origin` field. Read it in `snoop()`, while the
  cycle is on the bus.

**A board also sees its own cycles.** The bus calls `read()` or `write()` first, and then `snoop()`
for the same cycle. The FPB-A uses this order. One read can be both DATAIN and RESTART: `read()`
gives the response, and then `snoop()` starts the board again. If your own cycles do not count, test
the address and return.

**If the answer of `wantsSnoop()` changes, call `decodeChanged()`.** The bus keeps a list of the
boards that watch, and makes it again with the decode tables. The FujiNet board is the example. It
watches only until its power-on jump is complete, and then the fast path is available again.

### `peek()` — look without touching

```cpp
virtual bool peek(uint16_t addr, uint8_t& out) const { return false; }
```

**A `read()` may CONSUME.** An `IN` from a UART's data port takes the byte and the guest never
sees it again. So `DISASM`, `TRACE` and the debugger's register display are built on `peek()`,
never on a read — a disassembler that ate the console's input the first time someone
disassembled a page with a UART mapped into it would be a debugger you could not trust.

`peek()` runs the same decode, `PHANTOM*` and all, so a shadowed board is invisible to it
exactly as it is to a real read. It just never strobes anybody.

A board that cannot answer without side effects returns `false`, **and that is an honest answer,
not a failure**: the byte on a real bus is only defined *during* a cycle. The caller shows `FF`,
which is what the bus would have floated to.

## The floating bus — one rule, three consequences

> **If no board drives the bus, it floats high. Every read of an unmapped address or port
> returns `0xFF`. Writes go nowhere.**

One rule. Three things that would otherwise each need a special case fall straight out of it:

| Situation | What happens | Why it matters |
|---|---|---|
| Unpopulated memory | reads `0xFF` | Period software **sizes memory by reading**. Return `0x00` and every machine looks like it has 64K, and CP/M builds itself wrong. |
| Unmapped I/O port | reads `0xFF` | A guest probing for a board that is not there gets the answer real hardware gives it. |
| `IntAck` with nobody driving | reads `0xFF` = **`RST 7`** | The famous one. See below. |

**With no vector card in the machine: a board pulls pin 73, the CPU runs an `IntAck` cycle,
nobody claims it, the bus floats, the CPU reads `FF` — and `FF` is `RST 7`.** That is not a
fallback anybody coded. It is what a real Altair does, and it is why the PMMI's factory jumper
straight to pin 73 yields `RST 7` with no vector logic anywhere in the machine.

Model the floating bus honestly once and all three are free. Fake any one of them and you will
fake the other two differently.

**Therefore no board may ever manufacture `0xFF`,** and in particular no board may seed its own
store with it. A RAM chip does not power up holding `FF`; it powers up holding whatever it feels
like, which is what `fill = random` is for. Seed a board's store with `FF` and `DUMP` shows `FF`
for a board whose RAM is fine, `FF` for a board whose RAM was never filled, and `FF` for a board
that **isn't in the machine**. One symptom, three causes. The moment a board can produce `FF`,
the only signal the bus has stops being a signal. `tests/test_boundary.cpp` enforces it.

## Interrupts

Two wires' worth of interface, and the same rules apply to both.

```cpp
virtual bool    assertsInt() const { return false; }   // pINT, S-100 pin 73
virtual uint8_t assertsVi()  const { return 0; }       // VI0-VI7, pins 4-11, as a BITMASK
virtual bool    watchesVi()  const { return false; }   // an interrupt controller says yes
virtual int     intWinner()  const { return -1; }      // ...and it names the line that wins
void            intChanged();                          // "my pin may have moved"
```

NMI* has its own pair, `assertsNmi()` and `nmiChanged()`, with the same rules.

### An interrupt is a LEVEL, not an event

A UART with a character waiting and its interrupt jumper installed says `true`, **and keeps
saying `true` until the guest reads the character.** There is no queue, so a board cannot
"lose" an interrupt — there was never a queue to lose it from.

Both of these are **combinational and pure**, exactly like `decodes()`. `assertsInt()` reports
the settled state of a pin, computed from the state of the chip and nothing else. It does not
advance a receiver, take a byte off a line, or do any work the guest has not paid for.

**It used to do all three**, and there was a whole section of DESIGN.md defending it. The 6850
has to notice a character has finished arriving, which happens on the chip's own clock with no
help from the CPU — and being asked `assertsInt()` was the only thing that ever woke the card
up. **The poll was serving as the card's clock.** That work moved to where it belongs: a
`Clock` deadline the card sets for itself, and `pump()`. Read §4.4.1 of DESIGN.md before you
are tempted to do work inside one of these.

### `assertsVi()` is a bitmask, not a level

Bit *n* means "I am pulling VI*n*". It is a mask and not a level because **a card can pull two
lines at once**: the 88-SIO straps its input device and its output device independently, and
the manual is explicit that they may sit at different priorities. Both can be asking in the same
instant — a character has arrived *and* the transmitter has gone empty. A single `int` level
would have to pick one and drop the other, silently, and only when both fired. That is the worst
possible way to lose an interrupt.

Where a card's request is soldered is a **bus strap**, spelled the same on every card in the
machine (`src/core/board.h`):

```cpp
enum class IrqJumper { None, Int, Vi0, Vi1, Vi2, Vi3, Vi4, Vi5, Vi6, Vi7 };
Property irqJumperProperty(std::string name, std::string help, IrqJumper& j);
```

Use `irqJumperProperty()` and your board gets the same ten choices, the same spelling, the same
tab completion, and a `SHOW BUS IRQ` line — and a card with *two* straps gets them both for
free.

### The bus does not poll. It keeps the wire.

`Bus::intPending()` used to walk the backplane and ask every card `assertsInt()`, **once per
instruction** — sixty million times a second, to compute a boolean that changes maybe a thousand
times a second. It was the single largest per-instruction cost left in the simulator once the
decode was cached, and it *grew with every card you added*.

Now the board **pulls the pin** and the bus keeps a running wire-OR: `intCount_` for pin 73, and
`viCount_[8]` plus a `viMask_` for the eight VI lines. Reading pin 73 is one integer test, flat
in the number of cards.

The two hard-won rules turn out to be one rule:

| | combinational, pure | "it moved" | what the bus keeps |
|---|---|---|---|
| address decode | `decodes()` | `decodeChanged()` | a page table |
| interrupt | `assertsInt()` | `intChanged()` | a wire-OR count |

> **A board's outputs are pure functions of its state. When its state changes, it says so. The
> bus caches the rest.**

**Call `intChanged()` after anything that could move the pin**: a register written, a character
taken off the line, a deadline coming due, a jumper moved. A spurious call costs a virtual call.
**A missing one hangs the guest forever**, waiting for an interrupt that already happened — and
it presents as *"the emulator locks up sometimes"*, which is worth a week of anyone's life.

So it is not left to trust either. `Bus::setVerify(true)` re-derives the **whole** wire — pin 73
and all eight VI lines — from every board's `assertsInt()`/`assertsVi()` on every instruction,
and aborts the moment a board disagrees with the cache.

One call covers all nine wires on purpose. A board does not know which wire its jumper is in
today, and a card that had to announce each wire separately would eventually forget one.

### Where the vector comes from

Nowhere in the bus. **The vector comes from whoever claims the `IntAck` cycle — like any other
cycle.**

That is the whole design. `watchesVi()` and `intWinner()` belong to an interrupt controller, such as
the 88-VI: it watches the eight lines, applies its own priority and its own mask, drives pin 73 itself, and
then claims `IntAck` and jams an `RST n` onto the data bus. It is an **ordinary board**. It has
no special privileges, and neither will any new interrupt controller you invent — which is the
point of the project.

`watchesVi()` exists because a card that *pulls* a VI line announces it, but the card *watching*
those lines is a third party who was told nothing and whose own pin 73 has just gone stale. The
bus calls `intChanged()` on each watcher when a VI line actually moves. `intWinner()` exists so
`SHOW BUS IRQ` can say *which* line wins without the monitor knowing what an 88-VI is — the
alternative was a `dynamic_cast` in the monitor, and **the monitor does not get to know about
cards.**

One processor board has the encoder on it. The PolyMorphic `polycpu` watches the VI lines and drives
the INT pin of its own 8080 through `Cpu8080::setIntPin()`. Pin 73 does not reach that processor. It
claims `IntAck` like any other board. `viRst()` gives the vector of each line, which is reversed on
this board.

## DMA — a board that asks for the bus

```cpp
virtual bool       requestsBus() const { return false; }   // pulling pHOLD, pin 74?
virtual BusMaster* busMaster()         { return nullptr; } // who drives after the grant
void               holdChanged();                          // "my pHOLD pin may have moved"
```

`requestsBus()` is a level, pure and combinational, like `assertsInt()`. The bus caches it, so
**call `holdChanged()` after anything that could change it.** Without the call, the transfer never
runs, and there is no message.

The run loop looks at pHOLD between two instructions. It sets pHLDA high and calls `step()` on the
board's `BusMaster` until `requestsBus()` is false. It adds the time of each step to the clock, so
the processor loses that time.

- **The board decides the size of the transfer.** Keep `requestsBus()` true for the whole block, and
  the block goes in one grant. Make it false after one byte, and set a `Clock` deadline to ask
  again. The processor then runs between the bytes.
- **Slot order is the priority** when two boards ask at the same time.
- **The board *has* a `BusMaster`. It does not inherit one.** A board that inherits `BusMaster` is a
  processor board to `Machine::masters()`.

The Tarbell double-density controller (`src/boards/tarbell.cpp`) and the CompuPro Disk 1
(`src/boards/compupro-disk.cpp`) are the examples. `DESIGN.md` §4.5 has the reasons.

## Memory, ROM, and `PHANTOM*`

A memory card is **a list of regions**, not an address range: RAM here, a ROM socket there, an
empty socket between them. One card can occupy two separate ranges, because a real one does.
`SHOW BUS MAP` is per-*range*, not per-board, for that reason. It is also the bus as it is
*now*: the monitor takes each range from the board's `memMap()` and asks `Bus::respondersTo()`
which of its addresses the board answers, for a read or for a write. A PROM that the guest has
switched out has no row. A range with `whole` set prints in one row if the board answers at any
address in it. `memMap()` itself is a fixed description of the board, and
`SHOW MACHINE` prints it unchanged.

**An empty socket decodes nothing.** It does not read as zero — it floats to `FF`, like anything
else nobody drives.

### `PHANTOM*` is a signal a board pulls

`PHANTOM*` is **S-100 pin 67**, a line any board may pull low.

```cpp
virtual bool assertsPhantom(const BusCycle&) const { return false; }
```

A boot ROM pulls it. A memory board **strapped to honour it** takes *itself* off the bus for
that cycle — it returns `false` from its own `decodes()`. **The bus picks no winner.** The
overlay is *emergent*: the ROM is the only board still answering, because the RAM switched
itself off.

That is the entire overlay mechanism, and it is how a boot PROM shadows RAM at `FF00` and then
gets out of the way (`setEnabled(false)`, usually as its last act, usually triggered by the boot
code writing to the ROM card's own port — an ordinary `OUT` the card decodes).

Two things fall out of it that you must not re-derive by hand:

- **A shadow is not contention.** `Bus::respondersTo()` returns every board that *actually*
  decodes, so a phantomed-out board does not appear in it, and `SHOW BUS CONTENTION` stays
  quiet. Contention is decided *after* the phantom pass, on who is really driving. Two cards
  *registered* at one address is normal and correct — that is what a boot ROM over RAM **is**.
- **A card must not switch itself off with a signal it is itself driving.** The memory board's
  decode carries a `!assertsPhantom(c)` clause for exactly that, and its absence was a real bug
  in the default machine: the ROM pulls the pin, honours the pin, disappears, and reads back
  `FF` off its own floating bus.

**`PHANTOM*` is a LEVEL**, and the asserting card has no opinion about writes. **The read/write
distinction lives on the *honouring* board** — which is why the memory card's jumper is
`honors_phantom = none | read | all` and not a `bool`. `read` means *stop answering reads, keep
answering writes*, so the byte lands in the RAM under the shadow. That is what lets a Tarbell
bootstrap write the sector it is loading into the very RAM its own PROM is covering.

### The PROM burner

A bus write cannot program a PROM. On real hardware, you take the chip out and put it in a
programmer, and that is not a bus operation. `Machine::burn(addr, v, why)` is that programmer. The
monitor calls it when the operator writes to ROM.

`burn()` reaches the chip through `MemoryBoard::poke()`, which takes a **bus address**, `0000` to
`FFFF`. There are no board-local offsets. To write in another bank, select the bank first, as the
guest does.

`poke()` is on the memory board and not on `Board`. Your board needs nothing for the burner.

## Reflection is the keystone

```cpp
virtual std::vector<Property> properties() = 0;

struct Property {
    std::string name;                   // "baud", "phantom", "honors_phantom"
    std::string help;                   // one line, shown by SHOW
    Kind kind = Kind::Int;              // Int | Bool | Str | Enum

    std::vector<std::string> choices;   // Kind::Enum -- also feeds tab completion
    long long min = 0, max = 0;         // Kind::Int; min==max means unbounded
    int radix = 10;                     // 16 for addresses, so SHOW reads right
    std::string unit;                   // "Hz", "bytes" -- display only
    bool irqJumper = false;

    std::function<Value()> get;
    std::function<bool(const Value&, std::string& err)> set;
};
```

`SET`, `SHOW`, the TOML loader, `CONFIG SAVE`, the MCP tool schemas, tab completion **and the
manual's generated board reference** are all written **once**, against this. They know nothing
board-specific.

**There is no second schema anywhere.** A board's TOML keys *are* its properties. A board added
next year is configurable, scriptable, agent-drivable and documented **the day it lands**, and
none of those six consumers changes a line.

The cost of that is that a property has to carry enough metadata to validate, render and
describe itself. That is the whole trick, and it is why `radix` is there: `PORT=10` is port
`0x10` and `BAUD=9600` is nine thousand six hundred, because the property said so.

Three things to get right when you write one.

**A property with no setter is read-only.** Live pin state, a derived value, a lamp. Leave `set`
empty — **and that absence is the only signal any consumer has.** A setter that always refuses
would stop a `SET`, and simultaneously fool `SHOW`, `CONFIG SAVE`, the MCP schema and the
generated docs, all four of which read the *presence* of the function. Do not write one.

**There is no config-time-only property.** Every property can be set, always. You can only type
at the prompt when the machine is stopped — that is the front panel's STOP switch, and there is
no moment at which a `SET` races a running CPU. And on real hardware the gate would be a fiction
anyway: a card being worked on sits on an **extender**, out where you can reach it, and its
jumpers get moved with the power on.

**`boardUnitProperties()` is for a real sub-thing with its own settings.**

```cpp
virtual std::vector<Property> boardUnitProperties(const std::string& unit) { return {}; }
```

A board overrides `boardUnitProperties()`. Every caller reads the non-virtual
`unitProperties()`, which is the board's list plus the keys that every unit of a kind shares and
that the base adds. Today that is one key: `title` on a `UnitKind::Serial` unit (issue #940).

The two halves of a 2SIO are **two independent 6850s** with their own crystals' worth of
jumpers — independent baud rates, independent transforms — so they are units, and `SET sio0:a
BAUD=9600` reaches one of them. Folding them into `properties()` as `a_baud`/`b_baud` would work
for a 2SIO and fall apart on the first card with eight ports. Most boards return `{}` here, and
that is fine.

A unit is a **name and a kind** (`UnitDef`, `UnitKind::{Disk, Rom, Serial, Tape, Cpu}`), never
an index — so `MOUNT dj:drive0`, and mounting a disk image onto a serial port is an *error with
a sentence*, not undefined behaviour that half-works. `units()` is the only list; `SHOW`,
`MOUNT`, `CONNECT`, the MCP schemas and tab completion all read it, so they cannot disagree
about what exists.

## Reset is two different events

```cpp
enum class Reset {
    PowerOn,  // POC* -- pin 76. Nothing in software can assert it; only the power supply.
    Bus       // RESET* -- the front-panel button. Warm.
};

virtual void reset(Reset) {}
virtual void power() {}
```

Mixing these up is the classic source of *"works from power-on but not from the reset button."*

**Neither reset clears memory. Only removing power does.** That is not a nuance, it is the rule,
and the memory array is the proof: **a RAM chip has no POC\* pin.** Its contents are
indeterminate at power-up because *the chips just powered up*, not because a signal arrived. A
`Reset::Bus` leaves memory intact and leaves media mounted and streams connected.

`power()` is the only thing that loses RAM and re-reads ROM images.

**What each signal does is a fact about your board, and it comes from the manual.** It is
tempting to scrub the card clean on `RESET*` because it feels safe, and it is exactly backwards:
**a card that resets more of itself than the reset line physically reaches is inventing a machine
nobody built, and the invention is destructive.**

The 88-2SIO proves it. The **MC6850 has no RESET pin** — 24 pins, and RESET is not among them —
so `RESET*` reaches that card's address decoding and *nothing else*. This tree used to reset both
ACIAs anyway, throwing away the guest's word format and interrupt enables and eating a byte out
of the receive register, on a card where a real bus reset would have preserved all of it.

The memory card is the model to copy: **it clears its bank latch on either reset and touches not
one byte of RAM.**

Your board's `.md` must say concretely what each of the two does to it. That is a gate, not a
nicety (DESIGN.md §14).

## Lifecycle, time, and the host

### `pump()` — the one door to the outside world

```cpp
virtual void pump() {}
```

Give the host a turn: accept a socket connection, drain a keyboard. It is called **once per time
slice by the run loop, and NEVER from inside a bus cycle.**

**That seam is what keeps a board pure.** `read()` and `write()` are pure computation over the
card's state; anything that has to *talk to the outside world* happens here, at a known point in
emulated time. That is what would let a recorded session replay identically instead of depending
on when the host scheduler happened to deliver a packet.

Boards must **never** touch a socket, a file handle or `termios` directly. Everything they need
from the host comes through the services in `src/host/` and `src/platform/`.

### `Clock` — emulated time

Time is measured in **T-states**, never milliseconds, and it advances **only when the CPU
retires an instruction, by exactly the count the CPU reported** (`StepResult::tStates`).
`Machine::clock` is the one clock; a board is handed it by `attachClock()` when it goes into the
backplane.

A board never reads the host's time for something that the guest can time, except through the two
classes in [Real time](#real-time-hostticker-and-busclock), below. That is what makes the guest's
sense of time and a card's sense of time *the same sense of time* — a UART's idea of when a
character has finished going out is derived from the very instruction stream the guest is timing it
against, so the two cannot drift.

A card with nothing time-dependent on it never looks at the clock, and most don't. A UART
absolutely does: **TDRE is a deadline, not a flag.** Two facilities, and they answer different
questions:

- **`Clock::at()`/`after()`** — a *deadline*: something emulated time already knows is coming. A
  character finishing transmission. A sector arriving under the head.
- **`pump()`** — a *keystroke*, which is not in emulated time at all and which nothing could have
  scheduled.

The 6850 needs both, in the same function: `pump()` takes the byte off the line, and if the line
has not yet had time to deliver it, sets a deadline for when it will.

**To convert a real time or a rate to T-states, use the clock's rate.** `hz()` is the rate of the
processor's crystal. `tStatesPer(9600)` is the number of T-states in 1/9600 of a second.

**`hz()` is never 0.** With `clock_hz = 0` the machine runs flat out, and `hz()` is 2 MHz. The
T-states are the same as on a 2 MHz machine, and the host runs through them as fast as it can. A
board therefore needs no special case for `clock_hz = 0`. `free()` tells you that the machine runs
flat out, but few boards need to know.

**`now()` moves at the end of an instruction, not inside it.** Two bus cycles of one instruction see
the same `now()`. A time that you measure between two cycles can be wrong by one instruction.

If only the guest can see that a board is ready, by reading a status port, the board needs no
event. Store the T-state at which the board is ready, and compare it in `read()`:

```cpp
// The work takes `us` microseconds.
readyAt_ = clock_->now() + us * (uint64_t)clock_->hz() / 1000000;

// In read():
const bool ready = clock_->now() >= readyAt_;
```

`readyAt_` is one integer, so `serialize()` writes it as it is. Use `at()` or `after()` only when
something must happen with no bus cycle, such as an interrupt.

**The crystal is on the CPU card**, so `clock_hz` is that board's property. There is no machine
clock and there must never be one again — a machine-level copy would be a second place to say one
thing, and the day the two disagreed the machine would run at whichever was written last.

### Real time: `HostTicker` and `BusClock`

Flat out, T-states go by much faster than real time. A clock/calendar that counted them would run
fast. Choose the source of time by what the guest uses it for:

| The timing is | Use | Example |
|---|---|---|
| a clock/calendar, or a tick from a source that is not the processor's crystal | `HostTicker` (`src/core/hostticker.h`) | the RTC-100's seconds |
| a count of the bus CLOCK, pin 49, always 2 MHz | `bus_->busClock()` (`src/core/busclock.h`) | the CompuPro SS-1's 8253 |
| a delay that the guest measures against its own work or its own disk | T-states, as above | a disk, a UART |

A tick can be in the last row too. The PolyMorphic `polycpu` has a 60 Hz line clock, and its disk ROM
uses the tick to time the motor. It calls `HostTicker::followEmulatedWhenFree(true)`, so that the
tick and the disk use the same time. `DESIGN.md` §7.5 has the rules.

### `drainLog()` — what the card wants said out loud

```cpp
virtual std::vector<std::string> drainLog();   // the default says nothing
```

A bank select it could not decode. A ROM that failed to load. A sector whose checksum did not
match. Drained by the monitor after every command and after every run, and cleared by the
draining; MCP returns the same strings as structured data.

Return the messages of the board and of its chips. **Do not drain the board's lines.**
`Machine::drainBoardLog()` does that for every unit that has a stream, and puts `id:unit:` before
each message.

It is on `Board`, and it is virtual, because it used to be a `dynamic_cast<MemoryBoard*>` in
`Machine::drainBoardLog()` — which meant a disk controller with something to say about a bad
sector **had no way to say it**. A general facility with one card's name compiled into it is a
bug, every time.

## A chip is not a card

`src/chips/` holds the parts that get soldered onto more than one card: `mc6850.h` (both halves
of the 88-2SIO), `uart1602.h` (the COM2502 — the 88-SIO and the 88-ACR), `wd17xx.h` (the FD1771).

**Each chip is modelled from its DATA SHEET. Each board is modelled from its MANUAL.** A chip
built instead from the one BIOS that happens to drive it implements exactly the subset that BIOS
touches and quietly gets the rest wrong — and it looks finished while doing it.

**A chip knows nothing about S-100.** It has a clock, some pins, and (if it moves bytes) a
`ByteStream`. What it talks to is an **interface, never a file**: `Wd1771` has a `FloppyDrive`
— STEP, DIRC, TR00, WPRT, READY, IP, with a drive on the far end. It owns no image, no geometry
and no host file, and it has **no drive-select and no side-select pin**, because the FD1771
hasn't got either. Which drive those pins reach is a **latch on the card**. That absence is the
chip/board seam stated in silicon.

**And the seam is not "the chip does the work and the board forwards to it."** The 88-SIO's
status word is **inverted** and the 88-2SIO's is not. A shared UART class with a `bool invert`
on it is *precisely* the bug `src/chips/` exists to prevent — so those two cards share **no
code**, on purpose. What permits sharing is being **the same part**, not filling the same role.

**Where the seam falls is a fact about the chip, not a house style.** The chip is what the data
sheet describes, at its pins, in true sense. Everything between those pins and the S-100 bus —
the inverting buffers, which bit each signal lands on, the interrupt-enable flip-flops that live
in a *different IC*, the port decode — is the **card's**, and it stays on the card.

## Where this leaves you

You now know what a board is: a thing that is asked four pure questions (`assertsPhantom`,
`decodes`, `assertsInt`, `assertsVi`), that is *told* two things (`read`, `write`), that may
watch the backplane (`snoop`), that describes itself (`properties`), and that gets a turn to talk
to the host at one known point in emulated time (`pump`). Everything else on the vtable is a
detail of one of those.

You also know the traps: a decode with a side effect in it, a decode that changed without saying
so, a missing `intChanged()`, a card that resets more of itself than the real one does, and a
board that manufactures its own `0xFF`.

**That is enough to write a board. The next chapter writes one** — a lamp latch on `OUT FF`,
which is free precisely because the front panel decodes `IN FF` and nothing else.
