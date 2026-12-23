// DS Medic - the checks of the memory card: its file system and its speed
// (src/core/storage/storage.c).
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// What the card is set up for: TWiLight Menu++ on the console's own SD card, or a flashcart's menu.
dm_target card_target(void)
{
#ifdef DM_EDITION_TWL
    return DM_TARGET_TWL;
#else
    return app_on_dsi_sd() ? DM_TARGET_TWL : DM_TARGET_PICO;
#endif
}

// The card's section, from what the last check and the fake card test found.
static void storage_lines(dm_section *s)
{
    sec_kv(s, ST_NONE, "Device", "%s", plat_root_name());
    dm_storage_report(A.stor, s, card_target());
    dm_capacity_report(&A.capacity, s);
    if (A.hw.a7.sd_cid_ok && app_on_dsi_sd())
    {
        sec_head(s, "Card identity");
        dm_sdcard_describe(&A.hw, s, A.privacy);
    }
    if (!A.stor->chk_ran)
        sec_note(s, "Tip: the Full Report (thorough) also walks every folder to find lost or cross-linked files.");
    junk_scan(s, A.stor->rc == DM_FAT_OK && A.stor->v.cluster_bytes ? A.stor->v.cluster_bytes : 32768);
}

void storage_again(void)
{
    if (!A.stor_done)
    {
        run_storage(false);
        return;
    }
    dm_section *s = sec_begin(SEC_STORAGE);
    storage_lines(s);
    sec_end(s);
}

bool run_storage(bool chkdsk)
{
    dm_section *s = sec_begin(SEC_STORAGE);
    const dm_blockdev *bd = plat_bd_card();
    if (!bd)
    {
        sec_fail(s, 40, "No SD card / flashcart storage found");
        sec_note(s, "DS Medic could not access the card it was started from.");
        sec_end(s);
        return true;
    }
    if (!A.stor)
        A.stor = calloc(1, sizeof(dm_storage));
    if (!A.stor)
    {
        sec_skip(s, "Not enough memory for the storage check");
        sec_unscored(s);
        sec_end(s);
        return true;
    }
    A.stor_done = false;
    memset(A.stor, 0, sizeof(*A.stor));
    dm_storage_opts o;
    memset(&o, 0, sizeof(o));
    o.count_free = true;
    o.compare_fats = true;
    o.chkdsk = chkdsk;
    o.cb = work_progress_cb;
    work_begin("Storage Check", plat_root_name());
    bool ok = dm_storage_analyze(A.stor, bd, &o);
    work_end();
    if (!ok)
    {
        sec_skip(s, "Cancelled");
        sec_unscored(s);
        sec_end(s);
        return false;
    }
    storage_lines(s);
    sec_end(s);
    A.stor_done = true;
    return true;
}

bool run_speed(void)
{
    dm_section *s = sec_begin(SEC_SPEED);
    if (!plat_root()[0])
    {
        sec_skip(s, "No writable storage available");
        sec_unscored(s);
        sec_end(s);
        return true;
    }
    char why[320];
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        sec_skip(s, "Not possible on this card");
        sec_note(s, "%s", why);
        sec_unscored(s);
        sec_end(s);
        return true;
    }
    char dir[DM_PATH_MAX], path[DM_PATH_MAX];
    snprintf(dir, sizeof(dir), "%sDSMedic", plat_root());
    mkdir(dir, 0777);
    snprintf(path, sizeof(path), "%s/speedtest.tmp", dir);
    uint32_t kb = A.hw.dsi_mode ? 4096 : 2048;
    work_begin("Storage Speed Test", "Writing, verifying and reading a temporary file...");
    dm_bench_run(path, kb, work_progress_cb, NULL, &A.bench);
    work_end();
    remove(path);
    if (A.bench.cancelled)
    {
        sec_skip(s, "Cancelled");
        sec_unscored(s);
        sec_end(s);
        return false;
    }
    sec_kv(s, ST_NONE, "Device", "%s", plat_root_name());
    dm_bench_report(&A.bench, s);
    sec_end(s);
    A.bench_done = true;
    return true;
}
