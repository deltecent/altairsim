<!-- GENERATED FROM THE PROGRAM ITSELF. Do not edit by hand.
     Every default, range and description below is printed from the same tables the
     monitor resolves against, so it cannot disagree with the program you are running. -->

# Every monitor command

**Commands resolve by prefix, and the first match wins.** There are no aliases and
no fixed abbreviations: the shortest prefix that reaches a command is derived from
the table's order, so it is shown here as `D[UMP]` — type the part before the
bracket. (`?` is the one true alias, for `HELP`.)

**`.` repeats your last command.** It runs quietly, with no echo, so a single
keystroke walks the continuing verbs forward: `DI` disassembles a screenful, then
`.` `.` `.` keeps going; the same holds for `DUMP` and `STEP`.

**Numbers:** on the wire is **hex** (addresses, ports, bytes); never on the wire is
**decimal** (counts, widths, sizes). `0x`/`$`/`h` force hex, `0o`/trailing-`q` force
octal, `#` forces decimal, and a `K`/`M` suffix is always decimal. `SET CONSOLE
base=octal` makes the wire class read and print in **split octal** (each byte its own
`000`–`377` group, an address as two of them) — the MITS front-panel convention;
`base=hex` is the default. Either way both spellings stay typeable.

The commands are **grouped by what they do**, and within a group they are in
**alphabetical order**. The abbreviation beside each name is still derived from the
master table's priority order, not from this listing, so it is what you type
regardless of where the command sits here.

## Running the machine

### NEXT — `N[EXT]`

```
NEXT
```
STEP that does not descend. A CALL or RST runs to completion and stops at the
return address instead of stepping into it; anything else is a plain single
step. It is a temporary breakpoint at the return plus a RUN, so the callee is
LIVE -- it can use the console, and ^E (STOP) or ^C stops it. On a HLT that
nothing can end, NEXT does nothing. RESET ends the halt.

```
N  ; over the CALL/RST at PC (else single-step)
```


### NOPASTE — `NOP[ASTE]`

```
NOPASTE
```
Stop a PASTE that is not finished. The part of the file that the guest has not
read is dropped, with any TYPE that waited behind it, and the count is shown.

```
NOPASTE
```


### PASTE — `PA[STE]`

```
PASTE <file>
```
Send a host file to the guest's keyboard, as if you pasted it. TYPE sends a
short text; PASTE sends a file of ANY SIZE. The file is read as the guest takes
the characters, so no character is lost and the file is never held whole. At
the end of the file the keyboard is yours again.

The bytes go as they are in the file -- no line ending is changed. The guest
reads them when it looks at the keyboard, so PASTE before the RUN that starts
the guest is read at its first prompt. A TYPE after a PASTE waits for the file
to end, so the two arrive in the order you gave them.

A relative <file> is found beside the machine file, the same as LOAD.

This puts R.HEX on a CP/M disk. In CP/M, start PIP R.HEX=CON: and press ^E.
Then:

```
PASTE "hostbridge/R.HEX"
RUN
```

When PIP has shown the last line, press Ctrl-Z to close the file.

The keyboard comes first: a key that you press during a paste goes to the guest
before the remainder of the file. ^E stops the machine during a paste, and RUN
continues it. NOPASTE drops it.


### POWER — `P[OWER]`

```
POWER
```
Power cycle. THE ONLY THING THAT LOSES RAM -- a RESET does not, because on
real hardware it does not.


### RESET — `RES[ET]`

```
RESET [CPU]
```
A reset does NOT clear memory. Only removing power does that -- see POWER.
A reset ends a HLT: the PC goes to 0000, and the HLTA lamp goes out.
RESET CPU is a debugging convenience, NOT a real signal: no wire on the
backplane resets the processor and nothing else.


### RUN — `R[UN]`

```
RUN [addr] [UNTIL "text"] [TIMEOUT=<seconds>]
```
Start the machine. `RUN <addr>` is EXAMINE + RUN -- it loads the PC first,
exactly as you would on the panel.

If a unit holds the console, the GUEST GETS THE KEYBOARD -- every key,
including ^C, which a CP/M program is entitled to read. The way back is STOP
(^E), which the host takes before the guest is ever offered the byte, so the
guest cannot disable it. STOP halts the machine -- nothing executes while this
prompt is up -- but it does not DISTURB it: it is not RESET and not POWER, so
every register, every byte and every disk survives, and a bare RUN resumes at the
exact instruction. Stopped is not lost, and the debugger is at its most useful
here: REGS, EXAMINE, DUMP, DISASM and STEP all work at this prompt.

IT RUNS FLAT OUT unless the CPU board has a crystal. `clock_hz` defaults to 0,
so a cassette that took a real Altair 110 seconds comes off in about one. `SET
cpu0 clock_hz=2000000` buys back the 2 MHz machine AND its 110 seconds. What
the guest sees is identical either way -- the tape still costs the same
T-states -- so the crystal buys period FEEL, not period behaviour.

A CRYSTAL IS ALWAYS KEPT: at this prompt, from a script, from a pipe and under
--mcp. A script that must be fast leaves `clock_hz` at 0, or starts with
`SET cpu0 clock_hz=0`. SHOW CLOCK says which: `paced` or `free`.

With no console connected there is no keyboard to hand over: it simply runs,
^C stops it. Either way it stops on a breakpoint or on a HLT nothing can wake,
and it ALWAYS says which.

A HALTED PROCESSOR fetches nothing, so RUN does nothing until RESET. RUN <addr>
refuses any halt, because it cannot move the PC. A bare RUN refuses a HLT that
nothing can end. It continues a HLT that waits for an interrupt (EI, then HLT),
and the interrupt ends the halt.

UNTIL "text" stops the run when the guest prints the text and then waits for
a key. The guest must do both. A CP/M SUBMIT job prints A> before each of its
lines, but it does not wait for a key there. UNTIL "A>" thus stops at the
A> after the last line. The text can use the escapes of TYPE, such as \r.
UNTIL watches the console, so a unit must hold the console.

TIMEOUT=<seconds> stops the run after that many seconds of real time. The
number is decimal. A timeout is a failure, so QUIT then exits with status 1.
Without UNTIL, a run from a pipe stops when its input ends. With UNTIL, it
continues until the text, the timeout, or another stop.

A machine file can run a CP/M job with these. In a TOML "..." string the
backslash doubles:

```
startup = ["RUN FF00 UNTIL \"A>\"", "TYPE \"SUBMIT JOB\\r\"",
           "RUN UNTIL \"A>\" TIMEOUT=600", "QUIT"]
```

```
RUN F800             ; boot the monitor PROM
RUN                  ; carry on from wherever the PC is
RUN FF00 UNTIL "A>"  ; boot CP/M and stop at its prompt
```


### STEP — `S[TEP]`

```
STEP [n]
```
One instruction, with REAL bus cycles through the real decode. Prints one line
per instruction; past 32 it runs quietly and reports. `n` is a count, so it is
decimal. On a HLT that nothing can end, STEP does nothing. RESET ends the halt.

A LINE IS THE STATE AFTER THE INSTRUCTION RAN -- the registers as they now
stand, and the instruction the PC has reached next. So `S 3` prints three lines,
one per step, and the last line is where the monitor has left you: the next
instruction, not yet run.

```
S     ; one instruction
S 10  ; ten of them
```

```
altairsim> DEPOSIT 0 3E 05 06 0A 80 76  ; MVI A,5 / MVI B,0A / ADD B / HLT
altairsim> EX 0
0000  3E  >  00111110
C0Z0M0E0I0 A=00 BC=0000 DE=0000 HL=0000 SP=0000 IE=0 PC=0000  MVI A,05
altairsim> S 3
C0Z0M0E0I0 A=05 BC=0000 DE=0000 HL=0000 SP=0000 IE=0 PC=0002  MVI B,0A
C0Z0M0E0I0 A=05 BC=0A00 DE=0000 HL=0000 SP=0000 IE=0 PC=0004  ADD B
C0Z0M0E1I0 A=0F BC=0A00 DE=0000 HL=0000 SP=0000 IE=0 PC=0005  HLT
```

Three instructions ran, three lines. Each shows the result: A=05 lands on the
line for the MVI that loaded it, and the last line is the HLT waiting, not yet
run. The flags are the 8080's own five, in the Altair's lettering -- Carry,
Zero, Minus, Even parity, Interdigit carry -- and E goes to 1 on the ADD
because 0F has an even number of bits set.


### TYPE — `TY[PE]`

```
TYPE "text"
```
Put characters in the console's input buffer as if they were typed at the
guest -- the same keystrokes the VDM window or a terminal would send. The
guest reads them when it next looks at the keyboard, so they are TYPE-AHEAD:
they wait in the buffer and are not forced on a program that is not reading.

Escapes: \r carriage return, \n line feed, \t tab, \\ backslash, \" quote.
ENTER sends a carriage return, so a command line for the guest ends in \r.

Two more escapes send a key that you cannot put in the text. \^X is Ctrl-X:
\^C is Ctrl-C, \^Z is Ctrl-Z, \^[ is ESC and \^? is DEL. \xHH is the byte
with the hex value HH, and it must have two digits.

```
TYPE "PRINT \"HI\"\r"   ; a line with quotes in it
TYPE "\^C"               ; Ctrl-C, to stop a BASIC program
```

This is how a machine file starts a program the monitor cannot reach. `startup`
runs MONITOR commands; `XE TRK80` is input to SOLOS, a program INSIDE the machine.
Put TYPE before the RUN that starts the guest and the guest reads it at its first
prompt -- in a TOML "..." string the backslash doubles (\\r), because the
config parser keeps one for the command:

```
startup = ["MOUNT sol0:tape1 \"TRK80.WAV\"", "TYPE \"XE TRK80\\r\"", "RUN C000"]
TYPE "XE TRK80\r"  ; type it now, at a running guest
```

A program that clears its keyboard as it starts drops keystrokes sent before it
is ready; TYPE cannot help there, no more than a fast typist could.

TYPE is for a line or two. To send a whole file, use PASTE.

## Examining and changing memory

### COMPARE — `COM[PARE]`

```
COMPARE <range> <addr>
```
Byte for byte, a <range> against the SAME LENGTH starting at <addr> -- memory to
memory, both in the machine's address space. The first 32 mismatches print both
addresses and their bytes; then the total of all of them. COMPARE writes nothing.
It reads through the bus, as DUMP does.

```
COMPARE 0-FF 200        ; page 0 against page 2
COMPARE FF00-FFFF E000  ; the boot PROM against a copy up at E000
```


### DEPOSIT — `DE[POSIT]`

```
DEPOSIT <byte> [ROM] | DEPOSIT NEXT <bytes...> [ROM] | DEPOSIT <addr> <bytes...> [ROM]
```
The front-panel switches DEPOSIT and DEPOSIT NEXT. The PC is the address, as
on the panel:

```
DEPOSIT <byte>             ; writes the byte at the PC. The PC does not move.
DEPOSIT NEXT <bytes...>    ; for each byte, adds 1 to the PC, then writes.
DEPOSIT <addr> <bytes...>  ; loads the PC with <addr>, as EXAMINE does,
                           ; writes the first byte, then does DEPOSIT NEXT
                           ; for each byte after it.
```

The PC stops on the last byte written. To run what you wrote, give its start:
RUN <addr>, or EX <addr> and then RUN.

Each write is a REAL bus write. If no board decodes the address, the byte is
gone, and DEPOSIT says so. With ROM, DEPOSIT burns the bytes into the ROM at
that address instead. A byte is 00-FF. A larger value is an error, and DEPOSIT
writes nothing.

DEPOSIT needs a CPU, as the panel does. On a machine with no CPU, use EDIT,
FILL or LOAD. While the processor is halted, DEPOSIT does nothing. RESET ends
the halt.

```
DE 100 C3 00 F8  ; JMP F800 at 0100. The PC is now 0102
DE NEXT 00       ; 00 at 0103
DE 76            ; HLT at the PC (0103)
```


### DUMP — `D[UMP]`

```
DUMP [<addr>|<range>] [WIDTH=16]
```
Hex and ASCII. A bare address runs to the END OF ITS PAGE, and a bare DUMP
continues from there -- so the rows and the columns both stay page-aligned
however you first landed. WIDTH is a count, so it is decimal.

```
D 100        ; 0100-01FF, a whole page
D 0001       ; 0001-00FF: stops on the boundary, last line full
D            ; the next page
D FF00-FF0F  ; an explicit range means exactly what it says
D 100/20     ; 0100-011F (LEN is part of the address expression: hex)
D 0 WIDTH=8  ; eight bytes per line
```


### EDIT — `E[DIT]`

```
EDIT <addr> [ROM]
```
Interactive DEPOSIT. The prompt shows an address and the byte that is there;
type a new value and Enter writes it and drops to the next byte, bare Enter
leaves it and drops to the next, and '.' returns to the monitor. Runs REAL bus
writes, so it says so if no board decodes the address; ROM burns instead, the
way LOAD ... ROM does -- behind the bus, into the chip that answers there.
If the machine has a CPU, type an INSTRUCTION where a byte would go and it is
assembled in place -- the prompt then drops by the instruction's length, not one
byte. Operands are numbers in the console base (an H or Q suffix overrides); a
bare value is still a plain byte. The 8080 and 8085 assemble in full; the Z80 is
a convenience -- its documented main, CB and ED forms, but not the IX/IY indexed
forms (they carry a displacement) or the relative JR/DJNZ jumps (their byte is a
signed offset from the next address), which report "not implemented" -- deposit
those bytes directly, or use JP.
Look at four bytes, patch two instructions in, and read them back:

```
altairsim> EDIT 100
0100 C3 IN 10       ; assembles DB 10, on to 0102
0102 00 LXI H,FF13  ; assembles 21 13 FF, on to 0105
0105 76 .           ; '.' returns to the monitor
altairsim> DISASM 100 2
0100  DB 10     IN 10
0102  21 13 FF  LXI H,FF13
(needs an interactive or piped session -- with none, use DEPOSIT)
```


### EXAMINE — `EX[AMINE]`

```
EXAMINE [<addr>]
```
One byte: hex, ASCII, and the bits as the panel's LEDs showed them. EXAMINE
jams the address into the PROGRAM COUNTER, just like the panel switch, so
`EX <addr>` also shows the register line and the disassembled instruction the
PC now points at -- what the next STEP will execute. Bare EXAMINE is the
panel's EXAMINE NEXT -- it adds 1 to the PC and shows the byte there, without
the register line. A DUMP does not move the PC.

```
altairsim> EX 100
0100  C3  .  11000011
A=00 ... PC=0100  JMP 0138
altairsim> EX  ; and the next byte, and the next
```

While the processor is halted, EXAMINE does nothing. The panel loads the PC by
giving the processor a JMP, and a halted processor does not fetch it. RESET
ends the halt. DUMP and DISASM still read memory while it is halted.


### FILL — `F[ILL]`

```
FILL <range> <byte> [ROM]
```
Write <byte> to each address in <range>. FILL writes through the bus, so an
address in ROM does not change. With ROM, FILL burns the byte into ROM, as
MOVE, EDIT and DEPOSIT do. The byte must be 00-FF.

```
FILL 0-3FF 00         ; clear the first 1K
FILL FF00-FFFF FF ROM ; burn FF into the ROM at FF00
```


### IN — `I[N]`

```
IN <port>
```
Runs a REAL IN cycle, with real side effects: an IN from a UART's data port
consumes the byte and the guest never sees it. To look without touching, use
WHO IO <port>. Reports whether anybody actually answered.

```
I 10  ; port 10 -> FF   (nobody answered -- the bus floated it)
```


### LOAD — `L[OAD]`

```
LOAD <file> [AT <addr>] [FORMAT=BIN|HEX|SREC] [ROM]
```
Put a file into memory. There are three kinds of file and they differ in ONE
way -- whether the file knows where it goes.

```
HEX  Intel HEX. ASCII text, and it CARRIES ITS OWN ADDRESSES, so it needs
     no AT. Each line is one record: a ':', a length, the address, a type
     (00 data, 01 end-of-file), the bytes, and a checksum. Every checksum
     is verified and a bad one FAILS the load and names the record -- a
     half-loaded program is a miserable thing to debug.
       :10010000C300F8AF32004D3E0132014D76C9AA5509
       :00000001FF
        ^^^^^^^^^^                              ^^ checksum: the record
        |  |    |                                  sums to zero, byte-wise
        |  |    type 00 = data (01 = end of file)
        |  load address: these bytes go at 0100
        10 = sixteen data bytes follow
```

```
SREC Motorola S-records -- the Motorola-world counterpart to Intel HEX.
     ASCII text that CARRIES ITS OWN ADDRESSES too, so like HEX it needs no
     AT. Data records are S1/S2/S3 (2/3/4-byte addresses), the terminator
     S7/S8/S9. Every checksum is verified and a bad one FAILS the load.
       S1130100C300F8AF32004D3E0132014D76C9AA5505
       S9030000FC
```

```
BIN  A flat binary: bytes, and nothing else. It carries NO addresses, so
     it cannot say where it goes and AT is REQUIRED. Without one, LOAD
     refuses rather than guess.
```

WHICH ONE IS DECIDED BY THE FILE'S CONTENTS, not its name -- Intel HEX and
S-records each announce themselves, and a .bin full of HEX text is still HEX.
FORMAT= overrides that when the sniff is wrong; it always wins.

AT MEANS 'PUT IT HERE', for both kinds. On a HEX file it relocates: the
file's FIRST data record lands at AT and everything else moves by the same
amount, wrapping at FFFF (a file whose first record is F000, loaded AT 0,
puts its F800 record at 0800). Without AT, a HEX file loads where it says.

ROM is the PROM burner. LOAD writes through the bus, so a ROM never takes it
-- a bus write cannot program a PROM on real hardware either, and LOAD says
how many bytes landed nowhere rather than half-loading in silence. ROM goes
behind the bus, straight into whichever chip answers reads at that address:
the operator pulling the chip and putting it in a programmer. It is why the
operator can write a ROM and the guest cannot.

```
LOAD dbl.hex                  ; where the file says, through the bus
LOAD monitor.bin AT F000 ROM  ; a flat binary, burned into the ROM there
LOAD prog.hex AT 100          ; relocate: first record goes to 0100
LOAD odd.txt AT 0 FORMAT=HEX  ; it IS hex, whatever it is called
LOAD mon.txt FORMAT=SREC      ; read it as Motorola S-records
```


### MOVE — `MOV[E]`

```
MOVE <range> <dest> [ROM]
```
Copy a range of memory to <dest>. It reads the WHOLE range before it writes, so
source and dest may overlap either way without a block eating its own tail. The
writes are real bus cycles; ROM burns instead, the way EDIT and DEPOSIT do.

```
MOVE 100-1FF 200  ; page 1 up to page 2
MOVE 0-FFF 1000   ; the first 4K, up by 4K
```


### OUT — `O[UT]`

```
OUT <port> <byte>
```
Runs a REAL OUT cycle. Says so if no board decodes the port.

```
O 10 41
```


### REGS — `RE[GS]`

```
REGS | SET REG <r>=<v>
```
The flags are registers too, so SET REG CY=1 works. A register value is on
the wire, so it is HEX.

What it shows is the ACTIVE CPU's own set: an 8080 prints A, the pairs, SP, PC
and its flags on one line; a Z80 needs two -- the first carries that same set,
the second the alternate bank (A' BC' DE' HL'), its shadow flags, IX, IY, I and
IM. The register halves, R and F are reachable by name though they are off the
line. SET REG takes any name REGS knows -- and only those, so SET REG IX=0 needs
a Z80. BREAK ... IF reads the very same names.

```
REGS
SET REG A=3F
SET REG PC=FF00
SET REG IX=8000  ; Z80 only
```


### SAVE — `SA[VE]`

```
SAVE <file> <range> [FORMAT=BIN|HEX|OCTAL|PRN|ASM] [ENTRY=<addr>,...] [CPU=8080]
```
Memory to a file, through the bus -- so what you get is what the CPU would
read, ROM included. The range is what to save; a byte nobody drives reads FF.

THE NAME DECIDES THE FORMAT, and this is the other half of LOAD's rule rather
than the same one: LOAD can open the file and see what it IS, and SAVE cannot
-- the file does not exist yet. So a name ending .HEX writes Intel HEX, .OCT an
octal listing, .PRN (or .LST) a disassembly listing, .ASM 8080 source, and
anything else a flat binary. FORMAT= says it outright when the name would guess
wrong, and wins.

OCTAL and PRN are LISTINGS, not load formats: OCTAL is split-octal addresses
and octal bytes, the way the MITS manuals and front panel showed memory; PRN
is the DISASM listing -- address, object bytes, mnemonic and any SYMBOLS labels
-- written to a file for reading and marking up. OCTAL is always in octal.
PRN uses the console base, so a console in hex gives a listing in hex.
LOAD does not read either back: BIN and HEX round-trip, OCTAL and PRN do not.

ASM is source that Digital Research ASM assembles to the same bytes. SAVE
follows the jumps and calls from the ENTRY= addresses, or from the start of the
range. It writes the bytes that it reaches as instructions, and all other bytes
as DB. It then prints the DB ranges, and each PCHL, which it cannot follow. If a
DB range is code, add its address to ENTRY= and save again.

The source is for the 8080 only. With another CPU, or no CPU, add CPU=8080.
SYMBOLS names become labels. An LXI operand is always a number, because it can
be an address or a count.

To keep new names, put them in the .ASM file, assemble it, SYMBOLS LOAD the .PRN
from ASM, and SAVE again. SAVE writes a new file: your comments are not in it.

```
SAVE out.hex 0-FFF                  ; Intel HEX, by its name
SAVE out.bin F800-FFFF              ; a flat binary, by its name
SAVE out.oct 100-1FF                ; an octal listing, by its name
SAVE out.prn 100-1FF                ; a disassembly listing, by its name
SAVE out.asm 100-1FF ENTRY=100,180  ; 8080 source, by its name
SAVE out.dat 0-FFF FORMAT=HEX       ; hex, though it is not called .hex
```


### SEARCH — `SEA[RCH]`

```
SEARCH <range> <bytes...>|"str"
```
Find each place in <range> where the pattern starts. The pattern is one or more
bytes (00-FF), or a quoted string, or both. SEARCH prints the address of each
match, then the number of matches. A match must end inside the range. SEARCH
changes nothing.

```
SEA 0-FFFF C3
SEA 0-FFFF "CP/M"
```

## Debugging and tracing

### BREAK — `B[REAK]`

```
BREAK [<addr> | MEM R|W <addr> | IO R|W <port> | TAPE STOP] [IF <expr> | LOADS <expr>] [TRACE ON|OFF]
```
Bare BREAK lists them. Only the first kind is about the CPU at all -- MEM and IO
watch BUS CYCLES, so they catch a DMA transfer too and work unchanged on any
processor; TAPE STOP watches a DEVICE, halting when a cassette deck reaches its
auto-stop mark -- the way to stop right after a load lands without knowing where
the loader ends.

```
BREAK FF13       ; stop when PC gets there
BREAK 2C00-2CFF  ; ...anywhere in a range
BREAK MEM W 100  ; stop when anything WRITES 0100
BREAK IO R 10    ; stop on an IN from port 10
BREAK TAPE STOP  ; stop when a cassette deck auto-stops after a load
```

A breakpoint may carry a CONDITION and stop only when it holds. IF <expr> tests
the registers. A bare word that names a register IS that register, so a literal
is written with a leading zero (0A is ten, A is the accumulator). == != < > <= >=
compare; && || combine; & | mask.

IF works on every kind but TAPE STOP. On a plain BREAK <addr> it is the
PC-arrival state. On a MEM or IO breakpoint it is judged at the instruction
BOUNDARY, against the state the instruction began with -- its inputs -- so a
conditional cycle breakpoint stops just AFTER the access, where an unconditional
one stops just before it.

BREAK IO R also takes LOADS <expr>: like IF, but judged AFTER the IN retires, so
it sees the byte the port just delivered. IF gates on the inputs; LOADS on the
value read. (The Z80 reads a port into any register, or memory; name the one the
IN targets. On an 8080 it is always A.)

The names are the ACTIVE CPU's own -- exactly the set REGS shows, every register
and flag in it. On an 8080 that is A, BC/DE/HL, SP, PC and CY/Z/S/P/AC; a Z80
adds IX, IY, the alternate bank and its own flags. A name the running CPU does
not have is an error, so IF IX==0 waits for a Z80 to be the one in the socket.

```
BREAK 100 IF A==0
BREAK 100 IF HL==8000 && Z==1
BREAK 100 IF (A&0F)==0
BREAK IO R 10 IF B==5     ; stop on an IN from 10, but only while B==5
BREAK IO R 10 LOADS A>7F  ; ...only when port 10 hands back a byte over 7F
BREAK 100 IF IX==8000     ; Z80 -- IX is not an 8080 register
```

TRACE ON|OFF makes it a TRACEPOINT: instead of stopping, it turns TRACE on or
off and the machine RUNS ON. Two of them trace a REGION and nothing else --
which is how you trace one subroutine out of a program that would otherwise
bury you. Like IF, it works on the MEM and IO kinds too. TRACE ON at an address
traces the instruction AT it; TRACE OFF
does not -- the region is [on, off).

```
BREAK 2C00 TRACE ON             ; start tracing when PC gets to 2C00
BREAK 2C40 TRACE OFF            ; ...and stop again at 2C40
BREAK MEM W 2000 TRACE ON       ; start when anything writes 2000 (that write is
                                ; the first line -- a trace shows its own reason)
BREAK 200 IF HL==8000 TRACE ON  ; conditional, and still does not stop
```

Where the trace GOES is TRACE's business, not the tracepoint's: set it up with
TRACE ON <file> MASK=..., then TRACE OFF to arm it without emitting. An
unconfigured tracepoint traces to the console.


### DISASM — `DI[SASM]`

```
DISASM [<addr>|<range>] [n] [CPU=8080]
```
It needs an INSTRUCTION SET, not a CPU -- so it works on an empty backplane.
You normally never type CPU=: the active core says what it speaks, and DISASM
asks it. It PEEKS, so it cannot consume a byte from a UART in the range.

n is how many INSTRUCTIONS to decode -- a count, so it is decimal, and 16 when
you leave it off. It only applies to a start address: give a RANGE and the range
decides where to stop. CPU= is an instruction set, one of 8080 or z80, and is
only for when the machine has no CPU to ask.

```
DI FF00          ; sixteen instructions of the boot PROM
DI FF00 40       ; forty of them instead
DI               ; carry on from there
DI 0-2F          ; exactly that range
DI FF00 CPU=z80  ; decode as Z80 when nothing in the machine can say
```


### HISTORY — `H[ISTORY]`

```
HISTORY [BUS|CPU] [n]
```
The last n INSTRUCTIONS the machine ran, oldest first -- a flight recorder that
is always running while the machine runs, so it already holds the run-up to a
breakpoint or a crash when you ask. Each line is exactly what STEP prints: the
registers and flags as the machine stood, and the decoded mnemonic it was about
to run. n is a count, so it is decimal; bare HISTORY shows the last 16.

The mnemonic is decoded from the bytes that ACTUALLY ran at that address, not
from what the address holds by the time you look -- so code that rewrote itself
(a DDT breakpoint going back, an overlay) reads truthfully. The line reflects
the CPU that is in the socket now: on the twin-core card, switching cores makes
earlier lines read in the new core's terms.

HISTORY BUS is the other recorder -- the raw BUS CYCLES, no registers and no
mnemonics: T-STATE, TYPE (MR/MW a memory read/write, IN/OUT a port, INTA an
interrupt ack), ADDR (or the I/O port), DATA, and then the two that make it a
BUS trace rather than a CPU one -- who DROVE the cycle and who ANSWERED it, so
a DMA transfer's cycles are in there and say whose they were. HISTORY CPU names
the default out loud.

Each recorder is a FIXED ring of its last 8192: it overwrites its own oldest and
never grows, so it costs the same whether the machine ran for a second or a
week. Ask for more than 8192 and you get the 8192 it holds.

```
HISTORY          ; the last 16 instructions
HISTORY 100      ; the last hundred instructions
HISTORY BUS      ; the last 16 bus cycles
HISTORY BUS 100  ; the last hundred cycles
```


### NOBREAK — `NO[BREAK]`

```
NOBREAK [id]
```
Bare NOBREAK clears them all. An id is not on the wire, so it is decimal.

```
NOBREAK 2
NOBREAK
```


### SYMBOLS — `SY[MBOLS]`

```
SYMBOLS LOAD <file> [REPLACE] | SYMBOLS CLEAR
```
Load an assembler's symbols so you can BREAK, DUMP and EXAMINE by NAME instead of
by hex, and SHOW SYMBOLS to read the table. Two file kinds, and one absolute rule:

```
.PRN / .LST   an assembler LISTING -- CP/M ASM, Microsoft M80, DR MAC. It marks
              an EQU, so a constant is told apart from a program label.
.SYM          the CP/M symbol file DR MAC/RMAC write and SID reads. A flat list
              of name=value, no label/constant distinction. DR LINK writes
              one too, and so does L80 with /N/Y: global names only.
```

ADDRESSES MUST BE ABSOLUTE. A relocatable M80 listing is refused, by the line --
link it and load the .SYM, or assemble to an absolute origin. The .PRN and .SYM
from RMAC have addresses from before the link, but nothing marks them, so they are
NOT refused. Load the .SYM that the linker writes.

LOAD merges (the newest of a clashing name wins, and it says how many); REPLACE
clears first, unless the file is refused; CLEAR empties the table. A file named
in a machine's startup is reloaded on CONFIG LOAD and round-trips through
CONFIG SAVE.

```
SYMBOLS LOAD prog.SYM
SYMBOLS LOAD roms/ALTMON/ALTMON.PRN
SYMBOLS CLEAR
```


### TRACE — `T[RACE]`

```
TRACE ON|OFF [file] [MASK=IN,OUT,IRQ,DMA,CONTENTION]
```
Log every BUS CYCLE while the machine runs -- to the console, or to a file.
A cycle, not an instruction: MR/MW are memory, IN/OUT are I/O, INTA is an
interrupt acknowledge, and a granted DMA master's cycles are tagged [DMA].
This watches the same stream every board sees, so it is not a CPU feature and
works unchanged on any processor.

MASK keeps only the cycles you name (no MASK keeps all): IN, OUT, IRQ, DMA,
CONTENTION. A cycle is kept if it is any of them -- MASK=DMA is every cycle a
master drove, whatever its type.

```
TRACE ON              ; every cycle, to the console
TRACE ON run.log      ; ...to a file
TRACE ON MASK=IN,OUT  ; just the port traffic
TRACE OFF
```

TRACE OFF stops the tracing but REMEMBERS where it was going -- a later TRACE
ON, or a tracepoint, resumes to the same file and mask. That is what lets you
aim a tracepoint at a file: TRACE ON run.log MASK=DMA, then TRACE OFF to arm
it without emitting, then BREAK <addr> TRACE ON. See BREAK.


### WHO — `W[HO]`

```
WHO <addr> | WHO IO <port>
```
Who WOULD answer -- it looks without running a cycle, so nothing is consumed
and no board is poked. Reports contention, and reports PHANTOM*.

```
WHO FF00
WHO IO 10
```

## Configuring the machine

### BOARDS — `BO[ARDS]`

```
BOARDS [LIST]|ADD <type> <id> [k=v...]|REMOVE <id>
```
The backplane: what is in it, what each board answers to, and what is in its
sockets. A bare BOARDS lists them. RAM and ROM are named separately, and a
ROM range says which image is in it -- an empty socket decodes nothing, so it
is not in the memory column at all; it is in UNITS, marked (empty).

```
BOARDS                  ; the backplane
BOARD                   ; the same thing: a prefix of BOARDS
BOARDS ADD memory mem0  ; fit one -- SHOW BOARDS lists the types
BOARDS REMOVE mem0      ; pull one out
```


### CONFIG — `C[ONFIG]`

```
CONFIG LOAD <f.toml> | CONFIG SAVE <f.toml>
```
THE MACHINE, NOT WHAT IT IS DOING. SAVE saves the hardware you are actually
running -- which boards, in what order, every property SET can write, what each
unit is CONNECTed to, what is MOUNTed in each socket, and the startup list. It
is the same format you would write by hand, and the same one a built-in is
written in, so a saved machine is a first-class machine: LOAD it back, or name
it on the command line, and you get exactly what you saved.

IT DOES NOT SAVE STATE, and that is not a gap to be filled: a machine file
describes hardware, and none of this is hardware. NOT saved --

```
RAM             what you DEPOSITed is gone. LOAD/SAVE <file> <range> is for
                memory, and it is a separate file for a reason.
the registers   PC included, so a LOADed machine has not started.
breakpoints     nor tracepoints, nor where TRACE was pointed.
CONSOLE         stop, base, history and log belong to the person at the
                keyboard. LOAD keeps them, unless the file names them.
```

A SAVE IS A READ: it asks every property for its value and writes to nothing.

LOAD IS THE WHOLE MACHINE, so it REPLACES the one you have: the boards you had
are out of the backplane, the new ones are in, and it is powered up and running
its startup list -- a file whose startup says RUN comes up running. Naming that
same file on the command line does the identical thing; there is one road.

THE FILE ALSO SETS THE HOST. SAVE writes [display], [terminal] and the transforms
of [console]. LOAD sets these keys to their defaults, then applies the file.

AND IT IS ALL OR NOTHING. The machine is built off to one side first, so a file
that will not load -- a key that does not parse, a disk image that is not there
-- leaves you exactly where you were. What you do not get back is the machine
you REPLACED: there is no undo but the file you saved it to.

```
CONFIG SAVE machines/mine.toml
CONFIG LOAD machines/mine.toml  ; ...and this is how you get it back
```


### CONNECT — `CONN[ECT]`

```
CONNECT <id>:<u> <endpoint>
```
PLUG IN THE OTHER END OF THE CABLE. A unit is a socket on the back of a board --
one of the 2SIO's two ports, say; an ENDPOINT is the thing at the far end of the
cable, on the HOST side of the machine. It is not a board, it has no address, and
the guest cannot see it: the 6850 clocks bytes the same way whether the wire ends
at the console, a telnet session, a real RS-232 port, or nothing at all. No board
in the machine knows what any of these words mean.

Endpoints: console | null | loopback | scripted | socket:PORT[?banner] | socket:HOST:PORT |
telnet:PORT[?banner=off] | telnet:HOST:PORT | serial:DEVICE | pty[:LINK] |
in:PATH | out:PATH | terminal[?emulation=vt100&size=80x24] | printer:QUEUE |
<endpoint>|FILE | <endpoint>|socket:PORT | <endpoint>|pty[:LINK] |
<endpoint>|serial:DEVICE[?baud=N]

```
console     the window you started altairsim in, where the monitor runs
null        a cable to nowhere: writes vanish, reads never yield a byte
loopback    the unit's own transmit wired back to its receive, for testing
scripted    a terminal with a caller in place of a human -- what the MCP tools
            and the test suite type into. No tty need exist.
socket:     PORT alone LISTENS; HOST:PORT CALLS OUT. A RAW pipe -- no echo, no
            protocol -- for a PROGRAM at the far end (another machine, a
            transfer). ?banner greets each caller to a listening port.
telnet:     the same, but speaks the Telnet protocol, so a stock `telnet` client
            gets the terminal-server handshake: no double echo, keys sent one at a
            time. Use it when a PERSON telnets in. A listening port greets each
            caller with the machine, line and port; ?banner=off stops it.
serial:     a real port on this host. It is opened at 9600 8N1 and then
            immediately re-programmed by the board, which is the only thing that
            knows what it is strapped to. SHOW SERIAL lists the ports.
pty         a pseudo-terminal (macOS and Linux only), for a terminal program.
            The simulator prints a name, /tmp/altairsim0 for the first; open it
            as a serial port (`screen /tmp/altairsim0`). pty:LINK puts the name
            where you say. Carrier is up while a program has the name open.
in:         PATH -- a host file as a READER (a paper-tape reader): its bytes
            feed the line. ?cps=N (or ?baud=N) paces it -- in:tape.tap?cps=300
            is the 88-HSR; no option means full speed.
out:        PATH -- a host file as a PUNCH: the line's bytes land on disk,
            8-bit clean, from position 0 and never truncating. Combine them
            for a bidirectional line: in:TAPE.TAP,out:TAPE.PUN
terminal    a windowed terminal the simulator draws itself, no telnet client
            needed. ?emulation=vt100|adm3a|vt52|h19 picks the dialect (vt100
            default), ?size=COLSxROWS the geometry (80x24 default), ?phosphor=
            green|amber the tube colour, ?width=PX the opening window width.
            Needs a window, so only in an SDL build -- headless refuses it.
printer:    QUEUE -- a real print queue on this host (only where the build found
            one). The bytes buffer into a JOB, submitted after a few idle seconds
            (?idle=N, 0=never), on a form feed (?onff), or at a byte ceiling
            (?max=N). 8-bit clean -- a printer control language is not text.
<endpoint>|FILE   a TAP: append |FILE to ANY endpoint above to also log the line,
            both directions, to a hex FILE -- a poor man's protocol analyzer. The
            guest cannot tell it is there. ?fmt=dump|cols|jsonl picks the layout,
            ?ts=elapsed|wall|none the timestamps, ?pins=off drops the modem edges.
            ?fmt=text writes no hex: only what the guest prints, as it prints it,
            a transcript in an ordinary text file. ?append adds to the FILE. A tap
            can go on a mirror: <endpoint>|socket:PORT|FILE.
<endpoint>|socket:PORT   a live MIRROR: append |socket:PORT to ANY endpoint above
            and a second person can `nc localhost PORT` (or telnet) to WATCH the
            session -- and TYPE, sharing the line (take-over). ?ro makes it
            watch-only. The watcher never paces the guest; a slow one loses
            scrollback, not a byte.
<endpoint>|pty   the same MIRROR on a pseudo-terminal (macOS and Linux only): the
            simulator prints a name, /tmp/altairsim0 for the first, and a person
            opens it with a terminal program (`screen /tmp/altairsim0`).
            |pty:LINK puts the name where you say. ?ro makes it watch-only.
<endpoint>|serial:DEVICE   the same MIRROR on a real serial port: a hardware
            terminal on the port watches the line and can type on it. 8N1 at
            9600 baud; ?baud=N sets the rate, ?ro makes it watch-only.
```

Exactly ONE unit may hold the console; connecting a second STEALS it and says
who from. Two boards reading one keyboard would each get half the characters.

```
CONN sio0:a console
CONN sio0:b null
CONN sio0:b loopback
CONN sio0:b socket:2323                         ; `telnet localhost 2323` now reaches the guest
CONN sio0:b telnet:2323                         ; ...the same, but no double echo for a human
CONN sio0:b socket:bbs.example:23               ; the guest dials OUT, to somebody else's port
CONN sio0:b serial:/dev/tty.usbserial-AL009KFH  ; a real cable, real hardware
CONN sio0:b serial:COM3                         ; ...the same, on Windows
CONN sio0:b pty                                 ; `screen /tmp/altairsim0` now reaches the guest
CONN lpt0:prn out:printout.txt                  ; capture a printer to a file
CONN 4pio0:ja in:TAPE.TAP?cps=300               ; a paper-tape reader (88-HSR)
CONN 4pio0:jb out:TAPE.PUN                      ; a paper-tape punch
CONN sio0:a terminal?emulation=adm3a            ; a windowed ADM-3A of its own
CONN lpt0:prn printer:linewriter                ; print to a real host queue
CONN sio0:b socket:2323|bbs.hex?fmt=cols        ; telnet in, and TAP it to a log
```

DISCONNECT takes the cable out again; SHOW CONSOLE says which unit holds it.


### CONSOLE — `CONS[OLE]`

```
CONSOLE [<k>=<v>...]
```
A shortcut for SET CONSOLE. CONSOLE k=v is SET CONSOLE k=v, and CONSOLE alone
is SHOW CONSOLE. CONSOLE takes more than one setting. SET CONSOLE takes one.
The help for SET CONSOLE follows.

```
CONSOLE                        ; the settings, and which board unit holds the console
CONSOLE upper=on strip7out=on  ; two settings in one command
```

The console is the window you started altairsim in. These settings shape how
bytes cross it. SHOW CONSOLE lists them with their values, and which board unit
holds the console. CONSOLE is a shortcut for both.

The keys k, and the value v each takes:

```
stop       a control byte 01-1F (HEX): the key that returns to the monitor (alias: attn)
base       hex | octal -- the operator's number base for what it PRINTS
history    lines saved in .altairsim_history in the launch dir (default 50; 0 = off)
upper      on|off: fold typed input to uppercase (much period software insists)
strip7in   on|off: mask the high bit on input
strip7out  on|off: mask the high bit on output (MITS BASIC's end-of-message)
crlf       on|off: add LF after every CR the guest prints -- usually WRONG
echo       on|off: local echo, for half-duplex hardware
bell       on|off: pass 07 through to the host bell
bsdel      off | bs (fold DEL->BS) | del (fold BS->DEL)
log        a host file to copy the whole session to -- guest output and the
           keys you type both; off (or an empty path) stops it
```

These are the console's, not a board's. A board's own line coding (baud,
data_bits) is SHOW sio0.

DEBUG=<sink> is not one of these. It sets where the machine's diagnostic
channels print (stderr, stdout or a file), so SHOW CONSOLE does not list it.
SHOW DEBUG lists the channels and how to turn them on.

STOP is the key that takes the keyboard BACK from a running guest. The host
intercepts it before the guest is ever offered the byte, so the guest cannot
disable it -- and that is why it must not be a key the guest needs.

```
SET CONSOLE stop=1D                ; make it ^]  (hex: it is a byte on the wire; attn= also works)
SET CONSOLE upper=on               ; fold typed input to uppercase
SET CONSOLE strip7out=on           ; with upper=on, the classic MITS BASIC pair
SET CONSOLE DEBUG=dbg.log          ; the diagnostic channels print to dbg.log
```

This does NOT choose which board is the console -- CONNECT does that
(CONNECT <id>:<unit> console).


### DISCONNECT — `DISC[ONNECT]`

```
DISCONNECT <id>:<u>
```
A shortcut for CONNECT <id>:<u> null.

The line then goes nowhere. NOT an error: an unconnected 6850 sits there with
TDRE set forever, and a program that writes to it works fine and talks to
nobody -- which is exactly what the card does with no cable in it.

```
DISC sio0:b
```


### DISPLAY — `DISP[LAY]`

```
DISPLAY CLOSE
```
Close every video window now. The guest does not stop or change. The windows
stay shut until the guest runs again (RUN, or run, start or step under --mcp),
even if a board draws. While the guest is stopped, and always under --mcp, a
window's close box does the same for that one window. Picture settings are
SET DISPLAY, not this.

```
DISPLAY CLOSE
```


### DO — `DO`

```
DO <file>
```
Run a FILE of monitor commands, one per line, as if you had typed each here. A
DO file is a machine's `startup` list living in a plain text file -- the config
language and the command language are one language, so anything you can type, a
DO file can do. It is the easy landing for an AltairZ80 `.ini`, whose SET and
ATTACH lines are monitor commands too.

PATHS INSIDE IT ARE RELATIVE TO THE FILE, not to where you are standing -- so
`DO examples/cpm/cpm22-buffered.ini` mounts the disk beside that file from
anywhere. Blank lines and `;` or `#` comments are skipped, so a DO file reads like
a script.

It runs against whatever machine is loaded, so a DO file usually opens with MACHINE
to pick its own base -- `MACHINE default` then MOUNT/RUN, or `MACHINE none` then
BOARDS ADD to build one from scratch. On the command line, `altairsim -s FILE` runs
the same file at startup and exits with its status. FILE is named from where you
launched, and the paths in it are relative to it, as in a DO file.

A LINE THAT FAILS DOES NOT STOP A DO FILE. The lines after it run, as in a
machine's startup list. `-x` and `-s` stop at the first line that fails. A DO
given as an `-x` line fails if any of its lines failed, so `-x` stops after it.

It is a LINE RUNNER, not SIMH's scripting language: no arguments, no IF or GOTO.
For conditional or interactive automation, drive a live guest over --mcp.

```
DO cpm22-buffered.ini                  ; paths relative to the file's own directory
DO examples/basic4k/basic4k.ini       ; run it from anywhere
```


### FAULT — `FA[ULT]`

```
FAULT [<id>:<u> [LIST | ADD <t>/<h>/<s> <kind> [count=N] | CLEAR <t>/<h>/<s> [<kind>] | CLEAR ALL]]
```
Makes a sector of a mounted disk bad. Use it to test the retry code of a guest.
The disk image does not change. The faults are in the drive, and UNMOUNT removes
them.

<t>/<h>/<s> is the track, the head and the sector. The sector is the number that
the guest asks for. Use * for all tracks, heads or sectors.
<kind> is one of these:

```
data     The data field has a CRC error. The guest still gets the data.
id       The ID field has a CRC error. The controller does not find the sector.
missing  The sector has no ID field. The controller does not find the sector.
write    The drive does not write the sector. The controller reports a fault.
```

With no count, the sector fails each time. With count=N, the sector fails N
times. After that, the sector is good.

FAULT with no unit lists the faults of all the drives. HITS is the number of
times that a fault occurred. LEFT is the number of failures before the sector is
good. SET <id> DEBUG=fault writes a line each time that a fault occurs.

```
FAULT fdc0:drive0 ADD 2/0/1 data count=2  ; two CRC errors, then good
FAULT fdc0:drive0 ADD 5/*/* id            ; all of track 5, each time
FAULT fdc0:drive0                         ; the faults of one drive
FAULT fdc0:drive0 CLEAR 2/0/1
FAULT fdc0:drive0 CLEAR ALL
SET fdc0 DEBUG=fault                      ; a line for each fault
```


### MACHINE — `MA[CHINE]`

```
MACHINE <name> | MACHINE none
```
Load a BUILT-IN machine by name, replacing whatever is in the backplane. It is the
runtime twin of naming one on the command line (`altairsim default`) and the command
form of a machine file's `base = "<name>"` -- so a DO script opens with it and no
longer depends on how it was launched. SHOW MACHINES lists the names; SHOW MACHINE
<name> shows what is in one.

MACHINE none is the empty backplane `-n` gives you -- no boards, nothing driving
anything -- where you START a machine you build up by hand with BOARDS ADD.

It powers the result (RAM filled, ROM images read, POC* pulsed) but does NOT run the
built-in's startup: like `base =`, it gives you the HARDWARE, and the lines after it
do the MOUNTing and RUNning. For a machine from a FILE, use CONFIG LOAD.

```
MACHINE default  ; the 64K CP/M Altair, DBL PROM at FF00
MACHINE none     ; an empty backplane: BOARDS ADD 8080 cpu0, ..., POWER, RUN 0
```


### MOUNT — `M[OUNT]`

```
MOUNT <id>[:<u>] <file>|tnfs://<host>[:<port>]/<path> [WP] [CREATE] [extract[=<base>]] [k=v...]
```
Put a disk in a drive, a tape in a recorder, or an image in a ROM socket.
WP write-protects it: the guest may read it and may not write it.
RO is accepted and means the same -- it is the word for a ROM, which is
read-only because of what it is.

CREATE makes the file first if it is not there (empty), then mounts it -- a
fresh hard-sector disk to FORMAT, or a blank cassette. Without CREATE a missing
file is a 'no such file', because a mistyped name is a mistake, not a new disk.

tnfs://<host>[:<port>]/<path> mounts an image from a TNFS server, the FujiNet
network file system. The port is 16384 if you do not give one. The program
reads the whole image at MOUNT. It writes the changes back to the server when
the guest flushes the disk, and at UNMOUNT.

A TRAILING k=v IS CHECKED BEFORE ANYTHING IS CREATED OR MOUNTED. A bad key or
value is refused, and nothing is created or mounted.
media=NAME goes in with the disk, on a disk board that has a media key. It names
the disk's format. A blank disk gets its size and sides from it.
Any other k=v sets a unit property when the medium is in. These are the
properties that SHOW <id> lists and SET <id>:<unit> writes.

EXTRACT is not a property and runs after the mount: it splits a cassette WAV
into one .TAP per program on it, exactly as the EXTRACT verb does.
extract=<base> names those files instead of taking the default.

A NAME IS CASE-BLIND, and you may leave off what carries no information: the
trailing index when only one such board is in the machine, and the unit when the
board has only one you could mount into. Anything genuinely plural you must say,
and it will tell you so.

```
MOUNT dsk0:drive0 disks/cpm.dsk
MOUNT dsk0:drive1 disks/master.dsk WP
MOUNT dsk0:drive1 new.dsk CREATE      ; a blank disk to FORMAT from the guest
MOUNT fd0:drive1 new.dsk CREATE media=8ds ; a blank 8" two-sided disk
MOUNT dsk0:drive1 tnfs://fileserver/cpm/games.dsk ; an image on a TNFS server
MOUNT prom0:rom0 roms/monitor.bin
MOUNT ACR tape.bin                    ; the one cassette, its one tape: acr0:tape
MOUNT ACR new.wav CREATE mode=record  ; a blank tape, in and recording
MOUNT sol0:tape1 TRK80.WAV extract    ; mount a WAV and split it into .TAP files
```

SHOW MOUNTS is the other half of this command: every socket in the machine,
what is in it, and which are still empty. UNMOUNT takes it back out. A relative
path resolves against the machine's own directory -- the same folder the machine
file's own mounts come from -- as SHOW PATHS describes.


### REGION — `REGI[ON]`

```
REGION ADD <id> type=ram|rom at=<addr> [<key>=<value>...]
```
A region is a POPULATED part of a board. What is not covered by one is an
empty socket: it decodes nothing and floats to FF. `at` is an address, so it
is hex; `size` is a size, so it is decimal, and K/M work.

```
REGI ADD mem0 type=ram at=0 size=48K
REGI ADD mem0 type=rom at=FF00 mount=builtin:dbl
```

REGION ADD takes these keys. A [[board.region]] table in a machine file
takes the same keys.

```
type      ram|rom
          RAM, or ROM (which needs a `mount`, unless you want an empty
          socket)
at        0x0..0xFFFF
          Where it starts. An address: 0000, F800
size      1..65536
          How much. Decimal, and it takes a suffix: 48K, 1024, 2M
mount
          The ROM image. A file (relative to THIS FILE), or builtin:<name>
relocate  true|false
          Move a HEX/S-record image to `at` instead of its own record
          address
```


### RESTORE — `REST[ORE]`

```
RESTORE <file>
```
Load a SNAPSHOT back into THIS machine. Build the machine first, with its
machine file or a CONFIG LOAD. RESTORE matches each board in the file to a
board in this machine by id and type, and restores each match. A snapshot from
an earlier release is read too. RESTORE names each board that it cannot
restore, and that board starts as at power-on. RESTORE refuses a corrupt file,
a file from a newer release, and a file with no board in common with this
machine. A refused file leaves the machine as it was.

```
RESTORE before-boot.snap
```


### SET — `SE[T]`

```
SET <id>[:<u>]|CONSOLE|DISPLAY|TERMINAL|MACHINE|REG|BUS <k>=<v>
```
Each property has a base of its own -- a port is hex, a baud rate is decimal.
SHOW <id> lists them all, with each value.

A UNIT HAS PROPERTIES OF ITS OWN, and <id>:<unit> is how you reach them: the
tape in the recorder rather than the recorder, the disk in the drive rather
than the controller. SHOW <id> prints both tables, the board's and each unit's.

CONSOLE is the window you started altairsim in, and DISPLAY is every window
altairsim opens. Neither is a board, and both take settings the same way.
REG is a CPU register (see REGS), and BUS is the backplane's own diagnostics
rather than anything plugged into it.
MACHINE is the machine itself: its name is what SHOW MACHINE prints, the video
window's title, and what CONFIG SAVE saves.

TERMINAL is the built-in terminal window, the one that connect=terminal opens.
SHOW CONSOLE, SHOW DISPLAY and SHOW TERMINAL each list the keys and their values.

```
SET mem0 fill=zero
SET mem0 phantom=read
SET acr0:tape mode=record  ; the tape in the recorder, not the recorder
SET hb0 hostdir="a b"      ; put quotes around a value that has a space in it
SET vdm0 width=1024        ; how wide the video window opens, in pixels (auto = ~half the screen)
SET CONSOLE upper=on       ; change the letters you type to uppercase. HELP SET CONSOLE lists the keys.
SET TERMINAL bsdel=bs      ; the terminal window changes DEL to BS. SHOW TERMINAL lists the keys.
SET DISPLAY focus=on       ; a window comes to the front when it opens. SHOW DISPLAY lists the keys.
SET DISPLAY crt=on         ; paint the window like the period tube: soft phosphor and 4:3
SET MACHINE name=mybox     ; what CONFIG SAVE calls the machine
SET REG A=3F               ; a register in the CPU that is in the socket
SET BUS UNCLAIMED=WARN     ; warn on a cycle no board answered
                           ; (also CONTENTION=WARN|ERROR|SILENT, UNCLAIMED=WARN|HALT|SILENT)
```

#### SET CONSOLE

```
SET CONSOLE <k>=<v>
```
The console is the window you started altairsim in. These settings shape how
bytes cross it. SHOW CONSOLE lists them with their values, and which board unit
holds the console. CONSOLE is a shortcut for both.

The keys k, and the value v each takes:

```
stop       a control byte 01-1F (HEX): the key that returns to the monitor (alias: attn)
base       hex | octal -- the operator's number base for what it PRINTS
history    lines saved in .altairsim_history in the launch dir (default 50; 0 = off)
upper      on|off: fold typed input to uppercase (much period software insists)
strip7in   on|off: mask the high bit on input
strip7out  on|off: mask the high bit on output (MITS BASIC's end-of-message)
crlf       on|off: add LF after every CR the guest prints -- usually WRONG
echo       on|off: local echo, for half-duplex hardware
bell       on|off: pass 07 through to the host bell
bsdel      off | bs (fold DEL->BS) | del (fold BS->DEL)
log        a host file to copy the whole session to -- guest output and the
           keys you type both; off (or an empty path) stops it
```

These are the console's, not a board's. A board's own line coding (baud,
data_bits) is SHOW sio0.

DEBUG=<sink> is not one of these. It sets where the machine's diagnostic
channels print (stderr, stdout or a file), so SHOW CONSOLE does not list it.
SHOW DEBUG lists the channels and how to turn them on.

STOP is the key that takes the keyboard BACK from a running guest. The host
intercepts it before the guest is ever offered the byte, so the guest cannot
disable it -- and that is why it must not be a key the guest needs.

```
SET CONSOLE stop=1D                ; make it ^]  (hex: it is a byte on the wire; attn= also works)
SET CONSOLE upper=on               ; fold typed input to uppercase
SET CONSOLE strip7out=on           ; with upper=on, the classic MITS BASIC pair
SET CONSOLE DEBUG=dbg.log          ; the diagnostic channels print to dbg.log
```

This does NOT choose which board is the console -- CONNECT does that
(CONNECT <id>:<unit> console).


### SHOW — `SH[OW]`

```
SHOW <id>[:<unit>]|BOARDS|BOARD <type> [UNITS]|MACHINES|MACHINE [<name>]|BUS [MAP|IO|IRQ|CONTENTION]|ROMS|MOUNTS|PATHS|CONSOLE|DISPLAY|TERMINAL|JOYSTICKS|SERIAL|DEBUG|SYMBOLS|CLOCK|VERSION
```

```
SHOW mem0           ; regions and properties
SHOW sio0:b         ; one unit: what it holds, its properties, and for a serial
                    ; unit the bytes waiting for the guest (rx) and the host (tx)
SHOW BOARDS         ; the board types you can add
SHOW BOARD sol      ; one type's description and properties (add UNITS for just those)
SHOW MACHINES       ; the built-in machines you can boot
SHOW MACHINE        ; the current machine (add a name for a built-in's detail)
SHOW BUS            ; the whole backplane: MEMORY, I/O, and a short INTERRUPTS summary
SHOW BUS MAP        ; who decodes what, and what floats
SHOW BUS IO         ; who decodes each port, and whether it answers IN, OUT or both
SHOW BUS IRQ        ; VI0-VI7: who is strapped where, who is pulling, who wins
SHOW BUS CONTENTION ; two boards that answer the same address or port
SHOW MOUNTS         ; every disk, tape and ROM in the machine, and what is in it
SHOW PATHS          ; what a path resolves against -- and there is more than one answer
SHOW CONSOLE        ; which unit holds the keyboard, and its transforms
SHOW DISPLAY        ; the windows altairsim opens: focus, keys, and the CRT look
SHOW TERMINAL       ; the built-in terminal's transforms (strip7out, crlf, bsdel, ...)
SHOW JOYSTICKS      ; the host game controllers a board can read, such as a D+7A (SDL builds)
SHOW SERIAL         ; the host serial ports for serial:, and the unit that has each
SHOW DEBUG          ; the diagnostic channels and their flags, and where they print
SHOW SYMBOLS        ; the loaded symbols (SHOW SYMBOLS SIO* filters); load them with SYMBOLS
SHOW CLOCK          ; emulated time: T-states since POWER, and what they are in seconds
SHOW ROMS           ; the ROM images built into this binary, and where each came from
SHOW VERSION        ; which build this is, and the commit it was built from
```


### SNAPSHOT — `SN[APSHOT]`

```
SNAPSHOT <file>
```
Write the machine's STATE to a file: the CPU, the clock, and every board's
registers, RAM and latches. NOT its configuration -- a snapshot is state, the
way a machine file is configuration. RESTORE reads it back.

```
SNAPSHOT before-boot.snap
```


### STARTUP — `STA[RTUP]`

```
STARTUP [ADD <command> | REMOVE <n> | CLEAR]
```
The machine's boot list -- the commands a config replays on load, and what CONFIG
SAVE saves as startup = [...]. A bare STARTUP shows the list, numbered; the
rest edit it in place, so you can compose a boot sequence at the prompt and save it:

```
STARTUP                                       ; show the list, numbered
STARTUP ADD MOUNT dsk0:drive0 "CP-M 2.2.dsk"  ; append a line, verbatim
STARTUP REMOVE 2                              ; drop line 2
STARTUP CLEAR                                 ; empty the list
```

ADD takes the REST OF THE LINE exactly as typed -- quotes, spaces and all -- because
a startup entry is just a command line: anything valid at the prompt is valid in the
list, so it is stored unchecked, the same as a line you write in the file by hand.

```
STA ADD RUN FF00
```


### UNMOUNT — `U[NMOUNT]`

```
UNMOUNT <id>:<u>
```
Takes the disk, tape or ROM out of the unit. A drive or a tape recorder is then
empty. A ROM socket is then empty too: those pages float to FF, as on a board
with no chip in the socket.

```
U dsk0:drive0
```

## Getting help and leaving

### HELP — `HE[LP]`

```
HELP [<command>]
```
Bare HELP lists the commands and nothing else -- the whole set on a few
lines, which is what you want when you are hunting for the name. HELP with a
command gives the usage and the examples.

```
HELP       ; the list
HELP DUMP  ; the detail
?          ; the same as HELP
```


### QUIT — `Q[UIT]`

```
QUIT
```
Leave the monitor and end the program. It does NOT ask: the machine lives in
memory, so anything you have not written out -- CONFIG SAVE, SAVE, SNAPSHOT --
is gone with it. There is no EXIT; QUIT is the one word.

```
QUIT
```

