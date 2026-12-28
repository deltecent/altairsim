#pragma once
#include <cstdio>
#include <string>

extern int g_fail;
extern int g_run;

#define CHECK(cond, what)                                                                \
    do {                                                                                 \
        ++g_run;                                                                         \
        if (!(cond)) {                                                                   \
            ++g_fail;                                                                    \
            std::printf("  FAIL  %s\n        at %s:%d\n", (what), __FILE__, __LINE__);   \
        }                                                                                \
    } while (0)

#define SECTION(name) std::printf("\n%s\n", name)

void test_clock();
void test_busclock();
void test_hostticker();
void test_statefile();
void test_snapshot();
void test_bus();
void test_memory();
void test_bankmem();
void test_readonly_props();
void test_save_is_a_read();
void test_paths();
void test_hex();
void test_srec();
void test_symbols();
void test_media();
void test_tnfs();
void test_cardimg();
void test_imd();
void test_tapecodec();
void test_tapemount();
void test_roms();
void test_phantom();
void test_cli();
void test_console();
void test_debuglog();
void test_lineedit();
void test_tapecounter();
void test_idle_judgement();
void test_should_pace();
void test_may_nap();
void test_crystal_pacer();
void test_achieved_hz();
void test_boundary();
void test_numbers();
void test_units();
void test_machines();
void test_load_is_atomic();
void test_clock_survives_load();
void test_subunit_schema();
void test_subunit_values();
void test_toml_notes();
void test_toml_errors();
void test_isa();
void test_z80_isa();
void test_8085_isa();
void test_cpu();
void test_status();
void test_z80_cpu();
void test_8085_cpu();
void test_8085_undoc_alu();
void test_expr();
void test_debug();
void test_ddt();
void test_dma();
void test_sio2();
void test_tms5501();
void test_gsio();
void test_io4();
void test_interfacer1();
void test_boardlog();
void test_propio();
void test_88sio();
void test_sbc();
void test_lines();
void test_modemline();
void test_telnet();
void test_wd17xx();
void test_upd765();
void test_floppy_drive();
void test_diskfaults();
void test_bitserial();
void test_i8257();
void test_bt453();
void test_am9511a();
void test_am9512();
void test_hd63484();
void test_tms9918();
void test_ay38910();
void test_eda_cvs();
void test_cadzilla();
void test_versafloppy();
void test_tarbell();
void test_jadedd();
void test_disk1();
void test_disk1a();
void test_mdriveh();
void test_cromemco_fdc();
void test_spindle();
void test_dcdd();
void test_mds();
void test_northstar();
void test_fpb();
void test_fdcplus();
void test_hdsk();
void test_icom();
void test_dualsd();
void test_dualide();
void test_v2z80rom();
void test_88acr();
void test_88uio();
void test_c700();
void test_pb1();
void test_papertape();
void test_pmmi();
void test_lpc();
void test_printer();
void test_tee();
void test_mirror();
void test_ptystream();
void test_pio();
void test_4pio();
void test_vdm1();
void test_vdb8024();
void test_fwii();
void test_vti();
void test_polycpu();
void test_polysd();
void test_polydd();
void test_exec_hostbridge();
void test_dualmode();
void test_micropolis();
void test_bitstreamer2();
void test_zcb();
void test_bitstreamer();
void test_intel8255();
void test_mc6852();
void test_terminal();
void test_dazzler();
void test_dazzler2();
void test_multiwindow();
void test_framedump();
void test_d7a();
void test_music6();
void test_level_pcm();
void test_volume();
void test_votrax_sc01();
void test_paia_ss100();
void test_sol();
void test_turnkey();
void test_virtc();
void test_ss1();
void test_rtc100();
void test_hostdir();
void test_hostbridge();
void test_mcp();

// The Developer Guide's worked example (tests/boards/lamp/). Not a shipping
// board -- it is compiled into the test binary only, so the tutorial's code
// cannot rot, and the reader still performs the registry step themselves.
void test_lamp();
