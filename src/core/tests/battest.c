// DS Medic - the guided Battery Health Test: analysis and verdict.
// SPDX-License-Identifier: MIT
#include "battest.h"
#include "lang.h"

#include <stdio.h>

const char *dm_bverdict_name(dm_bverdict v)
{
    switch (v)
    {
    case DM_BV_GOOD:
        return "Good";
    case DM_BV_FAIR:
        return "Fair";
    case DM_BV_WORN:
        return "Worn";
    case DM_BV_REPLACE:
        return "Replace soon";
    default:
        return "Unknown";
    }
}

static bool load_known(const dm_battest *t)
{
    // a battery at least half charged (DS mode: HIGH), read in all three phases, without the charger
    return t->ran && !t->on_charger && t->load_bars >= 0 && t->after_bars >= 0 &&
           (t->ds_style ? t->rest_bars >= 4 : t->rest_bars >= 2);
}

int dm_battest_sag(const dm_battest *t)
{
    if (!load_known(t) || t->load_bars >= t->rest_bars || t->after_bars <= t->load_bars)
        return 0;
    // bars lost under load that came back: a voltage drop, not used charge
    int back = t->after_bars - t->load_bars;
    int lost = t->rest_bars - t->load_bars;
    return DM_MIN(back, lost);
}

static dm_bverdict runtime_verdict(const dm_batt_health *h)
{
    if (!h || !h->have_result)
        return DM_BV_UNKNOWN;
    if (h->health_pct >= 80)
        return DM_BV_GOOD;
    if (h->health_pct >= 55)
        return DM_BV_FAIR;
    return h->health_pct >= 35 ? DM_BV_WORN : DM_BV_REPLACE;
}

dm_bverdict dm_battery_verdict(const dm_battest *t, const dm_batt_health *h)
{
    dm_bverdict v = runtime_verdict(h);
    if (t && load_known(t))
    {
        int sag = dm_battest_sag(t);
        dm_bverdict lv = sag == 0 ? DM_BV_GOOD : (sag == 1 && !t->ds_style ? DM_BV_FAIR : DM_BV_WORN);
        if (lv > v)
            v = lv;
    }
    return v;
}

static void bars_text(const dm_battest *t, int bars, char *out, size_t len)
{
    if (bars < 0)
        phrase(out, len, "not read");
    else if (t->ds_style)
        snprintf(out, len, "%s", bars >= 4 ? "HIGH" : "LOW");
    else
        phrase(out, len, "%d/4 bars", bars);
}

// The score the runtime result already costs in dm_power_check.
static int runtime_penalty(const dm_batt_health *h)
{
    if (!h || !h->have_result || h->health_pct >= 80)
        return 0;
    return h->health_pct >= 55 ? 10 : 25;
}

void dm_battest_report(const dm_battest *t, const dm_batt_health *h, dm_section *s)
{
    if (!t->ran)
        return;
    sec_head(s, "Battery Health Test");
    char a[24], b[24], c[24];
    bars_text(t, t->rest_bars, a, sizeof(a));
    bars_text(t, t->load_bars, b, sizeof(b));
    bars_text(t, t->after_bars, c, sizeof(c));
    sec_kv(s, ST_NONE, "At rest", "%s", a);
    sec_kv(s, ST_NONE, "Under load", "%s (%lu s, full backlight, busy CPU)", b, (unsigned long)t->load_s);
    sec_kv(s, ST_NONE, "After a rest", "%s", c);
    if (t->on_charger)
        sec_info(s, "The charger was in, so the load test could not judge the battery");
    else if (!load_known(t))
    {
        sec_info(s, "The battery was too low for the load test: charge it and test again");
        sec_note(s, "The load test needs a battery that is at least half charged.");
    }
    else
    {
        int sag = dm_battest_sag(t);
        if (sag == 0 && t->load_bars < t->rest_bars)
            sec_info(s, "Lost a bar during the test (normal use, it did not come back)");
        else if (sag == 0)
            sec_pass(s, "Holds its voltage under load");
        else if (sag == 1 && !t->ds_style)
        {
            sec_warn(s, 0, "Drops a bar under load, back at rest");
            sec_note(s, "A small voltage drop under load: the battery is starting to wear.");
        }
        else
        {
            if (t->ds_style)
                sec_warn(s, 0, "Shows LOW under load, HIGH again at rest");
            else
                sec_warn(s, 0, "Drops %d bars under load, back at rest", sag);
            sec_note(s, "The voltage collapses under load, the sign of a worn battery. It can switch the console "
                        "off early even when it shows charge left.");
        }
    }
    if (t->charger == DM_CHG_SEEN)
        sec_pass(s, "The console sees the charger (charge port works)");
    else if (t->charger == DM_CHG_NOT_SEEN)
    {
        sec_fail(s, 25, "The console did not see the charger");
        sec_note(s, "Try another charger. If none works, the charge port is worn or loose, a common fault that a "
                    "repair shop can fix.");
    }
    else
        sec_kv(s, ST_NONE, "Charger", "not tested");

    dm_bverdict v = dm_battery_verdict(t, h);
    static const int k_pen[] = { 0, 0, 5, 15, 25 };
    int pen = DM_MAX(0, k_pen[v] - runtime_penalty(h));
    const char *basis = h && h->have_result ? "load and runtime tests" : "load test only";
    switch (v)
    {
    case DM_BV_GOOD:
        sec_pass(s, "Battery health: Good (%s)", basis);
        break;
    case DM_BV_FAIR:
        sec_warn(s, pen, "Battery health: Fair (%s)", basis);
        sec_note(s, "It still works well, but is no longer like new.");
        break;
    case DM_BV_WORN:
        sec_warn(s, pen, "Battery health: Worn (%s)", basis);
        sec_note(s, "Expect shorter play time. A new battery brings it back.");
        break;
    case DM_BV_REPLACE:
        sec_fail(s, pen, "Battery health: Replace soon (%s)", basis);
        sec_note(s, "The battery is worn out. A new one is cheap and easy to fit (a small screwdriver is enough on "
                    "most models).");
        break;
    default:
        sec_info(s, "Battery health: not known yet");
        break;
    }
    if (!(h && h->have_result))
        sec_note(s, "For a measured capacity, run All Tests > Power > Battery runtime test from a full charge.");
    if (v != DM_BV_UNKNOWN && h && h->have_result)
        sec_kv(s, ST_NONE, "Capacity", "about %d%% of a new battery", h->health_pct);
}
