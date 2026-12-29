// DS Medic - what the results of the clock accuracy, speaker and microphone,
// and hinge cable tests mean (the screens are in src/app/tests/).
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
        sec_fail(s, "The clock stopped: its seconds did not change");
        sec_note(s, "Run the Clock (RTC) check too. If it says the same, the clock chip or its crystal is faulty.");
        return;
    }
    int32_t ppm = dm_clockacc_ppm(c);
    int32_t d10 = dm_ppm_to_day10(ppm), a10 = iabs32(d10);
    bool fast = ppm >= 0;
    uint32_t secs = (uint32_t)((c->elapsed_us + 500000) / 1000000);
    sec_kv(s, ST_NONE, "Timed for", "%lu s against the CPU clock", (unsigned long)secs);
    sec_kv(s, ST_NONE, "Clock rate", "%+ld ppm", (long)ppm);
    sec_kv(s, ST_NONE, "Per day", fast ? "gains %ld.%ld s" : "loses %ld.%ld s", (long)(a10 / 10), (long)(a10 % 10));
    // Each change of the seconds is known to within edge_us, so only what goes
    // beyond that counts.
    int32_t a = iabs32(ppm), edges = 0;
    if (c->elapsed_us > 0)
    {
        edges = (int32_t)((uint64_t)c->edge_us * 2 * 1000000 / c->elapsed_us);
        sec_kv(s, ST_NONE, "Precision", "+/- %ld ppm", (long)edges);
    }
    if (a - edges <= DM_CLOCK_OFF_PPM)
        sec_pass(s, "The clock keeps time");
    else
    {
        sec_warn(s, fast ? "The clock gains about %ld s a day" : "The clock loses about %ld s a day", (long)((a10 + 5) / 10));
        sec_note(s, "That is more than two quartz crystals differ by. Run the 5 minute test to be sure. Repair Mode "
                    "can set the clock.");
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
        sec_fail(s, "Microphone capture could not start");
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
        sec_warn(s, "No tone reached the microphone");
        sec_note(s, "Turn the volume all the way up and try again. The Audio test checks the speakers and the "
                    "microphone on their own.");
        return;
    }
    if (hl && hr)
        sec_pass(s, "Both speakers and the microphone work");
    else if (hl || hr)
    {
        sec_warn(s, hl ? "Only the left speaker reached the microphone" : "Only the right speaker reached the microphone");
        sec_note(s, "Turn the volume all the way up and try again, and listen to both in the Audio test.");
    }
    else
    {
        sec_warn(s, "The tones only reached the microphone from both speakers");
        sec_note(s, "One speaker alone was too quiet. Turn the volume up and try again.");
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
        sec_fail(s, "A screen flickered while the lid moved");
        sec_note(s, "The top screen's cable runs through the hinge. It may be worn or loose. On a DS Lite it is part "
                    "of the screen and gets replaced together with it.");
    }
}

// ---------------------------------------------------------------------------
// Files that a Mac leaves on a card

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
    sec_head(s, "Files from a Mac");
    if (j->files + j->dirs == 0)
    {
        sec_pass(s, "No ._ or .DS_Store files");
        if (j->truncated)
            sec_note(s, "Only the first %lu files and folders were checked.", (unsigned long)j->scanned);
        return;
    }
    char sz[16];
    dm_fmt_size(sz, sizeof(sz), (uint64_t)j->clusters * (cluster_bytes ? cluster_bytes : 1));
    if (j->dirs)
        sec_info(s, "A Mac left %lu {1?file|files} and %lu {2?folder|folders} (%s)", (unsigned long)j->files,
                 (unsigned long)j->dirs, sz);
    else
        sec_info(s, "A Mac left %lu {1?file|files} (%s)", (unsigned long)j->files, sz);
    sec_note(s, "Names like ._game.nds and .DS_Store. A DS does not need them, and they do no harm. Repair Mode can "
                "move them away.");
    if (j->truncated)
        sec_note(s, "Only the first %lu files and folders were checked.", (unsigned long)j->scanned);
}
