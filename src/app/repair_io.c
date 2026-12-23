// DS Medic - Repair Mode storage: the undo journal file, device
// fingerprints, the repair log, NAND and firmware backups, and the start-up
// check that puts back the data of an interrupted repair.
//
// The undo journal (DSMedic/undo.jnl) is allocated in full when it is
// created, before any repair is planned. After that it is only overwritten
// in place, so writing it never changes the card's FAT while a repair of the
// card is in progress.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hash.h"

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
    vsnprintf(msg, sizeof(msg), fmt, ap);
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
        snprintf(t, sizeof(t),
                 "A repair of the %s was interrupted:\n%s\n\nIts undo data is kept on the card. Start %s in DSi "
                 "mode so it can put the original data back.",
                 dev_name(ji.device), ji.title,
                 DM_DS_ONLY ? "the TWiLight Menu++ or DSpico build of DS Medic" : "DS Medic");
        msg_box("Interrupted repair", t);
        return false;
    }
    if (ji.state == DM_J_DAMAGED)
        snprintf(t, sizeof(t),
                 "A repair of the %s failed and some of the original data could not be put back yet:\n%s\n\nThe "
                 "original data is saved on the card. DS Medic will try again to put it back.",
                 dev_name(ji.device), ji.title);
    else
        snprintf(t, sizeof(t),
                 "%s was interrupted while repairing the %s:\n%s\n\nThe original data was saved before anything "
                 "was changed. DS Medic will now check the %s and put the original data back.",
                 at_start ? "The last time, DS Medic" : "DS Medic", dev_name(ji.device), ji.title,
                 dev_name(ji.device));
    if (!ask_yes_no("Interrupted repair", t, "Put it back", "Not now"))
        return false;

    bool card = ji.device != DM_DEV_NAND;
    if (card)
        plat_card_prepare();
    js = repair_journal(false);
    if (js)
        repair_journal_settle();
    dm_tx_report r;
    memset(&r, 0, sizeof(r));
    plat_sleep_allowed(false);
    work_begin_repair("Undoing the repair", "Putting the original data back...");
    dm_tx_result res = js ? dm_tx_undo(bd, js, repair_fingerprint(ji.device), work_progress_cb, NULL, &r)
                          : DM_TX_ABORTED;
    work_end();
    repair_journal_close();
    if (card)
        plat_card_sync();
    plat_sleep_allowed(true);
    if (!js)
        dm_strlcpy(r.error, "The undo journal could not be opened.", sizeof(r.error));

    switch (res)
    {
    case DM_TX_ROLLED_BACK:
    case DM_TX_OK:
        repair_log(ST_PASS, "Interrupted repair undone (%s): %lu sector(s) put back and verified", ji.title,
                   (unsigned long)r.restored);
        snprintf(t, sizeof(t),
                 "Everything was put back how it was before the repair (%lu sector(s), each one read back and "
                 "checked).",
                 (unsigned long)r.restored);
        msg_box("Repair undone", t);
        return true;
    case DM_TX_NOCHANGE:
        repair_log(ST_INFO, "Interrupted repair checked (%s): nothing had been changed", ji.title);
        msg_box("Repair undone", "The repair had not changed anything yet, so nothing needed putting back.");
        return true;
    case DM_TX_DAMAGED:
        repair_log(ST_FAIL, "Interrupted repair (%s): %lu sector(s) could not be put back", ji.title,
                   (unsigned long)(r.planned - r.restored));
        snprintf(t, sizeof(t),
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
        snprintf(t, sizeof(t),
                 "The original data could not be put back:\n%s\n\nForget this repair? (Choose this when the %s "
                 "was changed or repaired some other way since.)",
                 r.error[0] ? r.error : "unknown reason", dev_name(ji.device));
        repair_log(ST_WARN, "Interrupted repair (%s) not undone: %s", ji.title, r.error);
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
// NAND backup

#define NAND_BK_MIN 0xF000000u // 240 MB eMMC
#define NAND_BK_MAX 0xF600000u // larger chips plus a footer
#define NAND_HEAD_SECTORS 16u   // compared to tell this console's backups apart

static bool backup_head_matches(const char *path, const uint8_t *head)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    uint8_t *b = malloc(NAND_HEAD_SECTORS * 512);
    bool ok = b && fread(b, 512, NAND_HEAD_SECTORS, f) == NAND_HEAD_SECTORS &&
              memcmp(b, head, NAND_HEAD_SECTORS * 512) == 0;
    free(b);
    fclose(f);
    return ok;
}

bool nand_backup_find(char *path, size_t len)
{
    if (!plat_root()[0])
        return false;
    // The NAND's raw sectors are encrypted with the console's own keys, so
    // only a backup of this console starts with the same bytes.
    uint8_t *head = malloc(NAND_HEAD_SECTORS * 512);
    if (!head || !plat_nand_raw_read(0, NAND_HEAD_SECTORS, head))
    {
        free(head);
        return false;
    }
    char dirs[2][DM_PATH_MAX];
    snprintf(dirs[0], sizeof(dirs[0]), "%s", plat_root());
    snprintf(dirs[1], sizeof(dirs[1]), "%sDSMedic", plat_root());
    bool found = false;
    for (int d = 0; d < 2 && !found; d++)
    {
        DIR *dir = opendir(dirs[d]);
        if (!dir)
            continue;
        size_t bl = strlen(dirs[d]);
        struct dirent *e;
        for (int n = 0; !found && n < 4000 && (e = readdir(dir)) != NULL; n++)
        {
            if (e->d_name[0] == '.')
                continue;
            char full[DM_PATH_MAX + 64];
            snprintf(full, sizeof(full), "%s%s%s", dirs[d], (bl && dirs[d][bl - 1] == '/') ? "" : "/", e->d_name);
            struct stat st;
            if (stat(full, &st) != 0 || !S_ISREG(st.st_mode))
                continue;
            if ((uint64_t)st.st_size < NAND_BK_MIN || (uint64_t)st.st_size > NAND_BK_MAX)
                continue;
            if (backup_head_matches(full, head))
            {
                dm_strlcpy(path, full, len);
                found = true;
            }
        }
        closedir(dir);
    }
    free(head);
    return found;
}

bool nand_backup_make(char *path, size_t len)
{
    const dm_blockdev *nb = app_dsi() ? plat_bd_nand() : NULL;
    if (!nb || !plat_root()[0])
    {
        msg_box("NAND backup", "The NAND cannot be read here (DSi mode is needed).");
        return false;
    }
    uint32_t total = nb->num_sectors;
    uint64_t need = (uint64_t)total * 512 + 64 + (4u << 20);
    uint64_t free_b = 0;
    if (!plat_card_free(&free_b) || free_b < need)
    {
        char t[300], a[16], b[16];
        dm_fmt_size(a, sizeof(a), need);
        dm_fmt_size(b, sizeof(b), free_b);
        snprintf(t, sizeof(t),
                 "A NAND backup needs %s free on the card, but only %s is free.\n\nFree up some space, or copy a "
                 "NAND backup of this console you already have to the card's root folder, then try again.",
                 a, b);
        msg_box("Not enough space", t);
        return false;
    }
    char p[DM_PATH_MAX];
    if (!repair_path("nand_backup.bin", p, sizeof(p)))
        return false;
    for (int i = 2; file_exists(p) && i < 100; i++)
    {
        char name[32];
        snprintf(name, sizeof(name), "nand_backup_%d.bin", i);
        repair_path(name, p, sizeof(p));
    }

    enum
    {
        CH = 64 // sectors per step (32 KB)
    };
    uint8_t *buf = aligned_alloc(32, CH * 512);
    FILE *f = buf ? fopen(p, "wb") : NULL;
    if (!f)
    {
        free(buf);
        msg_box("NAND backup failed", "The backup file could not be created on the card. Nothing was changed.");
        return false;
    }
    dm_sha1_ctx sh;
    dm_sha1_init(&sh);
    char err[120] = "";
    bool ok = true, cancelled = false;
    plat_sleep_allowed(false);
    work_begin("NAND backup", "Copying the whole NAND to the card (read-only)...");
    for (uint32_t s = 0; s < total; s += CH)
    {
        uint32_t n = DM_MIN((uint32_t)CH, total - s);
        bool rd = false;
        for (int a = 0; a < 3 && !rd; a++)
            rd = plat_nand_raw_read(s, n, buf);
        if (!rd)
        {
            snprintf(err, sizeof(err), "The NAND could not be read at sector %lu. The NAND chip may be failing.",
                     (unsigned long)s);
            ok = false;
            break;
        }
        dm_sha1_update(&sh, buf, n * 512);
        if (fwrite(buf, 512, n, f) != n)
        {
            dm_strlcpy(err, "Writing the backup to the card failed (card full or failing?).", sizeof(err));
            ok = false;
            break;
        }
        if (!work_tick((int)((uint64_t)s * 70 / total), NULL))
        {
            cancelled = true;
            ok = false;
            break;
        }
    }
    // no$gba footer: the eMMC CID and console ID, needed to decrypt the backup on a PC.
    uint8_t foot[64];
    bool have_foot = false;
    if (ok)
    {
        have_foot = plat_nand_footer(foot);
        if (have_foot && fwrite(foot, 1, 64, f) != 64)
        {
            dm_strlcpy(err, "Writing the backup to the card failed.", sizeof(err));
            ok = false;
        }
    }
    if (fclose(f) != 0 && ok)
    {
        dm_strlcpy(err, "Writing the backup to the card failed.", sizeof(err));
        ok = false;
    }
    uint8_t want[20], got[20];
    dm_sha1_final(&sh, want);

    // Read the whole file back and compare.
    if (ok)
    {
        work_tick(70, "Checking the backup file...");
        f = fopen(p, "rb");
        dm_sha1_ctx s2;
        dm_sha1_init(&s2);
        ok = f != NULL;
        for (uint32_t s = 0; ok && s < total; s += CH)
        {
            uint32_t n = DM_MIN((uint32_t)CH, total - s);
            if (fread(buf, 512, n, f) != n)
                ok = false;
            else
                dm_sha1_update(&s2, buf, n * 512);
            if (ok && !work_tick(70 + (int)((uint64_t)s * 30 / total), NULL))
            {
                cancelled = true;
                ok = false;
            }
        }
        if (ok && have_foot)
            ok = fread(buf, 1, 64, f) == 64 && memcmp(buf, foot, 64) == 0;
        if (f)
            fclose(f);
        dm_sha1_final(&s2, got);
        if (ok && memcmp(want, got, 20) != 0)
            ok = false;
        if (!ok && !cancelled && !err[0])
            dm_strlcpy(err, "The backup file did not read back correctly. The card may be failing.", sizeof(err));
    }
    // The footer holds the console ID: do not keep it in memory.
    memset(foot, 0, sizeof(foot));
    memset(buf, 0, CH * 512);
    work_end();
    plat_sleep_allowed(true);
    free(buf);
    if (!ok)
    {
        remove(p);
        if (cancelled)
            msg_box("NAND backup cancelled", "The unfinished backup file was deleted. Nothing was changed.");
        else
        {
            char t[220];
            snprintf(t, sizeof(t), "%s\n\nThe unfinished file was deleted. Nothing was changed.", err);
            msg_box("NAND backup failed", t);
        }
        repair_log(ST_WARN, "NAND backup %s%s%s", cancelled ? "cancelled" : "failed", err[0] ? ": " : "", err);
        return false;
    }
    dm_strlcpy(path, p, len);
    repair_log(ST_PASS, "NAND backup saved and verified (%lu MB%s)", (unsigned long)(total / 2048),
               have_foot ? ", with no$gba footer" : "");
    char t[DM_PATH_MAX + 220];
    snprintf(t, sizeof(t),
             "Saved and read back:\n%s\n\nCopy it to a PC and keep it safe. It belongs to this console only "
             "(do not share it).%s",
             p, have_foot ? "" : "\nNo console ID footer could be added.");
    msg_box("NAND backup saved", t);
    return true;
}

// ---------------------------------------------------------------------------
// firmware backup

bool firmware_backup_save(const uint8_t *fw, uint32_t size, char *path, size_t len)
{
    char p[DM_PATH_MAX];
    if (!repair_path("firmware_backup.bin", p, sizeof(p)))
        return false;
    for (int i = 2; file_exists(p); i++)
    {
        if (file_equals(p, fw, size))
        {
            dm_strlcpy(path, p, len); // the same backup is already there
            return true;
        }
        if (i >= 100)
            return false;
        char name[32];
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
    dm_strlcpy(path, p, len);
    return true;
}
