// DS Medic - Repair Mode: what it keeps on the card.
//
// The undo journal, the repair log and the backup of the firmware. At every
// start it looks for a repair that was interrupted and puts the data back.
//
// The undo journal (DSMedic/undo.jnl) is allocated in full when it is
// created, before any repair is planned. After that it is only overwritten
// in place, so writing it never changes the card's FAT while a repair of the
// card is in progress.
// SPDX-License-Identifier: MIT
#include "repairmode.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hash.h"
#include "lang.h"

// ---------------------------------------------------------------------------
// paths

bool repair_path(const char *name, char *out, size_t len)
{
    if (!plat_root()[0])
        return false;
    char dir[DM_PATH_MAX];
    snprintf(dir, sizeof(dir), "%sDSMedic", plat_root());
    mkdir(dir, 0777);
    snprintf(out, len, "%s/%s", dir, name);
    return true;
}

static bool file_exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

// The file holds exactly these bytes.
static bool file_equals(const char *path, const uint8_t *data, uint32_t size)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    uint8_t *b = malloc(4096);
    bool ok = b != NULL;
    uint32_t pos = 0;
    while (ok && pos < size)
    {
        uint32_t n = DM_MIN(4096u, size - pos);
        ok = fread(b, 1, n, f) == n && memcmp(b, data + pos, n) == 0;
        pos += n;
    }
    if (ok)
        ok = fgetc(f) == EOF; // no extra bytes
    free(b);
    fclose(f);
    return ok;
}

// ---------------------------------------------------------------------------
// undo journal

static struct
{
    FILE *f;
    dm_jstore js;
} J;

static bool j_read(void *ctx, uint32_t off, void *buf, uint32_t len)
{
    FILE *f = ctx;
    return fseek(f, (long)off, SEEK_SET) == 0 && fread(buf, 1, len, f) == len;
}

static bool j_write(void *ctx, uint32_t off, const void *buf, uint32_t len)
{
    FILE *f = ctx;
    if (fseek(f, (long)off, SEEK_SET) != 0 || fwrite(buf, 1, len, f) != len)
        return false;
    // The engine relies on this being on the card when it returns.
    return fflush(f) == 0 && fsync(fileno(f)) == 0;
}

const dm_jstore *repair_journal(bool create)
{
    if (J.f)
        return &J.js;
    char path[DM_PATH_MAX];
    if (!repair_path("undo.jnl", path, sizeof(path)))
        return NULL;
    FILE *f = fopen(path, "r+b");
    if (!f && create)
        f = fopen(path, "w+b");
    if (!f)
        return NULL;
    long size = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
    if (size < 0)
    {
        fclose(f);
        return NULL;
    }
    if ((uint32_t)size < DM_J_BYTES)
    {
        // A short file cannot hold a journal: allocate it in full now (or,
        // when only looking, there is nothing to find).
        if (!create)
        {
            fclose(f);
            return NULL;
        }
        uint8_t *z = calloc(1, 16384);
        bool ok = z != NULL;
        for (uint32_t pos = (uint32_t)size; ok && pos < DM_J_BYTES;)
        {
            uint32_t n = DM_MIN(16384u, DM_J_BYTES - pos);
            ok = fwrite(z, 1, n, f) == n;
            pos += n;
        }
        free(z);
        ok = ok && fflush(f) == 0 && fsync(fileno(f)) == 0;
        if (!ok)
        {
            fclose(f);
            remove(path);
            return NULL;
        }
    }
    J.f = f;
    J.js.read = j_read;
    J.js.write = j_write;
    J.js.ctx = f;
    return &J.js;
}

bool repair_journal_settle(void)
{
    // Rewriting the journal's first sector with its own contents makes the
    // card's FAT driver write back what it still holds (on FAT32, a pending
    // FSInfo update after it counted the free space), so that it writes
    // nothing of its own between reading the original sectors and the end
    // of the repair.
    uint8_t s[512];
    return J.f && j_read(J.f, 0, s, sizeof(s)) && j_write(J.f, 0, s, sizeof(s));
}

void repair_journal_close(void)
{
    if (J.f)
        fclose(J.f);
    J.f = NULL;
}

bool repair_pending(void)
{
    const dm_jstore *js = repair_journal(false);
    dm_jinfo ji;
    bool pending = js && dm_journal_info(js, &ji) && dm_jstate_pending(ji.state);
    repair_journal_close();
    return pending;
}

// ---------------------------------------------------------------------------
// fingerprints

uint32_t repair_fingerprint(uint32_t device)
{
    uint8_t s[512];
    uint32_t c;
    if (device == DM_DEV_NAND)
    {
        // Raw sector 0 is encrypted with this console's keys.
        if (!plat_nand_raw(0, s))
            return 0;
        c = dm_crc32(s, 512);
    }
    else
    {
        const dm_blockdev *bd = plat_bd_card();
        if (!bd || !dm_bd_read(bd, 0, 1, s))
            return 0;
        c = dm_crc32(s, 512);
        dm_mbr m;
        if (!dm_is_vbr(s) && dm_mbr_parse(s, &m))
            for (int i = 0; i < 4; i++)
                if (m.p[i].type && m.p[i].sectors && m.p[i].type != 0xEE && m.p[i].type != 0x05 &&
                    m.p[i].type != 0x0F)
                {
                    if (dm_bd_read(bd, m.p[i].lba, 1, s))
                        c = dm_crc32_update(c, s, 512);
                    break;
                }
    }
    return c ? c : 1;
}

// ---------------------------------------------------------------------------
// log

void app_now_string(char *out, size_t len)
{
    int64_t t = plat_unix_time();
    if (t <= 0)
    {
        dm_strlcpy(out, "(clock not set)", len);
        return;
    }
    int y, mo, d, hh, mi, ss;
    dm_civil_from_unix(t, &y, &mo, &d, &hh, &mi, &ss);
    snprintf(out, len, "%04d-%02d-%02d %02d:%02d", y, mo, d, hh, mi);
}

void repair_log(dm_status st, const char *fmt, ...)
{
    char msg[200];
    va_list ap;
    va_start(ap, fmt);
    vphrase(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    sec_add(&A.repairs, st, LN_TEXT, "%s", msg);
    sec_unscored(&A.repairs);
    sec_finish(&A.repairs);
    A.result_gen++;
    if (st == ST_FAIL)
        app_error("Repair: %s", msg);

    char path[DM_PATH_MAX];
    if (!repair_path("repair_log.txt", path, sizeof(path)))
        return;
    FILE *f = fopen(path, "ab");
    if (!f)
        return;
    char when[24];
    app_now_string(when, sizeof(when));
    fprintf(f, "%s  %-4s  %s\r\n", when, dm_status_tag(st), msg);
    fclose(f);
}

// ---------------------------------------------------------------------------
// interrupted repairs

static const char *dev_name(uint32_t device)
{
    return device == DM_DEV_NAND ? "NAND" : "SD card";
}

bool repair_resume(bool at_start)
{
    const dm_jstore *js = repair_journal(false);
    if (!js)
        return true;
    dm_jinfo ji;
    bool have = dm_journal_info(js, &ji);
    if (!have || !dm_jstate_pending(ji.state))
    {
        if (have && ji.state == DM_J_ARMED)
            dm_journal_set_state(js, DM_J_CLEAN); // prepared, but nothing was written
        repair_journal_close();
        return true;
    }
    repair_journal_close();

    char t[420];
    const dm_blockdev *bd = ji.device != DM_DEV_NAND ? plat_bd_card_rw() : app_dsi() ? plat_bd_nand_rw() : NULL;
    if (!bd || (ji.device == DM_DEV_NAND && A.con.is_3ds))
    {
        phrase(t, sizeof(t),
               "A repair of the %s was interrupted:\n%s\n\nIts undo data is kept on the card. Start %s in DSi "
               "mode so it can put the original data back.",
               dev_name(ji.device), ji.title,
               DM_DS_ONLY ? "the TWiLight Menu++ or DSpico build of DS Medic" : "DS Medic");
        msg_box("Interrupted repair", t);
        return false;
    }
    if (ji.state == DM_J_DAMAGED)
        phrase(t, sizeof(t),
               "A repair of the %s failed and some of the original data could not be put back yet:\n%s\n\nThe "
               "original data is saved on the card. DS Medic will try again to put it back.",
               dev_name(ji.device), ji.title);
    else
        phrase(t, sizeof(t),
               "%s was interrupted while repairing the %s:\n%s\n\nThe original data was saved before anything "
               "was changed. DS Medic will now check the %s and put the original data back.",
               at_start ? "The last time, DS Medic" : "DS Medic", dev_name(ji.device), ji.title,
               dev_name(ji.device));
    if (!ask_yes_no("Interrupted repair", t, "Put it back", "Not now") ||
        (ji.device == DM_DEV_NAND && !nand_power_ok()))
        return false;

    bool card = ji.device != DM_DEV_NAND;
    if (card)
        plat_card_prepare();
    js = repair_journal(false);
    if (js)
        repair_journal_settle();
    dm_tx_report r;
    memset(&r, 0, sizeof(r));
    plat_critical(true);
    work_begin_repair("Undoing the repair", "Putting the original data back...");
    dm_tx_result res = js ? dm_tx_undo(bd, js, repair_fingerprint(ji.device), work_progress_cb, NULL, &r)
                          : DM_TX_ABORTED;
    work_end();
    repair_journal_close();
    if (card)
        plat_card_sync();
    if (!js)
        dm_strlcpy(r.error, "The undo journal could not be opened.", sizeof(r.error));
    if (res == DM_TX_ROLLED_BACK || res == DM_TX_OK)
        repair_log(ST_PASS, "Interrupted repair undone (%s): %lu {2?sector|sectors} put back and verified", ji.title,
                   (unsigned long)r.restored);
    else if (res == DM_TX_NOCHANGE)
        repair_log(ST_INFO, "Interrupted repair checked (%s): nothing had been changed", ji.title);
    else if (res == DM_TX_DAMAGED)
        repair_log(ST_FAIL, "Interrupted repair (%s): %lu {2?sector|sectors} could not be put back", ji.title,
                   (unsigned long)(r.planned - r.restored));
    else
        repair_log(ST_WARN, "Interrupted repair (%s) not undone: %s", ji.title, r.error);
    plat_critical(false);

    switch (res)
    {
    case DM_TX_ROLLED_BACK:
    case DM_TX_OK:
        phrase(t, sizeof(t),
               "Everything was put back how it was before the repair (%lu {1?sector|sectors}, read back and "
               "checked).",
               (unsigned long)r.restored);
        msg_box("Repair undone", t);
        return true;
    case DM_TX_NOCHANGE:
        msg_box("Repair undone", "The repair had not changed anything yet, so nothing needed putting back.");
        return true;
    case DM_TX_DAMAGED:
        phrase(t, sizeof(t),
               "Some data could not be put back (%s).\n\nThe undo data is kept: DS Medic tries again at every "
               "start.%s",
               r.error,
               ji.device == DM_DEV_NAND ? " If the console stops starting, restore your NAND backup."
                                        : " Copy your files to a PC and check the card there.");
        msg_box("Undo failed", t);
        return false;
    case DM_TX_ABORTED:
    default:
    {
        phrase(t, sizeof(t),
               "The original data could not be put back:\n%s\n\nForget this repair? (Choose this when the %s "
               "was changed or repaired some other way since.)",
               r.error[0] ? r.error : "unknown reason", dev_name(ji.device));
        if (ask_yes_no("Undo not possible", t, "Forget it", "Keep for later"))
        {
            js = repair_journal(false);
            bool ok = js && dm_journal_set_state(js, DM_J_CLEAN);
            repair_journal_close();
            if (ok)
                repair_log(ST_INFO, "Undo data of the interrupted repair discarded by the user");
            return ok;
        }
        return false;
    }
    }
}

void repair_startup_check(void)
{
    if (!plat_root()[0])
        return;
    repair_resume(true);
}

// ---------------------------------------------------------------------------
// firmware backup

bool firmware_backup_save(const uint8_t *fw, uint32_t size, char *shown, size_t len)
{
    char name[32] = "firmware_backup.bin", p[DM_PATH_MAX];
    if (!repair_path(name, p, sizeof(p)))
        return false;
    for (int i = 2; file_exists(p); i++)
    {
        if (file_equals(p, fw, size))
        {
            snprintf(shown, len, "/DSMedic/%s", name); // the same backup is already there
            return true;
        }
        if (i >= 100)
            return false;
        snprintf(name, sizeof(name), "firmware_backup_%d.bin", i);
        repair_path(name, p, sizeof(p));
    }
    FILE *f = fopen(p, "wb");
    bool ok = f && fwrite(fw, 1, size, f) == size;
    if (f && fclose(f) != 0)
        ok = false;
    ok = ok && file_equals(p, fw, size);
    if (!ok)
    {
        remove(p);
        return false;
    }
    snprintf(shown, len, "/DSMedic/%s", name);
    return true;
}
