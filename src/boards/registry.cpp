#include "boards/registry.h"

#include "boards/compupro-disk1.h"
#include "boards/compupro-disk1a.h"
#include "boards/compupro-mdriveh.h"
#include "boards/compupro-ss1.h"
#include "boards/scitronics-rtc100.h"
#include "boards/cromemco-16fdc.h"
#include "boards/cromemco-64fdc.h"
#include "boards/cromemco-d7a.h"
#include "boards/newtech-music.h"
#include "boards/paia-ss100.h"
#include "boards/cromemco-dazzler.h"
#include "boards/cromemco-dazzler2.h"
#include "boards/cadzilla.h"
#include "boards/eda-cvs.h"
#include "boards/dualide.h"
#include "boards/dualsd.h"
#include "boards/bankmem.h"
#include "boards/hostbridge.h"
#include "boards/icom-fd3712.h"
#include "boards/mits-88acr.h"
#include "boards/mits-884pio.h"
#include "boards/mits-88c700.h"
#include "boards/mits-88cpu.h"
#include "boards/mits-88lpc.h"
#include "boards/mits-88pio.h"
#include "boards/mits-88uio.h"
#include "boards/mits-88dcdd.h"
#include "boards/mits-88hdsk.h"
#include "boards/mits-88mds.h"
#include "boards/northstar-fpb.h"
#include "boards/northstar-mds.h"
#include "boards/farmtek-fdcplus.h"
#include "boards/fujinet.h"
#include "boards/mits-88virtc.h"
#include "boards/mits-frontpanel.h"
#include "boards/mits-turnkey.h"
#include "boards/mits-z80cpu.h"
#include "boards/mits-8085cpu.h"
#include "boards/pmmi-mm103.h"
#include "boards/proctech-sol.h"
#include "boards/polymorphic-cpu.h"
#include "boards/polymorphic-dd.h"
#include "boards/polymorphic-sd.h"
#include "boards/polymorphic-vti.h"
#include "boards/proctech-vdm1.h"
#include "boards/s100-memory.h"
#include "boards/sd-sbc.h"
#include "boards/sd-vdb8024.h"
#include "boards/vector-bitstreamer2.h"
#include "boards/vector-dualmode.h"
#include "boards/vector-micropolis.h"
#include "boards/vector-fwii.h"
#include "boards/vector-bitstreamer.h"
#include "boards/vector-zcb.h"
#include "boards/sd-versafloppy.h"
#include "boards/ssm-pb1.h"
#include "boards/tarbell.h"
#include "boards/jade-dd.h"
#include "boards/gsio.h"
#include "boards/io4.h"
#include "boards/compupro-interfacer1.h"
#include "boards/propio.h"
#include "boards/v2z80rom.h"
#include "boards/mits-2sio.h"
#include "boards/mits-88sio.h"

namespace altair {

// Milestone 1a is CLI + bus + memory, and NO CPU: the monitor is the bus master.
// That is not a limitation to apologize for -- it is the point. Every claim the
// bus design makes (a ROM that never answers a write, an empty socket that
// floats, a PHANTOM* overlay that is not contention, banked cards that each own
// their decode) is testable with two boards, a hex file, and no processor. And it is
// worth testing BEFORE a CPU exists, because those behaviors differ SILENTLY:
// get one wrong and the symptom is a guest misbehaving ten thousand
// instructions later.
// The type name is the CHIP, because that is the word an operator reaches for --
// `BOARDS ADD 8080 cpu0`. Nobody asks for an 88-CPU by its catalog number, and
// when the Z80 cards land they will be `z80`, which is what people called those
// too. The card's identity lives in its .md, where it belongs.
std::vector<BoardType> boardTypes() {
    return {
        {"memory", "RAM/ROM board: plain, unbanked memory regions", "RAM/ROM board: a list of regions and PHANTOM* -- plain, unbanked memory (bank switching is its own board, `bankmem`)"},
        {"bankmem", "Bank-switched RAM (Vector, Cromemco, North Star, ExpandoRAM)", "S-100 bank-switched RAM. One card, five decoders (card=vector|cromemco64kz|northstar|expandoram2|expandoram3): a write-only select port swaps which RAM plane(s) drive the bus. Each card owns its own decode -- one-hot select (Vector 40), 8-bit bank mask (Cromemco 40), on/off+one-hot toggle (North Star C0), PROM page-select (ExpandoRAM II FF, low nibble), or the ExpandoRAM III PROM map (FF, low nibble)"},
        {"8080", "MITS 88-CPU: 8080A CPU board", "MITS 88-CPU: an 8080A CPU board. Decodes nothing -- it drives the bus"},
        {"z80", "Generic Z80 CPU board", "Generic Z80 CPU board. Decodes nothing -- it drives the bus. The 88-CPU's twin, with a Z80 core"},
        {"8085", "Generic 8085 CPU board", "Generic 8085 CPU board. Decodes nothing -- it drives the bus. The 88-CPU's twin, with an 8085 core (RIM/SIM + TRAP/RST 5.5/6.5/7.5)"},
        {"2sio", "MITS 88-2SIO: two 6850 serial ports", "MITS 88-2SIO: two 6850 ACIAs, units 'a' and 'b'. Four ports at BASE+0..3"},
        {"sio", "MITS 88-SIO: one serial port (COM2502 UART)", "MITS 88-SIO: one COM2502 UART, unit 'tty'. Two ports at BASE+0..1. INVERTED status bits"},
        {"sbc", "SD Systems SBC-100/200: Z80 single-board computer", "SD Systems SBC-100/200: Z80 single-board computer. One 8-port block (78-7F): Intel 8251 console (unit 'tty', data 7C / status 7D, RxD->/DSR auto-baud for MSMONR21), Z80-CTC (78-7B) whose ch1 raises a mode-2 keyboard interrupt (vector 0x82) off the 8251 RxRDY, and a parallel port (7E/7F) whose OUT 7F bit 1 switches the onboard PROM out. Optional onboard boot PROM via [[board.socket]] (at+mount). variant=sbc100|sbc200"},
        {"dcdd", "MITS 88-DCDD: 8\" hard-sector floppy controller", "MITS 88-DCDD: 8\" hard-sector floppy, up to 16 drives. Three ports at BASE+0..2. INVERTED status bits"},
        {"mds", "MITS 88-MDS: 5.25\" minidisk controller", "MITS 88-MDS: 5.25\" minidisk, 4 drives. Same three ports as the dcdd -- but 300 RPM, 64 us/byte, and a motor that stops after 6.4 s"},
        {"mdsa", "North Star MDS-A: single-density 5.25\" floppy controller", "North Star MDS-A: single-density 5.25\" hard-sector floppy, up to 3 drives. No ports: a 1 K memory block at BASE (default E800) where a memory READ is the command. Boot PROM on the board -- RUN E900"},
        {"mdsad", "North Star MDS-A-D: double-density 5.25\" floppy controller", "North Star MDS-A-D: double-density 5.25\" hard-sector floppy (single, double and two-sided), up to 4 drives. No ports: a 1 K memory block at BASE (default E800) where a memory READ is the command. Boot PROM on the board -- RUN E800"},
        {"fpb", "North Star FPB-A: BCD floating point arithmetic board", "North Star FPB-A: a hardware floating point board that adds, subtracts, multiplies and divides BCD values of 2 to 14 digits. No ports: a 16-byte memory block at BASE (default DFF0). A read of BASE+2 is RESTART, and the board takes the command and the operands from the data reads that follow. DATAIN (BASE+1) returns the status, then the result. No memory may decode the page of the block"},
        {"fdcplus", "FarmTek FDC+: 1.5 MB floppy (drive type 5), serial drive (6, 7)", "FarmTek FDC+. drivetype=5 is the 1.5 MB floppy: one 10,240-byte sector a track, from the disk images in drive0..drive3. drivetype=7 (8\", with the 8 MB drive) and 6 (Minidisk) are the serial drive, which is compatible with the 88-DCDD/88-MDS. A drive server on unit 'line' holds the images, and the board fetches a whole track at a time. The drive type is read at power-on. Four ports at BASE+0..3 (08 or 80)"},
        {"hdsk", "MITS 88-HDSK Datakeeper: Pertec hard disk controller", "MITS 88-HDSK Datakeeper: Pertec hard disk, 256-byte sectors from a linear .DSK. Eight ports at BASE+0..7 (default A0). Command/handshake protocol, four page buffers"},
        {"dualsd", "S100Computers Dual SD: two microSD sockets for CP/M 3", "S100Computers Dual SD: two microSD sockets (drives 0/1) presented as raw 512-byte-sector CF/SD cards, for CP/M 3. Two ports at BASE+0..1 (default 80): status/command + data. Programmed-I/O command/handshake engine (33H-lead + 8 commands). No boot PROM -- the CPU board's monitor loads CP/M from track 0. Mount a card image (a .img with a .geo geometry sidecar)"},
        {"dualide", "S100Computers IDE-AB: two CompactFlash sockets for CP/M 3", "S100Computers IDE-AB (CF): the IDE/CompactFlash half of the IDE+ESP32 combination board -- two CF sockets (drives 0/1 = A:/B:) for CP/M 3. Five 8255 ports at BASE+0..4 (default 30): A/B data, C control lines, mode config, drive select. Programmed-I/O ATA register engine (LBA read/write, 512-byte sectors). No boot PROM -- the CPU board's monitor boots CP/M from the CF. Mounts the SAME card image as dualsd (a .img with a .geo geometry sidecar); pair with dualsd for the full A:/B:+C:/D: system"},
        {"icom", "iCOM FD3712/FD3812: 8\" floppy controller with boot PROM", "iCOM FD3712/FD3812 8\" floppy: a programmed-I/O command/handshake controller on the S-100 Interface board. Two ports at BASE+0..1 (default C0) plus a boot PROM and 6810 scratch RAM in high memory (rom=builtin:icom-fd3712-cpm | icom-fd3712-fdos | icom-fd3812-cpm). Boots CP/M 2.2 (single and double density) and FDOS. Up to 4 drives"},
        {"versafloppy", "SD Systems VersaFloppy I/II: WD177x floppy controller", "SD Systems VersaFloppy I/II: WD FD177x soft-sector floppy, up to 4 drives. Eight ports at BASE+0..7 (default 60). variant=vfi (FD1771, single density) | vfii (FD1791, single+double). Boots SDOS with the SBC-200 + DDBIOS"},
        {"tarbell", "Tarbell #1011: single-density floppy controller", "Tarbell #1011: single-density WD FD1771 floppy, up to 4 drives. Eight ports at BASE+0..7 (default F8). Carries a 32-byte boot PROM that shadows 0000 over PHANTOM* -- boots CP/M automatically at reset (bootstrap=on)"},
        {"tarbelldd", "Tarbell #2022: double-density floppy controller", "Tarbell #2022: double-density WD FD1791 floppy (mixed-density media, SD track 0), up to 4 drives. The single-density card's twin with a bitmap OUT-FC latch and a port-FD DMA/ext-addr register. Same 32-byte boot PROM"},
        {"jadedd", "Jade Double D: double-density controller, own Z80", "Jade Double D Rev C: an intelligent double-density floppy controller with its own Z80A, 2 K RAM and WD FD1791. The host loads a program (Jade's DCM2) through a 1 K window at E000-FC00 and talks to it through one port (40-43, default 43). Up to 4 drives"},
        {"disk1", "CompuPro Disk 1: uPD765A floppy controller with DMA", "CompuPro Disk 1 (1981), the Disk 1A's predecessor: an NEC uPD765A floppy controller for 8\" drives, single and double density, up to 4 drives. Four ports at BASE+0..3 (default C0): 765 status, 765 data, board status / DMA address, and a bit-banged serial line on D7. All data moves by DMA. Carries a 2716 boot EPROM whose selected 256-byte routine answers at 0000 over PHANTOM* until the guest switches it off; any reset turns it back on"},
        {"disk1a", "CompuPro Disk 1A: uPD765A floppy controller with DMA", "CompuPro Disk 1A: an NEC uPD765A floppy controller for 8\" and 5.25\" drives, single and double density, up to 4 drives. Four ports at BASE+0..3 (default C0): 765 status / drive select, 765 data, board status / DMA address, motor control. All data moves by DMA. Carries a boot EPROM whose selected 512-byte routine answers at 0000 over PHANTOM* until the guest switches it off; any reset turns it back on"},
        {"mdriveh", "CompuPro M-Drive/H: 512K RAM disk on two I/O ports", "CompuPro M-Drive/H (board 197B): a solid-state disk of 512K dynamic RAM per board, reached through two I/O ports at BASE, BASE+1 (default C6, C7). Three OUTs to BASE+1 load a 22-bit address, high byte first; each IN or OUT at BASE moves one byte and counts the address up. One entry is the whole set of up to 8 boards (`boards`); an address on a board that is not there reads FF. Neither reset changes the RAM; POWER refills it"},
        {"16fdc", "Cromemco 16FDC: floppy controller + console UART, RDOS 2.52", "Cromemco 16FDC: WD FD1793 soft-sector floppy (single + double density), up to 4 drives. Disk registers at 30-34, a TMS 5501 console UART at 00-09 (unit 'tty'), and a 4K RDOS 2.52 boot PROM at C000 (OUT 40H banks it out, RESET restores it). Boots CDOS"},
        {"64fdc", "Cromemco 64FDC: floppy controller + console UART, RDOS 3.12", "Cromemco 64FDC: the 16FDC's 1983 successor -- same FD1793 + TMS 5501, carrying an 8K RDOS 3.12 boot PROM at C000-DFFF (OUT 40H banks it out, RESET restores it). Boots CDOS"},
        {"acr", "MITS 88-ACR: audio cassette interface", "MITS 88-ACR: cassette. An 88-SIO B + an FSK modem, unit 'tape'. Brings the WIND/REWIND/EXTRACT verbs and a tape counter"},
        {"uio", "MITS 88-UIO: serial port + cassette interface", "MITS 88-UIO: serial + cassette on one board. A 6850 (unit 'serial', default 0x10) and an 88-ACR cassette section (unit 'tape', default 0x06) with motor control and a SW-1 MITS/Kansas-City modulation switch. Defaults reproduce the standard 0x10 + 0x06 layout"},
        // "CONNECT it to a file" was true when a file was the only place printing could go.
        // It is not the offer any more -- printer:, socket: and the rest are on the same
        // list HELP CONNECT prints -- and a one-liner that names one endpoint reads as if
        // it named the only one.
        {"c700", "MITS 88-C700: Centronics line-printer controller", "MITS 88-C700: Centronics line-printer controller, unit 'prn'. Two ports at BASE+0..1 (default 02). Output-only; CONNECT it to a file, a socket, or a real printer queue"},
        {"lpc", "MITS 88-LPC: 88-LP line-printer controller", "MITS 88-LPC: 88-LP line-printer controller, unit 'prn'. Two ports at BASE+0..1 (default 02). Line-buffered: 6-bit codes + PRINT/LINE FEED/CLEAR. CONNECT it to a file, a socket, or a real printer queue"},
        {"pio", "MITS 88-PIO: 8-bit parallel port", "MITS 88-PIO: 8-bit parallel port, units 'out'/'in'. Two ports at BASE+0..1 (default 04). CONNECT a printer, a keyboard, a socket"},
        {"4pio", "MITS 88-4PIO: up to four 6820 parallel ports", "MITS 88-4PIO: up to four 6820 PIAs, sections ja/jb.. per port. 16 ports from BASE (default 20). Software-set direction; CONNECT each section"},
        {"vdm1", "Processor Technology VDM-1: 16x64 memory-mapped video", "Processor Technology VDM-1: memory-mapped 16x64 video, screen RAM at BASE (default CC00), scroll/status port (default CC). MCM6576 character ROM; control codes 00-1F show their glyphs unless `blanking` says not. Needs a Display"},
        {"dazzler", "Cromemco Dazzler: color graphics", "Cromemco Dazzler: color graphics from a framebuffer in main RAM. Two ports at BASE+0..1 (default 0E): control/status and format. 32x32 to 128x128, 16 colors/greys. Needs a Display"},
        {"dazzler2", "Cromemco Dazzler II: color graphics, on-board RAM", "Cromemco Dazzler II (a modern board): the Dazzler with its picture in 4 KB of RAM on the card, not main RAM. It watches memory writes, so the picture can sit in a ROM or an empty address, and it holds undefined data until a base is set. Ports 0E/0F as the Dazzler. Needs a Display"},
        {"vdb8024", "SD Systems VDB-8024: 80x24 video terminal board", "SD Systems VDB-8024: an 80x24 video terminal on one board -- the video console for an SBC-100/200 (the alternative to the 8251). Two I/O ports at BASE+0..1 (default 00): status/keyboard/display. Unit 'keyboard' (CONNECT). Optional keyboard-strobe interrupt strap (interrupt=vi0..vi7) for the SBC-200's CTC to vector -- what the SD video CBIOS needs; polled by default. Boots sdmonv21. Needs a Display"},
        {"vgdmdc", "Vector Graphic Dual-Mode: 5.25\" floppy controller, 4 drives", "Vector Graphic Dual-Mode Disk Controller, floppy half: 4 drives of 77-track 16-hard-sector disks in 275-byte slots, 1 or 2 sides, at four ports from PORT (default C0). A 512-byte buffer RAM, a 32-bit ECC, and a 4-second motor timer. While busy the board answers no port. Monitor 4.3 boots from drive 1"},
        {"vgmdc", "Vector Graphic Micropolis: 5.25\" floppy controller, 4 drives", "Vector Graphic Micropolis Disk Controller Board: 4 drives of 77-track 16-hard-sector disks in 275-byte slots, in a 1K memory block at BASE (default F800). A boot PROM, four registers at BASE+200, no buffer and no DMA: the guest moves each byte, paced by PRDY. Holds the MBOOT ROM"},
        {"vgbsii", "Vector Graphic Bitstreamer II: 3 8251s, 55 Hz clock", "Vector Graphic Bitstreamer II: three 8251 serial channels (units a, b, c), two parallel latches and a 55 Hz clock latch at eight ports from PORT (default 02). OUT to PORT+6 is the interrupt mask, and IN from PORT+7 clears the clock latch. Interrupts are jumpers, off by default. `j4_d0` is the wire OASIS needs on bit 0 of IN PORT+6"},
        {"vgbs", "Vector Graphic Bit Streamer: one 8251, two parallel ports", "Vector Graphic Bit Streamer: an I/O board at four ports from a multiple of 4. Base+0 and +1 are parallel ports A and B, with latched outputs and open inputs that read FF. Base+2 and +3 are the data and status of one 8251 (unit 'serial'). No clock and no interrupts"},
        {"vgzcb", "Vector Graphic ZCB: Z-80 single board computer", "Vector Graphic ZCB: a Z-80 processor with up to three PROM sockets in E000-EFFF ([[board.socket]], at + mount), 1K of RAM at FC00, one 8251 (unit 'serial', ports 04-07, 06 and 07 repeat 04 and 05) and one 8255 (ports 08-0B). After a reset the board pulls PHANTOM* and every address decodes as the E000 block, until the first memory cycle in E000-FFFF. No on-board interrupts"},
        {"vgfwii", "Vector Graphic Flashwriter II: 80x24 video and keyboard port", "Vector Graphic Flashwriter II: 2K of memory-mapped video RAM at BASE (default F000) shown as 24 rows of 80 characters, and two input ports at PORT (default 00): status and keyboard data. Unit 'keyboard' (CONNECT). The key flag drives pin 73 with no vector, so the acknowledge reads as RST 7 (`interrupt`). Needs a Display"},
        {"polycpu", "PolyMorphic processor board: 8080, ROM, RAM, 8251, interrupts", "PolyMorphic Systems processor board (POLY 88, System 88): an 8080 with 4K of on-board memory and 16 ports, moved together by BASE (default 0000). Three 1K ROM sockets ([[board.socket]], at + mount), 512 bytes of RAM at BASE+C00, one 8251 (units 'cassette' and 'printer', CONNECT), a 50/60 Hz line clock, single step, and an interrupt encoder for VI0-VI7 in which VI7 is the highest and VIn gives RST 7-n. Pin 73 is not connected"},
        {"polydd", "PolyMorphic double-density disk: 5.25\" controller, 3 drives", "PolyMorphic Systems 5.25\" double density disk controller (System 88 8813 and 8810): three drives with 20 sectors of 256 bytes on a track. Straps set one or two sides (`sides`), 35 or 77 tracks (`tracks`) and the drive table (`timing`). The host works through shared memory at 1C00-1EFF: a control area, a state byte at 1C04 and two pages. The board is a model of what its Z80 program (ROM 035095) does there; it does not run that program, so command F7 (run host code) answers an error. The image holds the data alone, in logical sector order: 358,400 bytes with two sides, 179,200 with one"},
        {"polysd", "PolyMorphic single-density disk: 5.25\" controller, 3 drives", "PolyMorphic Systems single-density disk controller (POLY 88, System 88): three 5.25\" drives of 35 tracks, 10 hard sectors and 256 bytes, one side. A 6852 at ports 20-27 and an 8255 at ports 28-2F, with no jumpers. The guest moves each byte. Each sector pulls VI5. The image holds the data alone (89,600 bytes), and the board makes the sector header and the checksum"},
        {"polyvti", "PolyMorphic VTI: 64x16 video with block graphics, keyboard port", "PolyMorphic Systems Video Terminal Interface: 1K of memory-mapped video RAM at BASE (default F800) shown as 16 lines of 64 characters. A byte with bit 7 set is a character, and any other byte is six graphics blocks. The high byte of BASE is the keyboard data port, and the next port is the status. Unit 'keyboard' (CONNECT). A key pulls a VI line (`interrupt`, default vi2). Needs a Display"},
        {"cadzilla", "CADzilla: HD63484 ACRTC graphics board with a Bt453 RAMDAC", "CADzilla: an HD63484 ACRTC graphics board with a Bt453 RAMDAC and 2 MB of fixed frame memory, on a fixed VESA monitor (mode: 640x480, 800x600, 1024x768 (default)). One 8-port I/O block at BASE (default 70): ACRTC RS=0 at +0, MODE register at +1 (write-only: HSPOL/VSPOL/AMODE/OLEN), ACRTC RS=1 at +2, Bt453 at +4..+7. Draws by command through the ACRTC FIFO; wired for 8 bpp, GAI +8, single or interleaved access set by MODE AMODE. Interrupts (SW1-8) optional (interrupt=none|int|vi0..vi7). Needs a Display"},
        {"edacvs", "EDA Color Video & Sound: TMS9918A video and AY-3-8910 sound", "EDA Color Video & Sound Generator: a TMS9918A video processor with 16 KB of its own RAM and an AY-3-8910 sound generator. Four ports from BASE (default 80): sound register number and data, video RAM data, video registers and status. The 60 Hz frame interrupt goes to a VI line (interrupt=none|vi0..vi7, default none). Needs a Display, and a crystal (clock_hz) to play"},
        {"d7a", "Cromemco D+7A: analog + parallel I/O, joysticks", "Cromemco D+7A: analog + parallel I/O. Eight ports from BASE (default 18): one parallel port + seven two's-complement A/D-in/D/A-out channels. Reads 1-2 JS-1 joysticks from the host"},
        {"music6", "Newtech Model 6 Music Board: 6-bit D/A and speaker", "Newtech Model 6 Music Board: one write-only port into a 6-bit D/A, an amplifier and a speaker. Answers at four addresses from BASE (default 24); DO7..DO2 are latched. A program makes the sound by writing the port in a timed loop. Needs a crystal (clock_hz) to play"},
        {"ss100", "PAiA SS-100: Votrax SC-01-A speech synthesizer", "PAiA SS-100: a Votrax SC-01-A phoneme speech synthesizer. Two write-only ports from BASE (default 30): data (phoneme b0-5, inflection b6-7) and control (enable, volume, mode, master clock). A/R raises an interrupt when enabled (interrupt=none|int|vi0..vi7, default vi0). Needs a crystal (clock_hz) to play"},
        {"sol", "Processor Technology Sol-PC I/O: serial, keyboard, tape", "Processor Technology Sol-PC I/O: serial, keyboard, parallel, CUTS tape as one board. Seven ports F8..FE. Units serial/printer/keyboard (CONNECT) and tape1/tape2 (MOUNT). Brings the WIND/REWIND/EXTRACT verbs and a tape counter"},
        // Not a toggle: the SENSE switches a guest reads at IN 0FFH are a CONFIGURED byte
        // (SET fp0 sense=, or TOML) -- there is no switch on this board to flip. No OUT.
        {"fp", "Altair front panel: the SENSE switches at IN 0FFH", "Altair front panel: the SENSE switches a guest reads at IN 0FFH -- a configured byte (SET fp0 sense= or TOML), not toggled here. No OUT"},
        {"turnkey", "MITS 8800b Turnkey Module: boot PROM, serial, auto-start", "MITS 8800b Turnkey Module: phantom boot PROM (FC00-FFFF), integrated 6850 SIO (unit 'tty', default 0x10), sense switches at FF, and the Auto-Start JMP jam. Sockets via [[board.socket]]"},
        {"virtc", "MITS 88-VI/RTC: vectored interrupts + real-time clock", "MITS 88-VI/RTC: vectored interrupts (VI0-VI7 -> RST n) and a real-time clock. One port at FE"},
        {"rtc100", "SciTronics RTC-100: battery-backed clock/calendar", "SciTronics RTC-100: an S-100 battery-backed real-time clock/calendar (OKI MSM5832) behind a 6821 PIA. Four consecutive ports from a base that must be a multiple of 4 (port A data/direction at base+0 -- digit address in the low nibble, digit data in the HIGH nibble on a read; port A control at base+1 -- CA2 is the clock's Hold, low = stopped; port B at base+2 -- bit 0 is the Write strobe; port B control at base+3 -- CB2 is the Read line). Keeps time from the host, battery-backed across RESET, and settable by the guest. Optional once-a-second interrupt on pin 73, vectored by the card itself with RST 0-7 (the `restart` switch)"},
        {"ss1", "CompuPro System Support 1: interrupts, timer, clock, serial", "CompuPro System Support 1: multifunction S-100 board. Dual 8259A interrupt controllers in a master/slave cascade (master/slave at base+0..+3; master watches VI0-6 and drives pin 73, slave takes the timer OUTs and the UART's Rx/TxRDY), an 8253 interval timer (three counters + control at base+4..+7, 2 MHz clock), the OKI MSM5832 battery-backed real-time clock/calendar (command/data at base+10/+11) and a 2651 UART serial channel (base+12..+15); base default 50H. The math socket (base+8/+9) takes an AMD 9511A or 9512 with `math`, and is empty by default"},
        {"hostbridge", "Host Bridge: file transfer to the host (not a period board)", "Host Bridge: guest <-> host file transfer, sandboxed. OUR OWN BOARD, not a period one. Two ports at BASE+0..1. R.COM/W.COM/HDIR.COM"},
        {"fujinet", "FujiNet S-100 board: pipe, disk controller, 2SIO and boot page", "FujiNet S-100 board, Rev0: the FujiBus pipe, the disk controller, the 2SIO and the boot page. The pipe is four ports from BASE (default A0) that carry packets between the guest and FujiNet: PUTC/GETC at +0, STATUS/CONTROL at +1, a 1 kHz counter at +2; +3 reads FF. CONNECT the unit 'link' to a running fujinet-pc, for example socket:127.0.0.1:1985. The board calls again when the connection is lost. With fdc=on, an 88-DCDD compatible disk controller answers at 08-0B, and its drives 0-7 are FujiNet's disk slots 1-8. With sio=on, a 2SIO answers at `sioport` (default 14-17): channel A is FujiNet's modem, and channel B is its printer. With rom=on, 256 bytes at `page` (default FF00) start the machine: RUN FF00 loads FujiNet's CONFIG program through the pipe, and RUN FF03 loads the disk boot loader. phantom=on takes RAM off the bus while the board answers a memory read, and jump=on starts the boot page after RESET. No interrupts"},
        {"pb1", "SSM PB1: 2708/2716 EPROM programmer", "SSM PB1: 2708/2716 EPROM programmer + on-board EPROM board. A 4K programming-socket window (default D000, sockets U22=2708/U23=2716) and one control port (default 10): OUT arms the board and picks the chip (D0=2708, D1=2716), then a window write burns a byte and a window read disarms it. Save the burn to a host hex file with `SAVE file window`. Optional read-only on-board EPROM area via [[board.prom]] (at + mount). The board ships no firmware -- run any 2708/2716 burner, such as SSM's own from the PB1 manual"},
        {"pmmi", "PMMI MM-103: Bell 103 modem", "PMMI MM-103: Bell 103 modem on an S-100 card, unit 'line'. Four ports at BASE+0..3 (default C0), read/write different registers. dial=host:port places a call over TCP when the guest goes off-hook with DTR; answer=port rings the guest on an inbound call. CONNECT the line to a file, socket or real serial port instead. Pulse digits are not decoded; no interrupts"},
        {"gsio", "Generic SIO: two strap-configurable serial channels", "Generic SIO: a strap-configurable serial board with TWO independent channels, units 'a' and 'b' (configure each under [board.unit.a] / [board.unit.b]). Basic transmit/receive only -- no programmable word length, parity, stop bits or framing/overrun status; a specific card that needs those is a separate emulated board. Per channel you strap: a status/control port (status_port -- read synthesizes DAV/TBMT at bit positions you pick, write is discarded) and a data port (data_port); one inverter_gate knob inverts both status bits together. Built-in profiles preset the straps: profile=sior1 (MITS SIO Rev 1, the default) | sior0 (MITS SIO Rev 0) | tuart (Cromemco TU-ART) | imsai-sio2 | compupro-if2 (CompuPro Interfacer II) | compupro-ss1 (CompuPro System Support 1). Channel a defaults to ports 0/1, b to 2/3. Polled, no interrupts. CONNECT each channel to a file, socket, serial port, in:/out:"},
        {"interfacer1", "CompuPro Interfacer 1: two serial channels", "CompuPro Interfacer 1 (Godbout 133H): two serial channels 'a' and 'b', each a real 1602-family UART at its own 2-port block (switch S2/S3: port, enabled; default A at 00-01, B at 02-03), data at the even address and status at the odd one unless J14 swaps them (swap_ports). An OUT to the status address writes a control latch: each 1 bit inverts that line from its power-up strap and each 0 returns it, for the word format (data_bits 7/8, parity_sense, parity, stop_bits), the RS-232 outputs ca (RTS) and cd (DTR), and the two interrupt enables; reset clears the latch. The status byte is TBMT D0, DAV D1, OPT D2 (opt = cf or eoc), PE D3, OR D4, FE D5, CC D6, CB D7; the RS-232 inputs read 0 when ON. Per channel, RxINT (DAV and the RX enable) and TxINT (TBMT and the TX enable) are jumpered on J11 to vi0..vi7 or none (rx_int/tx_int); J11 has no pin-73 position. Baud from switch S1, 50-19200. CONNECT each channel to a file, socket, serial port, in:/out:"},
        {"io4", "SSM IO-4: two serial + two parallel ports", "SSM IO-4 (2P+2S): the real Solid State Music board -- two full-duplex serial channels AND a four-port parallel section. Serial units 'a'/'b' are real 1602-family UARTs with programmable word length (data_bits 5-8), parity and stop bits (unlike the generic gsio), plus the full status-word strap-up (stat_* map, invert_status, port_reversal) and named profiles (default altair-rev1). A 4-port block set by switch S3 (default 0-3): Serial A status/data at BASE+0/+1, Serial B at BASE+2/+3. Parallel units 'pa'/'pb' are 8212 latched ports (input latch + service request, output latch) on their own 2-port block set by switch S4 (par_port, default 4-5): Parallel A at PAR+0, B at PAR+1; a byte the far end sends is strobed in, a write latches out, and the §3.2.2 status/data console flag is strappable (dav_bit/dav_source/dav_active_low). If the two blocks overlap, neither section answers the shared ports. Each serial channel's receive (DAV) and transmit (TBMT) and each parallel input (service request) can raise an interrupt, strapped on header W4 to a VI line, pin 73 (int), or none (rx_int/tx_int per serial channel, int per parallel port) -- there is no software enable, the strap is the enable, and a parallel input interrupt rises even when the port is not addressed. Configure each unit under [board.unit.a] / [board.unit.pa] etc.; CONNECT each to a file, socket, serial port, in:/out:"},
        {"propio", "S100Computers Console IO: Propeller console serial port", "S100Computers Console IO Board (Parallax-Propeller console), unit 'serial'. A strap-configurable serial subtype preset to the board's documented convention: status/data at 00/01, RX-ready = status bit 1, TX-ready = status bit 2, both active high. Every strap (status_port/data_port/dav/tbmt/inverter_gate) is still overridable -- the real board is jumpered. Polled, no interrupts. CONNECT it to a file, socket, serial port, in:/out:"},
        {"v2z80rom", "S100Computers V2 Z80: paged monitor EEPROM", "S100Computers V2 Z80 CPU board -- its onboard paged monitor EEPROM (the Z80 itself is board 'z80cpu'). An 8K 28C64 at F000-FFFF holding two 4K pages, builtin:master0 (low) / master1 (high), selected by OUT D3H bit1 (bit0=1 inactivates the EEPROM so RAM shows through). Shadows RAM in its window while enabled. Cold-start the MASTER monitor with startup=[\"RUN F000\"]; the 'I' command boots CP/M 3 off a dualsd card"},
    };
}

std::unique_ptr<Board> makeBoard(const std::string& typeName) {
    // A board type is a name the operator typed, so `2SIO` is `2sio` (core/board.h).
    const std::string type = lowerAscii(typeName);
    if (type == "memory") return std::make_unique<MemoryBoard>();
    if (type == "bankmem") return std::make_unique<MemBankBoard>();
    if (type == "8080") return std::make_unique<Cpu8080Board>();
    if (type == "z80") return std::make_unique<CpuZ80Board>();
    if (type == "8085") return std::make_unique<Cpu8085Board>();
    if (type == "2sio") return std::make_unique<Sio2Board>();
    if (type == "sio") return std::make_unique<SioBoard>();
    if (type == "sbc") return std::make_unique<SbcBoard>();
    if (type == "dcdd") return std::make_unique<DcddBoard>();
    if (type == "mds") return std::make_unique<MdsBoard>();
    if (type == "mdsa") return std::make_unique<MdsABoard>();
    if (type == "mdsad") return std::make_unique<MdsADBoard>();
    if (type == "fpb") return std::make_unique<NorthStarFpb>();
    if (type == "fdcplus") return std::make_unique<FdcPlusBoard>();
    if (type == "hdsk") return std::make_unique<HdskBoard>();
    if (type == "dualide") return std::make_unique<DualIdeBoard>();
    if (type == "dualsd") return std::make_unique<DualSdBoard>();
    if (type == "icom") return std::make_unique<IcomFdBoard>();
    if (type == "versafloppy") return std::make_unique<VersaFloppyBoard>();
    if (type == "tarbell") return std::make_unique<TarbellBoard>();
    if (type == "tarbelldd") return std::make_unique<TarbellDdBoard>();
    if (type == "jadedd") return std::make_unique<JadeDdBoard>();
    if (type == "16fdc") return std::make_unique<Fdc16Board>();
    if (type == "64fdc") return std::make_unique<Fdc64Board>();
    if (type == "acr") return std::make_unique<AcrBoard>();
    if (type == "uio") return std::make_unique<UioBoard>();
    if (type == "c700") return std::make_unique<C700Board>();
    if (type == "lpc") return std::make_unique<LpcBoard>();
    if (type == "pio") return std::make_unique<PioBoard>();
    if (type == "4pio") return std::make_unique<Pio4Board>();
    if (type == "vdm1") return std::make_unique<VdmBoard>();
    if (type == "dazzler") return std::make_unique<DazzlerBoard>();
    if (type == "dazzler2") return std::make_unique<Dazzler2Board>();
    if (type == "vdb8024") return std::make_unique<Vdb8024Board>();
    if (type == "vgbsii") return std::make_unique<Bitstreamer2Board>();
    if (type == "vgdmdc") return std::make_unique<DualModeBoard>();
    if (type == "vgmdc") return std::make_unique<MicropolisBoard>();
    if (type == "vgfwii") return std::make_unique<FwiiBoard>();
    if (type == "vgbs") return std::make_unique<BitstreamerBoard>();
    if (type == "vgzcb") return std::make_unique<ZcbBoard>();
    if (type == "polycpu") return std::make_unique<PolyCpuBoard>();
    if (type == "polydd") return std::make_unique<PolyDdBoard>();
    if (type == "polysd") return std::make_unique<PolySdBoard>();
    if (type == "polyvti") return std::make_unique<VtiBoard>();
    if (type == "cadzilla") return std::make_unique<CadzillaBoard>();
    if (type == "edacvs") return std::make_unique<EdaCvsBoard>();
    if (type == "d7a") return std::make_unique<D7aBoard>();
    if (type == "music6") return std::make_unique<NewtechMusicBoard>();
    if (type == "ss100") return std::make_unique<PaiaSs100>();
    if (type == "sol") return std::make_unique<SolBoard>();
    if (type == "fp") return std::make_unique<FrontPanelBoard>();
    if (type == "turnkey") return std::make_unique<TurnkeyBoard>();
    if (type == "virtc") return std::make_unique<VirtcBoard>();
    if (type == "ss1") return std::make_unique<Ss1Board>();
    if (type == "disk1") return std::make_unique<CompuProDisk1Board>();
    if (type == "disk1a") return std::make_unique<CompuProDisk1aBoard>();
    if (type == "mdriveh") return std::make_unique<MDriveHBoard>();
    if (type == "rtc100") return std::make_unique<Rtc100Board>();
    if (type == "hostbridge") return std::make_unique<HostBridgeBoard>();
    if (type == "fujinet") return std::make_unique<FujiNetBoard>();
    if (type == "pb1") return std::make_unique<Pb1Board>();
    if (type == "pmmi") return std::make_unique<PmmiBoard>();
    if (type == "gsio") return std::make_unique<GsioBoard>();
    if (type == "io4") return std::make_unique<Io4Board>();
    if (type == "interfacer1") return std::make_unique<InterfacerOneBoard>();
    if (type == "propio") return std::make_unique<PropIoBoard>();
    if (type == "v2z80rom") return std::make_unique<V2Z80RomBoard>();
    return nullptr;
}

} // namespace altair
