// DS Medic - Repair Mode: the damaged copy of the settings in the firmware.
//
// EXPERIMENTAL. The firmware chip keeps the user's settings twice. When the
// checksum of one copy is wrong, this writes the good copy over it: one block
// of 256 bytes. The other copy and the firmware's code are never written.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "lang.h"

#include <stdlib.h>
#include <string.h>

static const char k_risk[] =
    "Not tested on a real console yet. This writes to the firmware chip. If the power fails at the wrong moment, the "
    "settings can be lost and, rarely, the console may not start.\n\nOnly the damaged settings copy is written, never the "
    "firmware's code. A backup was saved first.";

typedef struct
{
    const fix_item *it;
    uint8_t *img; // the whole firmware
    uint32_t size;
    dm_fw_info fi;
    int good, bad;            // which copy of the settings: 0 or 1, for the user A or B
    uint32_t bad_at;          // where the damaged one is
    uint8_t old[256];         // the damaged copy as it was
    uint8_t now[512];         // both copies, read after the repair
    char backup[DM_PATH_MAX]; // the firmware backup on the card
    const char *error;        // what went wrong while writing
    bool intact;              // both copies are fine, or fine again
} fw_repair;

static char letter(int copy)
{
    return copy ? 'B' : 'A';
}

// Reads the firmware and finds the damaged copy. False, and the user knows why, when there is nothing to repair.
static bool find_damage(fw_repair *r)
{
    dm_fw_info *fi = &r->fi;
    if (!r->img || !plat_firmware_read(0, r->img, r->size))
        fix_refused(r->it, "The firmware could not be read.");
    else if (!dm_fw_parse(r->img, r->size, fi) || !fi->valid || fi->user_off < 0x200 || fi->user_off + 0x200 > r->size)
        fix_refused(r->it, "The firmware layout is not one DS Medic can repair.");
    else if (fi->copy[0].crc_ok && fi->copy[1].crc_ok)
    {
        repair_log(ST_PASS, "%s: already fine, nothing needed changing", r->it->title);
        result_box(ST_PASS, "Already fine", "Both settings copies are intact now. Nothing was changed.");
        r->intact = true;
    }
    else if (!fi->copy[0].crc_ok && !fi->copy[1].crc_ok)
        fix_refused(r->it, "Both settings copies are damaged now, so there is no good copy to repair from. Set everything "
                           "again in System Settings.");
    else
    {
        r->good = fi->copy[0].crc_ok ? 0 : 1;
        r->bad = 1 - r->good;
        r->bad_at = fi->user_off + (uint32_t)r->bad * 0x100;
        memcpy(r->old, r->img + r->bad_at, sizeof(r->old));
        return true;
    }
    return false;
}

static bool save_and_ask(fw_repair *r)
{
    if (!firmware_backup_save(r->img, r->size, r->backup, sizeof(r->backup)))
    {
        fix_refused(r->it, "The firmware backup could not be saved on the card.");
        return false;
    }
    char t[480];
    phrase(t, sizeof(t),
           "Settings copy %c will be replaced with the good one, copy %c.\n\nFirmware backup:\n%-s\n\nKeep the console "
           "on until it says it is done.",
           letter(r->bad), letter(r->good), r->backup);
    if (app_warning(true, "Start the repair?", k_risk, t, "Repair"))
        return true;
    msg_box("Repair cancelled", "Nothing was changed.");
    return false;
}

// Writes the good copy over the damaged one and reads both back.
static bool write_copy(fw_repair *r)
{
    uint8_t *good = r->img + r->fi.user_off + (uint32_t)r->good * 0x100, page[256];
    memcpy(page, good, sizeof(page));
    // Older update counter than the good copy, so the good copy stays in use.
    dm_wr16le(page + 0x70, (uint16_t)((r->fi.copy[r->good].counter - 1) & 0x7F));
    if (!plat_firmware_write(r->bad_at, page, sizeof(page)))
    {
        r->error = "the flash chip reported an error";
        return false;
    }
    work_tick(-1, "Checking the settings copies...");
    r->error = "the settings did not read back correctly";
    if (!plat_firmware_read(r->fi.user_off, r->now, sizeof(r->now)) ||
        memcmp(r->now + r->bad * 0x100, page, sizeof(page)) != 0 ||
        memcmp(r->now + r->good * 0x100, good, sizeof(page)) != 0)
        return false;
    memcpy(r->img + r->fi.user_off, r->now, sizeof(r->now));
    dm_fw_info fi;
    return dm_fw_parse(r->img, r->size, &fi) && fi.copy[0].crc_ok && fi.copy[1].crc_ok && fi.active == r->good;
}

// The read-back decides: a write can report an error after it reached the
// chip, or seem fine when it did not.
static bool put_back(const fw_repair *r)
{
    uint8_t back[256];
    for (int i = 0; i < 3; i++)
    {
        plat_firmware_write(r->bad_at, r->old, sizeof(r->old));
        if (plat_firmware_read(r->bad_at, back, sizeof(back)) && memcmp(back, r->old, sizeof(back)) == 0)
            return true;
    }
    return false;
}

static void tell_done(const fw_repair *r)
{
    if (A.fw && A.fw_size == r->size)
    {
        memcpy(A.fw + r->fi.user_off, r->now, sizeof(r->now));
        dm_fw_parse(A.fw, A.fw_size, &A.fwi);
    }
    fix_list_done(r->it, "Repaired and verified: both settings copies are intact.");
    char t[480];
    phrase(t, sizeof(t),
           "Both settings copies are intact again (read back and checked).\n\nThe firmware backup stays on "
           "the card:\n%s",
           r->backup);
    result_box(ST_PASS, "Repaired", t);
}

static void tell_failed(const fw_repair *r, bool restored)
{
    char t[480];
    if (restored)
        phrase(t, sizeof(t),
               "The repair did not work (%s), so DS Medic put the old data back (checked). Nothing is worse than "
               "before: the good settings copy was never touched.",
               r->error);
    else
        phrase(t, sizeof(t),
               "The repair did not work (%s) and the old data of the damaged copy could not be put back. The good "
               "copy was never touched, so the console keeps its settings.\n\nBackup: %s",
               r->error, r->backup);
    result_box(restored ? ST_WARN : ST_FAIL, restored ? "Failed - put back" : "Repair failed", t);
}

static void repair(fw_repair *r)
{
    const char *title = r->it->title;
    bool restored = false;
    plat_critical(true);
    work_begin_repair("Repairing", "Writing the settings copy...");
    r->intact = write_copy(r);
    if (!r->intact)
    {
        work_tick(-1, "Putting the old data back...");
        restored = put_back(r);
    }
    work_end();
    if (r->intact)
        repair_log(ST_PASS, "%s: settings copy %c rebuilt from copy %c and verified", title, letter(r->bad), letter(r->good));
    else if (restored)
        repair_log(ST_WARN, "%s: write failed (%s); old data put back", title, r->error);
    else
        repair_log(ST_FAIL, "%s: write failed (%s) and the old data could not be put back", title, r->error);
    plat_critical(false);
    if (r->intact)
        tell_done(r);
    else
        tell_failed(r, restored);
}

void fix_run_firmware(const fix_item *it)
{
    if (!experimental_on() || !fix_power_ok())
        return;
    fw_repair *r = calloc(1, sizeof(*r));
    if (!r)
    {
        fix_refused(it, "The firmware could not be read.");
        return;
    }
    r->it = it;
    r->size = A.fw_size;
    r->img = malloc(r->size);
    if (find_damage(r) && save_and_ask(r))
        repair(r);
    const bool intact = r->intact;
    free(r->img);
    free(r);
    if (intact)
        fix_look_again(it);
}
