// DS Medic - the button test: every button, the D-pad and the lid switch.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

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
    phrase(b, sizeof(b), "Tested %d/%d", dm_btn_tested(t), DM_BTN_COUNT);
    ui_text_center(SCR_TOP, &font_small, 128, 132, C_TEXT, b);
    int bounces = 0;
    for (int i = 0; i < DM_BTN_COUNT; i++)
        bounces += t->b[i].chatter;
    phrase(b, sizeof(b), "Bounces: %d", bounces);
    ui_text_center(SCR_TOP, &font_small, 128, 145, bounces ? C_WARN : C_DIM, b);

    ui_clear(SCR_BOT, C_BG);
    phrase(b, sizeof(b), "%d/%d tested", dm_btn_tested(t), DM_BTN_COUNT);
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
            phrase(v, sizeof(v), "%u (%u bounce)", s->presses, s->chatter);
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
        phrase(q, sizeof(q), "These buttons never registered:\n%s\n\nDid you press them during the test?", missing);
        pressed_missing = ask_yes_no("Buttons not detected", q, "Yes, I did", "No, skip them");
    }
    bool lid_tested = t.lid_closes > 0;
    if (!lid_tested && !t.lid_closed && nmiss < DM_BTN_COUNT)
        lid_tested = ask_yes_no("Lid switch", "Closing the lid was not detected.\n\nDid you close the lid during the test?",
                                "Yes, closed it", "No, skip it");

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
