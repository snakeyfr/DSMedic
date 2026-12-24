// DS Medic - the Battery Test: reads its log and compares the time with
// Nintendo's for a new battery.
// SPDX-License-Identifier: MIT
#include "battery_run.h"

#include "lang.h"

#include <stdio.h>
#include <stdlib.h>

#define HEAD "# DSMedic battery log v1,"

int dm_run_head(char *out, size_t len, const char *console, int brightness, bool dsi_mode)
{
    return snprintf(out, len, HEAD "%s,%d,%d\n", console, brightness, dsi_mode);
}

int dm_run_line(char *out, size_t len, uint32_t seconds, uint8_t raw, bool charging)
{
    return snprintf(out, len, "%lu,%u,%d\n", (unsigned long)seconds, raw & 0x0F, charging);
}

// Hours of play with a new battery, from https://en-americas-support.nintendo.com:
//   DSi, DSi XL  /app/answers/detail/a_id/3833
//   DS           /app/answers/detail/a_id/7464
//   DS Lite      the same page for the lowest and the brightest level, and
//                Nintendo's fact sheet of the DS Lite for the two between
//   3DS family   /app/answers/detail/a_id/385, the times for DS games
static void new_battery(dm_battery_run *r, const char *console, int brightness, bool dsi_mode)
{
    static const struct
    {
        const char *console;
        int brightness; // as libnds counts it; 0: only one, or not known
        float from, to;
    } k_new[] = {
        { "DSi", 1, 9, 14 },     { "DSi", 2, 8, 12 },     { "DSi", 3, 6, 9 },     { "DSi", 4, 4, 6 },
        { "DSi", 5, 3, 4 },      { "DSi XL", 1, 13, 17 }, { "DSi XL", 2, 11, 14 }, { "DSi XL", 3, 9, 11 },
        { "DSi XL", 4, 6, 8 },   { "DSi XL", 5, 4, 5 },   { "DS Lite", 2, 15, 19 }, { "DS Lite", 3, 10, 15 },
        { "DS Lite", 4, 7, 11 }, { "DS Lite", 5, 5, 8 },  { "DS", 0, 6, 10 },     { "3DS", 0, 5, 8 },
        { "3DS XL", 0, 6, 10 },  { "2DS", 0, 5, 9 },      { "New 3DS", 0, 6.5f, 10.5f }, { "New 3DS XL", 0, 7, 12 },
        { "New 2DS XL", 0, 5, 9 },
    };
    // In DS mode a DSi shows neither its brightness nor whether it is an XL.
    if (!dsi_mode && !strncmp(console, "DSi", 3))
    {
        r->new_from = 3 * 60;
        r->new_to = 17 * 60;
        r->any_level = true;
        return;
    }
    if (!strncmp(console, "iQue ", 5)) // the DS and DS Lite for China: iQue DS, iQue Lite
        console = strcmp(console + 5, "Lite") ? "DS" : "DS Lite";
    for (size_t i = 0; i < DM_ARRAY_LEN(k_new); i++)
    {
        if (strcmp(console, k_new[i].console) || (k_new[i].brightness && k_new[i].brightness != brightness))
            continue;
        r->new_from = (uint32_t)(k_new[i].from * 60);
        r->new_to = (uint32_t)(k_new[i].to * 60);
        r->any_level = strstr(console, "3DS") || strstr(console, "2DS");
        return;
    }
}

void dm_run_read(const char *log, dm_battery_run *r)
{
    memset(r, 0, sizeof(*r));
    bool head = false, full = false, low = false, charged = false, stopped = false;
    unsigned long start = 0, last = 0;
    for (const char *p = log; p && *p; p = strchr(p, '\n') ? strchr(p, '\n') + 1 : NULL)
    {
        if (!strncmp(p, HEAD, sizeof(HEAD) - 1))
        {
            char console[16];
            const char *c = p + sizeof(HEAD) - 1;
            size_t n = strcspn(c, ",\n");
            snprintf(console, sizeof(console), "%.*s", (int)n, c);
            char *e = NULL;
            long brightness = c[n] == ',' ? strtol(c + n + 1, &e, 10) : 0;
            new_battery(r, console, (int)brightness, e && e[0] == ',' && e[1] == '1');
            head = true;
        }
        else if (!strncmp(p, "# end", 5))
            stopped = true;
        else if (*p >= '0' && *p <= '9' && !charged)
        {
            char *e;
            unsigned long sec = strtoul(p, &e, 10);
            unsigned long level = *e == ',' ? strtoul(e + 1, &e, 10) : 16;
            if (level > 15 || sec < last || sec > 100 * 3600)
                continue; // not a line that DS Medic wrote
            last = sec;
            if (*e == ',' && e[1] == '1')
                charged = full; // before the start it does not matter
            else if (!full && level >= 15)
            {
                full = true;
                start = sec;
            }
            else if (full)
            {
                r->end_min = (uint32_t)((sec - start) / 60);
                if (level <= 3 && !low) // DS: the light is red. DSi: one red bar is left.
                {
                    low = true;
                    r->low_min = r->end_min;
                }
            }
        }
    }
    if (head)
        r->state = !full     ? DM_RUN_NOT_FULL
                   : low     ? (stopped || charged ? DM_RUN_STOPPED : DM_RUN_EMPTY)
                   : charged ? DM_RUN_CHARGED
                             : DM_RUN_TOO_SHORT;
}

void dm_run_new_hours(const dm_battery_run *r, char *out, size_t len)
{
    char a[16], b[16];
    dm_fmt_tenths(a, sizeof(a), (int32_t)(r->new_from / 6), false);
    dm_fmt_tenths(b, sizeof(b), (int32_t)(r->new_to / 6), false);
    if (r->new_from % 60 == 0 && r->new_to % 60 == 0)
        phrase(out, len, "%lu to %lu hours", (unsigned long)(r->new_from / 60), (unsigned long)(r->new_to / 60));
    else
        phrase(out, len, "%s to %s hours", a, b);
}

void dm_run_report(const dm_battery_run *r, dm_section *s)
{
    sec_head(s, "Battery Test");
    if (r->state < DM_RUN_STOPPED)
    {
        sec_info(s, "%s", r->state == DM_RUN_NONE        ? "Not done yet"
                          : r->state == DM_RUN_NOT_FULL  ? "No result: it did not start with a full battery"
                          : r->state == DM_RUN_CHARGED   ? "No result: the charger was plugged in"
                                                         : "No result: it ended before the battery was low");
        sec_note(s, "The gauge says nothing about wear. The Battery Test measures how long a full battery lasts.");
        return;
    }
    const bool empty = r->state == DM_RUN_EMPTY;
    sec_kv(s, ST_NONE, "Until the battery was low", "%lu h %02lu min", (unsigned long)(r->low_min / 60),
           (unsigned long)(r->low_min % 60));
    sec_kv(s, ST_NONE, empty ? "Until it was off" : "Stopped after", "%lu h %02lu min",
           (unsigned long)(r->end_min / 60), (unsigned long)(r->end_min % 60));
    if (!r->new_to)
        return;
    char hours[32];
    dm_run_new_hours(r, hours, sizeof(hours));
    sec_kv(s, ST_NONE, "New, says Nintendo", "%s", hours);
    if (empty && r->end_min < r->new_from)
    {
        sec_warn(s, "It lasts shorter than Nintendo says for a new one");
        sec_note(s, "Nintendo says the hours depend on the game, so a small difference means little. If it was not "
                    "fully charged, or was switched off by hand, do the test again.");
    }
    else if (r->any_level)
        sec_info(s, "Nintendo's time depends on the brightness, which cannot be read here");
    else if (r->end_min >= r->new_from)
        sec_pass(s, "It lasts as long as Nintendo says for a new one");
    else
        sec_info(s, "To compare it, let the test run until the console is off");
}
