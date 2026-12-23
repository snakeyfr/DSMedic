// DS Medic - host simulator platform layer.
//
// Runs the real application code (src/app + src/core) on a PC with a
// synthetic console: hardware profiles (DSi, DSi in DS mode, DS Lite, DS,
// 3DS), disk images for the SD card and the NAND, a scripted user (buttons,
// stylus, lid, microphone), simulated Wi-Fi/internet, fault injection and
// PNG screenshots of both screens. Used by `make sim`.
//
//   dsmedic_sim --profile dsi --script s.txt --out dir --root carddir
//               [--sd sd.img] [--nand nand.img] [options]
//
// Script commands (one per line, # comments):
//   wait N                 idle frames
//   press KEYS [N]         hold keys (A, B, X, Y, L, R, START, SELECT, UP,
//                          DOWN, LEFT, RIGHT; join with +) for N frames
//   tap X Y [N]            touch a point for N frames
//   drag X0 Y0 X1 Y1 N     stylus stroke over N frames
//   scribble               paint the whole touch screen (450 frames)
//   lid close|open         lid switch state
//   mic LEVEL              microphone RMS level from now on
//   bounce KEY             the next press of KEY bounces (switch chatter)
//   shot NAME              save both screens as NAME.png
//   until NAME             idle until the app shows the screen NAME (its
//                          plat_snapshot name, e.g. "results", "ask Exit";
//                          a trailing * matches a prefix); fails the run
//                          with exit code 4 after the frame limit
//   limit N                frame limit for the following until commands
//   quit                   save the results and exit
// SPDX-License-Identifier: MIT
#define _GNU_SOURCE // memmem
#include "plat.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "hash.h"
#include "seal.h"
#include "ui.h"

// ---------------------------------------------------------------------------
// options

typedef enum
{
    P_DSI = 0,
    P_DSI_DSMODE,
    P_DSLITE,
    P_DS,
    P_3DS,
} profile_t;

static struct
{
    profile_t prof;
    char script[512];
    char out[512];
    char root[512];
    char sd[512];
    char nand[512];
    char save_nand[512]; // write a NAND backup to this file and stop
    long max_frames;
    int touch_noise;
    int touch_dx, touch_dy;
    int dead_x0, dead_y0, dead_x1, dead_y1; // dead digitizer rectangle
    bool snap_all;
    bool rtc_stopped;
    bool wifi_fail, no_wfc, net_local, net_portal, dhcp_fail;
    bool cam_dead;
    bool mic_dead;
    bool spk_dead_l, spk_dead_r; // --speaker-dead left|right|both: no sound reaches the mic
    long rtc_ppm;                // --rtc-drift PPM: the clock runs this much fast (+) or slow (-)
    int wifi_board;              // --wifi-board N: DSi firmware byte 1FDh (1 DWM-W015, 2 DWM-W024), -1 default
    int batt_sag;                // --battery-sag N: N bars fewer while the backlight is at full
    int temp10;                  // --temp N: the touch controller measures N/10 degrees C (DS mode)
    long io_us;                  // --io-us N: reading a sector of the NAND or card takes N microseconds
    long cpu_us;                 // --cpu-us N: ...and every look at the time (25)
    bool fw_bad_crc;
    int battery_raw;
    // Repair Mode testing
    bool writable;      // images may be written (the runner passes copies)
    long fail_write;    // the Nth device write fails...
    long fail_write_n;  // ...and the following ones, this many in all (N:K)
    long corrupt_write; // the Nth device write stores wrong data...
    long corrupt_write_n;
    const char *faults[8]; // --fault NAME: named faults inside the app
    int nfaults;
    long cut_power;     // the power fails during the Nth device write
    long power_at;      // the POWER button is pressed before the Nth device write
    bool fail_restore;  // after an injected fault every later write fails
    bool rtc_reset;     // clock lost power: 2000-01-01, 12-hour mode
    bool rtc_invalid;   // clock holds garbage
    bool rtc_write_fail;
    bool fw_bad_copy;   // second user-settings copy corrupt
    bool fw_bad_copies; // both of them
    uint32_t fw_chip;   // the firmware chip's JEDEC ID, 0 = the usual one of the console
    int language;       // number in the firmware's user settings
    bool fw_write_fail;
    long card_free_mb;  // -1 = the real free space of --root
    char slot1[16];      // the game card, see plat_slot1_header()
    long card_lost_mb;   // a fake card: what is written above this is lost (0 = a real card)
    long card_repeat_mb; // a fake card that starts again from the beginning after so much
    // the DS Medic server
    const char *builtin_server, *builtin_key; // as if built into the app
    bool net_real;           // requests go to a real server on this PC
    bool server_fail;        // no answer from the server
    const char *trouble;     // what goes wrong with the first requests, one word for each
    int server_status;       // status of its answers to what is sent (200)
    const char *server_says; // the error text that goes with it
    int server_deleted;      // how many reports it says it deleted
    int server_outer;        // status of an answer that is not from the server itself
    bool server_forged;      // somebody else answers in its place
    bool server_chunked;     // answers come in chunks
    bool server_cut;         // answers stop halfway
    const char *hello_trouble; // --hello-trouble WORD: as --net-trouble, for the questions about unlocked features
    char unlock[100];        // --unlock "history files": what this console may use, "none" = it is not on the
                             // server's list, "" = a server that does not know the question
    char says[400];          // --says "12|Title|Text": a message that comes with it
    char fixes[512];    // file served as .../fixes.txt ("" = 404)
    bool fixes_cut;     // the fixes.txt download stops halfway
    char tools[512];    // data folder: <dir>/tools.txt and <dir>/tools/<file>, as diag_server.py
    char tools_cut[64]; // this file's download stops halfway
    char tools_bad[64]; // one byte of this file arrives changed
    long net_kbps;      // simulated download speed (KB/s of virtual time), 0 = 200
    char dldi_name[48]; // --dldi NAME IO FEATURES: another flashcart's driver
    char dldi_io[5];
    long dldi_features; // -1: the build's default
    bool on_sd;         // --on-sd: a build for flashcarts, started from the DSi's own SD card
    char self[128];     // --self fat:/PATH: where this copy of DS Medic is on the card
} O;

static bool prof_dsi_mode(void)
{
    return O.prof == P_DSI || O.prof == P_3DS;
}

static void net_finish(void);

static void die(const char *fmt, ...)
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
// virtual time: every call costs 25 us of "CPU time" (--cpu-us), frames are 16.715 ms

#define FRAME_US 16715ull
static uint64_t g_us, g_frame_us;

uint64_t dm_time_us(void)
{
    g_us += (uint64_t)O.cpu_us;
    return g_us;
}

// ---------------------------------------------------------------------------
// screenshots (PNG with stored deflate blocks, no zlib needed)

static uint32_t g_crc_tab[256];

static void crc_init(void)
{
    for (uint32_t n = 0; n < 256; n++)
    {
        uint32_t c = n;
        for (int k = 0; k < 8; k++)
            c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        g_crc_tab[n] = c;
    }
}

static uint32_t crc_upd(uint32_t c, const uint8_t *b, size_t n)
{
    for (size_t i = 0; i < n; i++)
        c = g_crc_tab[(c ^ b[i]) & 0xFF] ^ (c >> 8);
    return c;
}

static void be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void png_chunk(FILE *f, const char *type, const uint8_t *data, uint32_t len)
{
    uint8_t h[8];
    be32(h, len);
    memcpy(h + 4, type, 4);
    fwrite(h, 1, 8, f);
    if (len)
        fwrite(data, 1, len, f);
    uint32_t c = crc_upd(0xFFFFFFFFu, (const uint8_t *)type, 4);
    c = crc_upd(c, data, len) ^ 0xFFFFFFFFu;
    uint8_t t[4];
    be32(t, c);
    fwrite(t, 1, 4, f);
}

static void write_png(const char *path, int w, int h, const uint8_t *rgb)
{
    size_t rowlen = (size_t)w * 3 + 1;
    size_t rawlen = rowlen * (size_t)h;
    uint8_t *raw = malloc(rawlen);
    for (int y = 0; y < h; y++)
    {
        raw[y * rowlen] = 0;
        memcpy(raw + y * rowlen + 1, rgb + (size_t)y * w * 3, (size_t)w * 3);
    }
    size_t nblocks = (rawlen + 65534) / 65535;
    size_t zlen = 2 + rawlen + nblocks * 5 + 4;
    uint8_t *z = malloc(zlen);
    size_t o = 0;
    z[o++] = 0x78;
    z[o++] = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < rawlen; i++)
    {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
    for (size_t pos = 0; pos < rawlen; pos += 65535)
    {
        size_t n = rawlen - pos < 65535 ? rawlen - pos : 65535;
        z[o++] = (pos + n >= rawlen) ? 1 : 0;
        z[o++] = (uint8_t)n;
        z[o++] = (uint8_t)(n >> 8);
        z[o++] = (uint8_t)~n;
        z[o++] = (uint8_t)(~n >> 8);
        memcpy(z + o, raw + pos, n);
        o += n;
    }
    be32(z + o, (b << 16) | a);
    o += 4;
    FILE *f = fopen(path, "wb");
    if (!f)
        die("cannot write %s", path);
    static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    fwrite(sig, 1, 8, f);
    uint8_t ihdr[13];
    be32(ihdr, (uint32_t)w);
    be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8;  // bit depth
    ihdr[9] = 2;  // RGB
    ihdr[10] = 0; // deflate
    ihdr[11] = 0;
    ihdr[12] = 0;
    png_chunk(f, "IHDR", ihdr, 13);
    png_chunk(f, "IDAT", z, (uint32_t)o);
    png_chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(raw);
    free(z);
}

#define GAP 6
static int g_shot_no;
static uint32_t g_last_shot_hash;

static uint32_t screens_hash(void)
{
    uint32_t h = 2166136261u;
    for (int s = 0; s < 2; s++)
    {
        const uint16_t *fb = ui_fb(s);
        for (int i = 0; i < SCR_W * SCR_H; i += 3)
            h = (h ^ fb[i]) * 16777619u;
    }
    return h;
}

// The text on each screen (simulator): what ui_text drew since the screen was
// last cleared, saved as NNN_name.txt next to each screenshot.
#define TEXTLOG_MAX 160
typedef struct
{
    int16_t x, y;
    char s[96];
} textlog_ent;
static textlog_ent g_textlog[2][TEXTLOG_MAX];
static int g_ntextlog[2];

void plat_screen_cleared(int scr)
{
    g_ntextlog[scr & 1] = 0;
}

// A filled box (not a thin line) hides the text that starts inside it.
void plat_area_filled(int scr, int x, int y, int w, int h)
{
    if (w < 4 || h < 4)
        return;
    scr &= 1;
    int k = 0;
    for (int i = 0; i < g_ntextlog[scr]; i++)
    {
        const textlog_ent *e = &g_textlog[scr][i];
        if (e->x >= x && e->x < x + w && e->y >= y && e->y < y + h)
            continue;
        g_textlog[scr][k++] = *e;
    }
    g_ntextlog[scr] = k;
}

void plat_text_drawn(int scr, int x, int y, const char *s, int maxchars)
{
    scr &= 1;
    textlog_ent *e = NULL;
    for (int i = 0; i < g_ntextlog[scr]; i++)
        if (g_textlog[scr][i].x == x && g_textlog[scr][i].y == y)
            e = &g_textlog[scr][i]; // drawn again at the same place
    if (!e)
    {
        if (g_ntextlog[scr] == TEXTLOG_MAX)
            return;
        e = &g_textlog[scr][g_ntextlog[scr]++];
    }
    e->x = (int16_t)x;
    e->y = (int16_t)y;
    size_t n = strlen(s);
    if (maxchars >= 0 && n > (size_t)maxchars)
        n = (size_t)maxchars;
    if (n > sizeof(e->s) - 1)
        n = sizeof(e->s) - 1;
    for (size_t i = 0; i < n; i++)
        e->s[i] = s[i] == '\n' ? ' ' : s[i];
    e->s[n] = 0;
}

static int textlog_cmp(const void *a, const void *b)
{
    const textlog_ent *p = a, *q = b;
    return p->y != q->y ? p->y - q->y : p->x - q->x;
}

static void save_text(const char *png_path)
{
    char path[1100];
    dm_strlcpy(path, png_path, sizeof(path));
    char *dot = strrchr(path, '.');
    if (!dot)
        return;
    strcpy(dot, ".txt");
    FILE *f = fopen(path, "w");
    if (!f)
        return;
    for (int scr = 0; scr < 2; scr++)
    {
        textlog_ent sorted[TEXTLOG_MAX];
        int n = g_ntextlog[scr];
        memcpy(sorted, g_textlog[scr], sizeof(textlog_ent) * (size_t)n);
        qsort(sorted, (size_t)n, sizeof(sorted[0]), textlog_cmp);
        fprintf(f, "[%s]\n", scr == SCR_TOP ? "top" : "bottom");
        for (int i = 0; i < n; i++)
            fprintf(f, "%3d,%3d %s\n", sorted[i].x, sorted[i].y, sorted[i].s);
    }
    fclose(f);
}

static void save_shot(const char *name)
{
    int w = SCR_W, h = SCR_H * 2 + GAP;
    uint8_t *rgb = malloc((size_t)w * h * 3);
    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            uint8_t *p = rgb + ((size_t)y * w + x) * 3;
            uint16_t c;
            if (y < SCR_H)
                c = ui_fb(SCR_TOP)[y * SCR_W + x];
            else if (y < SCR_H + GAP)
                c = RGB15C(0x30, 0x30, 0x30);
            else
                c = ui_fb(SCR_BOT)[(y - SCR_H - GAP) * SCR_W + x];
            if (!(c & 0x8000))
                c = 0; // transparent pixels show the black backdrop
            int r = c & 31, g = (c >> 5) & 31, bl = (c >> 10) & 31;
            p[0] = (uint8_t)((r << 3) | (r >> 2));
            p[1] = (uint8_t)((g << 3) | (g >> 2));
            p[2] = (uint8_t)((bl << 3) | (bl >> 2));
        }
    }
    char path[1100];
    snprintf(path, sizeof(path), "%s/%03d_%s.png", O.out, g_shot_no++, name);
    for (char *q = path + strlen(O.out) + 1; *q; q++)
        if (*q == ' ' || *q == '/' || *q == '&' || *q == '(' || *q == ')')
            *q = '_';
    write_png(path, w, h, rgb);
    save_text(path);
    free(rgb);
    g_last_shot_hash = screens_hash();
    char log[1100];
    snprintf(log, sizeof(log), "%s/screens.txt", O.out);
    FILE *f = fopen(log, "a");
    if (f)
    {
        fprintf(f, "%s\n", path + strlen(O.out) + 1);
        fclose(f);
    }
}

// ---------------------------------------------------------------------------
// results

static void finish(int code, const char *why)
{
    char path[1100];
    snprintf(path, sizeof(path), "%s/results.tsv", O.out);
    FILE *f = fopen(path, "w");
    if (f)
    {
        fprintf(f, "# exit=%d %s\n", code, why);
        fprintf(f, "# basic=%d dsi_mode=%d frames=%lu model=%s\n", A.basic, A.hw.dsi_mode,
                (unsigned long)plat_frames(), A.con.short_name);
        for (int i = 0; i < SEC_COUNT; i++)
        {
            const dm_section *s = &A.sec[i];
            fprintf(f, "%s\t%d\t%d\t%d\t%s\t%d\t%d\t%d\t%s\n", s->id, s->ran, s->scored, s->score,
                    dm_status_tag(s->status), s->n_pass, s->n_warn, s->n_fail, s->summary);
        }
        int fails = 0;
        fprintf(f, "overall\t1\t1\t%d\t-\t0\t0\t%d\t-\n", app_overall(&fails), fails);
        fclose(f);
    }
    // full text of every section that ran, in report format
    snprintf(path, sizeof(path), "%s/sections.txt", O.out);
    f = fopen(path, "w");
    if (f)
    {
        dm_section *list[SEC_COUNT + INFO_COUNT + 1];
        int n = 0;
        for (int i = 0; i < SEC_COUNT; i++)
            if (A.sec[i].ran)
                list[n++] = &A.sec[i];
        for (int i = 0; i < INFO_COUNT; i++)
            if (A.info[i].ran)
                list[n++] = &A.info[i];
        if (A.repairs.ran && A.repairs.nlines)
            list[n++] = &A.repairs;
        dm_report_meta m;
        memset(&m, 0, sizeof(m));
        m.edition = DM_EDITION_NAME;
        m.console = A.con.name;
        m.mode = A.hw.dsi_mode ? "DSi mode" : "DS mode";
        m.datetime = "simulator";
        m.boot = "simulator";
        m.privacy = A.privacy;
        dm_report_write(f, &m, list, n);
        fclose(f);
    }
    net_finish();
    save_shot(code == 0 ? "final" : "aborted");
    fflush(stdout);
    exit(code);
}

// ---------------------------------------------------------------------------
// script

#define MAXARGS 8

typedef struct
{
    char cmd[16];
    char a[MAXARGS][48];
    int n;
} sline;

static sline *g_lines;
static int g_nlines, g_pc;

// active action
typedef enum
{
    ACT_NONE,
    ACT_WAIT,
    ACT_KEYS,
    ACT_TOUCH,
    ACT_DRAG,
    ACT_SCRIBBLE,
    ACT_GAP,
    ACT_UNTIL,
} act_t;

static struct
{
    act_t act;
    int left, total;
    uint32_t keys;
    int x0, y0, x1, y1;
    int frame;
} S;

// screens shown since the last input action (for "until")
#define SNAPLOG 64
static char g_snaplog[SNAPLOG][72];
static uint32_t g_snap_count, g_snap_mark;
static char g_until[400];
static long g_until_limit = 30000;
static bool g_until_hit;

static bool until_match(const char *name)
{
    size_t n = strlen(g_until);
    if (n && g_until[n - 1] == '*')
        return strncmp(name, g_until, n - 1) == 0;
    return strcmp(name, g_until) == 0;
}

void plat_snapshot(const char *name)
{
    dm_strlcpy(g_snaplog[g_snap_count % SNAPLOG], name, sizeof(g_snaplog[0]));
    g_snap_count++;
    if (S.act == ACT_UNTIL && until_match(name))
        g_until_hit = true;
    if (O.snap_all && screens_hash() != g_last_shot_hash)
        save_shot(name);
}

void plat_text_issue(const char *kind, int scr, int x, int y, const char *s)
{
    // one line per distinct text, so the scenario runner can flag layout bugs
    static uint32_t seen[256];
    static int nseen;
    uint32_t h = 2166136261u;
    for (const char *p = kind; *p; p++)
        h = (h ^ (uint8_t)*p) * 16777619u;
    for (const char *p = s; *p; p++)
        h = (h ^ (uint8_t)*p) * 16777619u;
    for (int i = 0; i < nseen; i++)
        if (seen[i] == h)
            return;
    if (nseen < 256)
        seen[nseen++] = h;
    char path[1100];
    snprintf(path, sizeof(path), "%s/clipped.txt", O.out);
    FILE *f = fopen(path, "a");
    if (!f)
        return;
    char vis[160];
    size_t o = 0;
    for (const char *p = s; *p && o + 5 < sizeof(vis); p++)
        o += (size_t)snprintf(vis + o, sizeof(vis) - o, (uint8_t)*p >= 0x80 || *p == '\n' ? "\\x%02X" : "%c",
                              (uint8_t)*p);
    fprintf(f, "%s\t%s\t%s\t%d,%d\t%s\n", kind, g_snap_count ? g_snaplog[(g_snap_count - 1) % SNAPLOG] : "-",
            scr < 0 ? "box" : scr == SCR_TOP ? "top" : "bottom", x, y, vis);
    fclose(f);
}

static bool g_lid_closed;
static int g_mic_level = 60;
static bool g_charger; // script: "charger on|off"
static void power_button(void); // script: "power"
static void save_nand(void);
static uint32_t g_bounce_key;
static plat_input g_in;
static uint32_t g_frames;
static uint32_t g_held_frames[16];
static int g_touch_frames;

static void load_script(void)
{
    if (!O.script[0])
        return;
    FILE *f = fopen(O.script, "r");
    if (!f)
        die("cannot open script %s", O.script);
    char line[256];
    int cap = 0;
    while (fgets(line, sizeof(line), f))
    {
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '#' || *p == '\n' || *p == '\r' || !*p)
            continue;
        if (g_nlines == cap)
        {
            cap = cap ? cap * 2 : 64;
            g_lines = realloc(g_lines, (size_t)cap * sizeof(sline));
        }
        sline *l = &g_lines[g_nlines++];
        memset(l, 0, sizeof(*l));
        char *tok = strtok(p, " \t\r\n");
        dm_strlcpy(l->cmd, tok ? tok : "", sizeof(l->cmd));
        while ((tok = strtok(NULL, " \t\r\n")) && l->n < MAXARGS)
            dm_strlcpy(l->a[l->n++], tok, sizeof(l->a[0]));
    }
    fclose(f);
}

static uint32_t parse_keys(const char *s)
{
    static const struct
    {
        const char *n;
        uint32_t k;
    } names[] = {
        { "A", K_A },         { "B", K_B },         { "X", K_X },       { "Y", K_Y },
        { "L", K_L },         { "R", K_R },         { "START", K_START }, { "SELECT", K_SELECT },
        { "UP", K_UP },       { "DOWN", K_DOWN },   { "LEFT", K_LEFT }, { "RIGHT", K_RIGHT },
    };
    uint32_t k = 0;
    char buf[64];
    dm_strlcpy(buf, s, sizeof(buf));
    for (char *t = strtok(buf, "+"); t; t = strtok(NULL, "+"))
    {
        bool found = false;
        for (unsigned i = 0; i < DM_ARRAY_LEN(names); i++)
            if (strcmp(t, names[i].n) == 0)
            {
                k |= names[i].k;
                found = true;
            }
        if (!found)
            die("unknown key %s", t);
    }
    return k;
}

// Runs instantaneous commands until one that produces input or waits.
static void next_action(void)
{
    while (g_pc < g_nlines)
    {
        sline *l = &g_lines[g_pc++];
        int n1 = l->n > 0 ? atoi(l->a[0]) : 0;
        if (strcmp(l->cmd, "wait") == 0)
        {
            S.act = ACT_WAIT;
            S.left = n1 > 0 ? n1 : 1;
            return;
        }
        if (strcmp(l->cmd, "until") == 0)
        {
            g_until[0] = '\0';
            for (int i = 0; i < l->n; i++)
            {
                size_t ul = strlen(g_until);
                snprintf(g_until + ul, sizeof(g_until) - ul, "%s%s", i ? " " : "", l->a[i]);
            }
            S.act = ACT_UNTIL;
            S.left = (int)g_until_limit;
            // the screen may already have appeared since the last input action
            g_until_hit = false;
            uint32_t from = g_snap_count - g_snap_mark > SNAPLOG ? g_snap_count - SNAPLOG : g_snap_mark;
            for (uint32_t i = from; i < g_snap_count; i++)
                if (until_match(g_snaplog[i % SNAPLOG]))
                    g_until_hit = true;
            return;
        }
        if (strcmp(l->cmd, "limit") == 0)
        {
            g_until_limit = n1 > 0 ? n1 : 30000;
            continue;
        }
        if (strcmp(l->cmd, "press") == 0 || strcmp(l->cmd, "tap") == 0 || strcmp(l->cmd, "drag") == 0 ||
            strcmp(l->cmd, "scribble") == 0)
            g_snap_mark = g_snap_count;
        if (strcmp(l->cmd, "press") == 0)
        {
            S.act = ACT_KEYS;
            S.keys = parse_keys(l->a[0]);
            S.left = l->n > 1 ? atoi(l->a[1]) : 2;
            return;
        }
        if (strcmp(l->cmd, "tap") == 0)
        {
            S.act = ACT_TOUCH;
            S.x0 = atoi(l->a[0]);
            S.y0 = atoi(l->a[1]);
            S.left = l->n > 2 ? atoi(l->a[2]) : 3;
            S.frame = 0;
            return;
        }
        if (strcmp(l->cmd, "drag") == 0)
        {
            S.act = ACT_DRAG;
            S.x0 = atoi(l->a[0]);
            S.y0 = atoi(l->a[1]);
            S.x1 = atoi(l->a[2]);
            S.y1 = atoi(l->a[3]);
            S.total = S.left = l->n > 4 ? atoi(l->a[4]) : 30;
            S.frame = 0;
            return;
        }
        if (strcmp(l->cmd, "scribble") == 0)
        {
            S.act = ACT_SCRIBBLE;
            S.frame = 0;
            S.left = 25 * 18;
            return;
        }
        if (strcmp(l->cmd, "lid") == 0)
            g_lid_closed = strcmp(l->a[0], "close") == 0;
        else if (strcmp(l->cmd, "mic") == 0)
            g_mic_level = n1;
        else if (strcmp(l->cmd, "charger") == 0)
            g_charger = strcmp(l->a[0], "on") == 0;
        else if (strcmp(l->cmd, "power") == 0)
            power_button();
        else if (strcmp(l->cmd, "bounce") == 0)
            g_bounce_key = parse_keys(l->a[0]);
        else if (strcmp(l->cmd, "unlock") == 0 || strcmp(l->cmd, "says") == 0)
        {
            // the server's side changes: as --unlock and --says
            char *t = l->cmd[0] == 'u' ? O.unlock : O.says;
            size_t len = l->cmd[0] == 'u' ? sizeof(O.unlock) : sizeof(O.says);
            t[0] = 0;
            for (int i = 0; i < l->n; i++)
                snprintf(t + strlen(t), len - strlen(t), "%s%s", i ? " " : "", l->a[i]);
        }
        else if (strcmp(l->cmd, "shot") == 0)
            save_shot(l->n ? l->a[0] : "shot");
        else if (strcmp(l->cmd, "quit") == 0)
            finish(0, "quit");
        else
            die("unknown script command '%s' (line %d)", l->cmd, g_pc);
    }
    finish(0, "end of script");
}

static void set_touch(int x, int y)
{
    // deterministic noise
    static uint32_t seed = 12345;
    int nx = 0, ny = 0;
    if (O.touch_noise)
    {
        seed = seed * 1103515245u + 12345u;
        nx = (int)((seed >> 16) % (2 * O.touch_noise + 1)) - O.touch_noise;
        seed = seed * 1103515245u + 12345u;
        ny = (int)((seed >> 16) % (2 * O.touch_noise + 1)) - O.touch_noise;
    }
    if (O.dead_x1 > O.dead_x0 && x >= O.dead_x0 && x < O.dead_x1 && y >= O.dead_y0 && y < O.dead_y1)
        return; // dead zone: no contact registered
    int px = DM_CLAMP(x + O.touch_dx + nx, 0, SCR_W - 1);
    int py = DM_CLAMP(y + O.touch_dy + ny, 0, SCR_H - 1);
    g_in.touching = true;
    g_in.px = (int16_t)px;
    g_in.py = (int16_t)py;
    // raw ADC through the firmware calibration used by the synthetic firmware
    g_in.rawx = (uint16_t)(0x02DF + (px - 32) * (0x0D3B - 0x02DF) / (224 - 32));
    g_in.rawy = (uint16_t)(0x032C + (py - 32) * (0x0CE7 - 0x032C) / (160 - 32));
    if (!prof_dsi_mode())
    {
        int p = DM_MIN(g_touch_frames, 200);
        g_in.z1 = (uint16_t)(250 + p * 6);
        g_in.z2 = (uint16_t)(3400 - p * 8);
    }
}

static void script_input(uint32_t *held)
{
    if (S.act == ACT_UNTIL)
    {
        if (g_until_hit)
        {
            // found: two idle frames so the screen's wait_release() passes
            S.act = ACT_GAP;
            S.left = 2;
        }
        else if (--S.left <= 0)
        {
            static char why[480];
            snprintf(why, sizeof(why), "timeout waiting for screen '%s' (last: '%s')", g_until,
                     g_snap_count ? g_snaplog[(g_snap_count - 1) % SNAPLOG] : "-");
            finish(4, why);
        }
    }
    if (S.act == ACT_NONE)
        next_action();
    g_in.touching = false;
    switch (S.act)
    {
    case ACT_WAIT:
        break;
    case ACT_KEYS:
        *held |= S.keys;
        break;
    case ACT_TOUCH:
        set_touch(S.x0, S.y0);
        break;
    case ACT_DRAG:
    {
        int f = S.total - S.left;
        int d = DM_MAX(S.total - 1, 1);
        set_touch(S.x0 + (S.x1 - S.x0) * f / d, S.y0 + (S.y1 - S.y0) * f / d);
        break;
    }
    case ACT_SCRIBBLE:
    {
        // zig-zag rows 8 px apart, 15 px steps, edge to edge
        int f = S.frame++;
        int row = f / 18, col = f % 18;
        int x = (row & 1) ? 253 - col * 15 : 2 + col * 15;
        int y = DM_MIN(2 + row * 8, SCR_H - 2);
        set_touch(x, y);
        break;
    }
    default:
        break;
    }
    if (g_in.touching)
        *held |= K_TOUCH;
    if (S.act != ACT_NONE && S.act != ACT_GAP && S.act != ACT_UNTIL)
    {
        if (--S.left <= 0)
        {
            // after input actions leave two idle frames so "down" is seen again
            bool input = S.act == ACT_KEYS || S.act == ACT_TOUCH || S.act == ACT_DRAG || S.act == ACT_SCRIBBLE;
            S.act = input ? ACT_GAP : ACT_NONE;
            S.left = 2;
        }
    }
    else if (S.act == ACT_GAP)
    {
        if (--S.left <= 0)
            S.act = ACT_NONE;
    }
}

// ---------------------------------------------------------------------------
// lifecycle

static void usage(void)
{
    die("usage: dsmedic_sim --profile dsi|dsi-dsmode|dslite|ds|3ds --out DIR --root DIR [--script F] [--sd IMG] "
        "[--nand IMG] [--snap-all] [--max-frames N] [--touch-noise N] [--touch-offset DX DY] "
        "[--touch-dead X0 Y0 X1 Y1] [--rtc-stopped] [--wifi-fail] [--no-wfc] [--net-local] [--net-portal] [--dhcp-fail] "
        "[--builtin-server URL] [--builtin-key HEX] [--net-real] [--server-fail] [--net-trouble LIST] [--server-status N] "
        "[--server-says TEXT] [--server-deleted N] [--server-outer N] [--server-forged] [--server-chunked] "
        "[--server-cut] [--fixes FILE] [--fixes-cut] [--dldi NAME IO FEATURES] [--on-sd] "
        "[--self fat:/PATH] "
        "[--cam-dead] [--mic-dead] [--speaker-dead left|right|both] [--rtc-drift PPM] [--wifi-board N] [--tools DIR] [--tools-cut FILE] [--tools-bad FILE] [--battery-sag N] [--temp TENTHS] [--io-us N] [--cpu-us N] [--fw-bad-crc] [--battery RAW] [--writable] [--fail-write N[:K]] "
        "[--corrupt-write N[:K]] [--cut-power N] [--power-at N] [--save-nand FILE] [--fail-restore] [--rtc-reset] [--rtc-invalid] [--rtc-write-fail] "
        "[--fw-bad-copy] [--fw-bad-copies] [--fw-chip HEX] [--fw-write-fail] [--card-free-mb N] [--card-lost-mb N] [--card-repeat-mb N] [--slot1 WHAT] [--fault NAME]");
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

static void build_profile(void);
static void open_images(void);

void plat_init(int argc, char **argv)
{
    memset(&O, 0, sizeof(O));
    O.max_frames = 400000;
    O.battery_raw = -1;
    O.card_free_mb = -1;
    O.wifi_board = -1;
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
        else if (strcmp(a, "--battery-sag") == 0)
            O.batt_sag = atoi(NEXT());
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
        else if (strcmp(a, "--says") == 0)
            snprintf(O.says, sizeof(O.says), "%s", NEXT());
        else if (strcmp(a, "--builtin-server") == 0)
            O.builtin_server = NEXT();
        else if (strcmp(a, "--builtin-key") == 0)
            O.builtin_key = NEXT();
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
        else if (!strcmp(a, "--slot1"))
            dm_strlcpy(O.slot1, NEXT(), sizeof(O.slot1));
        else if (!strcmp(a, "--card-lost-mb"))
            O.card_lost_mb = atol(NEXT());
        else if (!strcmp(a, "--card-repeat-mb"))
            O.card_repeat_mb = atol(NEXT());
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

void plat_frame(void)
{
    g_frames++;
    if ((long)g_frames > O.max_frames)
        finish(3, "frame budget exceeded (stuck screen?)");
    // advance virtual time to the next frame boundary
    g_frame_us += FRAME_US;
    if (g_us < g_frame_us)
        g_us = g_frame_us;
    else
        g_frame_us = g_us;
    for (int s = 0; s < 2; s++)
        ui_clean(s);

    uint32_t held = 0;
    script_input(&held);
    if (g_lid_closed)
        held |= K_LID;
    uint32_t prev = g_in.held;
    g_in.held = held;
    g_in.down = held & ~prev;
    g_in.up = prev & ~held;
    g_in.repeat = g_in.down;
    for (int b = 0; b < 16; b++)
    {
        if (held & (1u << b))
        {
            g_held_frames[b]++;
            if (g_held_frames[b] > 20 && (g_held_frames[b] - 20) % 4 == 0)
                g_in.repeat |= 1u << b;
        }
        else
            g_held_frames[b] = 0;
    }
    g_touch_frames = g_in.touching ? g_touch_frames + 1 : 0;
}

const plat_input *plat_in(void)
{
    return &g_in;
}

uint32_t plat_frames(void)
{
    return g_frames;
}

int plat_keys_burst(uint16_t *state, uint32_t *t_us, int max)
{
    // A key that was just pressed bounces once: off after 1 ms, on again
    // 8 ms later (the app must count it as chatter, not a second press).
    if (g_bounce_key && (g_in.held & g_bounce_key) && max >= 2)
    {
        uint16_t base = (uint16_t)(g_in.held & 0x3FF);
        uint64_t now = g_us;
        state[0] = (uint16_t)(base & ~g_bounce_key);
        t_us[0] = (uint32_t)(now + 1000);
        state[1] = base;
        t_us[1] = (uint32_t)(now + 9000);
        g_us = now + 9100;
        g_bounce_key = 0;
        return 2;
    }
    return 0;
}

bool plat_quit_requested(void)
{
    return false;
}

void plat_exit(void)
{
    finish(0, "exit");
}

// ---------------------------------------------------------------------------
// hardware profile

static uint8_t *g_fw;
static uint32_t g_fw_size;
static dm_arm7_info g_a7;
static int g_backlight = 3;

static void put_user(uint8_t *u, uint16_t counter)
{
    memset(u, 0, 0x100);
    dm_wr16le(u + 0x00, 5);
    u[0x02] = 11; // pink
    u[0x03] = 4;
    u[0x04] = 15;
    const char *name = "Medic";
    for (size_t i = 0; i < 5; i++)
        dm_wr16le(u + 0x06 + i * 2, (uint16_t)name[i]);
    dm_wr16le(u + 0x1A, 5);
    const char *msg = "DS Medic test unit";
    for (size_t i = 0; i < strlen(msg); i++)
        dm_wr16le(u + 0x1C + i * 2, (uint16_t)msg[i]);
    dm_wr16le(u + 0x50, (uint16_t)strlen(msg));
    u[0x52] = 7;
    u[0x53] = 30;
    dm_wr16le(u + 0x58, 0x02DF);
    dm_wr16le(u + 0x5A, 0x032C);
    u[0x5C] = 0x20;
    u[0x5D] = 0x20;
    dm_wr16le(u + 0x5E, 0x0D3B);
    dm_wr16le(u + 0x60, 0x0CE7);
    u[0x62] = 0xE0;
    u[0x63] = 0xA0;
    // a language that DS games do not know (6 Chinese, 7 Korean) stands in the extended settings too
    dm_wr16le(u + 0x64, (uint16_t)((O.language > 5 ? 1 : O.language) | (2 << 4) | 0xFC00));
    u[0x66] = 26;
    dm_wr16le(u + 0x70, counter);
    dm_wr16le(u + 0x72, dm_crc16(0xFFFF, u, 0x70));
    if (O.language > 5)
    {
        u[0x74] = 1;
        u[0x75] = (uint8_t)O.language;
        dm_wr16le(u + 0x76, 0xBE);
        memset(u + 0x78, 0xFF, 0x100 - 0x78);
        dm_wr16le(u + 0xFE, dm_crc16(0xFFFF, u + 0x74, 0x8A));
    }
}

static void make_firmware(void)
{
    bool dsi_fam = O.prof == P_DSI || O.prof == P_DSI_DSMODE || O.prof == P_3DS;
    g_fw_size = dsi_fam ? 128 * 1024 : 256 * 1024;
    g_fw = malloc(g_fw_size);
    memset(g_fw, 0xFF, g_fw_size);
    memset(g_fw, 0, 0x200);
    memcpy(g_fw + 0x08, "MACP", 4);
    static const uint8_t stamp_lite[5] = { 0x33, 0x21, 0x05, 0x02, 0x06 };
    static const uint8_t stamp_dsi[5] = { 0x00, 0x12, 0x01, 0x03, 0x08 };
    memcpy(g_fw + 0x18, dsi_fam ? stamp_dsi : stamp_lite, 5);
    g_fw[0x1D] = dsi_fam ? 0x57 : (O.prof == P_DS ? 0xFF : 0x20);
    uint32_t uoff = g_fw_size - 0x200;
    dm_wr16le(g_fw + 0x20, (uint16_t)(uoff / 8));
    dm_wr16le(g_fw + 0x2C, 0x138);
    g_fw[0x2F] = O.prof == P_3DS ? 34 : (dsi_fam ? (O.wifi_board == 2 ? 24 : 15) : 5);
    static const uint8_t mac[6] = { 0x00, 0x09, 0xBF, 0x12, 0x34, 0x56 };
    memcpy(g_fw + 0x36, mac, 6);
    dm_wr16le(g_fw + 0x3C, 0x3FFE);
    g_fw[0x40] = 3;
    g_fw[0x41] = 0x94;
    g_fw[0x42] = 0x29;
    dm_wr16le(g_fw + 0x2A, dm_crc16(0, g_fw + 0x2C, 0x138));
    if (O.fw_bad_crc)
        g_fw[0x2B] ^= 0x5A;
    for (int i = 0x17C; i < 0x200; i++)
        g_fw[i] = 0xFF;
    if (dsi_fam)
    {
        g_fw[0x1FD] = O.wifi_board >= 0 ? (uint8_t)O.wifi_board : (O.prof == P_3DS ? 3 : 1);
        g_fw[0x1FE] = 0x20;
    }
    put_user(g_fw + uoff, 20);
    put_user(g_fw + uoff + 0x100, 21);
    if (O.fw_bad_copy)
        g_fw[uoff + 0x100 + 0x10] ^= 0x33; // copy B (the newer one) fails its CRC
    if (O.fw_bad_copies)
        g_fw[uoff + 0x10] ^= 0x33;
    // WFC slot 1: DS mode can only join open/WEP networks, so the DS-mode
    // profiles use the WEP router seen in the scan
    uint8_t *ap = g_fw + uoff - 0x400;
    memset(ap, 0, 0x100);
    const char *ssid = prof_dsi_mode() ? "HomeNet" : "OldRouter";
    memcpy(ap + 0x40, ssid, strlen(ssid));
    ap[0xE7] = prof_dsi_mode() ? 0x00 : 0x01;
    ap[0xE8] = (uint8_t)strlen(ssid); // SSID length
    ap[0xC0] = 192, ap[0xC1] = 168, ap[0xC2] = 1, ap[0xC3] = 50;
    dm_wr16le(ap + 0xEA, 1400);
    dm_wr16le(ap + 0xFE, dm_crc16(0, ap, 0xFE));
}

static void build_profile(void)
{
    make_firmware();
    memset(&g_a7, 0, sizeof(g_a7));
    g_a7.magic = DM_ARM7_MAGIC;
    g_a7.dsi_mode = prof_dsi_mode();
    g_a7.pm_ok = 1;
    g_a7.pm[0] = 0x0D;
    g_a7.pm[1] = 0x00;
    g_a7.pm[2] = 0x01;
    g_a7.pm[3] = 0x00;
    switch (O.prof)
    {
    case P_DS:
        g_a7.wifi_id = 0x1440;
        g_a7.pm[4] = 0x00;
        g_a7.pm[5] = 0x00;
        g_backlight = 5;
        break;
    case P_DSLITE:
        g_a7.wifi_id = 0xC340;
        g_a7.pm[4] = 0x43; // DS Lite style, brightness 3 of 0..3
        g_a7.pm[5] = 0x03;
        g_backlight = 5;
        break;
    default: // DSi family
        g_a7.wifi_id = 0xC340;
        g_a7.pm[4] = 0x40;
        g_a7.pm[5] = 0x00;
        g_backlight = 3;
        break;
    }
    if (prof_dsi_mode())
    {
        g_a7.scfg_ok = 1;
        g_a7.scfg_rom7 = 0x0101;
        g_a7.scfg_clk7 = 0x0187;
        g_a7.scfg_ext7 = 0x93FFFB06;
        g_a7.scfg_mc = 0x0008;
        g_a7.scfg_wl = 0x0001;
        g_a7.scfg_op = 0x0000;
        g_a7.bptwl_ok = 1;
        static const uint8_t bp[DM_BPTWL_NREGS] = { 0x33, 0x00, 0x50, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x01, 0x00,
                                                    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                                    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                                    0x00, 0x00 };
        memcpy(g_a7.bptwl, bp, sizeof(bp));
        for (int i = 0; i < DM_BPTWL_NREGS; i++)
            if (dm_bptwl_regs[i] == 0x41)
                g_a7.bptwl[i] = (uint8_t)(g_backlight - 1);
        g_a7.cid_ok = 1;
        g_a7.cid_parsed_ok = 1;
        static const uint8_t cid_be[16] = { 0x15, 0x01, 0x00, 0x4D, 0x41, 0x47, 0x32, 0x47, 0x43,
                                            0x11, 0x0B, 0xAD, 0xC0, 0xDE, 0x7A, 0x00 };
        memcpy(g_a7.cid_parsed, cid_be, 16);
        for (int i = 0; i < 16; i++)
            g_a7.cid[i] = cid_be[15 - i];
        g_a7.consoleid_ok = 1;
        g_a7.emmc_sectors = 0x77000;
        g_a7.sd_cid_ok = 1;
        static const uint8_t sd_cid[16] = { 0x03, 'S', 'D', 'S', 'C', '3', '2', 'G', 0x80,
                                            0x12, 0x34, 0x56, 0x78, 0x01, 0x36, 0x00 };
        memcpy(g_a7.sd_cid, sd_cid, 16);
        g_a7.sd_sectors = 62333952;
    }
    else
    {
        g_a7.tsc_ok = 1;
        g_a7.tsc_temp = O.temp10 * 4096 / 10; // 20.12 fixed point
    }
    static const uint32_t k_chip[] = { [P_DSI] = 0x204011, [P_DSI_DSMODE] = 0x204011, [P_3DS] = 0x62620C, [P_DS] = 0x204012, [P_DSLITE] = 0x205012 };
    g_a7.jedec = O.fw_chip ? O.fw_chip : k_chip[O.prof];
    g_a7.fw_ok = 1;
    g_a7.fw_status = 0x00;
}

// Simulated RTC: a base time set at a moment of virtual time.
static struct
{
    bool init;
    int64_t base_unix;
    uint64_t base_us;
    uint8_t stat1, stat2;
    bool garbage;
    uint8_t raw[7]; // returned as is while 'garbage'
} g_rtc;

static void rtc_init(void)
{
    if (g_rtc.init)
        return;
    g_rtc.init = true;
    g_rtc.stat1 = 0x02; // 24-hour mode
    g_rtc.base_unix = dm_unix_from_civil(2026, 12, 20, 10, 0, 0);
    if (O.rtc_reset)
    {
        g_rtc.base_unix = dm_unix_from_civil(2000, 1, 1, 0, 0, 0);
        g_rtc.stat1 = 0x00; // after the chip reset: 12-hour mode
    }
    if (O.rtc_invalid)
    {
        static const uint8_t junk[7] = { 0x9A, 0x13, 0x45, 0x07, 0x2B, 0x7A, 0x66 };
        g_rtc.garbage = true;
        memcpy(g_rtc.raw, junk, 7);
    }
}

static void rtc_fill(dm_arm7_info *o)
{
    rtc_init();
    // base + virtual seconds (frozen if --rtc-stopped)
    uint64_t el = g_us - g_rtc.base_us;
    if (O.rtc_ppm)
        el = (uint64_t)((double)el * (1.0 + (double)O.rtc_ppm / 1e6));
    uint64_t secs = O.rtc_stopped ? 0 : el / 1000000;
    int64_t t = g_rtc.base_unix + (int64_t)secs;
    int64_t days = t / 86400, rem = t % 86400;
    // civil from days (H. Hinnant)
    int64_t z = days + 719468, era = z / 146097, doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int d = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9);
    if (m <= 2)
        y++;
    int hh = (int)(rem / 3600), mm = (int)(rem / 60 % 60), ss = (int)(rem % 60);
#define BCD(v) ((uint8_t)((((v) / 10) << 4) | ((v) % 10)))
    o->rtc_ok = 1;
    o->rtc_stat1 = g_rtc.stat1;
    o->rtc_stat2 = g_rtc.stat2;
    o->rtc_dt[0] = BCD((int)(y % 100));
    o->rtc_dt[1] = BCD(m);
    o->rtc_dt[2] = BCD(d);
    o->rtc_dt[3] = (uint8_t)dm_weekday_from_civil((int)y, m, d);
    if (g_rtc.stat1 & 0x02)
        o->rtc_dt[4] = (uint8_t)(BCD(hh) | (hh >= 12 ? 0x40 : 0));
    else
        o->rtc_dt[4] = (uint8_t)(BCD(hh % 12) | (hh >= 12 ? 0x40 : 0));
    o->rtc_dt[5] = BCD(mm);
    o->rtc_dt[6] = BCD(ss);
    if (g_rtc.garbage)
        memcpy(o->rtc_dt, g_rtc.raw, 7);
#undef BCD
}

bool plat_rtc_write(const uint8_t d[9], bool reset_first, dm_arm7_info *out)
{
    rtc_init();
    if (!O.rtc_write_fail)
    {
        if (reset_first)
        {
            g_rtc.garbage = false;
            g_rtc.base_unix = dm_unix_from_civil(2000, 1, 1, 0, 0, 0);
            g_rtc.base_us = g_us;
            g_rtc.stat1 = 0;
        }
        g_rtc.stat1 = d[0] & 0x0E;
        g_rtc.stat2 = d[1];
        const uint8_t *t = d + 2;
        bool ok = true;
        for (int i = 0; i < 7; i++)
            ok = ok && dm_bcd_valid(t[i] & (i == 4 ? 0x3F : 0xFF));
        int yy = (int)dm_bcd2bin(t[0]), mo = (int)dm_bcd2bin(t[1]), dd = (int)dm_bcd2bin(t[2]);
        int hh = (int)dm_bcd2bin(t[4] & 0x3F), mi = (int)dm_bcd2bin(t[5]), ss = (int)dm_bcd2bin(t[6]);
        if (!(g_rtc.stat1 & 0x02))
            hh = hh % 12 + ((t[4] & 0x40) ? 12 : 0);
        ok = ok && mo >= 1 && mo <= 12 && dd >= 1 && dd <= 31 && hh < 24 && mi < 60 && ss < 60;
        if (ok)
        {
            g_rtc.garbage = false;
            g_rtc.base_unix = dm_unix_from_civil(2000 + yy, mo, dd, hh, mi, ss);
            g_rtc.base_us = g_us;
        }
        else
        {
            g_rtc.garbage = true; // the chip keeps what it was given
            memcpy(g_rtc.raw, t, 7);
        }
    }
    if (out)
        plat_arm7(DM_CMD_RTC, 0, out);
    return true;
}

bool plat_arm7(int cmd, uint32_t arg, dm_arm7_info *out)
{
    (void)arg;
    if (!out)
        return true;
    *out = g_a7;
    out->last_cmd = (uint32_t)cmd;
    out->arm7_frames = g_frames;
    rtc_fill(out);
    if (prof_dsi_mode())
        for (int i = 0; i < DM_BPTWL_NREGS; i++)
            if (dm_bptwl_regs[i] == 0x41)
                out->bptwl[i] = (uint8_t)(g_backlight - 1);
    return true;
}

void plat_hwinfo(dm_hwinfo *hw)
{
    memset(hw, 0, sizeof(*hw));
    hw->dsi_mode = prof_dsi_mode();
    hw->arm7_ok = plat_arm7(DM_CMD_PROBE, 0, &hw->a7);
    if (hw->dsi_mode)
    {
        hw->scfg9_ok = true;
        hw->scfg_rom9 = 0x01;
        hw->scfg_clk9 = 0x0187;
        hw->scfg_ext9 = 0x8307F100;
        hw->scfg_mc9 = 0x0008;
        hw->ram_bytes = (O.prof == P_3DS ? 32u : 16u) << 20;
        hw->nand_ok = O.nand[0] != 0;
        hw->nand_sectors = 0x77000;
        hw->nand_ncsd = O.prof == P_3DS;
    }
    else
        hw->ram_bytes = 4u << 20;
    hw->heap_total = hw->ram_bytes - (512u << 10);
    hw->heap_free = plat_heap_free();
    hw->stack_free = 12 * 1024;
    dm_strlcpy(hw->argv0, hw->dsi_mode ? "sd:/_nds/DSMedic.nds" : "fat:/DSMedic.nds", sizeof(hw->argv0));
    dm_dldi_info d;
    plat_dldi(&d);
    hw->dldi_present = dm_dldi_patched(&d);
    dm_strlcpy(hw->dldi_name, d.name, sizeof(hw->dldi_name));
    memcpy(hw->dldi_iotype, d.io_type, sizeof(hw->dldi_iotype));
    hw->dldi_features = d.features;
    hw->powcnt1 = 0x820F;
    hw->exmemcnt = hw->dsi_mode ? 0xE880 : 0x6800;
}

bool plat_firmware_read(uint32_t off, void *buf, uint32_t len)
{
    if (off + len > g_fw_size)
        return false;
    memcpy(buf, g_fw + off, len);
    return true;
}

bool plat_firmware_write(uint32_t off, const void *buf, uint32_t len)
{
    if ((off & 0xFF) || (len & 0xFF) || off + len > g_fw_size)
        return false;
    if (O.fw_write_fail)
    {
        // the page program fails half-way (the ARM7 reports a verify error)
        memcpy(g_fw + off, buf, len / 2);
        return false;
    }
    memcpy(g_fw + off, buf, len);
    return true;
}

uint8_t plat_battery_raw(void)
{
    uint8_t raw = O.battery_raw >= 0 ? (uint8_t)O.battery_raw : 0x0F;
    if (g_charger)
        raw |= 0x80;
    if (O.batt_sag > 0 && g_backlight >= 5 && !(raw & 0x80))
    {
        // a worn battery: its voltage drops under load (full backlight)
        if (!prof_dsi_mode())
            return (uint8_t)((raw & 0xF0) | 0x03); // DS mode: LOW
        static const uint8_t k_codes[5] = { 0x01, 0x03, 0x07, 0x0B, 0x0F };
        int lv = raw & 0x0F, bars = lv >= 0xF ? 4 : lv >= 0xB ? 3 : lv >= 7 ? 2 : lv >= 3 ? 1 : 0;
        bars = DM_MAX(0, bars - O.batt_sag);
        return (uint8_t)((raw & 0xF0) | k_codes[bars]);
    }
    return raw;
}

bool plat_backlight(int level)
{
    g_backlight = level;
    return true;
}

int plat_backlight_get(void)
{
    return g_backlight;
}

void plat_led(int mode)
{
    (void)mode;
}

static bool g_awake; // the lid does not put the console to sleep

void plat_sleep_allowed(bool allow)
{
    // The switch does not count: the inner one of two would switch sleeping
    // on again in the middle of what the outer one guards.
    if (!allow && g_awake)
        die("sleeping is switched off twice");
    g_awake = !allow;
}

// A line in the run's faults.txt, for the tests.
static void sim_note(const char *fmt, ...)
{
    char path[1100];
    snprintf(path, sizeof(path), "%s/faults.txt", O.out);
    FILE *f = fopen(path, "a");
    if (!f)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static bool g_hold, g_power; // the POWER button has to wait; it was pressed (script: "power")

static void power_button(void)
{
    if (g_hold)
        sim_note("POWER button: waits");
    g_power = true;
    if (!g_hold)
        finish(0, "power");
}

void plat_critical(bool on)
{
    plat_sleep_allowed(!on);
    g_hold = on;
    if (!on && g_power)
        finish(0, "power");
}

uint32_t plat_heap_free(void)
{
    return prof_dsi_mode() ? 12u << 20 : (3u << 20) - (256u << 10);
}

// ---------------------------------------------------------------------------
// storage

typedef struct
{
    FILE *f;
    uint32_t sectors;
} img_t;

static img_t g_sd, g_nand;
static dm_blockdev g_bd_sd, g_bd_nand;
static char g_root[520];
static bool twl_sd(void);

// Where the sector of a fake card really is; UINT32_MAX: nowhere.
static uint32_t fake_card(const img_t *im, uint32_t sector)
{
    if (im != &g_sd)
        return sector;
    if (O.card_repeat_mb)
        sector %= (uint32_t)O.card_repeat_mb * 2048;
    return O.card_lost_mb && sector >= (uint32_t)O.card_lost_mb * 2048 ? UINT32_MAX : sector;
}

static bool img_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    img_t *im = ctx;
    if (!im->f || sector + count > im->sectors)
        return false;
    g_us += (uint64_t)O.io_us * count;
    if (im == &g_sd && (O.card_lost_mb || O.card_repeat_mb))
    {
        for (uint32_t i = 0; i < count; i++)
        {
            uint8_t *out = (uint8_t *)buf + i * 512;
            uint32_t at = fake_card(im, sector + i);
            memset(out, 0, 512);
            if (at != UINT32_MAX && (fseeko(im->f, (off_t)at * 512, SEEK_SET) != 0 || fread(out, 512, 1, im->f) != 1))
                return false;
        }
        return true;
    }
    if (fseeko(im->f, (off_t)sector * 512, SEEK_SET) != 0)
        return false;
    return fread(buf, 512, count, im->f) == count;
}

// Device writes (Repair Mode), with fault injection for the tests.
static long g_writes;
static bool g_writes_broken;

bool plat_sim_fault(const char *name)
{
    for (int i = 0; i < O.nfaults; i++)
        if (strcmp(O.faults[i], name) == 0)
        {
            sim_note("fault %s", name);
            return true;
        }
    return false;
}

static bool img_write(void *ctx, uint32_t sector, uint32_t count, const void *buf)
{
    img_t *im = ctx;
    if (!im->f || !O.writable || sector + count > im->sectors)
        return false;
    for (uint32_t i = 0; i < count; i++)
    {
        long n = ++g_writes;
        const uint8_t *src = (const uint8_t *)buf + i * 512;
        uint8_t tmp[512];
        if (g_writes_broken)
        {
            sim_note("write %ld sector %lu: refused (device broken)", n, (unsigned long)(sector + i));
            return false;
        }
        if (O.power_at && n == O.power_at)
            power_button();
        if (O.cut_power && n == O.cut_power)
        {
            // half of the sector reaches the medium, then the power goes
            if (fseeko(im->f, (off_t)(sector + i) * 512, SEEK_SET) == 0 && fread(tmp, 1, 512, im->f) == 512)
            {
                memcpy(tmp, src, 256);
                fseeko(im->f, (off_t)(sector + i) * 512, SEEK_SET);
                fwrite(tmp, 1, 512, im->f);
                fflush(im->f);
            }
            sim_note("write %ld sector %lu: power cut", n, (unsigned long)(sector + i));
            finish(3, "power cut");
        }
        if (O.fail_write && n >= O.fail_write && n < O.fail_write + O.fail_write_n)
        {
            sim_note("write %ld sector %lu: injected failure", n, (unsigned long)(sector + i));
            if (O.fail_restore)
                g_writes_broken = true;
            return false;
        }
        if (O.corrupt_write && n >= O.corrupt_write && n < O.corrupt_write + O.corrupt_write_n)
        {
            memcpy(tmp, src, 512);
            tmp[17] ^= 0x5A;
            src = tmp;
            sim_note("write %ld sector %lu: injected corruption", n, (unsigned long)(sector + i));
            if (O.fail_restore)
                g_writes_broken = true;
        }
        uint32_t at = fake_card(im, sector + i);
        if (at == UINT32_MAX)
            continue; // lost, and a fake card does not say so
        if (fseeko(im->f, (off_t)at * 512, SEEK_SET) != 0 || fwrite(src, 1, 512, im->f) != 512)
            return false;
    }
    return fflush(im->f) == 0;
}

static void img_open(img_t *im, dm_blockdev *bd, const char *path)
{
    im->f = fopen(path, O.writable ? "r+b" : "rb");
    if (!im->f)
        die("cannot open image %s", path);
    fseeko(im->f, 0, SEEK_END);
    im->sectors = (uint32_t)(ftello(im->f) / 512);
    bd->read = img_read;
    bd->ctx = im;
    bd->num_sectors = im->sectors;
}

static void open_images(void)
{
    if (O.sd[0])
        img_open(&g_sd, &g_bd_sd, O.sd);
    if (O.nand[0] && prof_dsi_mode())
        img_open(&g_nand, &g_bd_nand, O.nand);
    dm_dldi_info d;
    plat_dldi(&d);
    if (O.root[0] && (twl_sd() || dm_dldi_patched(&d))) // no driver, no card
    {
        mkdir(O.root, 0777);
        snprintf(g_root, sizeof(g_root), "%s/", O.root);
    }
}

const char *plat_root(void)
{
    return g_root;
}

// The simulated card is the root of both "sd:/" and "fat:/".
bool plat_self_path(char *out, size_t len)
{
    const char *a = O.self[0]         ? O.self
                    : prof_dsi_mode() ? "sd:/_nds/DSMedic.nds"
                                      : "fat:/DSMedic.nds",
               *c = strstr(a, ":/");
    int n = c ? snprintf(out, len, "%s", c + 1) : 0;
    return n > 1 && (size_t)n < len;
}

static bool twl_sd(void)
{
#ifdef DM_EDITION_TWL
    return prof_dsi_mode();
#else
    return prof_dsi_mode() && O.on_sd;
#endif
}

const char *plat_root_name(void)
{
    if (!g_root[0])
        return "none";
    if (twl_sd())
        return "DSi SD card";
    // like the DS: the name of the card's driver
    static char name[64];
    dm_dldi_info d;
    plat_dldi(&d);
    snprintf(name, sizeof(name), "Flashcart (%.40s)", d.name);
    return name;
}

const dm_blockdev *plat_bd_card(void)
{
    return g_sd.f ? &g_bd_sd : NULL;
}

const dm_blockdev *plat_bd_nand(void)
{
    return g_nand.f ? &g_bd_nand : NULL;
}

static dm_blockdev g_bd_sd_rw, g_bd_nand_rw;

const dm_blockdev *plat_bd_card_rw(void)
{
    if (!g_sd.f)
        return NULL;
    g_bd_sd_rw = g_bd_sd;
    g_bd_sd_rw.write = img_write;
    return &g_bd_sd_rw;
}

// Same hard limits as on the console: only inside the two FAT partitions.
static bool nand_write_guard(void *ctx, uint32_t sector, uint32_t count, const void *buf)
{
    uint32_t end = sector + count;
    bool p0 = sector > DM_DSI_P0_LBA && end <= DM_DSI_P0_LBA + DM_DSI_P0_SIZE;
    bool p1 = sector > DM_DSI_P1_LBA && end <= DM_DSI_P1_LBA + DM_DSI_P1_SIZE;
    if (end < sector || !(p0 || p1))
    {
        sim_note("NAND write to sector %lu refused by the guard", (unsigned long)sector);
        return false;
    }
    return img_write(ctx, sector, count, buf);
}

const dm_blockdev *plat_bd_nand_rw(void)
{
    if (!g_nand.f)
        return NULL;
    g_bd_nand_rw = g_bd_nand;
    g_bd_nand_rw.write = nand_write_guard;
    return &g_bd_nand_rw;
}

bool plat_card_prepare(void)
{
    return g_sd.f != NULL;
}

void plat_card_sync(void)
{
}

bool plat_card_free(uint64_t *bytes)
{
    if (!g_root[0])
        return false;
    if (O.card_free_mb >= 0)
    {
        *bytes = (uint64_t)O.card_free_mb << 20;
        return true;
    }
    struct statvfs st;
    if (statvfs(O.root, &st) != 0)
        return false;
    *bytes = (uint64_t)st.f_bavail * st.f_frsize;
    return true;
}

// The simulated NAND "encryption": decrypted image XOR a per-sector stream.
static void nand_keystream(uint32_t sector, uint8_t *b)
{
    uint32_t x = 0x9E3779B9u ^ (sector * 2654435761u);
    for (int i = 0; i < 512; i++)
    {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        b[i] = (uint8_t)x;
    }
}

bool plat_nand_raw_read(uint32_t sector, uint32_t count, void *buf)
{
    uint8_t *b = buf;
    if (!prof_dsi_mode() || !g_nand.f)
        return false;
    if (!img_read(&g_nand, sector, count, buf))
        return false;
    uint8_t ks[512];
    for (uint32_t s = 0; s < count; s++)
    {
        nand_keystream(sector + s, ks);
        for (int i = 0; i < 512; i++)
            b[s * 512 + i] ^= ks[i];
    }
    return true;
}

bool plat_nand_raw(uint32_t sector, void *buf512)
{
    uint8_t *b = buf512;
    if (!prof_dsi_mode())
        return false;
    if (O.prof == P_3DS)
    {
        memset(b, 0, 512);
        memcpy(b + 0x100, "NCSD", 4);
        return true;
    }
    if (g_nand.f)
        return plat_nand_raw_read(sector, 1, buf512);
    nand_keystream(sector, b); // looks like ciphertext
    return true;
}

bool plat_nand_footer(uint8_t out[64])
{
    if (!prof_dsi_mode() || O.prof == P_3DS)
        return false;
    memset(out, 0, 64);
    memcpy(out, "DSi eMMC CID/CPU", 16);
    memcpy(out + 16, g_a7.cid, 16);
    static const uint8_t fake_id[8] = { 0x5A, 0x1D, 0xC0, 0xDE, 0x01, 0x23, 0x10, 0x08 }; // not a real console
    memcpy(out + 32, fake_id, 8);
    return true;
}

// A NAND backup as other tools make one: the NAND as it is read (encrypted), then the footer.
static void save_nand(void)
{
    static uint8_t b[256 * 512];
    FILE *f = fopen(O.save_nand, "wb");
    if (!f)
        die("cannot create %s", O.save_nand);
    for (uint32_t s = 0; s < g_nand.sectors; s += 256)
        if (!plat_nand_raw_read(s, 256, b) || fwrite(b, 512, 256, f) != 256)
            die("cannot write %s", O.save_nand);
    if (!plat_nand_footer(b) || fwrite(b, 1, 64, f) != 64 || fclose(f) != 0)
        die("cannot write %s", O.save_nand);
    exit(0);
}

void plat_dldi(dm_dldi_info *d)
{
    memset(d, 0, sizeof(*d));
    d->present = true;
    if (twl_sd())
    {
        // the empty driver (libnds' dldi_stub.s), unless --dldi says that a flashcart is inserted too
        dm_strlcpy(d->name, "Default (No interface)", sizeof(d->name));
        memcpy(d->io_type, "DLDI", 4);
    }
    else
    {
#ifdef DM_EDITION_DSPICO
        dm_strlcpy(d->name, "DSpico", sizeof(d->name));
        memcpy(d->io_type, "PICO", 4);
#else
        dm_strlcpy(d->name, "R4i-SDHC (r4isdhc.com)", sizeof(d->name));
        memcpy(d->io_type, "R4IS", 4);
#endif
        d->features = 0x23;
    }
    if (O.dldi_name[0])
    {
        dm_strlcpy(d->name, O.dldi_name, sizeof(d->name));
        memcpy(d->io_type, O.dldi_io, 4);
        d->features = (uint32_t)O.dldi_features;
    }
    d->driver_size_log2 = 0x0E;
    d->alloc_size_log2 = 0x0F;
    d->version = 1;
}

static uint8_t g_gba[0xC0];

bool plat_slot2_present(void)
{
    if (O.prof != P_DSLITE)
        return false;
    memset(g_gba, 0, sizeof(g_gba));
    memcpy(g_gba + 0xA0, "DSMEDIC TEST", 12);
    memcpy(g_gba + 0xAC, "BDME", 4);
    memcpy(g_gba + 0xB0, "01", 2);
    g_gba[0xB2] = 0x96;
    int chk = 0;
    for (int i = 0xA0; i <= 0xBC; i++)
        chk -= g_gba[i];
    g_gba[0xBD] = (uint8_t)((chk - 0x19) & 0xFF);
    return true;
}

bool plat_slot2_read(uint32_t off, void *buf, uint32_t len)
{
    if (O.prof != P_DSLITE || off + len > sizeof(g_gba))
        return false;
    plat_slot2_present();
    memcpy(buf, g_gba + off, len);
    return true;
}

bool plat_slot1_status(uint16_t *scfg_mc, bool *inserted)
{
    if (!prof_dsi_mode())
        return false;
    bool empty = strcmp(O.slot1, "empty") == 0;
    if (scfg_mc)
        *scfg_mc = empty ? 0x0001 : 0x0008;
    if (inserted)
        *inserted = !empty;
    return true;
}

bool plat_slot1_can(const dm_hwinfo *hw)
{
    (void)hw;
    return twl_sd() && strcmp(O.slot1, "locked") != 0;
}

void plat_slot1_restart(void)
{
    g_us += 470000;
}

// --slot1 WHAT: "empty", "locked", "silent", or N: every Nth read has a wrong bit (0: none). The card is a made-up game.
void plat_slot1_header(uint8_t header[512])
{
    static int reads;
    memset(header, 0, 512);
    memcpy(header, "MEDIC TEST\0\0ADME01", 18);
    header[0x2D] = 0x10; // size of its ARM9 program
    dm_wr16le(header + 0x15C, 0xCF56);
    dm_wr16le(header + 0x15E, dm_crc16(0xFFFF, header, 0x15E));
    g_us += 15000;
    int n = atoi(O.slot1);
    if (strcmp(O.slot1, "silent") == 0)
        memset(header, 0xFF, 512);
    else if (n && ++reads % n == 0)
        header[(reads * 37) % 512] ^= 0x10;
}

void plat_slot1_end(void) {}

// ---------------------------------------------------------------------------
// registers / misc

void plat_regs_read(plat_regs *r)
{
    memset(r, 0, sizeof(*r));
    r->valid = true;
    r->dispcnt_a = 0x00010805;
    r->dispcnt_b = 0x00010805;
    r->dispstat = 0x0008;
    r->vcount = (uint16_t)(g_frames % 263);
    r->keyinput = (uint16_t)(~g_in.held & 0x3FF);
    r->powcnt1 = 0x820F;
    r->exmemcnt = prof_dsi_mode() ? 0xE880 : 0x6800;
    static const uint8_t v[9] = { 0x81, 0x00, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    memcpy(r->vramcnt, v, 9);
    r->wramcnt = 3;
    r->ime = 1;
    r->ie = 0x00040001;
    r->iflags = 0;
    r->cp15_id = 0x41059461;
    r->cp15_cache = 0x0F0D2112;
    r->cp15_tcm = 0x00140180;
    r->cp15_ctrl = 0x0005707D;
    r->itcm_reg = 0x00000020;
    r->dtcm_reg = 0x0080000A;
    r->sp = 0x00803EC0;
}

bool plat_own_header(uint8_t h[0x200])
{
    memset(h, 0, 0x200);
    memcpy(h, "HOMEBREW", 8);
    memcpy(h + 0x0C, "####", 4);
    h[0x12] = 0x02;
    h[0x14] = 0x02;
    h[0x1C] = 0x01;
    dm_wr32le(h + 0x20, 0x4000);
    dm_wr32le(h + 0x24, 0x02000800);
    dm_wr32le(h + 0x28, 0x02000000);
    dm_wr32le(h + 0x2C, 0x56C14);
    dm_wr32le(h + 0x84, 0x4000);
    dm_wr16le(h + 0x15E, dm_crc16(0xFFFF, h, 0x15E));
    return true;
}

int64_t plat_unix_time(void)
{
    rtc_init();
    if (g_rtc.garbage)
        return 0;
    return g_rtc.base_unix + (int64_t)((g_us - g_rtc.base_us) / 1000000);
}

const char *plat_wifi_lib_version(void)
{
    return "DSWiFi 0.4.2 (simulated)";
}

volatile uint32_t *plat_uncached(void *p, uint32_t len)
{
    (void)len;
    return p;
}

static const struct
{
    const char *name;
    uint32_t bytes;
} k_vram[] = {
    { "VRAM B (128 KB)", 128 * 1024 }, { "VRAM D (128 KB)", 128 * 1024 }, { "VRAM E (64 KB)", 64 * 1024 },
    { "VRAM F (16 KB)", 16 * 1024 },   { "VRAM G (16 KB)", 16 * 1024 },   { "VRAM H (32 KB)", 32 * 1024 },
    { "VRAM I (16 KB)", 16 * 1024 },
};
static uint32_t *g_vram[7];

int plat_vram_count(void)
{
    return (int)DM_ARRAY_LEN(k_vram);
}

const char *plat_vram_name(int i)
{
    return (i >= 0 && i < plat_vram_count()) ? k_vram[i].name : "?";
}

volatile uint32_t *plat_vram_map(int i, uint32_t *bytes)
{
    if (i < 0 || i >= plat_vram_count())
        return NULL;
    if (!g_vram[i])
        g_vram[i] = malloc(k_vram[i].bytes);
    *bytes = k_vram[i].bytes;
    return g_vram[i];
}

void plat_vram_unmap(int i)
{
    (void)i;
}

// ---------------------------------------------------------------------------
// audio

static int g_tone_freq, g_tone_pan;
static bool g_mic_on;

void plat_tone(int freq, int vol, int pan)
{
    (void)vol;
    g_tone_freq = freq;
    g_tone_pan = pan;
}

bool plat_mic_start(void)
{
    if (O.mic_dead)
        return true; // starts, but only silence arrives
    g_mic_on = true;
    return true;
}

bool plat_mic_level(int *peak, int *rms)
{
    static uint32_t last;
    if (g_frames == last)
        return false;
    last = g_frames;
    int lvl = O.mic_dead ? 3 : g_mic_level;
    if (g_tone_freq > 0 && !O.mic_dead)
    {
        // a playing tone reaches the mic from each speaker it plays on (pan 0 left, 127 right)
        if (g_tone_pan <= 96 && !O.spk_dead_l)
            lvl += 900;
        if (g_tone_pan >= 32 && !O.spk_dead_r)
            lvl += 900;
    }
    *rms = lvl + (int)(g_frames % 7);
    *peak = DM_MIN(lvl * 4 + 40, 32767);
    return true;
}

void plat_mic_stop(void)
{
    g_mic_on = false;
}

// ---------------------------------------------------------------------------
// cameras

static bool g_cam_on;
static int g_cam_which;
static uint32_t g_cam_last;

bool plat_cam_init(void)
{
    g_cam_on = prof_dsi_mode();
    return g_cam_on;
}

bool plat_cam_select(int which)
{
    g_cam_which = which;
    return g_cam_on;
}

bool plat_cam_poll(uint16_t *dst)
{
    if (!g_cam_on || O.cam_dead)
        return false;
    if (g_frames - g_cam_last < 4)
        return false;
    g_cam_last = g_frames;
    // synthetic scene: gradient sky, moving bar, a "face" for the inner camera
    for (int y = 0; y < SCR_H; y++)
        for (int x = 0; x < SCR_W; x++)
        {
            int r = 8 + x / 12, g = 6 + y / 10, b = 20 - y / 16;
            if (((x + (int)g_frames * 2) % 64) < 6)
                r = g = b = 28;
            if (g_cam_which == 0)
            {
                int dx = x - 128, dy = y - 96;
                if (dx * dx + dy * dy < 60 * 60)
                    r = 26, g = 20, b = 16;
            }
            dst[y * SCR_W + x] = (uint16_t)(DM_CLAMP(r, 0, 31) | (DM_CLAMP(g, 0, 31) << 5) | (DM_CLAMP(b, 0, 31) << 10));
        }
    return true;
}

void plat_cam_stop(void)
{
    g_cam_on = false;
}

// ---------------------------------------------------------------------------
// Wi-Fi / network

static bool g_wifi;
static uint32_t g_scan_start, g_conn_start;
static enum { NET_OFF, NET_JOINING, NET_ON } g_net;

// wifi_log.txt: when the console went online and off again, and what it asked
// for meanwhile.
static void wifi_log(const char *fmt, ...)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/wifi_log.txt", O.out);
    FILE *f = fopen(path, "a");
    if (!f)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static void net_finish(void)
{
    if (g_net != NET_OFF)
        wifi_log("left on");
    if (g_awake)
        wifi_log("kept awake");
}

bool plat_wifi_init(void)
{
    g_wifi = !O.wifi_fail;
    return g_wifi;
}

bool plat_wifi_dsi_mode(void)
{
    return g_wifi && prof_dsi_mode();
}

int plat_wifi_wfc_count(void)
{
    return (g_wifi && !O.no_wfc) ? 1 : 0;
}

void plat_wifi_scan_start(void)
{
    g_scan_start = g_frames;
}

void plat_wifi_off(void)
{
}

void plat_wifi_scan_get(dm_scan *sc)
{
    static const struct
    {
        const char *ssid;
        int ch, dbm;
        dm_sec sec;
    } aps[] = {
        { "HomeNet", 6, -48, DM_SEC_WPA2 },     { "HomeNet-Guest", 6, -52, DM_SEC_OPEN },
        { "Neighbour5G", 11, -71, DM_SEC_WPA2 }, { "OldRouter", 1, -66, DM_SEC_WEP },
        { "CoffeeShop", 1, -80, DM_SEC_OPEN },  { "PrinterSetup", 11, -84, DM_SEC_WPA },
        { "", 6, -77, DM_SEC_WPA2 },
    };
    memset(sc, 0, sizeof(*sc));
    sc->dsi_mode = plat_wifi_dsi_mode();
    if (!g_wifi)
        return;
    int visible = DM_MIN((int)((g_frames - g_scan_start) / 30) + 2, (int)DM_ARRAY_LEN(aps));
    for (int i = 0; i < visible; i++)
    {
        dm_ap *o = &sc->ap[sc->n++];
        dm_strlcpy(o->ssid, aps[i].ssid, sizeof(o->ssid));
        static const uint8_t base[6] = { 0x02, 0x1A, 0x11, 0x00, 0x00, 0x00 };
        memcpy(o->bssid, base, 6);
        o->bssid[5] = (uint8_t)(0x10 + i);
        o->channel = (uint8_t)aps[i].ch;
        // DS mode reports a raw 0..255-ish value instead of dBm
        o->rssi = sc->dsi_mode ? aps[i].dbm : (aps[i].dbm + 100) * 4;
        o->security = aps[i].sec;
        o->compatible = sc->dsi_mode ? aps[i].sec != DM_SEC_OTHER : (aps[i].sec == DM_SEC_OPEN || aps[i].sec == DM_SEC_WEP);
    }
}

int plat_net_connect_start(void)
{
    if (!g_wifi || O.no_wfc)
        return -1;
    if (g_net != NET_OFF)
        die("connecting while there is a connection already");
    g_net = NET_JOINING;
    g_conn_start = g_frames;
    uint16_t jitter = 0;
    if (O.net_real && getrandom(&jitter, sizeof(jitter), 0) == sizeof(jitter))
        g_us += jitter; // no two connections take equally long
    return 0;
}

int plat_net_connect_poll(dm_net_result *r)
{
    uint32_t f = g_frames - g_conn_start;
    if (f < 60)
        return 0;
    if (!r->associated)
    {
        r->associated = true;
        r->assoc_ms = 1830;
        dm_ap tmp;
        memset(&tmp, 0, sizeof(tmp));
        tmp.rssi = prof_dsi_mode() ? -48 : (-66 + 100) * 4;
        r->ap_signal_pct = dm_signal_percent(&tmp, prof_dsi_mode());
    }
    if (O.dhcp_fail)
    {
        if (f < 400)
            return 0;
        dm_strlcpy(r->error, "DHCP timed out", sizeof(r->error));
        return -1;
    }
    if (f < 110)
        return 0;
    dm_strlcpy(r->ap_ssid, prof_dsi_mode() ? "HomeNet" : "OldRouter", sizeof(r->ap_ssid));
    static const uint8_t ip[4] = { 192, 168, 1, 50 }, gw[4] = { 192, 168, 1, 1 }, mask[4] = { 255, 255, 255, 0 };
    memcpy(r->ip, ip, 4);
    memcpy(r->gw, gw, 4);
    memcpy(r->mask, mask, 4);
    memcpy(r->dns1, gw, 4);
    r->dhcp_ok = true;
    if (g_net != NET_ON)
        wifi_log("on");
    g_net = NET_ON;
    return 1;
}

void plat_net_disconnect(void)
{
    if (g_net == NET_ON)
        wifi_log("off");
    g_net = NET_OFF;
}

bool plat_net_dns(const char *host, uint8_t ip[4], uint32_t *ms)
{
    *ms = 23;
    if (O.net_local)
        return false;
    uint32_t h = 2166136261u;
    for (const char *p = host; *p; p++)
        h = (h ^ (uint8_t)*p) * 16777619u;
    ip[0] = 93;
    ip[1] = (uint8_t)(h >> 8);
    ip[2] = (uint8_t)(h >> 16);
    ip[3] = (uint8_t)(h >> 24);
    return true;
}

int plat_net_tcp(const uint8_t ip[4], uint16_t port, uint32_t timeout_ms, uint32_t *ms)
{
    (void)port;
    bool local = ip[0] == 192 && ip[1] == 168;
    if (O.net_local && !local)
    {
        *ms = timeout_ms;
        return -1;
    }
    *ms = local ? 3 : 18 + ip[0] % 17;
    return 1;
}

int32_t plat_net_http(const char *host, const char *path, char *buf, uint32_t buflen, uint32_t timeout_ms,
                      uint32_t *ms_first, uint32_t *ms_total)
{
    (void)timeout_ms;
    if (O.net_local)
        return -1;
    char date[64];
    int64_t now = plat_unix_time();
    static const char *wd[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char *mo[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    int64_t days = now / 86400, rem = now % 86400;
    int64_t z = days + 719468, era = z / 146097, doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int d = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9);
    if (m <= 2)
        y++;
    snprintf(date, sizeof(date), "%s, %02d %s %04d %02d:%02d:%02d GMT", wd[dm_weekday_from_civil((int)y, m, d)], d,
             mo[m - 1], (int)y, (int)(rem / 3600), (int)(rem / 60 % 60), (int)(rem % 60));
    char resp[600];
    int32_t total;
    if (strstr(host, "detectportal") && O.net_portal)
    {
        snprintf(resp, sizeof(resp), "HTTP/1.1 302 Found\r\nDate: %s\r\nLocation: http://login.hotspot/\r\n\r\n", date);
        total = (int32_t)strlen(resp);
    }
    else if (strstr(host, "detectportal"))
    {
        snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: %s\r\nContent-Length: 8\r\n\r\nsuccess\n", date);
        total = (int32_t)strlen(resp);
    }
    else if (strstr(path, "MB.zip"))
    {
        snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: %s\r\nContent-Type: application/zip\r\n\r\n", date);
        total = 600 * 1024;
    }
    else
    {
        snprintf(resp, sizeof(resp),
                 "HTTP/1.1 200 OK\r\nDate: %s\r\nContent-Type: text/html\r\nContent-Length: 1256\r\n\r\n<!doctype html>"
                 "<html><head><title>Example Domain</title></head></html>",
                 date);
        total = 1256 + 120;
    }
    dm_strlcpy(buf, resp, buflen);
    *ms_first = 41;
    *ms_total = strstr(path, "MB.zip") ? 4000 : 55;
    return total;
}

// ---------------------------------------------------------------------------
// The DS Medic server. A pretend one answers, and every request is saved in
// the output folder so that the scenario runner can check it: net_N.txt has
// the head and what the request says (a sealed one opened: "<op>\n<body>"),
// net_N.bin a sealed one exactly as others on the network would see it. With
// --net-real the requests go to a real server on this PC instead.

static int g_nreq;   // requests so far
static int g_nhello; // and questions about unlocked features, which come along with them
static bool g_hello; // it is one now

// The pretend server's secret; its public key is in tests/sim/run_scenarios.py.
static const uint8_t *server_seed(void)
{
    static uint8_t seed[32];
    memset(seed, 7, sizeof(seed));
    return seed;
}

const char *plat_sim_server(bool key)
{
    return key ? O.builtin_key : O.builtin_server;
}

static void save_request(const char *ext, const char *head, const void *body, size_t n)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/%s_%d.%s", O.out, g_hello ? "hello" : "net", g_hello ? g_nhello : g_nreq, ext);
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    if (head)
        fputs(head, f);
    if (body && n)
        fwrite(body, 1, n, f);
    fclose(f);
}

// One of the server's files ("fixes.txt", "tools.txt", "tools/x.nds", ...),
// laid out like tools/diag_server.py's data folder. NULL: not there.
static uint8_t *server_file(const char *rel, size_t *n)
{
    char path[1100];
    *n = 0;
    if (!strcmp(rel, "fixes.txt"))
        snprintf(path, sizeof(path), "%s", O.fixes);
    else if (O.tools[0] && !strstr(rel, ".."))
        snprintf(path, sizeof(path), "%s/%s", O.tools, rel);
    else
        return NULL;
    FILE *f = path[0] ? fopen(path, "rb") : NULL;
    struct stat st;
    uint8_t *b = NULL;
    if (f && fstat(fileno(f), &st) == 0 && S_ISREG(st.st_mode) && (b = malloc((size_t)st.st_size + 1)) != NULL)
        *n = fread(b, 1, (size_t)st.st_size, f);
    if (f)
        fclose(f);
    return b;
}

// What this console may use, as server/src/testers.js says it.
static uint8_t *hello_answer(size_t *n)
{
    static char t[1000];
    char list[sizeof(O.unlock)];
    bool none = !strcmp(O.unlock, "none");
    size_t w = (size_t)sprintf(t, "[unlocked]\ntester = %s\n", none ? "no" : "yes");
    strcpy(list, none ? "" : O.unlock);
    for (char *f = strtok(list, " "); f; f = strtok(NULL, " "))
        w += (size_t)sprintf(t + w, "feature = %s\n", f);
    char id[12], title[40], text[340];
    if (sscanf(O.says, "%11[^|]|%39[^|]|%339[^\n]", id, title, text) == 3)
        w += (size_t)sprintf(t + w, "\n[message]\nid = %s\ntitle = %s\ntext = %s\n", id, title, text);
    *n = w;
    return (uint8_t *)strdup(t);
}

// The answer to op: its status, and what it says (malloc'ed). text: what came with op.
static int server_answer(const char *op, const char *text, uint8_t **out, size_t *n)
{
    if (!strcmp(op, "hello") && O.unlock[0])
    {
        *out = hello_answer(n);
        return 200;
    }
    if (!strcmp(op, "hello"))
    {
        *out = (uint8_t *)strdup("{\"ok\":false,\"error\":\"There is nothing here.\"}");
        *n = strlen((char *)*out);
        return 404;
    }
    if (!strncmp(op, "get ", 4))
    {
        // a tester's console is offered test versions too
        if (!strcmp(op, "get update.txt") && text && strstr(text, "token = ") && strstr(O.unlock, "updates"))
            *out = server_file("update_test.txt", n);
        if (!*out)
            *out = server_file(op + 4, n);
        if (*out)
            return 200;
    }
    char *t = malloc(200);
    int st = !strncmp(op, "get ", 4) ? 404 : O.server_status ? O.server_status : 200;
    if (st == 404 && !O.server_says)
        snprintf(t, 200, "no %.80s here\n", op + 4); // as tools/diag_server.py says it
    else if (st < 200 || st > 299)
        snprintf(t, 200, "{\"ok\":false,\"error\":\"%s\"}", O.server_says ? O.server_says : "It is only a test.");
    else if (!strcmp(op, "forget"))
        snprintf(t, 200, "{\"ok\":true,\"deleted\":%d}", O.server_deleted);
    else
        snprintf(t, 200, "{\"ok\":true,\"id\":\"SIM-%04d\"}", g_nreq);
    *out = (uint8_t *)t;
    *n = strlen(t);
    return st;
}

// "GET /dsm/tools/x.nds HTTP/1.1" -> "get tools/x.nds"; a POST -> "upload".
static void plain_op(const char *head, char *op, size_t len)
{
    char path[200] = "";
    sscanf(head, "%*s %199s", path);
    if (strncmp(head, "GET ", 4))
    {
        const char *s = strrchr(path, '/');
        snprintf(op, len, "%s", s ? s + 1 : path);
        return;
    }
    static const char *const k_known[] = { "/tools/", "/update/", "/fixes.txt", "/tools.txt", "/update.txt" };
    const char *at = NULL;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_known) && !at; i++)
        at = strstr(path, k_known[i]);
    snprintf(op, len, "get %s", at ? at + 1 : "nothing");
}

// The same answer in chunks, as servers send what they make on the fly.
static uint8_t *in_chunks(const uint8_t *b, size_t n, size_t *len)
{
    uint8_t *out = malloc(n + n / 100 * 8 + 64);
    size_t w = 0, size = 1;
    for (size_t p = 0; p < n; p += size, size = size < 700 ? size * 3 : 1000)
    {
        if (size > n - p)
            size = n - p;
        w += (size_t)sprintf((char *)out + w, "%zx\r\n", size);
        memcpy(out + w, b + p, size);
        w += size;
        w += (size_t)sprintf((char *)out + w, "\r\n");
    }
    w += (size_t)sprintf((char *)out + w, "0\r\n\r\n");
    *len = w;
    return out;
}

// Nothing arrives for a while, and the app's screen goes on. false: it stopped waiting.
static bool quiet(plat_sink_fn sink, void *ctx, uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 100)
    {
        g_us += 100000;
        if (!sink(ctx, NULL, 0))
            return false;
    }
    return true;
}

// The next word of --net-trouble:
//   name     the server's name cannot be looked up
//   dead     nobody takes the connection
//   refused  the same, but at once
//   silent   the request arrives, and no answer comes back
//   closed   the same, but the connection ends at once
//   cut      the answer stops halfway
//   bad      one byte of the answer arrives changed
//   busy     an error page with status 503 comes back
//   ok       nothing goes wrong
static void next_trouble(char *word, size_t len)
{
    const char *p = O.trouble ? O.trouble : "";
    size_t n = strcspn(p, ",");
    snprintf(word, len, "%.*s", (int)n, p);
    O.trouble = p[n] ? p + n + 1 : NULL;
    static const char *const k_words[] = { "", "name", "dead", "refused", "silent", "closed", "cut", "bad", "busy", "ok" };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_words); i++)
        if (!strcmp(word, k_words[i]))
            return;
    die("--net-trouble does not know '%s'", word);
}

// --net-real: to a server on this PC, over a real connection.
static int32_t net_real(const char *host, uint16_t port, const char *head, const void *body, uint32_t body_len,
                        plat_sink_fn sink, void *ctx, uint32_t idle_ms)
{
    if (strcmp(host, "127.0.0.1"))
        die("--net-real only talks to 127.0.0.1, not to %s", host);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    struct timeval tv = { .tv_sec = 0, .tv_usec = 100000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    int32_t got = -1;
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0)
    {
        close(fd);
        return PLAT_NET_NO_CONNECTION;
    }
    if (send(fd, head, strlen(head), MSG_NOSIGNAL) == (ssize_t)strlen(head) &&
        (!body_len || send(fd, body, body_len, MSG_NOSIGNAL) == (ssize_t)body_len))
    {
        got = 0;
        for (uint32_t quiet = 0; quiet < idle_ms;)
        {
            char b[2048];
            struct timespec t0, t1;
            clock_gettime(CLOCK_MONOTONIC, &t0);
            ssize_t n = recv(fd, b, sizeof(b), 0);
            clock_gettime(CLOCK_MONOTONIC, &t1);
            g_us += (uint64_t)((t1.tv_sec - t0.tv_sec) * 1000000 + (t1.tv_nsec - t0.tv_nsec) / 1000) + 1;
            if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
                break;
            quiet = n > 0 ? 0 : quiet + 100;
            if (n > 0)
                got += (int32_t)n;
            if (!sink(ctx, n > 0 ? b : NULL, n > 0 ? (uint32_t)n : 0))
                break;
        }
    }
    close(fd);
    return got > 0 ? got : PLAT_NET_NO_ANSWER;
}

// Whether a request is the question about unlocked features.
static bool asks_hello(const void *body, uint32_t len)
{
    uint8_t *box = malloc(len + 1u), key[32];
    char *op = NULL, *text;
    size_t tl;
    memcpy(box, body, len);
    bool yes = dm_seal_open_request(server_seed(), box, len, &op, &text, &tl, key) && !strcmp(op, "hello");
    free(box);
    return yes;
}

int32_t plat_net_stream(const char *host, uint16_t port, const char *head, const void *body, uint32_t body_len,
                        plat_sink_fn sink, void *ctx, uint32_t idle_ms)
{
    if (g_net != NET_ON)
        die("a request without a connection");
    bool local = strncmp(host, "192.168.", 8) == 0 || strncmp(host, "10.", 3) == 0;
    char trouble[16];
    g_hello = !O.net_real && body_len && strstr(head, "/box HTTP/1.1\r\n") && asks_hello(body, body_len);
    if (g_hello) // --net-trouble is about what the user asked for
        snprintf(trouble, sizeof(trouble), "%s", O.hello_trouble ? O.hello_trouble : "");
    else
        next_trouble(trouble, sizeof(trouble));
    if ((O.net_local && !local) || !strcmp(trouble, "name"))
    {
        g_us += 7000000; // the lookup's tries; the screen stands still
        wifi_log("no name");
        return PLAT_NET_NO_NAME;
    }
    if (!strcmp(trouble, "refused") || !strcmp(trouble, "dead"))
    {
        if (trouble[0] == 'd')
            quiet(sink, ctx, 10000);
        wifi_log("no connection");
        return PLAT_NET_NO_CONNECTION;
    }
    if (g_hello)
        g_nhello++;
    else
        g_nreq++;
    if (O.net_real)
    {
        save_request("bin", head, body, body_len);
        return net_real(host, port, head, body, body_len, sink, ctx, idle_ms);
    }

    // open the request
    char op[120] = "", *text = NULL, *sealed_op = NULL, *kept = NULL;
    uint8_t *box = NULL, answer_key[32];
    size_t tl = 0;
    const char *e = strstr(head, " HTTP/1.1\r\n");
    bool sealed = e && e - head >= 4 && !strncmp(e - 4, "/box", 4);
    if (sealed)
    {
        save_request("bin", NULL, body, body_len);
        box = malloc(body_len + 1u);
        memcpy(box, body, body_len);
        if (!dm_seal_open_request(server_seed(), box, body_len, &sealed_op, &text, &tl, answer_key))
            sealed_op = NULL;
        else
        {
            // what others on the network must not be able to read
            if (tl > 8 && memmem(body, body_len, text, 8))
                die("request %d is not encrypted", g_nreq);
            char *plain = malloc(strlen(sealed_op) + tl + 2);
            size_t ol = (size_t)sprintf(plain, "%s\n", sealed_op);
            memcpy(plain + ol, text, tl);
            save_request("txt", head, plain, ol + tl);
            free(plain);
            kept = strndup(text, tl);
            snprintf(op, sizeof(op), "%s", sealed_op);
        }
    }
    else
    {
        save_request("txt", head, body, body_len);
        plain_op(head, op, sizeof(op));
    }
    free(box);
    wifi_log("%s%s%s", op, trouble[0] ? ": " : "", trouble);
    if (O.server_fail || !strcmp(trouble, "silent") || !strcmp(trouble, "closed"))
    {
        if (trouble[0] == 's')
            quiet(sink, ctx, idle_ms);
        free(kept);
        return PLAT_NET_NO_ANSWER;
    }

    // answer it
    uint8_t *data = NULL;
    size_t n = 0;
    int outer = strcmp(trouble, "busy") ? O.server_outer : 503;
    int st = outer ? outer : sealed && !sealed_op ? 421 : server_answer(op, sealed ? kept : NULL, &data, &n);
    free(kept);
    if (outer)
    {
        // a page of something on the way, as big as such pages are
        static const char page[] = "<!DOCTYPE html><html><head><title>Hello</title>";
        n = 8000;
        data = malloc(n);
        memset(data, '.', n);
        memcpy(data, page, sizeof(page) - 1);
    }
    const char *name = !strncmp(op, "get tools/", 10) ? op + 10 : !strncmp(op, "get update/", 11) ? op + 11 : "";
    bool cut = O.server_cut || (name[0] && !strcmp(name, O.tools_cut)) ||
               (O.fixes_cut && !strcmp(op, "get fixes.txt")) || !strcmp(trouble, "cut");
    if (n && ((name[0] && !strcmp(name, O.tools_bad)) || !strcmp(trouble, "bad")))
        data[n / 3] ^= 0x5A;
    if (sealed && data && !outer)
    {
        uint8_t nonce[24], *all = malloc(n + 64);
        memset(nonce, g_nreq, sizeof(nonce));
        if (O.server_forged)
            answer_key[0] ^= 1; // somebody else answers, without the server's secret
        n = dm_seal_answer(answer_key, nonce, st, data, n, all, n + 64);
        free(data);
        data = all;
        st = 200;
    }
    if (O.server_chunked && data)
    {
        uint8_t *all = in_chunks(data, n, &n);
        free(data);
        data = all;
    }
    char hdr[256];
    int hl = snprintf(hdr, sizeof(hdr), "HTTP/1.1 %d %s\r\nContent-Type: application/octet-stream\r\n", st,
                      st == 200 ? "OK" : "Other");
    if (O.server_chunked && data)
        hl += snprintf(hdr + hl, sizeof(hdr) - (size_t)hl, "Transfer-Encoding: chunked\r\n");
    else
        hl += snprintf(hdr + hl, sizeof(hdr) - (size_t)hl, "Content-Length: %zu\r\n", n);
    hl += snprintf(hdr + hl, sizeof(hdr) - (size_t)hl, "Connection: close\r\n\r\n");
    if (cut)
        n /= 2;
    size_t total = (size_t)hl + n;
    uint8_t *all = malloc(total);
    memcpy(all, hdr, (size_t)hl);
    if (n)
        memcpy(all + hl, data, n);
    free(data);
    // a few bytes first (the head arrives split), then 1460-byte packets at
    // the simulated speed; a quiet moment halfway lets the screen update
    long kbps = O.net_kbps > 0 ? O.net_kbps : 200;
    size_t pos = 0;
    int32_t got = 0;
    bool poked = false;
    while (pos < total)
    {
        size_t k = pos == 0 ? 7 : 1460;
        if (k > total - pos)
            k = total - pos;
        g_us += (uint64_t)k * 1000000u / ((uint64_t)kbps * 1024u);
        got += (int32_t)k;
        if (!sink(ctx, all + pos, (uint32_t)k))
            break;
        pos += k;
        if (!poked && pos > total / 2)
        {
            poked = true;
            if (!sink(ctx, NULL, 0))
                break;
        }
    }
    free(all);
    return got;
}
