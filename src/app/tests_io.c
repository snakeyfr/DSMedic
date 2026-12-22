// DS Medic - interactive hardware tests: buttons & hinge, display, audio and
// cameras.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ===========================================================================
// Buttons & hinge

typedef struct
{
    int16_t x, y, w, h;
    bool round;
    const char *label;
} btn_shape;

static const btn_shape k_shape[DM_BTN_COUNT] = {
    [DM_BTN_A] = { 212, 112, 20, 20, true, "A" },
    [DM_BTN_B] = { 192, 132, 20, 20, true, "B" },
    [DM_BTN_SELECT] = { 76, 168, 48, 13, false, "SELECT" },
    [DM_BTN_START] = { 132, 168, 48, 13, false, "START" },
    [DM_BTN_RIGHT] = { 64, 112, 20, 20, false, G_RIGHT },
    [DM_BTN_LEFT] = { 24, 112, 20, 20, false, G_LEFT },
    [DM_BTN_UP] = { 44, 92, 20, 20, false, G_UP },
    [DM_BTN_DOWN] = { 44, 132, 20, 20, false, G_DOWN },
    [DM_BTN_R] = { 184, 62, 64, 14, false, "R" },
    [DM_BTN_L] = { 8, 62, 64, 14, false, "L" },
    [DM_BTN_X] = { 192, 92, 20, 20, true, "X" },
    [DM_BTN_Y] = { 172, 112, 20, 20, true, "Y" },
};

#define DONE_X 170
#define DONE_Y 142
#define DONE_W 80
#define DONE_H 26

static void btn_colors(const dm_btn_stat *b, uint16_t *fill, uint16_t *edge, uint16_t *txt)
{
    if (b->down)
    {
        *fill = C_ACC;
        *edge = C_ACC_L;
        *txt = C_BLACK;
    }
    else if (b->chatter)
    {
        *fill = ui_mix(C_WARN, C_BG, 150);
        *edge = C_WARN;
        *txt = C_WHITE;
    }
    else if (b->seen)
    {
        *fill = ui_mix(C_PASS, C_BG, 160);
        *edge = C_PASS;
        *txt = C_WHITE;
    }
    else
    {
        *fill = C_PANEL2;
        *edge = C_LINE;
        *txt = C_DIM;
    }
}

static void buttons_draw(const dm_btn_test *t, int hold)
{
    top_header();
    ui_rect(SCR_TOP, 44, 112, 20, 20, C_PANEL2); // D-pad hub
    for (int i = 0; i < DM_BTN_COUNT; i++)
    {
        const btn_shape *sh = &k_shape[i];
        uint16_t fill, edge, txt;
        btn_colors(&t->b[i], &fill, &edge, &txt);
        if (sh->round)
        {
            int r = sh->w / 2;
            ui_circle(SCR_TOP, sh->x + r, sh->y + r, r, fill, true);
            ui_circle(SCR_TOP, sh->x + r, sh->y + r, r, edge, false);
        }
        else
        {
            ui_rect(SCR_TOP, sh->x, sh->y, sh->w, sh->h, fill);
            ui_frame(SCR_TOP, sh->x, sh->y, sh->w, sh->h, edge);
        }
        int tw = ui_text_width(&font_small, sh->label);
        ui_text(SCR_TOP, &font_small, sh->x + (sh->w - tw) / 2, sh->y + (sh->h - 9) / 2, txt, sh->label);
    }
    // lid switch
    uint16_t lf = t->lid_closed ? C_ACC : (t->lid_closes ? ui_mix(C_PASS, C_BG, 160) : C_PANEL2);
    ui_round_rect(SCR_TOP, 98, 84, 60, 38, lf);
    ui_text_center(SCR_TOP, &font_bold, 128, 87, t->lid_closed ? C_BLACK : C_TEXT, "LID");
    ui_text_center(SCR_TOP, &font_small, 128, 106, t->lid_closed ? C_BLACK : C_DIM,
                   t->lid_closed ? "closed" : (t->lid_closes ? "works " G_CHECK : "open"));
    char b[40];
    snprintf(b, sizeof(b), "Tested %d/%d", dm_btn_tested(t), DM_BTN_COUNT);
    ui_text_center(SCR_TOP, &font_small, 128, 132, C_TEXT, b);
    int bounces = 0;
    for (int i = 0; i < DM_BTN_COUNT; i++)
        bounces += t->b[i].chatter;
    snprintf(b, sizeof(b), "Bounces: %d", bounces);
    ui_text_center(SCR_TOP, &font_small, 128, 145, bounces ? C_WARN : C_DIM, b);

    ui_clear(SCR_BOT, C_BG);
    snprintf(b, sizeof(b), "%d/%d tested", dm_btn_tested(t), DM_BTN_COUNT);
    bot_title("Buttons & Hinge", b);
    ui_text(SCR_BOT, &font_small, 6, 22, C_TEXT, "Press and release every button.");
    ui_text(SCR_BOT, &font_small, 6, 33, C_TEXT, "Close the lid for a moment, then open it.");
    ui_text(SCR_BOT, &font_small, 6, 44, C_DIM, "Tap quickly too: worn buttons bounce.");
    for (int i = 0; i < DM_BTN_COUNT; i++)
    {
        int x = 6 + (i / 6) * 126, y = 60 + (i % 6) * 13;
        const dm_btn_stat *s = &t->b[i];
        uint16_t c = s->chatter ? C_WARN : (s->seen ? C_PASS : C_DIM);
        ui_text(SCR_BOT, &font_small, x, y, c, s->chatter ? G_WARN : (s->seen ? G_CHECK : G_BULLET));
        ui_text(SCR_BOT, &font_small, x + 9, y, s->down ? C_ACC : C_TEXT, dm_btn_name(i));
        char v[24];
        if (s->chatter)
            snprintf(v, sizeof(v), "%u (%u bounce)", s->presses, s->chatter);
        else
            snprintf(v, sizeof(v), "%u", s->presses);
        ui_text_right(SCR_BOT, &font_small, x + 118, y, c, v);
    }
    ui_text(SCR_BOT, &font_small, 6, 142, C_DIMMER, "Count = presses seen");
    ui_text(SCR_BOT, &font_small, 6, 153, C_DIMMER, "Sampled ~1000x per frame");
    bot_button(DONE_X, DONE_Y, DONE_W, DONE_H, "Done", true);
    if (hold > 0)
        ui_bar(SCR_BOT, DONE_X, DONE_Y + DONE_H + 2, DONE_W, 4, hold * 100 / 120, C_ACC, C_PANEL2);
    bot_footer("Tap Done, or hold START+SELECT for 2 s");
}

static uint32_t btn_signature(const dm_btn_test *t, int hold)
{
    uint32_t h = t->state * 2654435761u ^ (uint32_t)t->lid_closes ^ ((uint32_t)hold << 20);
    for (int i = 0; i < DM_BTN_COUNT; i++)
        h = h * 31u + t->b[i].presses * 7u + t->b[i].chatter * 131u + (t->b[i].seen ? 1u : 0u);
    return h;
}

static void buttons_run(void)
{
    msg_box("Buttons & Hinge",
            "Every button is sampled hundreds of times per frame to catch worn switches that flicker "
            "(double presses).\n\nPress each button, close and open the lid once, then tap Done.");
    wait_release();
    plat_sleep_allowed(false); // closing the lid must not put the console to sleep
    const uint32_t mask = K_ALL_BUTTONS | K_LID;
    dm_btn_test t;
    dm_btn_init(&t, plat_in()->held & mask, (uint32_t)dm_time_us());
    uint64_t start = dm_time_us();
    int hold = 0;
    uint32_t last_sig = 0xFFFFFFFFu;
    static uint16_t st[128];
    static uint32_t ts[128];
    for (;;)
    {
        int n = plat_keys_burst(st, ts, 128);
        for (int i = 0; i < n; i++)
            dm_btn_feed(&t, st[i], 0x3FF, ts[i]);
        plat_frame();
        const plat_input *in = plat_in();
        dm_btn_feed(&t, in->held & mask, mask, (uint32_t)dm_time_us());
        if ((in->held & (K_START | K_SELECT)) == (K_START | K_SELECT))
            hold++;
        else
            hold = 0;
        if (hold >= 120 || hit(DONE_X, DONE_Y, DONE_W, DONE_H) || plat_quit_requested())
            break;
        uint32_t sig = btn_signature(&t, hold / 6);
        if (sig != last_sig)
        {
            bool first = last_sig == 0xFFFFFFFFu;
            buttons_draw(&t, hold);
            if (first)
                plat_snapshot("buttons");
            last_sig = sig;
        }
    }
    plat_sleep_allowed(true);
    uint32_t secs = (uint32_t)((dm_time_us() - start) / 1000000);
    plat_snapshot("buttons_done");
    wait_release();

    char missing[128] = "";
    int nmiss = 0;
    for (int i = 0; i < DM_BTN_COUNT; i++)
    {
        if (t.b[i].seen)
            continue;
        size_t l = strlen(missing);
        snprintf(missing + l, sizeof(missing) - l, "%s%s", nmiss ? ", " : "", dm_btn_name(i));
        nmiss++;
    }
    bool pressed_missing = false;
    if (nmiss > 0 && nmiss < DM_BTN_COUNT)
    {
        char q[220];
        snprintf(q, sizeof(q), "These buttons never registered:\n%s\n\nDid you press them during the test?", missing);
        pressed_missing = ask_yes_no("Buttons not detected", q, "Yes, I did", "No, skip them");
    }
    bool lid_tested = t.lid_closes > 0;
    if (!lid_tested && !t.lid_closed && nmiss < DM_BTN_COUNT)
        lid_tested = ask_yes_no("Lid switch", "Closing the lid was not detected.\n\nDid you close the lid during the test?",
                                "Yes, I closed it", "No, skip it");

    dm_section *s = sec_begin(SEC_INPUT);
    if (nmiss == DM_BTN_COUNT && t.lid_closes == 0)
    {
        sec_skip(s, "No buttons were pressed");
        sec_unscored(s);
    }
    else
        dm_btn_report(&t, pressed_missing, lid_tested, s);
    sec_head(s, "Test details");
    sec_kv(s, ST_NONE, "Duration", "%lu s", (unsigned long)secs);
    sec_kv(s, ST_NONE, "Samples", "%lu", (unsigned long)t.samples);
    sec_end(s);
}

static void rerun_buttons(int idx)
{
    (void)idx;
    buttons_run();
}

void test_buttons(void)
{
    buttons_run();
    view_section(&A.sec[SEC_INPUT], rerun_buttons);
}

// ===========================================================================
// Display

typedef void (*pattern_fn)(int scr);

static void pat_fill(int scr, uint16_t c)
{
    ui_clear(scr, c);
}
static void pat_red(int scr)
{
    pat_fill(scr, RGB15C(255, 0, 0));
}
static void pat_green(int scr)
{
    pat_fill(scr, RGB15C(0, 255, 0));
}
static void pat_blue(int scr)
{
    pat_fill(scr, RGB15C(0, 0, 255));
}
static void pat_white(int scr)
{
    pat_fill(scr, C_WHITE);
}
static void pat_black(int scr)
{
    pat_fill(scr, C_BLACK);
}
static void pat_gray(int scr)
{
    pat_fill(scr, RGB15C(128, 128, 128));
}

static void pat_bars(int scr)
{
    static const uint16_t c[8] = {
        RGB15C(255, 255, 255), RGB15C(255, 255, 0), RGB15C(0, 255, 255), RGB15C(0, 255, 0),
        RGB15C(255, 0, 255),   RGB15C(255, 0, 0),   RGB15C(0, 0, 255),   RGB15C(0, 0, 0),
    };
    for (int i = 0; i < 8; i++)
        ui_rect(scr, i * 32, 0, 32, SCR_H, c[i]);
}

static void pat_gradient(int scr)
{
    // 32 steps per channel: a missing step means a dead colour bit/line
    for (int x = 0; x < SCR_W; x++)
    {
        int v = x * 32 / SCR_W;
        uint16_t gray = (uint16_t)(v | (v << 5) | (v << 10) | 0x8000);
        ui_vline(scr, x, 0, 48, gray);
        ui_vline(scr, x, 48, 48, (uint16_t)(v | 0x8000));
        ui_vline(scr, x, 96, 48, (uint16_t)((v << 5) | 0x8000));
        ui_vline(scr, x, 144, 48, (uint16_t)((v << 10) | 0x8000));
    }
}

static void pat_checker(int scr)
{
    uint16_t *fb = ui_fb(scr);
    for (int y = 0; y < SCR_H; y++)
        for (int x = 0; x < SCR_W; x++)
            fb[y * SCR_W + x] = ((x ^ y) & 1) ? C_WHITE : C_BLACK;
    ui_mark(scr);
}

static void pat_border(int scr)
{
    ui_clear(scr, C_BLACK);
    ui_frame(scr, 0, 0, SCR_W, SCR_H, C_WHITE);
    ui_frame(scr, 2, 2, SCR_W - 4, SCR_H - 4, RGB15C(255, 0, 0));
    for (int x = 16; x < SCR_W; x += 16)
        ui_vline(scr, x, 4, SCR_H - 8, RGB15C(64, 64, 64));
    for (int y = 16; y < SCR_H; y += 16)
        ui_hline(scr, 4, y, SCR_W - 8, RGB15C(64, 64, 64));
    ui_line(scr, 0, 0, SCR_W - 1, SCR_H - 1, C_ACC);
    ui_line(scr, SCR_W - 1, 0, 0, SCR_H - 1, C_ACC);
}

static const struct
{
    const char *name;
    const char *look;
    pattern_fn fn;
} k_patterns[] = {
    { "Red", "Look for dark or bright dots.", pat_red },
    { "Green", "Look for dark or bright dots.", pat_green },
    { "Blue", "Look for dark or bright dots.", pat_blue },
    { "White", "Dark dots = dead pixels. Check for yellow tint or dim corners.", pat_white },
    { "Black", "Bright dots = stuck pixels. Look for light bleed.", pat_black },
    { "Gray", "Should be even. Blotches or bands mean pressure damage.", pat_gray },
    { "Colour bars", "Eight clean bars: white, yellow, cyan, green, magenta, red, blue, black.", pat_bars },
    { "Gradients", "Four smooth ramps. Missing steps or bands = a bad colour line.", pat_gradient },
    { "Checkerboard", "Fine pattern. Flicker or crawling lines mean a cable or LCD fault.", pat_checker },
    { "Edges & grid", "The white border must touch every edge. Lines should be straight.", pat_border },
};
#define NPAT ((int)DM_ARRAY_LEN(k_patterns))

static bool show_patterns(void)
{
    int i = 0;
    bool redraw = true;
    uint32_t shown_at = 0;
    bool label = true;
    for (;;)
    {
        if (redraw)
        {
            k_patterns[i].fn(SCR_TOP);
            k_patterns[i].fn(SCR_BOT);
            if (label)
            {
                char b[48], look[2][64];
                int nl = ui_wrap(k_patterns[i].look, 38, look, 2);
                int y = 161 - nl * 11;
                ui_round_rect(SCR_BOT, 8, y, 240, 184 - y, C_PANEL);
                snprintf(b, sizeof(b), "%d/%d  %s", i + 1, NPAT, k_patterns[i].name);
                ui_text(SCR_BOT, &font_bold, 14, y + 2, C_ACC_L, b);
                for (int k = 0; k < nl; k++)
                    ui_text(SCR_BOT, &font_small, 14, y + 18 + k * 11, C_TEXT, look[k]);
            }
            plat_snapshot(k_patterns[i].name);
            redraw = false;
            shown_at = plat_frames();
        }
        plat_frame();
        const plat_input *in = plat_in();
        // the label hides after 3 s so the whole screen can be inspected
        if (label && plat_frames() - shown_at > 180)
        {
            label = false;
            redraw = true;
        }
        if ((in->down & (K_A | K_RIGHT | K_TOUCH)))
        {
            if (++i >= NPAT)
                return true;
            label = true;
            redraw = true;
        }
        if ((in->down & K_LEFT) && i > 0)
        {
            i--;
            label = true;
            redraw = true;
        }
        if (in->down & K_Y)
        {
            label = !label;
            redraw = true;
        }
        if (in->down & K_B)
            return false;
    }
}

static void big_number(int scr, const char *title, int n, const char *sub)
{
    ui_clear(scr, C_BG);
    ui_text_center(scr, &font_bold, SCR_W / 2, 60, C_ACC_L, title);
    char b[8];
    snprintf(b, sizeof(b), "%d", n);
    ui_text_center(scr, &font_big, SCR_W / 2, 84, C_WHITE, b);
    ui_text_center(scr, &font_small, SCR_W / 2, 120, C_DIM, sub);
}

static bool backlight_test(bool *responded, int *levels_tested)
{
    int orig = plat_backlight_get();
    int levels[6];
    int nl = 0;
    const char *what;
    if (A.hw.dsi_mode)
    {
        for (int l = 1; l <= 5; l++)
            levels[nl++] = l;
        what = "5 brightness levels";
    }
    else if (orig >= 2 && orig <= 5 && A.con.model != DM_MODEL_DS)
    {
        for (int l = 2; l <= 5; l++)
            levels[nl++] = l;
        what = "4 brightness levels";
    }
    else
    {
        levels[nl++] = 0;
        levels[nl++] = 5;
        what = "backlight off, then on";
    }
    char msg[200];
    snprintf(msg, sizeof(msg),
             "The screens will step through %s, about one second each.\n\nWatch whether the brightness changes "
             "every time.",
             what);
    if (!ask_yes_no("Backlight test", msg, "Start", "Skip"))
        return false;
    for (int i = 0; i < nl; i++)
    {
        big_number(SCR_TOP, "Backlight level", levels[i], levels[i] == 0 ? "(off)" : "");
        big_number(SCR_BOT, "Backlight level", levels[i], levels[i] == 0 ? "(off)" : "");
        plat_snapshot("backlight");
        plat_frame();
        plat_backlight(levels[i]);
        for (int f = 0; f < (levels[i] == 0 ? 60 : 75); f++)
            plat_frame();
    }
    plat_backlight(orig > 0 ? orig : 5);
    *levels_tested = nl;
    *responded = ask_yes_no("Backlight test", "Did the brightness change at every step, evenly on both screens?",
                            "Yes", "No");
    return true;
}

static void display_run(void)
{
    msg_box("Display test",
            "Both screens will show test patterns.\n\nA or tap: next pattern\nLeft: previous\nY: hide/show the "
            "label\nB: stop\n\nLook closely for dead or stuck pixels, lines, stains and uneven colours.");
    wait_release();
    bool completed = show_patterns();
    wait_release();
    dm_section *s = sec_begin(SEC_DISPLAY);
    if (!completed)
    {
        sec_skip(s, "Pattern test stopped early");
        sec_unscored(s);
        sec_end(s);
        return;
    }
    sec_head(s, "Panels");
    bool pixels = ask_yes_no("Display test", "Did you see any dead (dark) or stuck (bright) pixels on either screen?",
                             "Yes", "No");
    if (pixels)
    {
        bool many = ask_yes_no("Display test", "More than 3 bad pixels, or a cluster of them?", "Yes", "No");
        if (many)
            sec_warn(s, 20, "Several dead/stuck pixels reported");
        else
            sec_warn(s, 8, "A few dead/stuck pixels reported");
        sec_note(s, "Dead pixels cannot be repaired, only by replacing the screen. Stuck pixels sometimes recover: "
                    "try the Stuck Pixel Fixer in Repair Mode.");
    }
    else
        sec_pass(s, "No dead or stuck pixels reported");
    A.pixels_reported = pixels;
    bool faults = ask_yes_no("Display test",
                             "Did any pattern show lines, wrong or missing colours, flicker or a shifted image?",
                             "Yes", "No");
    if (faults)
    {
        sec_fail(s, 35, "Lines, colour or flicker fault reported");
        sec_note(s, "This is usually a loose, dirty or damaged screen ribbon cable. Reseating it often helps.");
    }
    else
        sec_pass(s, "Colours, gradients and fine detail look correct");
    bool stains = ask_yes_no("Display test", "Any stains, dark patches, uneven light or yellow tint?", "Yes", "No");
    if (stains)
    {
        sec_warn(s, 10, "Stains or uneven backlight reported");
        sec_note(s, "Pressure marks or a worn backlight/diffuser layer.");
    }
    else
        sec_pass(s, "Even backlight, no stains reported");
    sec_head(s, "Backlight");
    bool ok = false;
    int nl = 0;
    if (backlight_test(&ok, &nl))
    {
        if (ok)
            sec_pass(s, nl == 2 ? "Backlight responds to both settings" : "Backlight responds to all %d settings", nl);
        else
        {
            sec_warn(s, 15, "Backlight did not respond to every setting");
            sec_note(s, "A dim or dead backlight can be a failing LED or a loose screen cable.");
        }
    }
    else
        sec_skip(s, "Backlight test skipped");
    sec_end(s);
}

static void rerun_display(int idx)
{
    (void)idx;
    display_run();
}

void test_display(void)
{
    display_run();
    view_section(&A.sec[SEC_DISPLAY], rerun_display);
}

// ===========================================================================
// Audio

static void audio_screen(const char *title, const char *l1, const char *l2)
{
    top_header();
    top_identity(58);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 100, C_ACC_L, title);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 120, C_TEXT, l1);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 134, C_DIM, l2);
    ui_clear(SCR_BOT, C_BG);
    bot_title("Audio Test", "");
    bot_footer("B: stop");
    plat_snapshot(title);
}

static void speaker_icon(int x, int y, bool on)
{
    uint16_t c = on ? C_ACC : C_DIMMER;
    ui_rect(SCR_BOT, x, y + 8, 10, 14, c);
    for (int i = 0; i < 10; i++)
        ui_vline(SCR_BOT, x + 10 + i, y + 8 - i, 14 + 2 * i, c);
    if (on)
        for (int r = 0; r < 3; r++)
            for (int a = -6; a <= 6; a++)
                ui_pixel(SCR_BOT, x + 26 + r * 6 + (a * a) / (12 + r * 4), y + 15 + a * (r + 2) / 2, C_ACC_L);
}

// Plays a tone; returns false when B was pressed.
static bool play_tone(int f0, int f1, int vol, int pan, int frames, const char *title, const char *where)
{
    audio_screen(title, where, "Turn the volume slider up.");
    int cx = pan < 32 ? 40 : (pan > 96 ? 180 : 110);
    for (int f = 0; f < frames; f++)
    {
        int freq = f0 + (f1 - f0) * f / DM_MAX(frames - 1, 1);
        plat_tone(freq, vol, pan);
        if ((f & 7) == 0)
        {
            ui_rect(SCR_BOT, 0, 40, SCR_W, 100, C_BG);
            speaker_icon(cx, 60, (f / 8) % 2 == 0);
            char b[24];
            snprintf(b, sizeof(b), "%d Hz", freq);
            ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 110, C_TEXT, b);
        }
        plat_frame();
        if (plat_in()->down & K_B)
        {
            plat_tone(0, 0, 0);
            return false;
        }
    }
    plat_tone(0, 0, 0);
    return true;
}

static void meter(int y, int level, int max, uint16_t c)
{
    int pct = max ? DM_CLAMP(level * 100 / max, 0, 100) : 0;
    ui_bar(SCR_BOT, 20, y, 216, 14, pct, c, C_PANEL2);
}

// Measures the mic for 'frames' frames. Returns false when B was pressed.
static bool mic_phase(int frames, const char *title, const char *l1, const char *l2, int *rms_avg, int *rms_max,
                      int *peak_max)
{
    audio_screen(title, l1, l2);
    int64_t sum = 0;
    int n = 0, rmax = 0, pmax = 0;
    for (int f = 0; f < frames; f++)
    {
        plat_frame();
        int pk, rms;
        if (plat_mic_level(&pk, &rms))
        {
            sum += rms;
            n++;
            if (rms > rmax)
                rmax = rms;
            if (pk > pmax)
                pmax = pk;
            ui_rect(SCR_BOT, 0, 30, SCR_W, 120, C_BG);
            ui_text(SCR_BOT, &font_small, 20, 40, C_DIM, "Level (RMS)");
            meter(52, rms, 8000, C_ACC);
            ui_text(SCR_BOT, &font_small, 20, 74, C_DIM, "Peak");
            meter(86, pk, 32767, pk > 30000 ? C_WARN : C_ACC_L);
            char b[48];
            snprintf(b, sizeof(b), "%d s left", (frames - f + 59) / 60);
            ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 120, C_TEXT, b);
        }
        if (plat_in()->down & K_B)
            return false;
    }
    *rms_avg = n ? (int)(sum / n) : 0;
    *rms_max = rmax;
    *peak_max = pmax;
    return true;
}

static void audio_run(void)
{
    if (!ask_yes_no("Audio test",
                    "Speakers: you will hear tones from the left, the right and both speakers, then answer what you "
                    "heard.\n\nMicrophone: stay quiet for a moment, then blow on the mic or say \"Aaah\".\n\nUnplug "
                    "headphones first.",
                    "Start", "Cancel"))
        return;
    dm_section *s = sec_begin(SEC_AUDIO);
    sec_head(s, "Speakers");
    bool stopped = false;
    static const struct
    {
        const char *name, *where, *question;
        int pan;
    } sp[2] = {
        { "Left speaker", "Playing on the LEFT speaker", "Did you hear the tone from the left speaker?", 0 },
        { "Right speaker", "Playing on the RIGHT speaker", "Did you hear the tone from the right speaker?", 127 },
    };
    for (int i = 0; i < 2 && !stopped; i++)
    {
        if (!play_tone(880, 880, 100, sp[i].pan, 90, sp[i].name, sp[i].where))
        {
            stopped = true;
            break;
        }
        if (ask_yes_no(sp[i].name, sp[i].question, "Yes", "No"))
            sec_pass(s, "%s works", sp[i].name);
        else
        {
            sec_fail(s, 25, "%s: no sound reported", sp[i].name);
            sec_note(s, "Check the volume slider and the headphone jack: a stuck jack switch mutes the speakers.");
        }
    }
    if (!stopped)
    {
        if (!play_tone(150, 6000, 90, 64, 180, "Frequency sweep", "Both speakers, low to high"))
            stopped = true;
        else if (ask_yes_no("Frequency sweep", "Did the sweep sound clean, without crackling, buzzing or cutting out?",
                            "Yes", "No"))
            sec_pass(s, "Clean sound across the range");
        else
        {
            sec_warn(s, 15, "Crackle, buzz or drop-outs reported");
            sec_note(s, "A torn speaker or a loose speaker wire. Crackle when moving the volume slider is a dirty "
                        "slider.");
        }
    }
    if (!stopped)
    {
        dm_mic_result m;
        memset(&m, 0, sizeof(m));
        m.started = plat_mic_start();
        if (m.started)
        {
            int avg, mx, pk;
            if (mic_phase(120, "Microphone: stay quiet", "Measuring the background noise...", "Please stay silent.", &avg,
                          &mx, &pk))
            {
                m.quiet_rms = avg;
                m.quiet_peak = pk;
                if (mic_phase(180, "Microphone: make noise", "Blow on the microphone or say \"Aaah\"",
                              "The mic is in the middle of the hinge.", &avg, &mx, &pk))
                {
                    m.loud_rms = mx;
                    m.loud_peak = pk;
                    m.readings = 1;
                }
                else
                    stopped = true;
            }
            else
                stopped = true;
            plat_mic_stop();
        }
        if (!stopped)
            dm_mic_report(&m, s);
    }
    if (stopped)
        sec_stopped(s, "Audio test stopped early");
    sec_end(s);
}

static void rerun_audio(int idx)
{
    (void)idx;
    audio_run();
}

void test_audio(void)
{
    audio_run();
    if (A.sec[SEC_AUDIO].ran)
        view_section(&A.sec[SEC_AUDIO], rerun_audio);
}

// ===========================================================================
// Cameras (DSi mode)

// Shows one camera until A is pressed. Returns false when the user stopped with
// B: then there is no result (r->tested is false).
static bool camera_preview(int which, dm_cam_result *r)
{
    memset(r, 0, sizeof(*r));
    r->tested = true;
    r->user_ok = -1;
    r->present = plat_cam_select(which);
    if (!r->present)
        return true;
    const char *name = which ? "Outer camera" : "Inner camera";
    ui_clear(SCR_BOT, C_BG);
    bot_title("Camera Test", name);
    ui_text(SCR_BOT, &font_small, 8, 30, C_TEXT, "The live picture is on the top screen.");
    ui_text(SCR_BOT, &font_small, 8, 42, C_TEXT, which ? "Point it at something bright."
                                                       : "It should show your face.");
    bot_button(60, 120, 136, 30, "A: Looks good / next", false);
    bot_footer("A: continue  B: stop");
    ui_clear(SCR_TOP, C_BLACK);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 90, C_ACC_L, "Starting camera...");
    plat_snapshot(which ? "camera_outer_start" : "camera_inner_start");
    uint16_t *fb = ui_fb(SCR_TOP);
    uint64_t t0 = dm_time_us();
    uint64_t first = 0, last = 0;
    int frames = 0;
    bool ready = false; // A counts once the picture has been there for a second
    for (int f = 0;; f++)
    {
        if (plat_cam_poll(fb))
        {
            for (int i = 0; i < SCR_W * SCR_H; i++)
                fb[i] |= 0x8000;
            ui_mark(SCR_TOP);
            if (!first)
                first = dm_time_us();
            last = dm_time_us();
            frames++;
        }
        plat_frame();
        const plat_input *in = plat_in();
        if (ready && ((in->down & K_A) || hit(60, 120, 136, 30)))
            break;
        if (in->down & K_B)
        {
            r->tested = false;
            return false;
        }
        if (!ready && frames > 0 && dm_time_us() - first >= 1000000)
        {
            ready = true;
            bot_button(60, 120, 136, 30, "A: Looks good / next", true);
        }
        // no picture after 4 s: give up on this camera
        if (frames == 0 && dm_time_us() - t0 > 4000000)
            break;
        // update stats display every second
        if (f % 60 == 59)
        {
            ui_rect(SCR_BOT, 8, 60, 240, 40, C_BG);
            uint32_t ms = (uint32_t)((last - first) / 1000);
            uint32_t fps10 = frames > 1 && ms ? (uint32_t)(frames - 1) * 10000u / ms : 0;
            char b[48];
            snprintf(b, sizeof(b), "%d frames, %lu.%lu fps", frames, (unsigned long)(fps10 / 10),
                     (unsigned long)(fps10 % 10));
            ui_text(SCR_BOT, &font_small, 8, 64, C_DIM, b);
        }
    }
    r->frames = frames > 1 ? frames - 1 : frames;
    r->ms = (uint32_t)((last - first) / 1000);
    if (frames > 0)
        dm_cam_frame_stats(fb, SCR_W, SCR_H, r);
    plat_snapshot(which ? "camera_outer" : "camera_inner");
    if (frames > 0)
    {
        char q[96];
        snprintf(q, sizeof(q), "Did the %s show a clear, live picture with normal colours?", which ? "outer camera" : "inner camera");
        r->user_ok = ask_yes_no(name, q, "Yes", "No") ? 1 : 0;
    }
    return true;
}

static void cameras_run(void)
{
    dm_section *s = sec_begin(SEC_CAMERA);
    if (!A.hw.dsi_mode)
    {
        sec_skip(s, "Cameras need DSi mode");
        sec_unscored(s);
        sec_end(s);
        return;
    }
    dm_cam_result in, out;
    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    work_begin("Cameras", "Powering on the cameras...");
    bool ok = plat_cam_init();
    work_end();
    if (!ok)
    {
        sec_fail(s, 50, "The camera hardware did not start");
        sec_note(s, "Both cameras share one connection; a damaged ribbon cable stops them both.");
        sec_end(s);
        return;
    }
    bool finished = camera_preview(0, &in) && camera_preview(1, &out);
    plat_cam_stop();
    wait_release();
    dm_cam_report(&in, &out, s);
    if (!finished)
        sec_stopped(s, "Camera test stopped early");
    sec_end(s);
}

static void rerun_cameras(int idx)
{
    (void)idx;
    cameras_run();
}

void test_cameras(void)
{
    cameras_run();
    view_section(&A.sec[SEC_CAMERA], rerun_cameras);
}
