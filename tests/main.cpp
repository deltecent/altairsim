#include "test.h"

#include "boards/cromemco-d7a.h"
#include "boards/cadzilla.h"
#include "boards/eda-cvs.h"
#include "boards/cromemco-dazzler.h"
#include "boards/mits-2sio.h"
#include "boards/vector-bitstreamer2.h"
#include "boards/mits-884pio.h"
#include "boards/mits-88c700.h"
#include "boards/mits-88lpc.h"
#include "boards/farmtek-fdcplus.h"
#include "boards/fujinet.h"
#include "boards/mits-88pio.h"
#include "boards/mits-88sio.h"
#include "boards/mits-frontpanel.h"
#include "boards/mits-88uio.h"
#include "boards/mits-turnkey.h"
#include "boards/cromemco-16fdc.h"
#include "boards/pmmi-mm103.h"
#include "boards/gsio.h"
#include "boards/io4.h"
#include "boards/compupro-interfacer1.h"
#include "boards/proctech-sol.h"
#include "boards/proctech-vdm1.h"
#include "boards/compupro-disk1.h"
#include "boards/compupro-ss1.h"
#include "boards/sd-sbc.h"
#include "boards/sd-vdb8024.h"
#include "boards/vector-fwii.h"
#include "boards/polymorphic-cpu.h"
#include "boards/polymorphic-vti.h"
#include "boards/vector-bitstreamer.h"
#include "boards/vector-zcb.h"
#include "boards/terminal-font.h"
#include "host/display_null.h"
#include "host/endpoint.h"
#include "host/audio_null.h"
#include "host/speaker.h"
#include "host/joystick_null.h"
#include "host/cardimg.h"
#include "host/media.h"
#include "host/terminal/stream.h"

#include <cstdio>

int g_fail = 0;
int g_run = 0;

namespace {

// The whole suite as an ordered name->function table, keyed by each test
// function's name minus its `test_` prefix. No args runs all of it in this
// order (identical to the historic flat call list, so the `unit` ctest test and
// CI are unaffected); named args run only the matching rows. See the plan and
// CLAUDE.md's Testing section -- this is a local iteration speed-up, not a
// substitute for the pre-commit full run.
const struct {
    const char* name;
    void (*fn)();
} kTests[] = {
    {"paths", test_paths},
    {"hex", test_hex},
    {"srec", test_srec},
    {"symbols", test_symbols},
    {"asmsource", test_asmsource},
    {"media", test_media},
    {"tnfs", test_tnfs},
    {"cardimg", test_cardimg},
    {"imd", test_imd},
    {"tapecodec", test_tapecodec},
    {"roms", test_roms},
    {"clock", test_clock},
    {"busclock", test_busclock},
    {"hostticker", test_hostticker},
    {"statefile", test_statefile},
    {"snapshot", test_snapshot},
    {"bus", test_bus},
    {"memory", test_memory},
    {"bankmem", test_bankmem},
    {"readonly_props", test_readonly_props},
    {"save_is_a_read", test_save_is_a_read},
    {"phantom", test_phantom},
    {"cli", test_cli},
    {"console", test_console},
    {"debuglog", test_debuglog},
    {"lineedit", test_lineedit},
    {"tapecounter", test_tapecounter},
    {"idle_judgement", test_idle_judgement},
    {"should_pace", test_should_pace},
    {"may_nap", test_may_nap},
    {"crystal_pacer", test_crystal_pacer},
    {"achieved_hz", test_achieved_hz},
    {"boundary", test_boundary},
    {"numbers", test_numbers},
    {"units", test_units},
    {"machines", test_machines},
    {"load_is_atomic", test_load_is_atomic},
    {"clock_survives_load", test_clock_survives_load},
    {"subunit_schema", test_subunit_schema},
    {"subunit_values", test_subunit_values},
    {"toml_notes", test_toml_notes},
    {"toml_errors", test_toml_errors},
    {"isa", test_isa},
    {"z80_isa", test_z80_isa},
    {"8085_isa", test_8085_isa},
    {"cpu", test_cpu},
    {"status", test_status},
    {"z80_cpu", test_z80_cpu},
    {"8085_cpu", test_8085_cpu},
    {"8085_undoc_alu", test_8085_undoc_alu},
    {"expr", test_expr},
    {"debug", test_debug},
    {"ddt", test_ddt},
    {"dma", test_dma},
    {"fastpath", test_fastpath},
    {"sio2", test_sio2},
    {"tms5501", test_tms5501},
    {"gsio", test_gsio},
    {"io4", test_io4},
    {"interfacer1", test_interfacer1},
    {"boardlog", test_boardlog},
    {"propio", test_propio},
    {"88sio", test_88sio},
    {"sbc", test_sbc},
    {"lines", test_lines},
    {"modemline", test_modemline},
    {"telnet", test_telnet},
    {"wd17xx", test_wd17xx},
    {"upd765", test_upd765},
    {"floppydrive", test_floppy_drive},
    {"diskfaults", test_diskfaults},
    {"bitserial", test_bitserial},
    {"i8257", test_i8257},
    {"bt453", test_bt453},
    {"am9511a", test_am9511a},
    {"am9512", test_am9512},
    {"hd63484", test_hd63484},
    {"tms9918", test_tms9918},
    {"ay38910", test_ay38910},
    {"edacvs", test_eda_cvs},
    {"cadzilla", test_cadzilla},
    {"versafloppy", test_versafloppy},
    {"tarbell", test_tarbell},
    {"jadedd", test_jadedd},
    {"disk1", test_disk1},
    {"disk1a", test_disk1a},
    {"mdriveh", test_mdriveh},
    {"cromemco_fdc", test_cromemco_fdc},
    {"spindle", test_spindle},
    {"dcdd", test_dcdd},
    {"mds", test_mds},
    {"northstar", test_northstar},
    {"fpb", test_fpb},
    {"fdcplus", test_fdcplus},
    {"fujinet_link", test_fujinet_link},
    {"fujinet_disk", test_fujinet_disk},
    {"fujinet_serial", test_fujinet_serial},
    {"fujinet", test_fujinet},
    {"hdsk", test_hdsk},
    {"icom", test_icom},
    {"dualsd", test_dualsd},
    {"dualide", test_dualide},
    {"v2z80rom", test_v2z80rom},
    {"88acr", test_88acr},
    {"88uio", test_88uio},
    {"c700", test_c700},
    {"pb1", test_pb1},
    {"papertape", test_papertape},
    {"pmmi", test_pmmi},
    {"lpc", test_lpc},
    {"printer", test_printer},
    {"tee", test_tee},
    {"mirror", test_mirror},
    {"pty", test_ptystream},
    {"pio", test_pio},
    {"4pio", test_4pio},
    {"vdm1", test_vdm1},
    {"vdb8024", test_vdb8024},
    {"vgfwii", test_fwii},
    {"polyvti", test_vti},
    {"polycpu", test_polycpu},
    {"polysd", test_polysd},
    {"polydd", test_polydd},
    {"exechb", test_exec_hostbridge},
    {"vgdmdc", test_dualmode},
    {"vgmdc", test_micropolis},
    {"vgbsii", test_bitstreamer2},
    {"vgzcb", test_zcb},
    {"vgbs", test_bitstreamer},
    {"intel8255", test_intel8255},
    {"mc6852", test_mc6852},
    {"terminal", test_terminal},
    {"dazzler", test_dazzler},
    {"dazzler2", test_dazzler2},
    {"multiwindow", test_multiwindow},
    {"framedump", test_framedump},
    {"d7a", test_d7a},
    {"music6", test_music6},
    {"levelpcm", test_level_pcm},
    {"volume", test_volume},
    {"sc01", test_votrax_sc01},
    {"ss100", test_paia_ss100},
    {"sol", test_sol},
    {"tapemount", test_tapemount},
    {"turnkey", test_turnkey},
    {"virtc", test_virtc},
    {"ss1", test_ss1},
    {"rtc100", test_rtc100},
    {"hostdir", test_hostdir},
    {"hostbridge", test_hostbridge},
    {"mcp", test_mcp},
    {"lamp", test_lamp},
};

bool nameEq(const char* a, const char* b) {
    for (; *a && *b; ++a, ++b) {
        unsigned char ca = static_cast<unsigned char>(*a);
        unsigned char cb = static_cast<unsigned char>(*b);
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb) return false;
    }
    return *a == *b;
}

} // namespace

int main(int argc, char** argv) {
    // THE SAME WIRING main() DOES (DESIGN.md 7.7). The monitor knows the endpoint
    // grammar; boards do not. If the tests installed a DIFFERENT resolver -- a
    // convenient one that quietly turned `console` into a NullStream, say -- then
    // machines/default.toml would be exercised here in a configuration that no
    // user will ever run, and the first thing to break would be the real one.
    altair::Sio2Board::setResolver(altair::resolveEndpoint);
    altair::TurnkeyBoard::setResolver(altair::resolveEndpoint);
    altair::SioBoard::setResolver(altair::resolveEndpoint);
    altair::SbcBoard::setResolver(altair::resolveEndpoint);
    altair::Bitstreamer2Board::setResolver(altair::resolveEndpoint);
    altair::ZcbBoard::setResolver(altair::resolveEndpoint);
    altair::BitstreamerBoard::setResolver(altair::resolveEndpoint);
    altair::UioBoard::setResolver(altair::resolveEndpoint);
    altair::C700Board::setResolver(altair::resolveEndpoint);
    altair::LpcBoard::setResolver(altair::resolveEndpoint);
    altair::PioBoard::setResolver(altair::resolveEndpoint);
    altair::Pio4Board::setResolver(altair::resolveEndpoint);
    altair::SolBoard::setResolver(altair::resolveEndpoint);
    altair::Vdb8024Board::setResolver(altair::resolveEndpoint);
    altair::FwiiBoard::setResolver(altair::resolveEndpoint);
    altair::PolyCpuBoard::setResolver(altair::resolveEndpoint);
    altair::VtiBoard::setResolver(altair::resolveEndpoint);
    altair::PmmiBoard::setResolver(altair::resolveEndpoint);
    altair::StrapSerialBoard::setResolver(altair::resolveEndpoint);
    altair::InterfacerOneBoard::setResolver(altair::resolveEndpoint);
    altair::Io4Board::setResolver(altair::resolveEndpoint);
    altair::CromemcoFdcBoard::setResolver(altair::resolveEndpoint);
    altair::CompuProDisk1Board::setResolver(altair::resolveEndpoint);
    altair::FrontPanelBoard::setResolver(altair::resolveEndpoint);
    altair::Ss1Board::setResolver(altair::resolveEndpoint);
    altair::FdcPlusBoard::setResolver(altair::resolveEndpoint);
    altair::FujiNetBoard::setResolver(altair::resolveEndpoint);

    // A graphics board draws into an injected Display; headless tests give it a
    // NullDisplay, so a VDM-1 renders into memory and a test reads the pixels back
    // with no window. The SAME injection main() does, one backend down.
    static altair::NullDisplay g_display;
    altair::VdmBoard::setDisplay(&g_display);
    altair::DazzlerBoard::setDisplay(&g_display);
    altair::Vdb8024Board::setDisplay(&g_display);
    altair::FwiiBoard::setDisplay(&g_display);
    altair::VtiBoard::setDisplay(&g_display);
    altair::CadzillaBoard::setDisplay(&g_display);
    altair::EdaCvsBoard::setDisplay(&g_display);

    // The generic terminal endpoint reads these the same way (issue #244). A NullDisplay is
    // not windowed, so `terminal:` refuses at CONNECT here -- which test_terminal asserts,
    // while it drives the VT100 engine directly (no window, no endpoint) to read the grid.
    altair::TerminalStream::setDisplay(&g_display);
    altair::TerminalStream::setFont(&altair::bundledTerminalFont());

    // The game-controller service, injected the same way: a D+7A or an EDA CVS reads its
    // sticks from here. Headless tests give it a NullJoystick (every stick centered, no
    // buttons -- a board with no console plugged in); a test that cares installs its own
    // stub for its length (see test_d7a.cpp), exactly as test_media swaps resolvers.
    static altair::NullJoystick g_joystick;
    altair::D7aBoard::setJoystick(&g_joystick);
    altair::EdaCvsBoard::setJoystick(&g_joystick);

    // The sound service, the same again: every board with a speaker plays through it.
    // Headless tests give it a NullAudio (a speaker that is not plugged in); test_d7a.cpp
    // installs a stub that keeps the samples.
    static altair::NullAudio g_audio;
    altair::Speaker::setAudio(&g_audio);

    // The REAL media resolver, for the same reason -- and the SAME one the CLI
    // installs: openHostMedia routes an image with a `.geo` sidecar to a CardImage and a
    // plain file to a HostFile. A test that wants a disk without a filesystem installs a
    // MemoryMedia resolver for its length and puts this one back -- see test_media.cpp.
    altair::setMediaResolver(altair::openHostMedia);

    const int kCount = static_cast<int>(sizeof(kTests) / sizeof(kTests[0]));

    // Collect selectors, and handle --list up front. `--except` as the first word turns the names
    // after it round: run every suite but those.
    const bool except = argc > 1 && nameEq(argv[1], "--except");
    const int  first  = except ? 2 : 1;
    if (except && argc == 2) {
        std::fprintf(stderr, "error: --except needs a test name (try --list)\n");
        return 2;
    }
    bool haveSelectors = false;
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (nameEq(arg, "--list") || nameEq(arg, "-l")) {
            for (int t = 0; t < kCount; ++t)
                std::printf("%s\n", kTests[t].name);
            return 0;
        }
        haveSelectors = true;
    }

    if (!haveSelectors) {
        // No args: run the whole table in order -- identical to the historic behavior.
        for (int t = 0; t < kCount; ++t)
            kTests[t].fn();
    } else {
        // Named selectors: an unknown name is a hard error, so a typo can't run
        // zero tests and print "0 failed" (which would read as a pass).
        for (int i = first; i < argc; ++i) {
            bool matched = false;
            for (int t = 0; t < kCount; ++t) {
                if (nameEq(argv[i], kTests[t].name)) { matched = true; break; }
            }
            if (!matched) {
                std::fprintf(stderr,
                    "error: unknown test '%s' (try --list)\n", argv[i]);
                return 2;
            }
        }
        // Run matching rows in table order, each under a header.
        for (int t = 0; t < kCount; ++t) {
            bool selected = false;
            for (int i = first; i < argc; ++i) {
                if (nameEq(argv[i], kTests[t].name)) { selected = true; break; }
            }
            if (selected == except) continue;
            std::printf("== %s ==\n", kTests[t].name);
            kTests[t].fn();
        }
    }

    std::printf("\n%d checks, %d failed\n", g_run, g_fail);
    return g_fail ? 1 : 0;
}
