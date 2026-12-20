// DS Medic - evaluation of the interactive hardware tests.
// SPDX-License-Identifier: MIT
#include "iotests.h"

#include <stdio.h>

// ---------------------------------------------------------------------------
// buttons

static const char *const k_btn_names[DM_BTN_COUNT] = {
    "A", "B", "SELECT", "START", "D-pad Right", "D-pad Left", "D-pad Up", "D-pad Down", "R", "L", "X", "Y",
};

const char *dm_btn_name(int i)
{
    return (i >= 0 && i < DM_BTN_COUNT) ? k_btn_names[i] : "?";
}

void dm_btn_init(dm_btn_test *t, uint32_t state, uint32_t now_us)
{
    memset(t, 0, sizeof(*t));
    t->state = state;
    t->t_start_us = t->t_last_us = now_us;
    for (int i = 0; i < DM_BTN_COUNT; i++)
    {
        if (state & (1u << i))
        {
            t->b[i].down = true;
            t->b[i].held_at_start = true;
            t->b[i].press_start_us = now_us;
        }
    }
    t->lid_closed = t->lid_closed_at_start = (state >> DM_BTN_LID_BIT) & 1;
}

void dm_btn_feed(dm_btn_test *t, uint32_t state, uint32_t valid, uint32_t now_us)
{
    uint32_t merged = (t->state & ~valid) | (state & valid);
    t->samples++;
    for (int i = 0; i < DM_BTN_COUNT; i++)
    {
        uint32_t bit = 1u << i;
        if (!(valid & bit))
            continue;
        dm_btn_stat *b = &t->b[i];
        bool d = (merged & bit) != 0;
        if (d && !b->down)
        {
            // contact made
            bool had_release = b->last_release_us != 0;
            uint32_t gap = now_us - b->last_release_us;
            if (had_release && gap < DM_BOUNCE_MIN_US)
            {
                // Sub-millisecond contact noise: every switch does this a
                // little and games never see it. Not counted.
            }
            else if (had_release && gap < DM_CHATTER_US)
            {
                // Bounce: the switch re-made contact right after letting
                // go. Treat it as a continuation of the previous press.
                b->chatter++;
            }
            else
            {
                b->presses++;
                b->press_start_us = now_us;
            }
            if (had_release && gap >= DM_BOUNCE_MIN_US && (b->shortest_gap_us == 0 || gap < b->shortest_gap_us))
                b->shortest_gap_us = gap;
            b->down = true;
            b->seen = true;
        }
        else if (!d && b->down)
        {
            b->down = false;
            uint32_t held_ms = (now_us - b->press_start_us) / 1000;
            if (held_ms > b->longest_hold_ms)
                b->longest_hold_ms = held_ms;
            b->last_release_us = now_us ? now_us : 1;
            if (b->seen)
                b->released = true;
        }
        if (b->down)
        {
            uint32_t held_ms = (now_us - b->press_start_us) / 1000;
            if (held_ms > b->longest_hold_ms)
                b->longest_hold_ms = held_ms;
        }
    }
    // A D-pad is a rocker: opposite directions cannot close together unless
    // the membrane or contacts are damaged/dirty. Count each onset once.
    const uint32_t lr = (1u << DM_BTN_LEFT) | (1u << DM_BTN_RIGHT);
    const uint32_t ud = (1u << DM_BTN_UP) | (1u << DM_BTN_DOWN);
    if ((merged & lr) == lr && (t->state & lr) != lr)
        t->opposite_lr++;
    if ((merged & ud) == ud && (t->state & ud) != ud)
        t->opposite_ud++;
    // lid switch
    const uint32_t lid = 1u << DM_BTN_LID_BIT;
    if (valid & lid)
    {
        bool c = (merged & lid) != 0;
        if (c && !t->lid_closed)
            t->lid_closed = true;
        else if (!c && t->lid_closed)
        {
            t->lid_closed = false;
            t->lid_closes++;
        }
    }
    t->state = merged;
    t->t_last_us = now_us;
}

int dm_btn_tested(const dm_btn_test *t)
{
    int n = 0;
    for (int i = 0; i < DM_BTN_COUNT; i++)
        if (t->b[i].seen && t->b[i].released)
            n++;
    return n;
}

void dm_btn_report(const dm_btn_test *t, bool user_pressed_missing, bool lid_tested, dm_section *s)
{
    int tested = 0, missing = 0, bouncy = 0, stuck = 0;
    char missing_list[96] = "";
    sec_head(s, "Buttons");
    for (int i = 0; i < DM_BTN_COUNT; i++)
    {
        const dm_btn_stat *b = &t->b[i];
        const char *name = k_btn_names[i];
        bool is_stuck = b->down && b->longest_hold_ms >= DM_STUCK_MS && !b->released;
        if (is_stuck)
        {
            stuck++;
            sec_kv(s, ST_FAIL, name, "held down for %lu s without release: stuck?",
                   (unsigned long)(b->longest_hold_ms / 1000));
            sec_penalty(s, 20);
            continue;
        }
        if (!b->seen)
        {
            missing++;
            size_t l = strlen(missing_list);
            snprintf(missing_list + l, sizeof(missing_list) - l, "%s%s", l ? ", " : "", name);
            if (user_pressed_missing)
            {
                sec_kv(s, ST_FAIL, name, "no response when pressed");
                sec_penalty(s, 20);
            }
            else
                sec_kv(s, ST_SKIP, name, "not tested");
            continue;
        }
        tested++;
        char gap[32] = "";
        if (b->shortest_gap_us)
            snprintf(gap, sizeof(gap), ", fastest re-press %lu ms", (unsigned long)(b->shortest_gap_us / 1000));
        if (b->chatter == 0)
            sec_kv(s, ST_PASS, name, "%u press%s, clean%s", b->presses, b->presses == 1 ? "" : "es",
                   b->presses > 1 ? gap : "");
        else if (b->chatter <= 2)
        {
            bouncy++;
            sec_kv(s, ST_WARN, name, "%u press%s, %u bounce%s", b->presses, b->presses == 1 ? "" : "es", b->chatter,
                   b->chatter == 1 ? "" : "s");
            sec_penalty(s, 6);
        }
        else
        {
            bouncy++;
            sec_kv(s, ST_FAIL, name, "%u press%s, %u bounces (double inputs)", b->presses,
                   b->presses == 1 ? "" : "es", b->chatter);
            sec_penalty(s, 15);
        }
    }
    sec_kv(s, ST_NONE, "Tested", "%d of %d buttons", tested, DM_BTN_COUNT);
    if (bouncy)
    {
        sec_note(s, "Bounce = the switch flickered off and on within 25 ms, faster than a finger can. Worn or "
                    "dirty contacts cause double presses; cleaning or a new membrane usually fixes it.");
    }
    if (missing && !user_pressed_missing)
        sec_note(s, "Not pressed during the test: %s.", missing_list);
    if (missing && user_pressed_missing)
        sec_note(s, "Buttons that never respond usually have a worn conductive pad or a dirty contact.");

    sec_head(s, "D-pad");
    if (t->opposite_lr || t->opposite_ud)
    {
        sec_warn(s, 10, "Opposite directions registered together (%u left+right, %u up+down)", t->opposite_lr,
                 t->opposite_ud);
        sec_note(s, "A rocking D-pad cannot press both sides. Debris or a damaged membrane can short them.");
    }
    else if (t->b[DM_BTN_LEFT].seen || t->b[DM_BTN_UP].seen)
        sec_pass(s, "No impossible direction combinations");
    else
        sec_skip(s, "D-pad not tested");

    sec_head(s, "Hinge / lid switch");
    if (t->lid_closes > 0)
        sec_pass(s, "Lid close detected and released (%u time%s)", t->lid_closes, t->lid_closes == 1 ? "" : "s");
    else if (t->lid_closed)
    {
        sec_warn(s, 10, "Lid switch still reads closed");
        sec_note(s, "If the lid is open, the hinge sensor is stuck: the console may go to sleep by itself.");
    }
    else if (lid_tested)
    {
        sec_fail(s, 15, "Closing the lid was not detected");
        sec_note(s, "The console may not sleep when closed (worn hinge switch or magnet).");
    }
    else
        sec_skip(s, "Lid switch not tested");
    if (t->lid_closed_at_start)
        sec_note(s, "The lid read as closed when the test started.");

    if (stuck)
        sec_note(s, "A stuck button can be a sticky membrane or a short on the board.");
}

// ---------------------------------------------------------------------------
// microphone

static uint32_t ilog2_q16(uint32_t x)
{
    // log2(x) in 16.16 fixed point, x >= 1
    uint32_t ip = 0;
    while ((x >> ip) > 1)
        ip++;
    // normalise mantissa to [1,2) in Q30
    uint64_t m = ((uint64_t)x << 30) >> ip;
    uint32_t frac = 0;
    for (int b = 15; b >= 0; b--)
    {
        m = (m * m) >> 30;
        if (m >= (2ull << 30))
        {
            m >>= 1;
            frac |= 1u << b;
        }
    }
    return (ip << 16) | frac;
}

int dm_db20_10(uint32_t num, uint32_t den)
{
    if (den == 0)
        den = 1;
    if (num == 0)
        num = 1;
    int64_t l = (int64_t)ilog2_q16(num) - (int64_t)ilog2_q16(den); // Q16 log2 of the ratio
    // 20*log10(r) = 20*log10(2)*log2(r) = 6.0206*log2(r); tenths -> 60.206
    int64_t v = l * 60206 / 1000; // still Q16
    return (int)((v >= 0 ? v + 32768 : v - 32768) / 65536);
}

void dm_mic_report(const dm_mic_result *m, dm_section *s)
{
    sec_head(s, "Microphone");
    if (!m->started)
    {
        sec_fail(s, 30, "Microphone capture could not start");
        return;
    }
    sec_kv(s, ST_NONE, "Quiet level", "RMS %d, peak %d", m->quiet_rms, m->quiet_peak);
    sec_kv(s, ST_NONE, "Sound level", "RMS %d, peak %d", m->loud_rms, m->loud_peak);
    int gain10 = dm_db20_10((uint32_t)DM_MAX(m->loud_rms, 1), (uint32_t)DM_MAX(m->quiet_rms, 1));
    sec_kv(s, ST_NONE, "Response", "%+d.%d dB above the quiet level", gain10 / 10, (gain10 < 0 ? -gain10 : gain10) % 10);
    bool noisy = m->quiet_rms > 2500 || m->quiet_peak >= 30000;
    if (m->loud_peak < 1200 && m->loud_rms < 300)
    {
        sec_fail(s, 40, "No sound picked up");
        sec_note(s, "The microphone, its wire or its connector may be broken or unplugged.");
    }
    else if (gain10 < 60)
    {
        sec_warn(s, 15, "Very weak response to sound (%d.%d dB)", gain10 / 10, (gain10 < 0 ? -gain10 : gain10) % 10);
        sec_note(s, "Blocked mic hole or a weak microphone. Try again closer to the mic.");
    }
    else
        sec_pass(s, "Microphone responds to sound");
    if (noisy)
    {
        sec_warn(s, 10, "Lots of noise while silent (RMS %d)", m->quiet_rms);
        sec_note(s, "Crackling or hum often comes from a loose microphone connector.");
    }
}

// ---------------------------------------------------------------------------
// cameras

void dm_cam_frame_stats(const uint16_t *px, int w, int h, dm_cam_result *r)
{
    uint64_t sum = 0, sum2 = 0;
    int mn = 255, mx = 0;
    int dead = 0;
    for (int y = 0; y < h; y++)
    {
        int row_max = 0;
        for (int x = 0; x < w; x++)
        {
            uint16_t c = px[y * w + x];
            int r5 = c & 31, g5 = (c >> 5) & 31, b5 = (c >> 10) & 31;
            // Rec.601 luma, 5-bit -> 8-bit
            int l = (r5 * 77 + g5 * 150 + b5 * 29) * 255 / (31 * 256);
            sum += (uint64_t)l;
            sum2 += (uint64_t)(l * l);
            if (l < mn)
                mn = l;
            if (l > mx)
                mx = l;
            if (l > row_max)
                row_max = l;
        }
        if (row_max < 4)
            dead++;
    }
    uint32_t n = (uint32_t)(w * h);
    if (n == 0)
        return;
    int mean = (int)(sum / n);
    int64_t var = (int64_t)(sum2 / n) - (int64_t)mean * mean;
    int sd = 0;
    while ((int64_t)(sd + 1) * (sd + 1) <= var)
        sd++;
    r->mean_luma = mean;
    r->sd_luma = sd;
    r->min_luma = mn;
    r->max_luma = mx;
    // Black rows only matter when the rest of the picture is lit.
    r->dead_lines = (mean > 30 && dead < h) ? dead : 0;
}

static void cam_one(const char *name, const dm_cam_result *c, dm_section *s)
{
    sec_head(s, "%s camera", name);
    if (!c->tested)
    {
        sec_skip(s, "Not tested");
        return;
    }
    if (!c->present)
    {
        sec_fail(s, 35, "%s camera did not respond", name);
        sec_note(s, "The camera or its ribbon cable may be disconnected or broken.");
        return;
    }
    if (c->frames <= 0)
    {
        sec_fail(s, 35, "No picture received from the %s camera", name);
        return;
    }
    uint32_t fps10 = c->ms ? (uint32_t)c->frames * 10000u / c->ms : 0;
    sec_kv(s, ST_NONE, "Frame rate", "%lu.%lu fps (%d frames)", (unsigned long)(fps10 / 10), (unsigned long)(fps10 % 10),
           c->frames);
    sec_kv(s, ST_NONE, "Brightness", "average %d, range %d-%d, contrast %d", c->mean_luma, c->min_luma, c->max_luma,
           c->sd_luma);
    if (fps10 < 50)
        sec_warn(s, 10, "Very slow frame rate");
    if (c->mean_luma < 8 && c->sd_luma < 3)
    {
        sec_warn(s, 15, "The picture is completely black");
        sec_note(s, "Lens covered, too dark, or a dead image sensor. Point it at a light and retest.");
    }
    else if (c->sd_luma < 2)
    {
        sec_warn(s, 15, "The picture is one flat colour");
        sec_note(s, "A healthy sensor always shows some detail or noise.");
    }
    if (c->dead_lines > 2)
        sec_warn(s, 10, "%d black lines across the picture", c->dead_lines);
    if (c->user_ok == 1)
        sec_pass(s, "Picture confirmed by you");
    else if (c->user_ok == 0)
    {
        sec_fail(s, 25, "You reported a bad picture");
        sec_note(s, "Lines, wrong colours or noise point to a damaged camera or ribbon cable.");
    }
    else if (fps10 >= 50 && c->sd_luma >= 2)
        sec_pass(s, "The camera delivers live images");
}

void dm_cam_report(const dm_cam_result *inner, const dm_cam_result *outer, dm_section *s)
{
    cam_one("Inner", inner, s);
    cam_one("Outer", outer, s);
}
