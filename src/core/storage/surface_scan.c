// DS Medic - reads a card or the NAND from one end to the other and notes what
// cannot be read or is slow.
// SPDX-License-Identifier: MIT
#include "storage.h"

#include <stdlib.h>
#include <string.h>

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
            uint32_t k = dm_kbs((uint64_t)n * 512, dt);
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
    r->avg_kbs = dm_kbs((uint64_t)r->sectors_read * 512, chunk_us_sum ? chunk_us_sum : total_us);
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
