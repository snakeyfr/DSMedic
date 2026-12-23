// DS Medic - battery and power checks.
//
// Where the facts come from: GBATEK, "DS Power Management Device" (DS and DS
// Lite) and "DSi I2C Device 4Ah (BPTWL chip)" (the battery register of a
// DSi), and Nintendo's support pages for how long a new battery lasts.
// SPDX-License-Identifier: MIT
#include "power.h"

#include <stdio.h>
#include <stdlib.h>

void dm_battery_decode(uint8_t raw, bool dsi_mode, dm_battery *b)
{
    memset(b, 0, sizeof(*b));
    b->valid = true;
    b->raw = raw;
    b->level = raw & 0x0F;
    b->charging = (raw & 0x80) != 0;
    b->ds_style = !dsi_mode;
    if (!dsi_mode)
    {
        // libnds reports 15 (high, green LED) or 3 (low, red LED) on DS
        b->bars = b->level >= 8 ? 4 : 1;
        b->percent_approx = b->level >= 8 ? 75 : 10;
        return;
    }
    // DSi power controller codes: F = 4 bars, B = 3, 7 = 2, 3 = one bar and a
    // red light, 1 = the red light blinks, 0 = the console turns itself off
    if (b->charging)
        b->bars = b->percent_approx = -1;
    else if (b->level >= 0xF)
        b->bars = 4, b->percent_approx = 100;
    else if (b->level >= 0xB)
        b->bars = 3, b->percent_approx = 75;
    else if (b->level >= 0x7)
        b->bars = 2, b->percent_approx = 50;
    else if (b->level >= 0x3)
        b->bars = 1, b->percent_approx = 25;
    else
        b->bars = 0, b->percent_approx = 5;
}

bool dm_battery_ok_for_nand(const dm_battery *b)
{
    return b->charging || b->percent_approx >= DM_NAND_POWER_PCT;
}

int dm_battlog_format_header(char *out, size_t len, const char *model, int backlight, bool dsi_mode)
{
    return snprintf(out, len, "# DSMedic battery log v1,%s,%d,%d\n", model, backlight, dsi_mode ? 1 : 0);
}

int dm_battlog_format_sample(char *out, size_t len, uint32_t seconds, uint8_t raw, bool charging)
{
    return snprintf(out, len, "%lu,%u,%d\n", (unsigned long)seconds, raw & 0x0F, charging ? 1 : 0);
}

bool dm_battlog_parse(const char *text, dm_battlog *log)
{
    memset(log, 0, sizeof(*log));
    const char *p = text;
    bool header = false;
    while (*p)
    {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        char line[96];
        size_t n = DM_MIN(len, sizeof(line) - 1);
        memcpy(line, p, n);
        line[n] = '\0';
        if (strncmp(line, "# DSMedic battery log v1,", 25) == 0)
        {
            char *f = line + 25;
            char *c1 = strchr(f, ',');
            if (c1)
            {
                *c1 = '\0';
                dm_strlcpy(log->model, f, sizeof(log->model));
                char *c2 = strchr(c1 + 1, ',');
                log->backlight = atoi(c1 + 1);
                if (c2)
                    log->dsi_mode = atoi(c2 + 1) != 0;
                header = true;
            }
        }
        else if (strncmp(line, "# end", 5) == 0)
            log->finished = true;
        else if (line[0] >= '0' && line[0] <= '9' && log->n < DM_BATTLOG_MAX)
        {
            unsigned long sec = strtoul(line, NULL, 10);
            char *c1 = strchr(line, ',');
            if (c1)
            {
                dm_batt_sample *s = &log->s[log->n++];
                s->t_min10 = (uint16_t)DM_MIN(sec / 6, 65535ul);
                s->level = (uint8_t)atoi(c1 + 1);
                char *c2 = strchr(c1 + 1, ',');
                s->charging = c2 ? (uint8_t)atoi(c2 + 1) : 0;
            }
        }
        if (!eol)
            break;
        p = eol + 1;
    }
    return header && log->n > 0;
}

uint32_t dm_nominal_runtime_min(const char *model, int bl, bool dsi_mode)
{
    // Nintendo's published hours of play: the middle of each range, in
    // minutes. The 3DS family's are those for DS games.
    static const struct
    {
        const char *name;
        uint16_t min;
    } k_3ds[] = {
        { "New 3DS XL", 570 }, // 7 to 12 hours
        { "New 2DS XL", 420 }, // 5 to 9
        { "New 3DS", 510 },    // 6.5 to 10.5
        { "3DS XL", 480 },     // 6 to 10
        { "2DS", 420 },        // 5 to 9
        { "3DS", 390 },        // 5 to 8
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_3ds) && !strstr(model, "DSi"); i++) // not "DSi/3DS", which is probably a DSi
        if (strstr(model, k_3ds[i].name))
            return k_3ds[i].min;
    // By brightness, from the lowest to the highest.
    if (strstr(model, "DSi XL") || strstr(model, "DSi LL"))
    {
        // 13 to 17 hours, 11 to 14, 9 to 11, 6 to 8, 4 to 5
        static const uint16_t t[6] = { 900, 900, 750, 600, 420, 270 }; // levels 1..5
        return t[DM_CLAMP(bl, 1, 5)];
    }
    if (strstr(model, "DSi") || dsi_mode)
    {
        // 9 to 14 hours, 8 to 12, 6 to 9, 4 to 6, 3 to 4
        static const uint16_t t[6] = { 690, 690, 600, 450, 300, 210 }; // levels 1..5
        return t[DM_CLAMP(bl, 1, 5)];
    }
    if (strstr(model, "Lite"))
    {
        // 15 to 19 hours, 10 to 15, 7 to 11, 5 to 8
        static const uint16_t t[6] = { 1020, 1020, 1020, 750, 540, 390 }; // 2..5 = levels 1..4
        return t[DM_CLAMP(bl, 1, 5)];
    }
    return 480; // original DS: 6 to 10 hours
}

void dm_battlog_analyze(const dm_battlog *log, dm_batt_health *h)
{
    memset(h, 0, sizeof(*h));
    if (log->n < 2)
        return;
    // Start: first sample that is full and not charging
    int start = -1;
    for (int i = 0; i < log->n; i++)
    {
        if (!log->s[i].charging && log->s[i].level >= 15)
        {
            start = i;
            break;
        }
    }
    if (start < 0)
    {
        dm_strlcpy(h->basis, "test did not start on a full battery", sizeof(h->basis));
        return;
    }
    // End: first sample at low level (DSi <= 3 = one bar, DS low) or
    // charger plugged in; otherwise the last sample if power was lost.
    int end = -1;
    for (int i = start + 1; i < log->n; i++)
    {
        if (log->s[i].charging)
        {
            end = i;
            dm_strlcpy(h->basis, "the charger was plugged in", sizeof(h->basis));
            break;
        }
        if (log->s[i].level <= 3)
        {
            end = i;
            h->complete = true;
            dm_strlcpy(h->basis, "full to low-battery warning", sizeof(h->basis));
            break;
        }
    }
    if (end < 0 && !log->finished)
    {
        end = log->n - 1;
        h->complete = true;
        dm_strlcpy(h->basis, "full until the console shut off", sizeof(h->basis));
    }
    if (end < 0)
    {
        end = log->n - 1;
        dm_strlcpy(h->basis, "stopped early (partial result)", sizeof(h->basis));
    }
    h->runtime_min = (uint32_t)(log->s[end].t_min10 - log->s[start].t_min10) / 10;
    h->nominal_min = dm_nominal_runtime_min(log->model, log->backlight, log->dsi_mode);
    // The low-battery warning arrives with some charge left; how much is not
    // documented, about 15% is assumed here.
    uint32_t nominal = h->nominal_min;
    if (strcmp(h->basis, "full to low-battery warning") == 0)
        nominal = nominal * 85 / 100;
    if (h->complete && nominal)
    {
        h->health_pct = (int)DM_MIN(120u, h->runtime_min * 100 / nominal);
        h->have_result = h->runtime_min >= 20;
    }
}

void dm_power_check(const dm_battery *b, const dm_batt_health *h, const dm_hwinfo *hw, const dm_console *c,
                    dm_section *s)
{
    if (!b->valid)
        sec_fail(s, 30, "Battery level could not be read");
    else if (b->ds_style)
    {
        if (b->level >= 8)
            sec_pass(s, "Battery level: HIGH (power LED green)");
        else
        {
            sec_warn(s, 10, "Battery level: LOW (power LED red)");
            sec_note(s, "Charge the console before long tests.");
        }
    }
    else if (b->bars < 0)
        sec_info(s, "Battery level: only known once the charger is unplugged");
    else
    {
        static const char *codes = "\x01\x03\x07\x0B\x0F";
        if (b->level == 0)
            sec_warn(s, 10, "Battery reports level 0 (empty or no battery)");
        else if (!strchr(codes, b->level))
            sec_info(s, "Unusual battery code %X", b->level);
        if (b->bars >= 3)
            sec_pass(s, "Battery: %d/4 bars (code %X)", b->bars, b->level);
        else if (b->bars >= 1)
            sec_info(s, "Battery: %d/4 bars (code %X)", b->bars, b->level);
        else
            sec_warn(s, 8, "Battery critically low (code %X)", b->level);
        sec_bar(s, ST_NONE, b->percent_approx, "Charge (approx.)");
    }
    if (b->valid)
    {
        if (b->charging)
            sec_info(s, "Charger connected%s", b->ds_style ? "" : " (charging)");
        else
            sec_kv(s, ST_NONE, "Charger", "not connected");
    }
    if (b->valid && b->ds_style)
        sec_note(s, "%s", c->dsi_family ? "In DS mode, only high or low can be read." : "A DS or DS Lite can only report high or low.");

    // Power management chip sanity (DS/DS Lite)
    if (hw->arm7_ok && hw->a7.pm_ok && !c->dsi_family)
    {
        uint8_t r0 = hw->a7.pm[0];
        if (!(r0 & 0x0C))
            sec_warn(s, 5, "Both backlights report OFF in PM register 0");
        if (hw->a7.pm[1] & 1)
            sec_info(s, "PM chip flags the battery as low");
    }
    if (c->has_bptwl && hw->a7.bptwl_ok)
        sec_kv(s, ST_NONE, "BPTWL battery", "%02X", hw->a7.bptwl[6]);

    sec_head(s, "Battery health estimate");
    if (h && h->have_result)
    {
        sec_kv(s, ST_NONE, "Measured", "%lu h %02lu min (%s)", (unsigned long)(h->runtime_min / 60),
               (unsigned long)(h->runtime_min % 60), h->basis);
        sec_kv(s, ST_NONE, "Expected new", "about %lu h %02lu min", (unsigned long)(h->nominal_min / 60),
               (unsigned long)(h->nominal_min % 60));
        sec_bar(s, ST_NONE, DM_MIN(h->health_pct, 100), "Capacity ~%d%%", h->health_pct);
        if (h->health_pct >= 80)
            sec_pass(s, "Battery holds a good charge (~%d%% of new)", h->health_pct);
        else if (h->health_pct >= 55)
        {
            sec_warn(s, 10, "Battery is wearing out (~%d%% of new)", h->health_pct);
            sec_note(s, "Plan a replacement battery.");
        }
        else
        {
            sec_fail(s, 25, "Battery is worn out (~%d%% of new)", h->health_pct);
            sec_note(s, "A new battery will restore runtime.");
        }
        sec_note(s, "Estimate only: based on DS Medic's runtime test vs. Nintendo's published battery life.");
    }
    else
    {
        bool tried = h && h->basis[0];
        sec_info(s, "%s", tried ? "No runtime result yet" : "No runtime test yet");
        if (tried)
            sec_note(s, "Last test: %s.", h->basis);
        sec_note(s, "Run All Tests > Power > Battery runtime test from a full charge to estimate its capacity.");
    }
}
