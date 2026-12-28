// DS Medic in the simulator - the options of the program, and its start.
//
// The simulator runs the app's real code (src/app and src/core) on a PC with a
// made-up console: a DSi, a DSi in DS mode, a DS Lite, a DS or a 3DS, disk
// images as its card and its NAND, a script as its user, a pretend network,
// and faults when a test wants them. It saves a picture of every screen. `make
// sim` runs all scenarios of tests/sim with it.
//
//   dsmedic_sim --profile dsi --script s.txt --out dir --root carddir
//               [--sd sd.img] [--nand nand.img] [options]
// SPDX-License-Identifier: MIT
#include "sim.h"
#include "ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

sim_options O;

bool prof_dsi_mode(void)
{
    return O.prof == P_DSI || O.prof == P_3DS;
}

void die(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "dsmedic_sim: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    va_end(ap);
    exit(2);
}

// ---------------------------------------------------------------------------
// lifecycle

static void usage(void)
{
    die("usage: dsmedic_sim --profile dsi|dsi-dsmode|dslite|ds|3ds --out DIR --root DIR [--script F] [--sd IMG] "
        "[--nand IMG] [--snap-all] [--max-frames N] [--touch-noise N] [--touch-offset DX DY] "
        "[--touch-dead X0 Y0 X1 Y1] [--rtc-stopped] [--wifi-fail] [--no-wfc] [--net-local] [--net-portal] [--dhcp-fail] "
        "[--builtin-server URL] [--builtin-key HEX] [--builtin-sign-key HEX] [--net-real] [--server-fail] [--net-trouble LIST] [--server-status N] "
        "[--server-says TEXT] [--server-deleted N] [--server-outer N] [--server-forged] [--server-chunked] "
        "[--server-cut] [--fixes FILE] [--fixes-cut] [--dldi NAME IO FEATURES] [--on-sd] "
        "[--self fat:/PATH] "
        "[--cam-dead] [--mic-dead] [--speaker-dead left|right|both] [--rtc-drift PPM] [--wifi-board N] [--main-chip N] [--tools DIR] [--tools-cut FILE] [--tools-bad FILE] [--temp TENTHS] [--io-us N] [--cpu-us N] [--fw-bad-crc] [--battery RAW] [--writable] [--fail-write N[:K]] "
        "[--corrupt-write N[:K]] [--cut-power N] [--power-at N] [--save-nand FILE] [--fail-restore] [--rtc-reset] [--rtc-invalid] [--rtc-write-fail] "
        "[--fw-bad-copy] [--fw-bad-copies] [--fw-chip HEX] [--fw-write-fail] [--card-free-mb N] [--card-locked] [--card-full KB] [--fail-read N[:K]] [--no-memory N[:K]] [--card-lost-mb N] [--card-repeat-mb N] [--card-bad N[:K]] [--nand-bad N[:K]] [--nand-shaky N] [--slot1 WHAT] [--fault NAME]");
}

// "N" or "N:K" (K writes from the Nth on)
static void range_arg(const char *s, long *first, long *count)
{
    char *end;
    *first = strtol(s, &end, 0);
    *count = *end == ':' ? strtol(end + 1, NULL, 0) : 1;
    if (*count < 1)
        *count = 1;
}

void plat_init(int argc, char **argv)
{
    memset(&O, 0, sizeof(O));
    O.max_frames = 400000;
    O.battery_raw = -1;
    O.card_free_mb = -1;
    O.wifi_board = -1;
    O.main_chip = 1;
    O.language = 1; // English
    O.temp10 = 315;
    O.cpu_us = 25;
    for (int i = 1; i < argc; i++)
    {
        const char *a = argv[i];
#define NEXT() (i + 1 < argc ? argv[++i] : (usage(), ""))
        if (strcmp(a, "--profile") == 0)
        {
            const char *p = NEXT();
            if (strcmp(p, "dsi") == 0)
                O.prof = P_DSI;
            else if (strcmp(p, "dsi-dsmode") == 0)
                O.prof = P_DSI_DSMODE;
            else if (strcmp(p, "dslite") == 0)
                O.prof = P_DSLITE;
            else if (strcmp(p, "ds") == 0)
                O.prof = P_DS;
            else if (strcmp(p, "3ds") == 0)
                O.prof = P_3DS;
            else
                usage();
        }
        else if (strcmp(a, "--script") == 0)
            dm_strlcpy(O.script, NEXT(), sizeof(O.script));
        else if (strcmp(a, "--out") == 0)
            dm_strlcpy(O.out, NEXT(), sizeof(O.out));
        else if (strcmp(a, "--root") == 0)
            dm_strlcpy(O.root, NEXT(), sizeof(O.root));
        else if (strcmp(a, "--sd") == 0)
            dm_strlcpy(O.sd, NEXT(), sizeof(O.sd));
        else if (strcmp(a, "--nand") == 0)
            dm_strlcpy(O.nand, NEXT(), sizeof(O.nand));
        else if (strcmp(a, "--snap-all") == 0)
            O.snap_all = true;
        else if (strcmp(a, "--max-frames") == 0)
            O.max_frames = atol(NEXT());
        else if (strcmp(a, "--touch-noise") == 0)
            O.touch_noise = atoi(NEXT());
        else if (strcmp(a, "--touch-offset") == 0)
        {
            O.touch_dx = atoi(NEXT());
            O.touch_dy = atoi(NEXT());
        }
        else if (strcmp(a, "--touch-dead") == 0)
        {
            O.dead_x0 = atoi(NEXT());
            O.dead_y0 = atoi(NEXT());
            O.dead_x1 = atoi(NEXT());
            O.dead_y1 = atoi(NEXT());
        }
        else if (strcmp(a, "--rtc-stopped") == 0)
            O.rtc_stopped = true;
        else if (strcmp(a, "--wifi-fail") == 0)
            O.wifi_fail = true;
        else if (strcmp(a, "--no-wfc") == 0)
            O.no_wfc = true;
        else if (strcmp(a, "--net-local") == 0)
            O.net_local = true;
        else if (strcmp(a, "--net-portal") == 0)
            O.net_portal = true;
        else if (strcmp(a, "--dhcp-fail") == 0)
            O.dhcp_fail = true;
        else if (strcmp(a, "--cam-dead") == 0)
            O.cam_dead = true;
        else if (strcmp(a, "--mic-dead") == 0)
            O.mic_dead = true;
        else if (strcmp(a, "--speaker-dead") == 0)
        {
            const char *w = NEXT();
            O.spk_dead_l = !strcmp(w, "left") || !strcmp(w, "both");
            O.spk_dead_r = !strcmp(w, "right") || !strcmp(w, "both");
        }
        else if (strcmp(a, "--temp") == 0)
            O.temp10 = atoi(NEXT());
        else if (strcmp(a, "--io-us") == 0)
            O.io_us = strtol(NEXT(), NULL, 10);
        else if (strcmp(a, "--cpu-us") == 0)
            O.cpu_us = strtol(NEXT(), NULL, 10);
        else if (strcmp(a, "--rtc-drift") == 0)
            O.rtc_ppm = strtol(NEXT(), NULL, 10);
        else if (strcmp(a, "--wifi-board") == 0)
            O.wifi_board = (int)strtol(NEXT(), NULL, 0);
        else if (strcmp(a, "--main-chip") == 0)
            O.main_chip = (int)strtol(NEXT(), NULL, 0);
        else if (strcmp(a, "--fw-bad-crc") == 0)
            O.fw_bad_crc = true;
        else if (strcmp(a, "--battery") == 0)
            O.battery_raw = (int)strtol(NEXT(), NULL, 0);
        else if (strcmp(a, "--save-nand") == 0)
            dm_strlcpy(O.save_nand, NEXT(), sizeof(O.save_nand));
        else if (strcmp(a, "--writable") == 0)
            O.writable = true;
        else if (strcmp(a, "--fail-write") == 0)
            range_arg(NEXT(), &O.fail_write, &O.fail_write_n);
        else if (strcmp(a, "--corrupt-write") == 0)
            range_arg(NEXT(), &O.corrupt_write, &O.corrupt_write_n);
        else if (strcmp(a, "--fault") == 0)
        {
            const char *f = NEXT();
            if (O.nfaults < 8)
                O.faults[O.nfaults++] = f;
        }
        else if (strcmp(a, "--cut-power") == 0)
            O.cut_power = atol(NEXT());
        else if (strcmp(a, "--power-at") == 0)
            O.power_at = atol(NEXT());
        else if (strcmp(a, "--fail-restore") == 0)
            O.fail_restore = true;
        else if (strcmp(a, "--rtc-reset") == 0)
            O.rtc_reset = true;
        else if (strcmp(a, "--rtc-invalid") == 0)
            O.rtc_invalid = true;
        else if (strcmp(a, "--rtc-write-fail") == 0)
            O.rtc_write_fail = true;
        else if (strcmp(a, "--language") == 0)
            O.language = atoi(NEXT());
        else if (strcmp(a, "--fw-bad-copy") == 0)
            O.fw_bad_copy = true;
        else if (strcmp(a, "--fw-bad-copies") == 0)
            O.fw_bad_copy = O.fw_bad_copies = true;
        else if (strcmp(a, "--fw-chip") == 0)
            O.fw_chip = (uint32_t)strtoul(NEXT(), NULL, 16);
        else if (strcmp(a, "--fw-write-fail") == 0)
            O.fw_write_fail = true;
        else if (strcmp(a, "--server-fail") == 0)
            O.server_fail = true;
        else if (strcmp(a, "--net-trouble") == 0)
            O.trouble = NEXT();
        else if (strcmp(a, "--server-status") == 0)
            O.server_status = atoi(NEXT());
        else if (strcmp(a, "--server-says") == 0)
            O.server_says = NEXT();
        else if (strcmp(a, "--server-deleted") == 0)
            O.server_deleted = atoi(NEXT());
        else if (strcmp(a, "--server-outer") == 0)
            O.server_outer = atoi(NEXT());
        else if (strcmp(a, "--server-forged") == 0)
            O.server_forged = true;
        else if (strcmp(a, "--server-chunked") == 0)
            O.server_chunked = true;
        else if (strcmp(a, "--server-cut") == 0)
            O.server_cut = true;
        else if (strcmp(a, "--hello-trouble") == 0)
            O.hello_trouble = NEXT();
        else if (strcmp(a, "--unlock") == 0)
            snprintf(O.unlock, sizeof(O.unlock), "%s", NEXT());
        else if (strcmp(a, "--unlock-unsigned") == 0)
            O.unlock_unsigned = NEXT();
        else if (strcmp(a, "--says") == 0)
            snprintf(O.says, sizeof(O.says), "%s", NEXT());
        else if (strcmp(a, "--builtin-server") == 0)
            O.builtin_server = NEXT();
        else if (strcmp(a, "--builtin-key") == 0)
            O.builtin_key = NEXT();
        else if (strcmp(a, "--builtin-sign-key") == 0)
            O.builtin_sign_key = NEXT();
        else if (strcmp(a, "--net-real") == 0)
            O.net_real = true;
        else if (strcmp(a, "--fixes") == 0 && i + 1 < argc)
            dm_strlcpy(O.fixes, argv[++i], sizeof(O.fixes));
        else if (strcmp(a, "--fixes-cut") == 0)
            O.fixes_cut = true;
        else if (strcmp(a, "--tools") == 0)
            dm_strlcpy(O.tools, NEXT(), sizeof(O.tools));
        else if (strcmp(a, "--tools-cut") == 0)
            dm_strlcpy(O.tools_cut, NEXT(), sizeof(O.tools_cut));
        else if (strcmp(a, "--tools-bad") == 0)
            dm_strlcpy(O.tools_bad, NEXT(), sizeof(O.tools_bad));
        else if (strcmp(a, "--dldi") == 0)
        {
            dm_strlcpy(O.dldi_name, NEXT(), sizeof(O.dldi_name));
            const char *io = NEXT();
            memset(O.dldi_io, 0, sizeof(O.dldi_io));
            memcpy(O.dldi_io, io, strlen(io) < 4 ? strlen(io) : 4);
            O.dldi_features = strtol(NEXT(), NULL, 0);
        }
        else if (strcmp(a, "--on-sd") == 0)
            O.on_sd = true;
        else if (strcmp(a, "--self") == 0)
            dm_strlcpy(O.self, NEXT(), sizeof(O.self));
        else if (strcmp(a, "--card-free-mb") == 0)
            O.card_free_mb = atol(NEXT());
        else if (strcmp(a, "--card-locked") == 0)
            O.card_locked = true;
        else if (strcmp(a, "--card-full") == 0)
            O.card_full = atol(NEXT());
        else if (strcmp(a, "--fail-read") == 0)
            range_arg(NEXT(), &O.fail_read, &O.fail_read_n);
        else if (strcmp(a, "--no-memory") == 0)
            range_arg(NEXT(), &O.no_memory, &O.no_memory_n);
        else if (!strcmp(a, "--slot1"))
            dm_strlcpy(O.slot1, NEXT(), sizeof(O.slot1));
        else if (!strcmp(a, "--card-lost-mb"))
            O.card_lost_mb = atol(NEXT());
        else if (!strcmp(a, "--card-repeat-mb"))
            O.card_repeat_mb = atol(NEXT());
        else if (!strcmp(a, "--card-bad"))
            range_arg(NEXT(), &O.card_bad, &O.card_bad_n);
        else if (!strcmp(a, "--nand-bad"))
        {
            if (O.nand_bads == DM_ARRAY_LEN(O.nand_bad))
                usage();
            range_arg(NEXT(), &O.nand_bad[O.nand_bads], &O.nand_bad_n[O.nand_bads]);
            O.nand_bads++;
        }
        else if (!strcmp(a, "--nand-shaky"))
            O.nand_shaky = atol(NEXT());
        else if (!strcmp(a, "--wifi-walk"))
            O.wifi_walk = true;
        else
            usage();
#undef NEXT
    }
    if (!O.out[0])
        usage();
    mkdir(O.out, 0777);
    crc_init();
    load_script();
    build_profile();
    open_images();
    if (O.save_nand[0])
        save_nand();
    ui_clear(SCR_TOP, C_BG);
    ui_clear(SCR_BOT, C_BG);
}
