// DS Medic - Repair Mode: repairs of a file system, on the NAND or on the card.
//
// EXPERIMENTAL. repair() is the whole way:
//   open_journal()     the undo journal, before anything is planned
//   plan()             on a fresh read: src/core/repair/fix_*.c says which sectors change
//   ask()              one page with the risk and what will happen
//   write_and_check()  src/core/repair/repair.c writes; a check that fails puts everything back
//   tell()             what came of it, on the screen and in the log
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "fatfix.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct
{
    const dm_blockdev *rw, *ro;
    uint32_t device;
    uint32_t part_lba, part_sectors;
    uint32_t fp;
} fix_target;

typedef struct
{
    int src;
    uint32_t nsec, src_err, freed;
    bool creates;
} fix_plan_info;

static bool g_cancelled;

static bool plan_cb(void *ctx, int pct, const char *what)
{
    (void)ctx;
    if (!work_tick(pct, what))
        g_cancelled = true;
    return !g_cancelled;
}

static bool fix_target_get(const fix_item *it, fix_target *t, char *why, size_t wl)
{
    memset(t, 0, sizeof(*t));
    const dm_fat *pv;
    if (fix_is_nand(it->kind))
    {
        if (!A.nand)
            return false;
        t->rw = app_dsi() ? plat_bd_nand_rw() : NULL;
        t->ro = app_dsi() ? plat_bd_nand() : NULL;
        t->device = DM_DEV_NAND;
        pv = it->kind == FIX_NAND_PHOTO_FATSYNC ? &A.nand->photo : &A.nand->main;
    }
    else
    {
        if (!A.stor)
            return false;
        if (app_cannot(DM_NEED_WRITE, why, wl))
            return false;
        t->rw = plat_bd_card_rw();
        t->ro = plat_bd_card();
        t->device = DM_DEV_CARD;
        pv = &A.stor->v;
    }
    t->part_lba = pv->part_lba;
    t->part_sectors = pv->part_sectors;
    if (!t->rw || !t->ro)
    {
        phrase(why, wl, "The %s cannot be written from here.", t->device == DM_DEV_NAND ? "NAND" : "card");
        return false;
    }
    t->fp = repair_fingerprint(t->device);
    if (!t->fp)
    {
        phrase(why, wl, "The %s could not be identified.", t->device == DM_DEV_NAND ? "NAND" : "card");
        return false;
    }
    return true;
}

static bool fix_plan(const fix_item *it, dm_fat *v, dm_changeset *cs, fix_plan_info *pi, char *why, size_t wl)
{
    switch (it->kind)
    {
    case FIX_NAND_FATSYNC:
    case FIX_NAND_PHOTO_FATSYNC:
    case FIX_CARD_FATSYNC:
        return dm_fix_plan_fat_sync(v, cs, &pi->src, &pi->nsec, &pi->src_err, plan_cb, NULL, why, wl);
    case FIX_CARD_DIRTY:
        return dm_fix_plan_dirty(v, cs, plan_cb, NULL, why, wl);
    case FIX_CARD_FSINFO:
        return dm_fix_plan_fsinfo(v, cs, why, wl);
    case FIX_CARD_BACKUPBOOT:
        return dm_fix_plan_backup_boot(v, cs, why, wl);
    case FIX_CARD_LOST:
        return dm_fix_plan_lost(v, cs, &pi->freed, plan_cb, NULL, why, wl);
    case FIX_NAND_TWIN:
        return dm_fix_plan_twin(v, cs, it->path, it->twin, &pi->creates, why, wl);
    default:
        phrase(why, wl, "Not a file system repair.");
        return false;
    }
}

// The problem is gone, judged from the volume as it is now.
static bool fix_check(const fix_item *it, dm_fat *v, const fix_plan_info *pi, char *why, size_t wl)
{
    switch (it->kind)
    {
    case FIX_NAND_FATSYNC:
    case FIX_NAND_PHOTO_FATSYNC:
    case FIX_CARD_FATSYNC:
        return dm_fix_check_fat_sync(v, pi->src_err, why, wl);
    case FIX_CARD_DIRTY:
        return dm_fix_check_dirty(v, why, wl);
    case FIX_CARD_FSINFO:
        return dm_fix_check_fsinfo(v, why, wl);
    case FIX_CARD_BACKUPBOOT:
        return dm_fix_check_backup_boot(v, why, wl);
    case FIX_CARD_LOST:
        return dm_fix_check_lost(v, why, wl);
    case FIX_NAND_TWIN:
        return dm_fix_check_twin(v, it->path, it->twin, why, wl);
    default:
        return false;
    }
}

// Puts back the data recorded in the journal (after a failed check, or to
// retry a rollback that could not finish).
static dm_tx_result undo_now(const fix_target *t, dm_tx_report *r)
{
    bool card = t->device == DM_DEV_CARD;
    if (card)
        plat_card_prepare();
    const dm_jstore *js = repair_journal(false);
    if (js)
        repair_journal_settle();
    dm_tx_result res;
    if (js)
        res = dm_tx_undo(t->rw, js, t->fp, work_progress_cb, NULL, r);
    else
    {
        memset(r, 0, sizeof(*r));
        dm_strlcpy(r->error, "The undo journal could not be opened.", sizeof(r->error));
        res = DM_TX_ABORTED;
    }
    repair_journal_close();
    if (card)
        plat_card_sync();
    return res;
}

void fix_look_again(const fix_item *it)
{
    if (fix_is_nand(it->kind))
        run_nand(false);
    else if (fix_is_card(it->kind))
    {
        bool chk = A.stor && A.stor->chk_ran;
        run_storage(chk);
    }
    else if (it->kind == FIX_FW_USERCOPY)
        run_firmware();
    else if (it->kind == FIX_CLOCK)
        run_clock();
}

static void damaged_help(const fix_target *t, char *out, size_t len)
{
    if (t->device == DM_DEV_NAND)
        phrase(out, len,
               "The undo data is kept on the SD card and DS Medic tries again at every start. Keep the console "
               "on. If it stops starting, restore your NAND backup.");
    else
        phrase(out, len,
               "The undo data is kept and DS Medic tries again at every start. Copy your files to a PC and check "
               "the card there.");
}

// Offers to retry putting the original data back until it works or the user stops.
static void retry_undo(const fix_item *it, const fix_target *t)
{
    for (;;)
    {
        if (!ask_yes_no("Repair failed", "Some of the original data could not be put back yet.\n\nTry again now?",
                        "Try again", "Later"))
            return;
        dm_tx_report r;
        plat_critical(true);
        work_begin_repair("Undoing the repair", "Putting the original data back...");
        dm_tx_result res = undo_now(t, &r);
        work_end();
        bool back = res == DM_TX_ROLLED_BACK || res == DM_TX_NOCHANGE;
        if (back)
            repair_log(ST_PASS, "%s: original data put back on a later try", it->title);
        else
            repair_log(ST_FAIL, "%s: putting the data back failed again (%s)", it->title, r.error);
        plat_critical(false);
        if (back)
        {
            result_box(ST_WARN, "Put back",
                        "Everything is back how it was before the repair (read back and checked).\n\nNothing is "
                        "worse than before.");
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// one repair

typedef struct
{
    const fix_item *it;
    fix_target t;
    bool nand;
    const dm_jstore *js;
    dm_fat *v;
    dm_changeset cs; // the sectors that change
    fix_plan_info pi;
    dm_tx_result res; // of writing them
    dm_tx_report r;
    bool verified;        // the check afterwards passed
    char check_why[200];  // or why not,
    dm_tx_result undo;    // and what came of putting everything back
    dm_tx_report undone;
} fat_job;

// The undo journal first: creating it changes the card, so it has to be there before the repair is planned.
static bool open_journal(fat_job *j)
{
    j->js = repair_journal(true);
    dm_jinfo ji;
    if (j->js && dm_journal_info(j->js, &ji) && dm_jstate_pending(ji.state))
    {
        repair_journal_close();
        if (!repair_resume(false))
            return false;
        j->js = repair_journal(true);
    }
    if (!j->js)
    {
        fix_refused(j->it, "The undo journal (DSMedic/undo.jnl, about 1 MB) could not be created on the card.");
        return false;
    }
    if ((!j->nand && !plat_card_prepare()) || !repair_journal_settle())
    {
        fix_refused(j->it, "The card's file system driver could not be prepared for the repair.");
        return false;
    }
    return true;
}

// Plans the repair on a fresh read of the volume.
static bool plan(fat_job *j)
{
    char why[320] = "";
    bool planned = false, already = false;
    g_cancelled = false;
    dm_cs_init(&j->cs, j->t.rw);
    j->v = calloc(1, sizeof(dm_fat));
    if (!j->v)
        dm_strlcpy(why, "Out of memory.", sizeof(why));
    else
    {
        work_begin("Repair Mode", "Planning the repair (nothing is written yet)...");
        if (dm_fat_mount(j->v, j->t.rw, j->t.part_lba, j->t.part_sectors) != DM_FAT_OK)
            dm_strlcpy(why, "The file system could not be opened.", sizeof(why));
        else
        {
            planned = fix_plan(j->it, j->v, &j->cs, &j->pi, why, sizeof(why));
            if (!planned && !g_cancelled)
            {
                fix_plan_info any = j->pi;
                any.src_err = 0xFFFFFFFFu;
                work_tick(-1, "Checking whether the problem is still there...");
                already = fix_check(j->it, j->v, &any, NULL, 0);
            }
        }
        work_end();
    }
    if (planned)
        return true;
    if (g_cancelled)
        msg_box("Repair cancelled", "Nothing was changed.");
    else if (already)
    {
        repair_journal_close();
        repair_log(ST_PASS, "%s: already fine, nothing needed changing", j->it->title);
        fix_list_done(j->it, "The problem was already gone when DS Medic looked again, so nothing was changed.");
        result_box(ST_PASS, "Already fine",
                   "The problem is no longer there (it may have been fixed by the card's file system driver). "
                   "Nothing was changed.");
        fix_look_again(j->it);
    }
    else
        fix_refused(j->it, why);
    return false;
}

// The one question before anything is written.
static bool ask(fat_job *j)
{
    char risk[420], text[420];
    const unsigned long sectors = dm_cs_changes(&j->cs);
    if (j->nand)
    {
        phrase(risk, sizeof(risk),
               "Not tested on a real DSi yet. This writes %lu {1?sector|sectors} of the NAND, the DSi's internal storage. If "
               "it goes wrong, the DSi may not start until a NAND backup is restored.\n\nDS Medic saves what is there now "
               "and puts it back when the repair fails, but cannot promise that.",
               sectors);
        const char *backup = nand_backup_checked();
        phrase(text, sizeof(text), "Checked backup: %-s\n\n%s\n\nKeep the DSi on until it is done.",
               backup ? backup : "?", bootguard_words());
    }
    else
    {
        dm_strlcpy(risk,
                   "So far, this repair has only been tested on simulated cards and in an emulator. It changes the card's "
                   "file system directly.\n\nDS Medic saves undo data first and puts everything back when a repair fails. "
                   "Still, copy anything important to a PC first.",
                   sizeof(risk));
        phrase(text, sizeof(text),
               "%s\n\n%lu {2?sector|sectors} of the card will be changed.\n\nKeep the console on until it says it is done.",
               j->it->title, sectors);
    }
    if (app_warning(j->nand, "Start the repair?", risk, text, "Repair"))
        return true;
    msg_box("Repair cancelled", "Nothing was changed.");
    return false;
}

static void write_and_check(fat_job *j)
{
    dm_tx_opts o;
    memset(&o, 0, sizeof(o));
    o.js = j->js;
    o.device = j->t.device;
    o.fingerprint = j->t.fp;
    o.time = (uint32_t)plat_unix_time();
    o.title = j->it->title;
    o.min_sector = j->t.part_lba + 1; // never the partition's boot sector
    o.max_sector = j->t.part_lba + j->t.part_sectors;
    o.cb = work_progress_cb;
    work_begin_repair("Repairing", "Saving undo data...");
    j->res = dm_tx_apply(&j->cs, &o, &j->r);
    repair_journal_close();
    if (!j->nand)
        plat_card_sync(); // the card's driver must re-read what was changed

    // Check the result on a fresh read; undo if the check fails.
    j->undo = DM_TX_NOCHANGE;
    if (j->res == DM_TX_OK)
    {
        work_tick(-1, "Checking the repaired file system...");
        memset(j->v, 0, sizeof(*j->v));
        if (dm_fat_mount(j->v, j->t.ro, j->t.part_lba, j->t.part_sectors) != DM_FAT_OK)
            dm_strlcpy(j->check_why, "the file system could not be opened after the repair", sizeof(j->check_why));
        else
            j->verified = fix_check(j->it, j->v, &j->pi, j->check_why, sizeof(j->check_why));
        if (j->verified && plat_sim_fault("post-check"))
        {
            j->verified = false;
            dm_strlcpy(j->check_why, "a test fault made the check fail", sizeof(j->check_why));
        }
        if (!j->verified)
        {
            work_tick(-1, "The check failed: putting the original data back...");
            j->undo = undo_now(&j->t, &j->undone);
        }
    }
    work_end();
}

static bool put_back(const fat_job *j)
{
    return j->undo == DM_TX_ROLLED_BACK || j->undo == DM_TX_NOCHANGE;
}

// What came of it, for the log.
static void record(const fat_job *j)
{
    const char *title = j->it->title;
    if (j->res == DM_TX_OK && j->verified)
        repair_log(ST_PASS, "%s: repaired and verified (%lu {2?sector|sectors} changed)", title, (unsigned long)j->r.written);
    else if (j->res == DM_TX_OK && put_back(j))
        repair_log(ST_WARN, "%s: check after the repair failed (%s); everything put back", title, j->check_why);
    else if (j->res == DM_TX_OK)
        repair_log(ST_FAIL, "%s: check failed (%s) and the undo failed (%s)", title, j->check_why, j->undone.error);
    else if (j->res == DM_TX_ROLLED_BACK)
        repair_log(ST_WARN, "%s: write failed (%s); everything put back", title, j->r.error);
    else if (j->res == DM_TX_NOCHANGE)
        repair_log(ST_PASS, "%s: the device already held the repaired data", title);
    else if (j->res == DM_TX_DAMAGED)
        repair_log(ST_FAIL, "%s: write failed (%s) and the rollback was incomplete", title, j->r.error);
}

static void tell_written(fat_job *j)
{
    const fix_item *it = j->it;
    char text[560], help[200];
    if (j->verified)
    {
        phrase(text, sizeof(text),
               "%s\n\n%lu {2?sector was|sectors were} changed, read back and checked, and the file system was checked again "
               "afterwards.\n\nA record was added to DSMedic/repair_log.txt.",
               it->title, (unsigned long)j->r.written);
        char done[200];
        phrase(done, sizeof(done), "Repaired and verified: %lu {1?sector|sectors} changed.", (unsigned long)j->r.written);
        fix_list_done(it, done);
        result_box(ST_PASS, "Repaired", text);
        fix_look_again(it);
    }
    else if (put_back(j))
    {
        phrase(text, sizeof(text),
               "The repair was written, but the check afterwards found a problem (%s).\n\nSo DS Medic put everything "
               "back how it was: %lu {2?sector|sectors}, read back and checked. Nothing is worse than before.",
               j->check_why, (unsigned long)j->undone.restored);
        result_box(ST_WARN, "Repair undone", text);
    }
    else
    {
        damaged_help(&j->t, help, sizeof(help));
        phrase(text, sizeof(text),
               "The check after the repair failed (%s), and putting the original data back failed too (%s).\n\n%s",
               j->check_why, j->undone.error, help);
        result_box(ST_FAIL, "Repair failed", text);
        retry_undo(it, &j->t);
    }
}

static void tell(fat_job *j)
{
    const fix_item *it = j->it;
    const dm_tx_report *r = &j->r;
    char text[560], help[200];
    switch (j->res)
    {
    case DM_TX_OK:
        tell_written(j);
        break;
    case DM_TX_ROLLED_BACK:
        phrase(text, sizeof(text),
               "Writing failed: %s\n\nDS Medic put every changed sector back how it was and read them back to "
               "check (%lu {2?sector|sectors}). Nothing is worse than before.%s",
               r->error, (unsigned long)r->restored,
               j->nand ? "\n\nThe NAND may be failing: keep your NAND backup safe." : "");
        result_box(ST_WARN, "Failed - put back", text);
        break;
    case DM_TX_NOCHANGE:
        fix_list_done(it, "Nothing needed changing.");
        result_box(ST_PASS, "Nothing to change",
                   "The device already holds the repaired data. Nothing was changed.");
        fix_look_again(it);
        break;
    case DM_TX_DAMAGED:
        damaged_help(&j->t, help, sizeof(help));
        phrase(text, sizeof(text), "Writing failed (%s) and %lu {2?sector|sectors} could not be put back.\n\n%s", r->error,
               (unsigned long)(r->written + 1 > r->restored ? r->written + 1 - r->restored : 0), help);
        result_box(ST_FAIL, "Repair failed", text);
        retry_undo(it, &j->t);
        break;
    case DM_TX_ABORTED:
    default:
        fix_refused(it, r->error);
        break;
    }
}

static void repair(const fix_item *it)
{
    char why[320] = "";
    fat_job *j = calloc(1, sizeof(*j));
    if (!j)
        dm_strlcpy(why, "Out of memory.", sizeof(why));
    if (!j || !fix_target_get(it, &j->t, why, sizeof(why)))
    {
        free(j);
        fix_refused(it, why);
        return;
    }
    j->it = it;
    j->nand = j->t.device == DM_DEV_NAND;
    if (open_journal(j))
    {
        // the battery once more: the user may have read the page for a while, or taken the charger off
        bool go = plan(j) && ask(j) && (!j->nand || (nand_power_ok() && bootguard_begin()));
        if (go)
        {
            plat_critical(true);
            write_and_check(j);
            record(j);
            if (!repair_pending()) // else DS Medic has to start again to put the data back
                bootguard_end();
            plat_critical(false);
        }
        dm_cs_free(&j->cs);
        free(j->v);
        j->v = NULL;
        repair_journal_close();
        if (go)
        {
            tell(j);
            if (!repair_pending())
                bootguard_end(); // when "Try again" put the data back
            bootguard_tell();
        }
    }
    repair_journal_close();
    free(j);
}

void fix_run_nand(const fix_item *it)
{
    if (nand_tools_on() && nand_guard())
        repair(it);
}

void fix_run_card(const fix_item *it)
{
    if (fix_power_ok())
        repair(it);
}
