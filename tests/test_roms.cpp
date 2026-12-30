#include "test.h"

#include "core/crc32.h"
#include "core/roms.h"

using namespace altair;

// DESIGN.md 0.1 applied to binaries. A ROM image is a HARDWARE FACT: if a bit is
// wrong, every piece of software above it gets debugged against the wrong ground
// truth, and it looks like a software bug for a very long time. So the CRC of
// every built-in is checked here, against the value recorded in docs/roms.md --
// and someone's editor mangling a binary becomes a failing test instead of a
// mystery.
void test_roms() {
    SECTION("built-in ROMs -- provenance (docs/roms.md)");

    CHECK(!builtinRoms().empty(), "at least one ROM is compiled in");

    const BuiltinRom* dbl = findRom("dbl");
    CHECK(dbl != nullptr, "builtin:dbl exists");
    if (!dbl) return;

    Image img;
    std::string err;
    CHECK(decodeRom(*dbl, 0, img, err), "DBL.HEX decodes (every record checksums)");

    // Altair Disk Boot Loader 4.1, disassembled by Martin Eberhard from an EPROM
    // labeled "DBL 4.1" found socketed in a MITS Turnkey board.
    CHECK(img.size() == 256, "DBL is exactly 256 bytes -- a complete part, not truncated");
    CHECK(img.lo() == 0xFF00, "DBL starts at FF00");
    CHECK(img.hi() == 0xFFFF, "DBL ends at FFFF");
    CHECK(img.contiguous(), "DBL has no gaps");

    auto flat = img.flat();
    CHECK(crc32(flat) == 0x8E658905u, "DBL CRC32 == 8E658905 (docs/roms.md)");

    // The PROM's first act: copy ITSELF from FF13 into RAM at 2C00 and jump
    // there, because the EPROM was too slow to execute from. Checked here
    // because it is the fact that disproves the "DBL needs shadow RAM" claim
    // that was fabricated in an earlier draft -- DBL never writes to FFxx at all.
    CHECK(flat[0] == 0x21 && flat[1] == 0x13 && flat[2] == 0xFF, "FF00: LXI H,FF13");
    CHECK(flat[3] == 0x11 && flat[4] == 0x00 && flat[5] == 0x2C, "FF03: LXI D,2C00");
    CHECK(flat[6] == 0x0E && flat[7] == 0xEB, "FF06: MVI C,EB  (235 bytes to copy)");
    CHECK(flat[0x10] == 0xC3 && flat[0x11] == 0x00 && flat[0x12] == 0x2C, "FF10: JMP 2C00");

    // ---- MDBL: the MINIdisk boot loader, and it is NOT the same PROM ----------------
    //
    // Same address, same size, same self-relocating trick -- and it will not read an 8"
    // floppy any more than DBL will read a minidisk. The two are one instruction apart at
    // FF03 and a whole controller apart in fact, which is exactly why they both get a CRC
    // here: put the wrong one at FF00 and nothing announces it. The machine just hangs.
    const BuiltinRom* mdbl = findRom("mdbl");
    CHECK(mdbl != nullptr, "builtin:mdbl exists");
    if (!mdbl) return;

    Image m;
    CHECK(decodeRom(*mdbl, 0, m, err), "MDBL.HEX decodes (every record checksums)");
    CHECK(m.size() == 256, "MDBL is exactly 256 bytes");
    CHECK(m.lo() == 0xFF00 && m.hi() == 0xFFFF, "MDBL lives at FF00-FFFF, same socket as DBL");
    CHECK(m.contiguous(), "MDBL has no gaps");

    auto mf = m.flat();
    CHECK(crc32(mf) == 0x3BC20ADDu, "MDBL CRC32 == 3BC20ADD (docs/roms.md)");

    // The same opening move as DBL -- copy myself into RAM, because a 1702A is too slow to
    // run from -- but to 4C00, not 2C00, and 227 bytes, not 235. THAT is the whole tell.
    CHECK(mf[0] == 0x21 && mf[1] == 0x13 && mf[2] == 0xFF, "FF00: LXI H,FF13  (same as DBL)");
    CHECK(mf[3] == 0x11 && mf[4] == 0x00 && mf[5] == 0x4C, "FF03: LXI D,4C00  -- and DBL says 2C00");
    CHECK(mf[6] == 0x0E && mf[7] == 0xE3, "FF06: MVI C,E3  (227 bytes -- DBL copies 235)");
    CHECK(mf != flat, "so they are DIFFERENT PROMS, and the CRCs above are what keep them apart");

    // ---- Martin Eberhard's improved boot loaders and monitors -----------------------
    //
    // Same rule as DBL/MDBL: a ROM image is a hardware fact, so every built-in gets its
    // CRC32 checked against the value recorded in docs/roms.md. A corrupted embed then
    // fails the BUILD, not a user chasing a phantom software bug. Provenance and the
    // per-ROM listing each was verified against are in docs/roms.md and roms/<NAME>/.
    struct Case {
        const char* name;
        uint16_t lo, hi;
        size_t size;
        uint32_t crc;
        bool contiguous;
    };
    // CDBL 3.00, HDBL 2.00, ACUTER 1.0 and CUTER 1.3 place themselves contiguously; AMON
    // 3.0 is a 4K monitor image with gaps (a vector at F000, the bulk from F800), so flat()
    // spans F000-FFFE (4095 bytes) with the 288 unprogrammed bytes read back as FF -- the
    // CRC below is over that FF-filled span, exactly what SHOW ROMS and a mounted region see.
    // CUTER 1.3 is the original Processor Technology part (VDM console at CC00, port C8),
    // distinct from ACUTER, which is Douglas's serial-console Altair port of the same source.
    // SOLOS 1.3 is CUTER's Sol-20 sibling -- the same era and vendor, but the Sol-PC's own OS,
    // driving its integrated I/O at the fixed hardware ports F8-FF (a complete 2048-byte part).
    // MBL is the odd one out: not a disk loader at all but the Multi Boot Loader, a paper/cassette
    // tape bootstrap at FE00 (not FF00) that reads any MITS tape format. It is NOT mdbl -- one is
    // the MINIdisk loader, the other the multi-TAPE loader, and the near-identical names are
    // exactly the confusion (issue #124) the CRC and address below exist to nail down.
    const Case cases[] = {
        {"cdbl",   0xFF00, 0xFFF4,  245, 0x0558293Eu, true},
        {"hdbl",   0xFC00, 0xFCFE,  255, 0x796FCA9Bu, true},
        {"amon",   0xF000, 0xFFFE, 4095, 0xC00DC413u, false},
        {"acuter", 0xF000, 0xF7FF, 2048, 0x4A4E608Du, true},
        {"cuter",  0xC000, 0xC7FA, 2043, 0xB0106ED2u, true},
        {"solos",  0xC000, 0xC7FF, 2048, 0x4D0AF383u, true},
        {"mbl",    0xFE00, 0xFEFF,  256, 0x5E21410Eu, true},
        // SD Systems parts, embedded ahead of the SBC-100/200 and VersaFloppy boards
        // (docs/roms.md): the MS monitor PROM at E000 and the VersaFloppy DDBIOS at F000,
        // both complete 2K-window images verified against their own assembler listings.
        {"ddb200",   0xF000, 0xF7F9, 2042, 0xD94C68DCu, true},
        {"msmonr21", 0xE000, 0xE7FF, 2048, 0x64428921u, true},
        // sdmonv21 is the SD (VDB-8024 video console, ports 00/01) sibling of msmonr21;
        // same E000 window and size, a different console driver -- and a different CRC.
        {"sdmonv21", 0xE000, 0xE7FF, 2048, 0x4B101B4Bu, true},
        // PolyMorphic monitor 4.0 for the POLY 88, the first of the three 1K sockets.
        {"polymon40", 0x0000, 0x03FF, 1024, 0x0BAA1A4Cu, true},
        // Polex 3.11, for the second socket. The last two bytes of the 1K are not programmed.
        {"polex311", 0x0400, 0x07FD, 1022, 0x85E5F9C5u, true},
        // The Helper Monitor 1.2, for the same socket. The last six bytes are not programmed.
        {"helprmon", 0x0400, 0x07F9, 1018, 0x6F6DE9F7u, true},
        // Bootmod 1.2, for the third socket. deramp's HEX has the addresses F000-F3F2, where the
        // code runs after it copies itself. Ours has the socket's address, with the same bytes.
        {"bootmod", 0x0800, 0x0BF2, 1011, 0x19E0D262u, true},
        // The PolyMorphic disk ROMs, version 7.5, for the second and third sockets. deramp's one HEX,
        // cut at 0800.
        {"polydisk75-2", 0x0400, 0x07FF, 1024, 0x7011F3A3u, true},
        {"polydisk75-1", 0x0800, 0x0BFF, 1024, 0x9F7570E2u, true},
        // The PolyMorphic ROMs 8.1, for all three sockets. Made here from deramp's BIN images.
        {"polymon81", 0x0000, 0x03FF, 1024, 0xF32B2C00u, true},
        {"polydisk81-2", 0x0400, 0x07FF, 1024, 0x60C4C0FAu, true},
        {"polydisk81-1", 0x0800, 0x0BFF, 1024, 0x797EF415u, true},
        // Vector Graphic Monitor 4.3, a binary image with no listing. A .BIN has no address of
        // its own, so the range starts at 0000; the machine file mounts it at E000.
        {"vgmon43", 0x0000, 0x0FFF, 4096, 0x29A0FCEEu, true},
        // Monitors 4.0 and 4.0c, the same: mounted at E000. 4.0c is the 1616 bytes that assemble,
        // and the sum 78 on Vector's sheet is the sum of those bytes.
        {"vgmon40",  0x0000, 0x07FF, 2048, 0x95D8858Fu, true},
        {"vgmon40c", 0x0000, 0x064F, 1616, 0x6662335Cu, true},
        // Monitor 2.0C, mounted at C000 on vgmz. deramp's HEX with B set to D800.
        {"vgmon20c", 0x0000, 0x03D5, 982, 0xF1103B3Du, true},
        // Monitor 4.1, assembled from the listing. Sum 17 where Vector's sheet says 16.
        {"vgmon41", 0x0000, 0x07FF, 2048, 0x80011EC9u, true},
        // The Tarbell floppy boot PROM: 32 bytes at 0000, shared by the single- and
        // double-density cards. Reads track 0 sector 1 into 0000 and jumps into it (07D).
        {"tarbell-sd", 0x0000, 0x001F, 32, 0x55E3446Du, true},
        // MITS Extended ROM BASIC 16K: the whole interpreter in eight 2K PROMs at
        // C000-FFFF, executed in place (no RAM copy). A complete, contiguous 16K part;
        // its last 2K is the disk bootloader reached via RUN FF00. machines/rombasic.toml.
        {"rombasic", 0xC000, 0xFFFF, 16384, 0x643FE88Bu, true},
        // Cromemco RDOS boot/monitor PROMs (the 16FDC/64FDC floppy controllers). RDOS 2.52
        // is the 16FDC part (Joe's ROM): its rdos0252.hex spans C000-D000 (4097 bytes) --
        // 4K of 2732 at C000-CFFF plus one trailing assembler pad byte at D000, one past the
        // EPROM, which the board's 4K ROM window never maps. RDOS 3.12 is the 64FDC's 8K
        // successor at C000-DFFF -- grew past the 16FDC's 4K into the second half. Both are
        // .hex (absolute addresses); docs/roms.md carries the provenance and both listings.
        {"rdos252", 0xC000, 0xD000, 4097, 0xA006878Eu, true},
        {"rdos312", 0xC000, 0xDFFF, 8192, 0x59EBD5ECu, true},
        // The iCOM FD3712/FD3812 8" floppy interface boot PROMs. The FD3712 carries two:
        // a CP/M 2.2 loader at F000 (JMP F073) and iCOM's own FDOS/EDOS bootstrap +
        // mini-monitor at C000 (JMP C015). The FD3812 double-density card's Lifeboat CP/M
        // 2.2 loader also lives at F000 but is 1010 bytes (F000-F3F1), not a full 1K -- put
        // the wrong one in and the machine hangs the same silent way, so each gets a CRC.
        // Mike Douglas disassemblies, deramp.com; the icom board maps them via rom=.
        {"icom-fd3712-cpm",  0xF000, 0xF3FF, 1024, 0x82361A3Bu, true},
        {"icom-fd3712-fdos", 0xC000, 0xC3FF, 1024, 0x47140DCCu, true},
        {"icom-fd3812-cpm",  0xF000, 0xF3F1, 1010, 0x7FCFCA76u, true},
        // The Jade Double D host boot PROM (DDBOOT, CP/M 2.2 Release 2): 590 bytes at F000,
        // assembled by DRI ASM from Jade's own source on the master disk. It starts the board
        // Z80 and is the console for Jade's BIOS, so it stays mapped while CP/M runs. An ORG
        // puts the injection module's NMI handler at its offset 0066h, which leaves F1E3-F1EB
        // unprogrammed (read as FF).
        {"ddboot",           0xF000, 0xF24D,  590, 0x631C3AD5u, false},
        // The same PROM patched at Jade's patch points for an 88-2SIO console at 10/11 (INIT
        // resets the 6850; status bits RDRF/TDRE). Every address, the gap included, is unmoved.
        {"ddboot-2sio",      0xF000, 0xF24D,  590, 0xA017E174u, false},
        // S100Computers MASTER V6.6, the V2 Z80 CPU board's onboard 28C64 monitor EEPROM
        // (docs/roms.md). Two 4K "pages" both assembled ORG F000, selected by OUT D3H bit 1:
        // master0 = the low page (everyday menu), master1 = the high page (XModem + the SD/CF
        // CP/M-3 boot). Each is programmed only part-way into the 4K F000-FFFF window and reads
        // FF past its end, so the flat span stops short of FFFF -- put the wrong page image in
        // and the machine hangs the same silent way, which is why each gets a CRC here.
        {"master0", 0xF000, 0xFF18, 3865, 0xE2276961u, true},
        {"master1", 0xF000, 0xFDB2, 3507, 0x70A572EDu, true},
        // SSM Microcomputer Products 8080 System Monitor V1.0 (C. E. Ohme): a single 2K
        // EPROM at F000-F7FF assembled from three independent modules -- the monitor (F000),
        // the System Configuration Package/driver tables (F600), and the VB1 video driver
        // (F700). They do not link against one another, so the image has two small gaps that
        // read FF (F5EE-F5FF and F6EA-F6FF) -> non-contiguous, CRC over the FF-filled 2K span.
        // Built with M80/L80 under CP/M (roms/SSM-8080MON/, docs/devguide/assembling-roms.md);
        // boots to "MONITOR V1.0" with a working prompt. This is the PB1 manual's MONIT.
        {"ssm-8080mon", 0xF000, 0xF7FF, 2048, 0x27636BB0u, false},
        // The North Star floppy boot PROMs, one per controller, each a complete 256-byte
        // part. The MDS-A's is assembled for E900 (the board answers it at E800 too); the
        // MDS-A-D's is the first page of the window, E800. Both are Martin Eberhard
        // disassemblies that reassemble to the PROM bytes. The CP/M and North Star DOS disks
        // CALL the MDS-A PROM's read routine at E91E, so a wrong byte here is a disk that
        // boots halfway.
        {"nsboot-sd", 0xE900, 0xE9FF, 256, 0x754E53E5u, true},
        {"nsboot-dd", 0xE800, 0xE8FF, 256, 0x7AAFA134u, true},
        // The CompuPro Disk 1A's 2764: sixteen 512-byte boot routines in one full 8 KB part.
        // The board shows one routine at 0000 (`routine`), so the image starts at 0 too.
        {"disk1a", 0x0000, 0x1FFF, 8192, 0x93DBAEF4u, true},
        // The CompuPro Disk 1's 2716, a factory dump: eight 256-byte routines, 0-3 for the 8086
        // and 4-7 for the 8080/Z80. The board shows one at 0000 (`routine`).
        {"disk1", 0x0000, 0x07FF, 2048, 0xEBA8EE41u, true},
        // The three images of the FujiNet S-100 board. The board places them, not a region.
        {"fuji-bootpage", 0x0000, 0x00FF, 256, 0xB5481F0Du, true},
        {"fuji-config", 0x0000, 0x4CCB, 19660, 0x096D0F6Au, true},
        {"fuji-loader", 0x0000, 0x0201, 514, 0x26F678C2u, true},
    };
    for (const auto& c : cases) {
        std::string tag = std::string("builtin:") + c.name;
        const BuiltinRom* r = findRom(c.name);
        CHECK(r != nullptr, (tag + " exists").c_str());
        if (!r) continue;

        Image ri;
        std::string rerr;
        CHECK(decodeRom(*r, 0, ri, rerr), (tag + " decodes (every record checksums)").c_str());
        CHECK(ri.lo() == c.lo && ri.hi() == c.hi,
              (tag + " occupies the range docs/roms.md records").c_str());
        CHECK(ri.flat().size() == c.size, (tag + " decodes to its recorded size").c_str());
        CHECK(ri.contiguous() == c.contiguous,
              (tag + " gap structure matches docs/roms.md").c_str());
        CHECK(crc32(ri.flat()) == c.crc, (tag + " CRC32 matches docs/roms.md").c_str());
    }
}
