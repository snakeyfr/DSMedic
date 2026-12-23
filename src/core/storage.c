// DS Medic - storage analysis, benchmark and surface scan.
// SPDX-License-Identifier: MIT
#include "storage.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>

bool dm_storage_analyze(dm_storage *st, const dm_blockdev *bd, const dm_storage_opts *o)
{
    memset(st, 0, sizeof(*st));
    st->bd = bd;
    st->dev_sectors = bd->num_sectors;
    st->part_index = -1;
    st->backup_ok = -1;
    st->fatdiff = -2;
    uint8_t s[512];
    if (!dm_bd_read(bd, 0, 1, s))
    {
        st->rc = DM_FAT_E_IO;
        return true;
    }
    if (dm_is_vbr(s))
    {
        st->superfloppy = true;
        st->rc = dm_fat_mount(&st->v, bd, 0, bd->num_sectors);
    }
    else
    {
        dm_mbr_parse(s, &st->mbr);
        st->rc = DM_FAT_E_NOFS;
        for (int i = 0; i < 4; i++)
        {
            if (st->mbr.p[i].type == 0xEE)
                st->gpt = true;
            if (st->part_index < 0 && st->mbr.p[i].type && st->mbr.p[i].sectors && st->mbr.p[i].type != 0xEE &&
                st->mbr.p[i].type != 0x05 && st->mbr.p[i].type != 0x0F)
            {
                st->part_index = i;
                st->part_type = st->mbr.p[i].type;
                st->rc = dm_fat_mount(&st->v, bd, st->mbr.p[i].lba, st->mbr.p[i].sectors);
            }
        }
    }
    if (st->rc != DM_FAT_OK)
        return true;
    st->fsi_ok = dm_fat_fsinfo(&st->v, &st->fsi);
    st->dirty_known = dm_fat_dirty_flags(&st->v, &st->clean, &st->no_errors);
    st->backup_ok = dm_fat_backup_boot_ok(&st->v);
    if (o && o->count_free)
    {
        st->usage_ok = dm_fat_count(&st->v, &st->usage, o->cb, o->ctx);
        if (st->usage.cancelled)
            return false;
    }
    if (o && o->compare_fats && st->v.num_fats > 1)
    {
        st->fatdiff = dm_fat_compare_copies(&st->v, 1, o->cb, o->ctx);
        if (st->fatdiff == DM_FATCMP_STOPPED)
            return false;
    }
    if (o && o->chkdsk)
    {
        dm_chk_opts co = { 0 };
        co.cb = o->cb;
        co.ctx = o->ctx;
        st->chk_ran = true;
        if (!dm_fat_check(&st->v, &co, &st->chk))
            return false;
    }
    return true;
}

void dm_storage_describe(const dm_storage *st, dm_section *s)
{
    char a[24];
    if (st->dev_sectors)
    {
        dm_fmt_size(a, sizeof(a), (uint64_t)st->dev_sectors * 512);
        sec_kv(s, ST_NONE, "Card size", "%s (%lu sectors)", a, (unsigned long)st->dev_sectors);
    }
    if (st->superfloppy)
        sec_kv(s, ST_NONE, "Layout", "no partition table");
    else
    {
        sec_kv(s, ST_NONE, "Layout", "MBR, %d {1?partition|partitions}%s", st->mbr.nparts, st->gpt ? " (GPT)" : "");
        for (int i = 0; i < 4; i++)
        {
            const dm_mbr_part *p = &st->mbr.p[i];
            if (!p->type)
                continue;
            dm_fmt_size(a, sizeof(a), (uint64_t)p->sectors * 512);
            char key[16];
            phrase(key, sizeof(key), "Partition %d", i + 1);
            sec_kv(s, ST_NONE, key, "%02X %s @%lu, %s%s", p->type, dm_part_type_name(p->type), (unsigned long)p->lba, a,
                   p->status == 0x80 ? " boot" : "");
        }
    }
    if (st->rc == DM_FAT_OK || st->rc == DM_FAT_E_EXFAT || st->rc == DM_FAT_E_NTFS)
        dm_fat_describe((dm_fat *)&st->v, s);
    if (st->usage_ok)
    {
        dm_fmt_size(a, sizeof(a), (uint64_t)st->usage.free_clusters * st->v.cluster_bytes);
        char b[24];
        dm_fmt_size(b, sizeof(b), (uint64_t)st->usage.used_clusters * st->v.cluster_bytes);
        sec_kv(s, ST_NONE, "Free / used", "%s / %s", a, b);
    }
    if (st->fsi_ok)
        sec_kv(s, ST_NONE, "FSInfo", "%s, free %lu, next %lu", st->fsi.sig_ok ? "valid" : "BAD SIGNATURE",
               (unsigned long)st->fsi.free_count, (unsigned long)st->fsi.next_free);
    if (st->dirty_known)
        sec_kv(s, ST_NONE, "Volume flags", "%s, %s", st->clean ? "clean" : "DIRTY", st->no_errors ? "no errors" : "ERRORS");
}

void dm_storage_report(const dm_storage *st, dm_section *s, dm_target target)
{
    char a[24], b[24];
    if (st->rc == DM_FAT_E_IO)
    {
        sec_fail(s, 60, "Card does not respond (read error at sector 0)");
        return;
    }
    if (st->gpt)
    {
        sec_fail(s, 40, "GPT partition table (not supported by DS homebrew)");
        sec_note(s, "Re-partition the card with an MBR table.");
    }
    if (st->superfloppy)
        sec_info(s, "No partition table (\"superfloppy\") - works, but unusual");
    else if (st->mbr.nparts > 1)
        sec_info(s, "%d partitions; only the first FAT partition is used", st->mbr.nparts);

    if (st->rc == DM_FAT_E_EXFAT)
    {
        sec_fail(s, 45, "Card is formatted as exFAT");
        sec_note(s, "nds-bootstrap and Pico Loader need FAT32.");
        sec_note(s, "Back up and reformat as FAT32 (32 KB clusters).");
        return;
    }
    if (st->rc == DM_FAT_E_NTFS)
    {
        sec_fail(s, 50, "Card is formatted as NTFS (unsupported)");
        return;
    }
    if (st->rc != DM_FAT_OK)
    {
        sec_fail(s, 50, "No readable FAT file system found (error %d)", st->rc);
        return;
    }
    const dm_fat *v = &st->v;
    if (v->type == DM_FS_FAT32)
        sec_pass(s, "File system is FAT32");
    else if (v->type == DM_FS_FAT16)
    {
        if (target == DM_TARGET_TWL)
            sec_warn(s, 8, "FAT16 - nds-bootstrap needs FAT32 for best results");
        else
            sec_warn(s, 5, "File system is FAT16 (FAT32 recommended)");
    }
    else
        sec_warn(s, 10, "File system is FAT12 (very small card?)");
    if (v->type_mismatch)
    {
        sec_warn(s, 10, "FAT32 volume with only %lu clusters", (unsigned long)v->num_clusters);
        sec_note(s, "Some drivers (FatFs) will misread it as FAT16.");
    }

    // Partition type byte vs file system
    if (!st->superfloppy)
    {
        uint8_t t = st->part_type;
        bool fat32t = t == 0x0B || t == 0x0C;
        bool fat16t = t == 0x04 || t == 0x06 || t == 0x0E;
        bool ok = (v->type == DM_FS_FAT32 && fat32t) || (v->type == DM_FS_FAT16 && fat16t) ||
                  (v->type == DM_FS_FAT12 && (t == 0x01 || fat16t));
        if (!ok)
            sec_warn(s, 3, "Partition type %02X does not match %s", t, dm_fs_name(v->type));
        const dm_mbr_part *p = &st->mbr.p[st->part_index];
        if (st->dev_sectors && (uint64_t)p->lba + p->sectors > st->dev_sectors)
            sec_fail(s, 30, "Partition extends past the end of the card");
        uint32_t lba = p->lba;
        if (lba % 8192 == 0)
            sec_pass(s, "Partition aligned to 4 MB (sector %lu)", (unsigned long)lba);
        else if (lba % 2048 == 0)
            sec_pass(s, "Partition aligned to 1 MB (sector %lu)", (unsigned long)lba);
        else
            sec_warn(s, 3, "Partition not aligned (sector %lu) - slower writes", (unsigned long)lba);
        if (v->total_sectors > p->sectors)
            sec_fail(s, 30, "File system is larger than its partition");
        if (st->dev_sectors && (uint64_t)p->sectors * 10 < (uint64_t)st->dev_sectors * 7)
        {
            dm_fmt_size(a, sizeof(a), (uint64_t)p->sectors * 512);
            dm_fmt_size(b, sizeof(b), (uint64_t)st->dev_sectors * 512);
            sec_info(s, "Partition uses only %s of %s", a, b);
        }
    }
    if ((v->data_lba % v->sec_per_clus) != 0)
        sec_info(s, "Clusters are not aligned to their size");

    // Cluster size
    dm_fmt_size(a, sizeof(a), v->cluster_bytes);
    if (target == DM_TARGET_TWL)
    {
        if (v->cluster_bytes == 32768)
            sec_pass(s, "Cluster size 32 KB (recommended)");
        else if (v->cluster_bytes > 32768)
            sec_info(s, "Cluster size %s (32 KB recommended)", a);
        else
        {
            sec_warn(s, 5, "Cluster size %s - 32 KB recommended", a);
            sec_note(s, "Smaller clusters slow nds-bootstrap down.");
        }
    }
    else if (v->cluster_bytes < 4096)
        sec_warn(s, 3, "Small cluster size %s (slow)", a);
    else
        sec_pass(s, "Cluster size %s", a);

    // Health flags
    if (st->dirty_known)
    {
        if (!st->clean)
        {
            sec_warn(s, 8, "Card was not safely removed (dirty flag)");
            sec_note(s, "Run a disk check on a PC (chkdsk / fsck).");
        }
        if (!st->no_errors)
            sec_warn(s, 12, "The OS recorded disk I/O errors on this card");
        if (st->clean && st->no_errors)
            sec_pass(s, "Volume flags: clean, no recorded errors");
    }
    if (v->type == DM_FS_FAT32)
    {
        if (!st->fsi_ok)
            sec_warn(s, 3, "FSInfo sector missing");
        else if (!st->fsi.sig_ok)
            sec_warn(s, 5, "FSInfo sector damaged (bad signature)");
        else if (st->usage_ok && st->fsi.free_count != 0xFFFFFFFFu && st->fsi.free_count != st->usage.free_clusters)
            sec_info(s, "FSInfo free count is stale (harmless)");
        if (st->backup_ok == 0)
            sec_warn(s, 5, "Backup boot sector differs from the primary");
        else if (st->backup_ok == 1)
            sec_pass(s, "Backup boot sector matches");
    }
    if (st->fatdiff > 0)
        sec_warn(s, 10, "FAT copies differ in %ld {1?sector|sectors}", (long)st->fatdiff);
    else if (st->fatdiff == 0)
        sec_pass(s, "FAT copies are identical");
    if (v->io_errors)
        sec_fail(s, 20, "%lu read {1?error|errors} while scanning", (unsigned long)v->io_errors);

    if (st->usage_ok)
    {
        uint64_t freeb = (uint64_t)st->usage.free_clusters * v->cluster_bytes;
        uint64_t total = (uint64_t)v->num_clusters * v->cluster_bytes;
        dm_fmt_size(a, sizeof(a), freeb);
        dm_fmt_size(b, sizeof(b), total);
        int pct = total ? (int)(freeb * 100 / total) : 0;
        // "Almost full" needs both: little space left in absolute terms (a
        // game or save no longer fits) and most of the card used, so small
        // cards that are mostly empty are not flagged.
        if (freeb < 64ull * 1024 * 1024 && pct < 25)
            sec_warn(s, 8, "Almost full: %s free of %s", a, b);
        else if (pct < 5)
            sec_warn(s, 4, "Low space: %s free of %s (%d%%)", a, b, pct);
        else
            sec_pass(s, "%s free of %s (%d%%)", a, b, pct);
        sec_bar(s, ST_NONE, 100 - pct, "Space used");
        if (st->usage.bad_clusters)
            sec_warn(s, 10, "%lu {1?cluster|clusters} marked bad", (unsigned long)st->usage.bad_clusters);
    }
    if (st->chk_ran)
    {
        sec_head(s, "File system consistency");
        dm_chk_report(&st->chk, s, false);
    }
}

// --- benchmark ---------------------------------------------------------

void dm_pattern_fill(uint8_t *buf, uint32_t len, uint32_t *state)
{
    uint32_t x = *state ? *state : 0x9E3779B9u;
    uint32_t i = 0;
    for (; i + 4 <= len; i += 4)
    {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        dm_wr32le(buf + i, x);
    }
    for (; i < len; i++)
    {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        buf[i] = (uint8_t)x;
    }
    *state = x;
}

const char *dm_speed_rating(uint32_t kbs, bool write)
{
    if (write)
        return kbs >= 800 ? "Excellent" : kbs >= 400 ? "Good" : kbs >= 150 ? "Fair" : "Slow";
    return kbs >= 1500 ? "Excellent" : kbs >= 700 ? "Good" : kbs >= 300 ? "Fair" : "Slow";
}

static uint32_t kbs_of(uint64_t bytes, uint64_t us)
{
    if (us == 0)
        us = 1;
    return (uint32_t)(bytes * 1000000ull / 1024ull / us);
}

bool dm_bench_run(const char *path, uint32_t size_kb, dm_progress_fn cb, void *ctx, dm_bench *b)
{
    enum
    {
        CHUNK = 32 * 1024
    };
    memset(b, 0, sizeof(*b));
    b->size_kb = size_kb;
    uint8_t *buf = (uint8_t *)malloc(CHUNK);
    uint8_t *ref = (uint8_t *)malloc(CHUNK);
    if (!buf || !ref)
    {
        free(buf);
        free(ref);
        dm_strlcpy(b->error, "out of memory", sizeof(b->error));
        return false;
    }
    uint32_t total = size_kb * 1024, done = 0, seed = 0x44534D31u;
    bool ok = false;
    FILE *f = fopen(path, "wb");
    if (!f)
    {
        dm_strlcpy(b->error, "cannot create test file", sizeof(b->error));
        goto out;
    }
    uint64_t t0 = dm_time_us();
    while (done < total)
    {
        uint32_t n = DM_MIN((uint32_t)CHUNK, total - done);
        dm_pattern_fill(buf, n, &seed);
        if (fwrite(buf, 1, n, f) != n)
        {
            fclose(f);
            remove(path);
            dm_strlcpy(b->error, "write failed (card full?)", sizeof(b->error));
            goto out;
        }
        done += n;
        if (cb && !cb(ctx, (int)((uint64_t)done * 45 / total), "Writing test file"))
        {
            fclose(f);
            remove(path);
            b->cancelled = true;
            goto out;
        }
    }
    if (fclose(f) != 0)
    {
        remove(path);
        dm_strlcpy(b->error, "close failed", sizeof(b->error));
        goto out;
    }
    uint64_t t1 = dm_time_us();
    b->write_ms = (uint32_t)((t1 - t0) / 1000);
    b->write_kbs = kbs_of(total, t1 - t0);

    f = fopen(path, "rb");
    if (!f)
    {
        remove(path);
        dm_strlcpy(b->error, "cannot reopen test file", sizeof(b->error));
        goto out;
    }
    seed = 0x44534D31u;
    done = 0;
    b->verify_ok = true;
    t0 = dm_time_us();
    while (done < total)
    {
        uint32_t n = DM_MIN((uint32_t)CHUNK, total - done);
        if (fread(buf, 1, n, f) != n)
        {
            fclose(f);
            remove(path);
            dm_strlcpy(b->error, "read failed", sizeof(b->error));
            goto out;
        }
        dm_pattern_fill(ref, n, &seed);
        if (b->verify_ok && memcmp(buf, ref, n) != 0)
        {
            b->verify_ok = false;
            for (uint32_t i = 0; i < n; i++)
                if (buf[i] != ref[i])
                {
                    b->mismatch_at = done + i;
                    break;
                }
        }
        done += n;
        if (cb && !cb(ctx, 45 + (int)((uint64_t)done * 45 / total), "Reading back"))
        {
            fclose(f);
            remove(path);
            b->cancelled = true;
            goto out;
        }
    }
    t1 = dm_time_us();
    b->read_ms = (uint32_t)((t1 - t0) / 1000);
    b->read_kbs = kbs_of(total, t1 - t0);

    // Random 4 KB reads
    uint32_t blocks = total / 4096, x = 12345, nops = 64;
    t0 = dm_time_us();
    for (uint32_t i = 0; i < nops && blocks; i++)
    {
        x = x * 1103515245u + 12345u;
        if (fseek(f, (long)((x >> 8) % blocks) * 4096, SEEK_SET) != 0 || fread(buf, 1, 4096, f) != 4096)
            break;
    }
    t1 = dm_time_us();
    b->rand_iops = (uint32_t)((uint64_t)nops * 1000000ull / ((t1 - t0) ? (t1 - t0) : 1));
    fclose(f);
    remove(path);
    if (cb)
        cb(ctx, 100, "Done");
    b->ok = true;
    ok = true;
out:
    free(buf);
    free(ref);
    return ok;
}

void dm_bench_report(const dm_bench *b, dm_section *s)
{
    if (!b->ok)
    {
        sec_fail(s, 30, "Speed test failed: %s", b->error);
        return;
    }
    sec_kv(s, ST_NONE, "Test size", "%lu KB", (unsigned long)b->size_kb);
    const char *wr = dm_speed_rating(b->write_kbs, true);
    const char *rr = dm_speed_rating(b->read_kbs, false);
    dm_status ws = b->write_kbs >= 400 ? ST_PASS : (b->write_kbs >= 150 ? ST_INFO : ST_WARN);
    dm_status rs = b->read_kbs >= 700 ? ST_PASS : (b->read_kbs >= 300 ? ST_INFO : ST_WARN);
    sec_kv(s, ws, "Write speed", "%lu KB/s (%s)", (unsigned long)b->write_kbs, wr);
    sec_kv(s, rs, "Read speed", "%lu KB/s (%s)", (unsigned long)b->read_kbs, rr);
    sec_bar(s, ST_NONE, (int)DM_MIN(100u, b->write_kbs * 100 / 2000), "Write");
    sec_bar(s, ST_NONE, (int)DM_MIN(100u, b->read_kbs * 100 / 4000), "Read");
    sec_kv(s, ST_NONE, "Random 4 KB", "%lu reads/s", (unsigned long)b->rand_iops);
    if (ws == ST_WARN)
        sec_penalty(s, 10);
    if (rs == ST_WARN)
        sec_penalty(s, 10);
    if (b->verify_ok)
        sec_pass(s, "Data read back matches what was written");
    else
    {
        sec_fail(s, 50, "DATA CORRUPTION at byte %lu", (unsigned long)b->mismatch_at);
        sec_note(s, "The card returned different data. It may be fake or failing - back up your files now.");
    }
}

// --- surface scan --------------------------------------------------------

bool dm_surface_scan(const dm_blockdev *bd, uint32_t start, uint32_t count, uint32_t chunk, dm_progress_fn cb,
                     void *ctx, dm_scan_result *r)
{
    memset(r, 0, sizeof(*r));
    r->first_error = 0xFFFFFFFFu;
    r->min_kbs = 0xFFFFFFFFu;
    if (chunk == 0)
        chunk = 64;
    uint8_t *buf = (uint8_t *)malloc(chunk * 512);
    if (!buf)
        return false;
    uint64_t t_start = dm_time_us();
    uint64_t chunk_us_sum = 0;
    uint32_t chunks = 0;
    // Median-ish baseline: running average of the first chunks
    uint64_t base_us = 0;
    for (uint32_t pos = 0; pos < count; pos += chunk)
    {
        uint32_t n = DM_MIN(chunk, count - pos);
        uint64_t t0 = dm_time_us();
        bool ok = dm_bd_read(bd, start + pos, n, buf);
        uint64_t dt = dm_time_us() - t0;
        if (!ok)
        {
            // Isolate the bad sectors
            for (uint32_t i = 0; i < n; i++)
            {
                if (!dm_bd_read(bd, start + pos + i, 1, buf))
                {
                    r->errors++;
                    if (r->first_error == 0xFFFFFFFFu)
                        r->first_error = start + pos + i;
                }
            }
        }
        else
        {
            chunks++;
            chunk_us_sum += dt;
            if (chunks == 8)
                base_us = chunk_us_sum / 8;
            if (base_us && dt > base_us * 8 && dt > 20000)
                r->slow_chunks++;
            uint32_t k = kbs_of((uint64_t)n * 512, dt);
            if (n == chunk)
            {
                r->min_kbs = DM_MIN(r->min_kbs, k);
                r->max_kbs = DM_MAX(r->max_kbs, k);
            }
        }
        r->sectors_read += n;
        if (cb && (pos / chunk) % 16 == 0 &&
            !cb(ctx, (int)((uint64_t)pos * 100 / count), r->errors ? "Scanning (errors found)" : "Scanning"))
        {
            r->cancelled = true;
            break;
        }
    }
    uint64_t total_us = dm_time_us() - t_start;
    r->elapsed_ms = (uint32_t)(total_us / 1000);
    r->avg_kbs = kbs_of((uint64_t)r->sectors_read * 512, chunk_us_sum ? chunk_us_sum : total_us);
    if (r->min_kbs == 0xFFFFFFFFu)
        r->min_kbs = 0;
    free(buf);
    return !r->cancelled;
}

void dm_surface_report(const dm_scan_result *r, dm_section *s, const char *what, bool critical)
{
    char a[24];
    dm_fmt_size(a, sizeof(a), (uint64_t)r->sectors_read * 512);
    sec_kv(s, ST_NONE, "Scanned", "%s of %s in %lu.%lus", a, what, (unsigned long)(r->elapsed_ms / 1000),
           (unsigned long)((r->elapsed_ms % 1000) / 100));
    sec_kv(s, ST_NONE, "Read speed", "avg %lu KB/s (min %lu, max %lu)", (unsigned long)r->avg_kbs,
           (unsigned long)r->min_kbs, (unsigned long)r->max_kbs);
    if (r->cancelled)
        sec_skip(s, "Scan cancelled before the end");
    if (r->errors)
    {
        sec_fail(s, critical ? 50 : 35, "%lu unreadable {1?sector|sectors}, first at %lu", (unsigned long)r->errors,
                 (unsigned long)r->first_error);
        sec_note(s, "Unreadable sectors mean failing flash memory.");
    }
    else if (!r->cancelled)
        sec_pass(s, "Every sector could be read");
    if (r->slow_chunks)
        sec_warn(s, 5, "%lu unusually slow {1?area|areas} (worn flash?)", (unsigned long)r->slow_chunks);
}
