// DS Medic - the second part of NAND Health: reads every block of the DSi's
// NAND, with a map of them on the top screen. What counts as a bad block, and
// what a DSi never tells about them, is in src/core/nand/nandblocks.h.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The map: one square of the screen for each block.
#define SQUARE 4 // pixels, one of them is the gap
#define COLUMNS (SCR_W / SQUARE)
#define MAP_Y 50

static uint32_t g_colored; // so many blocks have their colour

static uint16_t color_of(dm_block_state st)
{
    switch (st)
    {
    case DM_BLOCK_GOOD:
        return C_PASS;
    case DM_BLOCK_SECOND_TRY:
        return C_WARN;
    case DM_BLOCK_BAD:
        return C_FAIL;
    default:
        return C_LINE;
    }
}

static void square(uint32_t i, dm_block_state st)
{
    ui_rect(SCR_TOP, (int)(i % COLUMNS) * SQUARE, MAP_Y + (int)(i / COLUMNS) * SQUARE, SQUARE - 1, SQUARE - 1,
            color_of(st));
}

static void map_head(void)
{
    top_page("Map of the NAND's blocks");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 28, C_DIM, "One square is one block of 128 KB");
}

static bool show(void *ctx, int pct, const char *what)
{
    (void)what;
    const dm_blocks *b = ctx;
    if (!b->done)
        for (uint32_t i = 0; i < b->total; i++)
            square(i, DM_BLOCK_UNREAD);
    for (; g_colored < b->done; g_colored++)
        square(g_colored, b->state[g_colored]);
    char t[64];
    phrase(t, sizeof(t), "Reading every block. Bad ones so far: %lu", (unsigned long)b->bad);
    return work_tick(pct, t);
}

void run_blocks(void)
{
    if (!A.blocks)
        A.blocks = malloc(sizeof(*A.blocks));
    if (!A.blocks)
        return;
    g_colored = 0;
    map_head();
    work_begin_part("NAND Health", "Reading every block...", "Skip", NULL);
    dm_blocks_read(A.blocks, A.nand, plat_nand_chip_read, show, A.blocks);
    plat_snapshot("blocks");
    for (int i = 0; i < 30; i++) // the finished map stays for half a second
        plat_frame();
    work_end();
}

// ---------------------------------------------------------------------------
// the map once more, from the results

static void legend(int y, dm_block_state st, const char *what, uint32_t n)
{
    char t[16];
    snprintf(t, sizeof(t), "%lu", (unsigned long)n);
    ui_round(SCR_BOT, 20, y + 3, 10, 10, 2, color_of(st));
    ui_text(SCR_BOT, &font_text, 38, y, C_TEXT, what);
    ui_text_right(SCR_BOT, &font_bold, SCR_W - 20, y, C_TEXT, t);
}

static bool map_screen(int page)
{
    static const page_button k_back[] = { BACK_BUTTON };
    const dm_blocks *b = A.blocks;
    (void)page;
    map_head();
    for (uint32_t i = 0; i < b->total; i++)
        square(i, b->state[i]);
    bot_page();
    ui_card(SCR_BOT, 8, 30, SCR_W - 16, 104);
    legend(40, DM_BLOCK_GOOD, "Good", b->done - b->bad - b->second_try);
    legend(63, DM_BLOCK_SECOND_TRY, "Good at the second try", b->second_try);
    legend(86, DM_BLOCK_BAD, "Bad", b->bad);
    legend(109, DM_BLOCK_UNREAD, "Not read", b->total - b->done);
    buttons_draw(k_back, 1);
    plat_snapshot("block map");
    do
        plat_frame();
    while (!(plat_in()->down & (K_A | K_Y)) && !buttons_input(k_back, 1) && !plat_quit_requested());
    wait_release();
    return true; // draw the result again
}

static const char *map_label(void)
{
    return A.blocks && A.blocks->total ? "Map" : NULL;
}

const view_extra blocks_button = { map_label, map_screen };
