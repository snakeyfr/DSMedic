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

void fix_run_firmware(const fix_item *it)
{
    if (!experimental_on() || !fix_power_ok())
        return;
    uint32_t size = A.fw_size;
    uint8_t *img = malloc(size);
    char t[480];
    if (!img || !plat_firmware_read(0, img, size))
    {
        free(img);
        fix_refused(it, "The firmware could not be read.");
        return;
    }
    dm_fw_info fi;
    if (!dm_fw_parse(img, size, &fi) || !fi.valid || fi.user_off < 0x200 || fi.user_off + 0x200 > size)
    {
        free(img);
        fix_refused(it, "The firmware layout is not one DS Medic can repair.");
        return;
    }
    if (fi.copy[0].crc_ok && fi.copy[1].crc_ok)
    {
        free(img);
        repair_log(ST_PASS, "%s: already fine, nothing needed changing", it->title);
        result_box(ST_PASS, "Already fine", "Both settings copies are intact now. Nothing was changed.");
        fix_look_again(it);
        return;
    }
    if (!fi.copy[0].crc_ok && !fi.copy[1].crc_ok)
    {
        free(img);
        fix_refused(it, "Both settings copies are damaged now, so there is no good copy to repair from. Set everything "
                    "again in System Settings.");
        return;
    }
    int good = fi.copy[0].crc_ok ? 0 : 1, bad = 1 - good;
    char bpath[DM_PATH_MAX];
    if (!firmware_backup_save(img, size, bpath, sizeof(bpath)))
    {
        free(img);
        fix_refused(it, "The firmware backup could not be saved on the card.");
        return;
    }
    uint32_t bad_off = fi.user_off + (uint32_t)bad * 0x100;
    uint8_t page[256], orig[256];
    memcpy(orig, img + bad_off, 256);
    memcpy(page, img + fi.user_off + (uint32_t)good * 0x100, 256);
    // Older update counter than the good copy, so the good copy stays in use.
    dm_wr16le(page + 0x70, (uint16_t)((fi.copy[good].counter - 1) & 0x7F));
    phrase(t, sizeof(t),
           "Settings copy %c will be replaced with the good one, copy %c.\n\nFirmware backup:\n%-s\n\nKeep the console "
           "on until it says it is done.",
           bad ? 'B' : 'A', good ? 'B' : 'A', bpath);
    if (!app_warning(true, "Start the repair?", k_risk, t, "Repair"))
    {
        free(img);
        msg_box("Repair cancelled", "Nothing was changed.");
        return;
    }
    plat_critical(true);
    work_begin_repair("Repairing", "Writing the settings copy...");
    bool ok = plat_firmware_write(bad_off, page, 256);
    char err[120] = "";
    if (!ok)
        dm_strlcpy(err, "the flash chip reported an error", sizeof(err));
    uint8_t chk[512];
    if (ok)
    {
        work_tick(-1, "Checking the settings copies...");
        ok = plat_firmware_read(fi.user_off, chk, 512) && memcmp(chk + bad * 0x100, page, 256) == 0 &&
             memcmp(chk + good * 0x100, img + fi.user_off + good * 0x100, 256) == 0;
        if (ok)
        {
            memcpy(img + fi.user_off, chk, 512);
            dm_fw_info f2;
            ok = dm_fw_parse(img, size, &f2) && f2.copy[0].crc_ok && f2.copy[1].crc_ok && f2.active == good;
        }
        if (!ok)
            dm_strlcpy(err, "the settings did not read back correctly", sizeof(err));
    }
    bool restored = false;
    if (!ok)
    {
        // The read-back decides: a write can report an error after it
        // reached the chip, or seem fine when it did not.
        work_tick(-1, "Putting the old data back...");
        uint8_t back[256];
        for (int a = 0; a < 3 && !restored; a++)
        {
            plat_firmware_write(bad_off, orig, 256);
            restored = plat_firmware_read(bad_off, back, 256) && memcmp(back, orig, 256) == 0;
        }
    }
    work_end();
    if (ok)
        repair_log(ST_PASS, "%s: settings copy %c rebuilt from copy %c and verified", it->title, bad ? 'B' : 'A',
                   good ? 'B' : 'A');
    else if (restored)
        repair_log(ST_WARN, "%s: write failed (%s); old data put back", it->title, err);
    else
        repair_log(ST_FAIL, "%s: write failed (%s) and the old data could not be put back", it->title, err);
    plat_critical(false);
    if (ok)
    {
        if (A.fw && A.fw_size == size)
        {
            memcpy(A.fw + fi.user_off, chk, 512);
            dm_fw_parse(A.fw, A.fw_size, &A.fwi);
        }
        fix_list_done(it, "Repaired and verified: both settings copies are intact.");
        phrase(t, sizeof(t),
               "Both settings copies are intact again (read back and checked).\n\nThe firmware backup stays on "
               "the card:\n%s",
               bpath);
        result_box(ST_PASS, "Repaired", t);
        fix_look_again(it);
    }
    else if (restored)
    {
        phrase(t, sizeof(t),
               "The repair did not work (%s), so DS Medic put the old data back (checked). Nothing is worse than "
               "before: the good settings copy was never touched.",
               err);
        result_box(ST_WARN, "Failed - put back", t);
    }
    else
    {
        phrase(t, sizeof(t),
               "The repair did not work (%s) and the old data of the damaged copy could not be put back. The good "
               "copy was never touched, so the console keeps its settings.\n\nBackup: %s",
               err, bpath);
        result_box(ST_FAIL, "Repair failed", t);
    }
    free(img);
}
