// DS Medic - the Stress Test: runs the memory test, the Chip Test and reads of
// the firmware, the card and the NAND in turn, for as long as the user likes,
// and counts every error. For faults that come and go, or only show when the
// console is warm. It writes nothing.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "hash.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char k_title[] = "Stress Test";

typedef enum { LOAD_MEMORY, LOAD_CHIPS, LOAD_FIRMWARE, LOAD_CARD, LOAD_NAND, LOADS } load_id;

static const struct
{
    const char *name;
    ui_icon_id icon;
    const char *meaning; // of an error
} k_loads[LOADS] = {
    [LOAD_MEMORY] = { "Memory", ICO_MEMORY, "Memory: faulty RAM causes random crashes and glitches." },
    [LOAD_CHIPS] = { "Chips", ICO_CHIP, "Chips: run the Chip Test, it says which part gave a wrong answer." },
    [LOAD_FIRMWARE] = { "Firmware", ICO_FIRMWARE, "Firmware: its chip did not give back the same data each time." },
    [LOAD_CARD] = { "Memory card", ICO_SD, "Card: it did not give back the same data each time. Take it out, put it in "
                                           "again and repeat the test. If it stays like this, copy your files to a PC." },
    [LOAD_NAND] = { "NAND", ICO_NAND, "NAND: it did not give back the same data each time." },
};

// Pieces of a card or of the NAND. The first round keeps their checksums, and the others compare.
#define PIECES 48
#define PIECE_SECTORS 64
typedef struct
{
    uint32_t sector[PIECES], crc[PIECES];
    bool known;
} pieces;

static struct
{
    uint64_t start_us, end_us; // end_us 0: until the user stops it
    uint32_t rounds;
    struct
    {
        bool on;
        uint32_t runs, errors;
    } load[LOADS];
    load_id now;
    uint32_t firmware_crc;
    pieces card, nand;
    dm_battery battery_first, battery;
    const char *ended; // why it stopped by itself, NULL: time over, or the user
    uint32_t shown_s;
} T;

static uint32_t seconds(void)
{
    return (uint32_t)((dm_time_us() - T.start_us) / 1000000);
}

static uint32_t errors(void)
{
    uint32_t n = 0;
    for (int i = 0; i < LOADS; i++)
        n += T.load[i].errors;
    return n;
}

// ---------------------------------------------------------------------------
// the top screen

static void load_row(load_id i, int y)
{
    char t[40];
    const bool now = T.now == i;
    const uint32_t bad = T.load[i].errors;
    if (now)
        ui_round(SCR_TOP, 14, y - 1, SCR_W - 28, 16, 5, C_SEL);
    ui_icon(SCR_TOP, k_loads[i].icon, UI_SMALL, 20, y + 1, now ? C_ACC_L : C_DIMMER);
    ui_text(SCR_TOP, now ? &font_bold : &font_text, 37, y, now ? C_ON_SEL : C_TEXT, k_loads[i].name);
    if (bad)
        phrase(t, sizeof(t), "%lu {1?error|errors}", (unsigned long)bad);
    else
        phrase(t, sizeof(t), "%lu {1?time|times}", (unsigned long)T.load[i].runs);
    ui_text_right(SCR_TOP, &font_text, SCR_W - 20, y, bad ? C_FAIL : now ? C_ON_SEL : C_DIM, t);
}

static void top_draw(void)
{
    const uint32_t s = seconds();
    if (s == T.shown_s)
        return;
    T.shown_s = s;
    char t[40];
    top_page(k_title);
    ui_card(SCR_TOP, 8, 26, SCR_W - 16, 68);
    snprintf(t, sizeof(t), "%lu:%02lu:%02lu", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60),
             (unsigned long)(s % 60));
    ui_text_center(SCR_TOP, &font_huge, SCR_W / 2, 32, C_TEXT, t);
    const uint32_t bad = errors();
    if (bad)
        phrase(t, sizeof(t), "Round %lu, %lu {2?error|errors} so far", (unsigned long)(T.rounds + 1), (unsigned long)bad);
    else
        phrase(t, sizeof(t), "Round %lu, no errors so far", (unsigned long)(T.rounds + 1));
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 72, bad ? C_FAIL : C_PASS, t);
    ui_card(SCR_TOP, 8, 100, SCR_W - 16, 88);
    int y = 104;
    for (int i = 0; i < LOADS; i++)
        if (T.load[i].on)
        {
            load_row((load_id)i, y);
            y += 16;
        }
}

// ---------------------------------------------------------------------------
// what it does. Each returns false when the user stopped it.

static void memory_told(void *ctx, const char *name, const dm_memtest_result *r)
{
    (void)ctx;
    (void)name;
    if (r)
        T.load[LOAD_MEMORY].errors += r->errors;
}

static bool load_memory(void)
{
    return memory_ask(true, memory_told, NULL);
}

static bool load_chips(void)
{
    dm_chip_results r;
    if (!chips_ask(&r))
        return false;
    T.load[LOAD_CHIPS].errors += (uint32_t)dm_chip_errors(&r);
    return true;
}

static bool load_firmware(void)
{
    enum { PIECE = 8192 };
    static uint8_t buf[PIECE];
    uint32_t crc = 0;
    for (uint32_t at = 0; at < A.fw_size; at += PIECE)
    {
        if (!work_tick((int)(at * 100 / A.fw_size), "Reading the firmware..."))
            return false;
        if (!plat_firmware_read(at, buf, PIECE))
            T.load[LOAD_FIRMWARE].errors++;
        crc = dm_crc32_update(crc, buf, PIECE);
    }
    if (T.load[LOAD_FIRMWARE].runs == 0)
        T.firmware_crc = crc;
    T.load[LOAD_FIRMWARE].errors += crc != T.firmware_crc;
    return true;
}

typedef bool (*piece_reader)(uint32_t sector, uint32_t count, void *buf);

static bool card_reader(uint32_t sector, uint32_t count, void *buf)
{
    return dm_bd_read(plat_bd_card(), sector, count, buf);
}

// Every piece, in another order in each round.
static bool load_pieces(load_id id, pieces *p, uint32_t sectors, piece_reader read, const char *what)
{
    uint8_t *buf = malloc(PIECE_SECTORS * 512);
    if (!buf)
        return true;
    bool go = true;
    for (uint32_t i = 0; i < PIECES && go; i++)
    {
        const uint32_t k = (i * 17 + T.rounds) % PIECES; // 17 and 48 have no factor in common: each comes once
        if (!p->known)
            p->sector[k] = sectors / PIECES * k;
        const bool ok = read(p->sector[k], PIECE_SECTORS, buf);
        const uint32_t crc = ok ? dm_crc32(buf, PIECE_SECTORS * 512) : 0;
        if (!p->known)
            p->crc[k] = crc;
        T.load[id].errors += !ok || crc != p->crc[k];
        go = work_tick((int)(i * 100 / PIECES), what);
    }
    p->known |= go;
    free(buf);
    return go;
}

static bool load_card(void)
{
    return load_pieces(LOAD_CARD, &T.card, plat_bd_card()->num_sectors, card_reader, "Reading the card...");
}

static bool load_nand(void)
{
    return load_pieces(LOAD_NAND, &T.nand, A.hw.nand_sectors, plat_nand_raw_read, "Reading the NAND...");
}

// ---------------------------------------------------------------------------

static bool time_over(void)
{
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &T.battery);
    if (T.battery.bars >= 0 && T.battery.bars <= 1 && !T.battery.charging)
        T.ended = "It stopped by itself, because the battery is nearly empty.";
    return T.ended || (T.end_us && dm_time_us() >= T.end_us);
}

// Until the time is over or the user has had enough.
static void run(void)
{
    static bool (*const k_run[LOADS])(void) = {
        [LOAD_MEMORY] = load_memory, [LOAD_CHIPS] = load_chips, [LOAD_FIRMWARE] = load_firmware,
        [LOAD_CARD] = load_card,     [LOAD_NAND] = load_nand,
    };
    plat_sleep_allowed(false);
    top_draw();
    work_begin_part(k_title, "Testing main RAM...", "Stop", top_draw);
    for (bool go = true; go;)
    {
        for (int i = 0; i < LOADS && go; i++)
        {
            if (!T.load[i].on)
                continue;
            T.now = (load_id)i;
            T.shown_s = UINT32_MAX;
            go = k_run[i]();
            T.load[i].runs += go;
            go = go && !time_over();
        }
        T.rounds += go;
    }
    work_end();
    plat_sleep_allowed(true);
}

static void report(dm_section *s)
{
    const uint32_t took = seconds();
    char t[40];
    phrase(t, sizeof(t), "%lu:%02lu:%02lu", (unsigned long)(took / 3600), (unsigned long)(took / 60 % 60),
           (unsigned long)(took % 60));
    sec_kv(s, ST_NONE, "Time", "%s", t);
    sec_kv(s, ST_NONE, "Full rounds", "%lu", (unsigned long)T.rounds);
    for (int i = 0; i < LOADS; i++)
    {
        const unsigned long runs = T.load[i].runs, bad = T.load[i].errors;
        if (bad)
        {
            sec_kv(s, i == LOAD_CHIPS ? ST_WARN : ST_FAIL, k_loads[i].name, "%lu {1?error|errors}", bad);
            sec_note(s, "%s", k_loads[i].meaning);
        }
        else if (runs)
            sec_kv(s, ST_PASS, k_loads[i].name, "%lu {1?time|times}, no error", runs);
    }
    if (T.ended)
        sec_note(s, "%s", T.ended);
}

static uint32_t minutes_wanted(void) // UINT32_MAX: none
{
    static const uint32_t k_minutes[] = { 10, 60, 0 };
    static const menu_item k_items[] = {
        { .label = "10 minutes", .desc = "Long enough for several rounds.", .icon = ICO_CLOCK, .sec = -1 },
        { .label = "1 hour", .desc = "The console gets warm, as in a long game. Connect the charger.",
          .icon = ICO_CLOCK, .sec = -1 },
        { .label = "Until I stop it", .desc = "For a fault that comes once a day. Connect the charger.",
          .icon = ICO_LOOP, .sec = -1 },
    };
    static int sel;
    const int i = menu_pick(k_title, k_items, DM_ARRAY_LEN(k_items), &sel, NULL);
    return i < 0 ? UINT32_MAX : k_minutes[i];
}

bool test_stress(bool deep)
{
    (void)deep;
    const uint32_t minutes = minutes_wanted();
    if (minutes == UINT32_MAX)
        return false;
    memset(&T, 0, sizeof(T));
    T.shown_s = UINT32_MAX;
    T.load[LOAD_MEMORY].on = T.load[LOAD_CHIPS].on = true;
    T.load[LOAD_FIRMWARE].on = A.fw_read_ok && A.fw_size;
    T.load[LOAD_CARD].on = plat_bd_card() && plat_bd_card()->num_sectors > PIECES * PIECE_SECTORS;
    T.load[LOAD_NAND].on = A.hw.nand_ok && A.hw.nand_sectors > PIECES * PIECE_SECTORS;
    T.start_us = dm_time_us();
    T.end_us = minutes ? T.start_us + minutes * 60000000ull : 0;
    run();
    dm_section *s = sec_begin(SEC_STRESS);
    if (T.load[LOAD_MEMORY].runs || errors())
        report(s);
    else
        sec_skip(s, "Stopped before the first part was over");
    sec_end(s);
    return true;
}
