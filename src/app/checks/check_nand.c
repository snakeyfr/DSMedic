// DS Medic - the NAND check (DSi mode). It only reads the DSi's internal
// storage; what is right and wrong there is in src/core/nand/dsinand.c.
// SPDX-License-Identifier: MIT
#include "app.h"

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

bool run_nand(bool thorough)
{
    dm_section *h = sec_begin(SEC_NAND);
    if (!app_dsi())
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
        sec_end(h);
        return true;
    }
    const dm_blockdev *bd = plat_bd_nand();
    if (!bd)
    {
        sec_fail(h, "The NAND (eMMC) could not be opened");
        sec_note(h, "The internal storage did not answer. This can mean a failing eMMC.");
        sec_end(h);
        return true;
    }
    if (!A.nand)
        A.nand = calloc(1, sizeof(dm_nand));
    if (!A.nand)
    {
        sec_skip(h, "Not enough memory");
        sec_end(h);
        return true;
    }
    A.nand_done = false; // the result of an earlier check goes now, also when this one is stopped
    memset(A.nand, 0, sizeof(*A.nand));
    memset(A.nand_raw0, 0, sizeof(A.nand_raw0));
    plat_nand_raw(0, A.nand_raw0);
    dm_nand_opts o;
    memset(&o, 0, sizeof(o));
    o.verify_hashes = true;
    o.include_dsiware = thorough;
    o.run_chkdsk = thorough;
    o.compare_fats = true;
    o.cb = work_progress_cb;
    work_begin("NAND Health", "Reading the internal storage (read-only)...");
    bool ok = dm_nand_analyze(A.nand, bd, A.nand_raw0, &o);
    work_end();
    if (!ok)
    {
        const bool no_memory = A.nand->no_memory;
        sec_skip(h, no_memory ? "Not enough memory" : "Cancelled");
        sec_end(h);
        return no_memory; // false ends the other checks, too
    }
    dm_nand_report(A.nand, h, NULL, A.privacy);
    sec_head(h, "Safety");
    sec_note(h, "DS Medic only reads the NAND. Nothing was written.");
    sec_end(h);
    A.nand_done = true;
    nand_page();
    app_board_update();
    return true;
}
