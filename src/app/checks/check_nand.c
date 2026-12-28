// DS Medic - NAND Health (DSi mode): checks the files on the DSi's internal
// storage, then its blocks (check_blocks.c). It only reads. What is right and
// wrong there is in src/core/nand.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdlib.h>
#include <string.h>

// The NAND page of System Info, from the last check.
void nand_page(void)
{
    dm_section *info = &A.info[INFO_NAND];
    sec_clear(info);
    info_name(INFO_NAND); // titled for a report saved before System Info is opened
    dm_nand_report(A.nand, NULL, info, A.privacy);
    sec_finish(info);
}

// Why there is nothing to check, for a console or a start without access to the NAND.
static void nand_none(dm_section *h)
{
    if (A.con.dsi_family && DM_DS_ONLY)
        sec_skip(h, "The Flashcart build does not check the NAND");
    else if (A.con.dsi_family)
    {
        sec_skip(h, "NAND access needs DSi mode");
        sec_note(h, "This console is a DSi/3DS running DS Medic in DS mode. Launch it from TWiLight Menu++ "
                    "or Unlaunch in DSi mode to check the NAND.");
    }
    else
        sec_info(h, "%s has no NAND chip to check", A.con.short_name);
}

// The partitions and their files. false: stopped, or no memory (A.nand->no_memory).
static bool nand_files(const dm_blockdev *bd, bool thorough)
{
    A.nand_done = false; // the result of an earlier check goes now, also when this one is stopped
    memset(A.nand, 0, sizeof(*A.nand));
    memset(A.nand_raw0, 0, sizeof(A.nand_raw0));
    plat_nand_raw(0, A.nand_raw0);
    const dm_nand_opts o = {
        .verify_hashes = true,
        .include_dsiware = thorough,
        .run_chkdsk = thorough,
        .compare_fats = true,
        .cb = work_progress_cb,
    };
    work_begin("NAND Health", "Reading the internal storage (read-only)...");
    bool ok = dm_nand_analyze(A.nand, bd, A.nand_raw0, &o);
    work_end();
    return ok;
}

// The health and the number of bad blocks, unless something else is wrong too.
static void summary(dm_section *h)
{
    const dm_blocks *b = A.blocks;
    const int health = b ? dm_blocks_health(b) : -1;
    if (health < 0 || h->lost || h->n_fail)
        return;
    const int from_blocks = dm_blocks_status(b) == ST_WARN ? 1 : 0;
    if (h->n_warn == from_blocks)
        phrase(h->summary, sizeof(h->summary), "Health %d%%, %lu bad {2?block|blocks}", health, (unsigned long)b->bad);
}

// blocks: look for bad blocks too. If not, what is known of them stays.
static bool nand_check(bool thorough, bool blocks)
{
    dm_section *h = sec_begin(SEC_NAND);
    const dm_blockdev *bd = app_dsi() ? plat_bd_nand() : NULL;
    if (bd && !A.nand)
        A.nand = calloc(1, sizeof(dm_nand));
    if (blocks && A.blocks)
        memset(A.blocks, 0, sizeof(*A.blocks)); // an earlier result
    bool go_on = true; // with the other checks
    if (!app_dsi())
        nand_none(h);
    else if (!bd)
    {
        sec_fail(h, "The NAND (eMMC) could not be opened");
        sec_note(h, "The internal storage did not answer. This can mean a failing eMMC.");
    }
    else if (!A.nand)
        sec_skip(h, "Not enough memory");
    else if (!nand_files(bd, thorough))
    {
        go_on = A.nand->no_memory;
        sec_skip(h, go_on ? "Not enough memory" : "Cancelled");
    }
    else
    {
        A.nand_done = true;
        if (blocks && !A.nand->is_3ds)
            run_blocks();
        if (!A.nand->is_3ds)
            dm_blocks_report(A.blocks, h);
        dm_nand_report(A.nand, h, NULL, A.privacy);
        sec_head(h, "Safety");
        sec_note(h, "DS Medic only reads the NAND. Nothing was written.");
        summary(h);
    }
    sec_end(h);
    if (A.nand_done)
    {
        nand_page();
        app_board_update();
    }
    return go_on;
}

bool run_nand(bool thorough)
{
    return nand_check(thorough, true);
}

void run_nand_after_repair(void)
{
    // What was written may have made a bad block readable again: the chip takes a spare one for it.
    nand_check(false, !A.blocks || A.blocks->bad);
}
