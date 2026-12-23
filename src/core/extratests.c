// DS Medic - "More Tests": result analysis (the screens are in
// src/app/tests/more_tests.c).
// SPDX-License-Identifier: MIT
#include "extratests.h"

#include <stdio.h>
#include <string.h>

static int32_t iabs32(int32_t v)
{
    return v < 0 ? -v : v;
}

// ---------------------------------------------------------------------------
// clock accuracy

int32_t dm_clockacc_ppm(const dm_clockacc *c)
{
    if (!c->ran || c->stopped || c->elapsed_us == 0)
        return 0;
    int64_t el = (int64_t)c->elapsed_us;
    int64_t gained = c->rtc_s * 1000000 - el; // microseconds the RTC gained
    int64_t num = gained * 1000000;
    num += num >= 0 ? el / 2 : -el / 2; // round to the nearest ppm
    return (int32_t)(num / el);
}

int32_t dm_ppm_to_day10(int32_t ppm)
{
    // 1 ppm = 0.0864 s a day = 0.864 tenths
    int64_t v = (int64_t)ppm * 864;
    v += v >= 0 ? 500 : -500;
    return (int32_t)(v / 1000);
}

void dm_clockacc_report(const dm_clockacc *c, dm_section *s)
{
    if (!c->ran)
        return;
    sec_head(s, "Clock accuracy");
    if (c->stopped)
    {
        sec_fail(s, 40, "The clock stopped: its seconds did not change");
        sec_note(s, "The real-time clock is not running. Run the Clock (RTC) check; if it says the same, the clock "
                    "chip or its crystal is faulty.");
        return;
    }
    int32_t ppm = dm_clockacc_ppm(c);
    int32_t d10 = dm_ppm_to_day10(ppm), a10 = iabs32(d10);
    bool fast = ppm >= 0;
    uint32_t secs = (uint32_t)((c->elapsed_us + 500000) / 1000000);
    sec_kv(s, ST_NONE, "Timed for", "%lu s against the CPU clock", (unsigned long)secs);
    sec_kv(s, ST_NONE, "Clock rate", "%+ld ppm", (long)ppm);
    sec_kv(s, ST_NONE, "Per day", fast ? "gains %ld.%ld s" : "loses %ld.%ld s", (long)(a10 / 10), (long)(a10 % 10));
    int32_t a = iabs32(ppm);
    int32_t day_s = (a10 + 5) / 10;                              // whole seconds a day, as shown above
    int32_t month = (int32_t)(((int64_t)a * 2592 + 500) / 1000); // seconds in 30 days
    if (month >= 60)
        sec_kv(s, ST_NONE, "Per month", fast ? "gains about %ld min %02ld s" : "loses about %ld min %02ld s",
               (long)(month / 60), (long)(month % 60));
    else
        sec_kv(s, ST_NONE, "Per month", fast ? "gains about %ld s" : "loses about %ld s", (long)month);
    // each edge is known to within edge_us: a rate this close to zero cannot
    // be told apart from good time, so only what is beyond it counts
    int32_t edges = 0;
    if (c->elapsed_us > 0)
    {
        edges = (int32_t)((uint64_t)c->edge_us * 2 * 1000000 / c->elapsed_us);
        // the CPU crystal adds about 50 ppm
        sec_kv(s, ST_NONE, "Precision", "about +/- %lu ppm", (unsigned long)(edges + 50));
    }
    int32_t judged = a > edges ? a - edges : 0;
    if (judged <= 150)
    {
        sec_pass(s, "Clock keeps good time");
        if (a > 150)
            sec_note(s, "The difference measured is within this test's precision, so it does not count. The 5 "
                        "minute test gives a closer figure.");
    }
    else if (judged <= 600)
    {
        sec_warn(s, 10, fast ? "Clock gains about %ld s a day" : "Clock loses about %ld s a day", (long)day_s);
        sec_note(s, "A watch crystal drifts with heat and age. Set the clock now and then (Repair Mode can). If it "
                    "keeps drifting this much, the 32 kHz crystal by the clock chip may be failing.");
    }
    else
    {
        sec_fail(s, 25, fast ? "Clock gains %ld s a day: far off" : "Clock loses %ld s a day: far off", (long)day_s);
        sec_note(s, "A clock this far off has a damaged crystal, or stops for moments now and then (a loose battery "
                    "connector can do that).");
    }
}

// ---------------------------------------------------------------------------
// speakers to microphone

bool dm_audioloop_heard(int quiet, int level)
{
    if (quiet < 0)
        quiet = 0;
    return level >= quiet * 2 && level - quiet >= 100;
}

static void loop_kv(dm_section *s, const char *key, int quiet, int level)
{
    int up = level - quiet;
    if (dm_audioloop_heard(quiet, level))
        sec_kv(s, ST_NONE, key, "level %d (+%d)", level, up);
    else
        sec_kv(s, ST_NONE, key, "level %d (not heard)", level);
}

void dm_audioloop_report(const dm_audioloop *a, dm_section *s)
{
    if (!a->ran)
        return;
    sec_head(s, "Speakers to microphone");
    if (!a->mic_ok)
    {
        sec_fail(s, 20, "Microphone capture could not start");
        return;
    }
    sec_kv(s, ST_NONE, "Quiet room", "level %d", a->quiet);
    loop_kv(s, "Left speaker", a->quiet, a->left);
    loop_kv(s, "Right speaker", a->quiet, a->right);
    loop_kv(s, "Both speakers", a->quiet, a->both);
    bool hl = dm_audioloop_heard(a->quiet, a->left);
    bool hr = dm_audioloop_heard(a->quiet, a->right);
    bool hb = dm_audioloop_heard(a->quiet, a->both);
    if (!hl && !hr && !hb)
    {
        if (a->quiet < 10)
        {
            sec_warn(s, 15, "The microphone picked up no sound at all");
            sec_note(s, "The microphone may be dead or unplugged. The Audio test checks it on its own.");
        }
        else
        {
            sec_warn(s, 10, "No test tone reached the microphone");
            sec_note(s, "Turn the volume all the way up and try again. If you heard the tones, the microphone may be "
                        "weak; if you did not, check the speakers in the Audio test.");
        }
        return;
    }
    if (hl && hr)
    {
        int il = a->left - a->quiet, ir = a->right - a->quiet;
        int lo = DM_MIN(il, ir), hi = DM_MAX(il, ir);
        if (lo * 4 < hi)
        {
            bool left_weak = il < ir;
            sec_warn(s, 15, "The %s speaker is much quieter than the %s", left_weak ? "left" : "right",
                     left_weak ? "right" : "left");
            sec_note(s, "A weak or torn speaker, or a loose speaker wire. Listen to it in the Audio test.");
        }
        else
            sec_pass(s, "Both speakers and the microphone work");
    }
    else if (hl || hr)
    {
        sec_warn(s, 20, "Only the %s speaker reached the microphone", hl ? "left" : "right");
        sec_note(s, "The %s speaker may be dead or its wire loose. Listen to it in the Audio test.", hl ? "right" : "left");
    }
    else
    {
        sec_warn(s, 10, "Tones reached the microphone only from both speakers");
        sec_note(s, "Each speaker alone was too quiet to hear. Turn the volume up and try again.");
    }
    sec_note(s, "An automatic test: a noisy room can upset it.");
}

// ---------------------------------------------------------------------------
// stability

uint32_t dm_stability_word(uint32_t round, uint32_t i)
{
    // a 32-bit integer hash (multiplies and shifts keep the CPU busy too)
    uint32_t x = (round + 1u) * 0x9E3779B9u ^ (i * 0x85EBCA6Bu) ^ 0xA5A5A5A5u;
    x ^= x >> 16;
    x *= 0x7FEB352Du;
    x ^= x >> 15;
    x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

uint32_t dm_stability_chunk(uint32_t *chunk, size_t words, uint32_t old, uint32_t round)
{
    volatile uint32_t *p = chunk;
    uint32_t bad = 0;
    if (old != DM_STAB_NONE)
        for (size_t i = 0; i < words; i++)
            if (p[i] != dm_stability_word(old, (uint32_t)i))
                bad++;
    uint32_t sum_a = 0, sum_b = 0;
    for (size_t i = 0; i < words; i++)
    {
        uint32_t w = dm_stability_word(round, (uint32_t)i);
        p[i] = w;
        sum_a += w ^ (uint32_t)i;
    }
    for (size_t i = words; i-- > 0;)
    {
        uint32_t w = p[i];
        sum_b += w ^ (uint32_t)i;
        if (w != dm_stability_word(round, (uint32_t)i))
            bad++;
    }
    if (sum_a != sum_b && bad == 0)
        bad = 1; // the sums disagree although every word compared equal: a calculation error
    return bad;
}

void dm_stability_report(const dm_stability *r, dm_section *s)
{
    if (!r->ran)
        return;
    sec_head(s, "Stability (burn-in)");
    if (r->cancelled && r->seconds < 20 && r->errors == 0)
    {
        sec_skip(s, "Stopped after %lu s: too short to tell", (unsigned long)r->seconds);
        return;
    }
    sec_kv(s, ST_NONE, "Ran for", "%lu min %02lu s%s", (unsigned long)(r->seconds / 60),
           (unsigned long)(r->seconds % 60), r->cancelled ? " (stopped early)" : "");
    sec_kv(s, ST_NONE, "Work done", "%lu rounds over %lu KB", (unsigned long)r->rounds, (unsigned long)r->kb);
    if (r->batt0 >= 0 && r->batt1 >= 0)
        sec_kv(s, ST_NONE, "Battery", "%d%% at the start, %d%% at the end%s", r->batt0, r->batt1,
               r->charging ? " (charging)" : "");
    if (r->temp_ok)
    {
        char a[16], b[16];
        dm_fmt_tenths(a, sizeof(a), r->temp0, false);
        dm_fmt_tenths(b, sizeof(b), r->temp1, false);
        sec_kv(s, ST_NONE, "Temperature", "%s C at the start, %s C at the end", a, b);
    }
    if (r->errors == 0)
        sec_pass(s, "No errors under full load");
    else
    {
        sec_fail(s, 40, "%lu {1?error|errors} under load (first in round %lu)", (unsigned long)r->errors,
                 (unsigned long)r->first_bad);
        sec_note(s, "Errors under load point to failing memory, overheating or an unsteady power supply. Let the "
                    "console cool down and run the test again: errors that come back mean a hardware fault.");
    }
}

// ---------------------------------------------------------------------------
// hinge cable

void dm_hinge_report(const dm_hinge *h, dm_section *s)
{
    if (!h->ran)
        return;
    sec_head(s, "Hinge cable");
    if (h->answer == 0)
        sec_pass(s, "Both screens stayed steady while the lid moved");
    else
    {
        sec_fail(s, 30, "A screen flickered while the lid moved");
        sec_note(s, "The ribbon cables through the hinge are worn or loose, a common fault on the DS Lite. Reseating "
                    "or replacing the cable (or the top screen with its cable) fixes it.");
    }
}

// ---------------------------------------------------------------------------
// macOS junk files

dm_junk dm_junk_kind(const char *name, bool is_dir, bool at_root, const uint8_t *head, size_t n)
{
    if (!name || !name[0])
        return DM_JUNK_NONE;
    if (is_dir)
    {
        static const char *const k_dirs[] = { ".Trashes", ".Spotlight-V100", ".fseventsd", ".TemporaryItems" };
        if (!at_root)
            return DM_JUNK_NONE;
        for (size_t i = 0; i < DM_ARRAY_LEN(k_dirs); i++)
            if (strcmp(name, k_dirs[i]) == 0)
                return DM_JUNK_MACDIR;
        return DM_JUNK_NONE;
    }
    if (name[0] == '.' && name[1] == '_' && name[2])
    {
        static const uint8_t k_ad[4] = { 0x00, 0x05, 0x16, 0x07 };
        return head && n >= 4 && memcmp(head, k_ad, 4) == 0 ? DM_JUNK_APPLEDOUBLE : DM_JUNK_NONE;
    }
    if (strcmp(name, ".DS_Store") == 0)
    {
        static const uint8_t k_ds[8] = { 0, 0, 0, 1, 'B', 'u', 'd', '1' };
        return head && n >= 8 && memcmp(head, k_ds, 8) == 0 ? DM_JUNK_DSSTORE : DM_JUNK_NONE;
    }
    return DM_JUNK_NONE;
}

void dm_junk_report(const dm_junkscan *j, uint32_t cluster_bytes, dm_section *s)
{
    if (!j->ran)
        return;
    sec_head(s, "macOS junk files");
    if (j->files + j->dirs == 0)
    {
        sec_pass(s, "No macOS junk files");
        if (j->truncated)
            sec_note(s, "Only the first %lu files and folders were checked.", (unsigned long)j->scanned);
        return;
    }
    char sz[16];
    dm_fmt_size(sz, sizeof(sz), (uint64_t)j->clusters * (cluster_bytes ? cluster_bytes : 1));
    if (j->dirs)
        sec_warn(s, 1, "macOS junk files: %lu {1?file|files}, %lu {2?folder|folders}", (unsigned long)j->files,
                 (unsigned long)j->dirs);
    else
        sec_warn(s, 1, "macOS junk files: %lu {1?file|files}", (unsigned long)j->files);
    sec_note(s, "A Mac leaves ._ and .DS_Store files on cards it copies to. Some menus list them as games that do "
                "not start, and each takes a whole cluster (%s in all). Repair Mode can move them away.",
             sz);
    if (j->truncated)
        sec_note(s, "Only the first %lu files and folders were checked.", (unsigned long)j->scanned);
}
