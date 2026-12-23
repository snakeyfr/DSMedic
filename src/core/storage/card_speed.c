// DS Medic - the speed test of the memory card.
// SPDX-License-Identifier: MIT
#include "storage.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

uint32_t dm_kbs(uint64_t bytes, uint64_t us)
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
    b->write_kbs = dm_kbs(total, t1 - t0);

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
    b->read_kbs = dm_kbs(total, t1 - t0);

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
