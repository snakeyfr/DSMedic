// DS Medic - the button test: every button, the D-pad and the lid switch.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

static const char k_title[] = "Buttons & Hinge";

// "Done" can only be tapped, or START and SELECT held: every button is being tested.
#define DONE_X 150
#define DONE_W 102

// ---------------------------------------------------------------------------
// the screens

// The console, with each button in the colour of what was seen of it so far.
static void top_draw(const dm_btn_test *t)
{
    art_look a = { .held = t->state & K_ALL_BUTTONS };
    art_box screen;
    int bounces = 0;
    char b[40];
    for (int i = 0; i < DM_BTN_COUNT; i++)
    {
        bounces += t->b[i].chatter;
        if (t->b[i].chatter)
            a.bad |= 1u << i;
        else if (t->b[i].seen)
            a.good |= 1u << i;
    }
    top_page(k_title);
    art_lower_half(SCR_TOP, 28, 32, 200, &a, &screen);
    snprintf(b, sizeof(b), "%d/%d", dm_btn_tested(t), DM_BTN_COUNT);
    ui_text_inside(SCR_TOP, &font_big, screen.x, screen.y + 8, screen.w, 30, C_ON_ACC, b);
    ui_text_inside(SCR_TOP, &font_small, screen.x, screen.y + 38, screen.w, 14, C_ON_ACC, "tested");

    ui_card(SCR_TOP, 8, 155, SCR_W - 16, 32);
    ui_icon(SCR_TOP, ICO_HINGE, UI_NORMAL, 18, 163, t->lid_closed ? C_ACC : t->lid_closes ? C_PASS : C_DIMMER);
    phrase(b, sizeof(b), "Lid: %s", t->lid_closed ? "closed" : t->lid_closes ? "works " G_CHECK : "open");
    ui_text(SCR_TOP, &font_bold, 40, 164, t->lid_closes ? C_PASS : C_TEXT, b);
    phrase(b, sizeof(b), "Bounces: %d", bounces);
    ui_text_right(SCR_TOP, &font_bold, SCR_W - 18, 164, bounces ? C_WARN : C_DIM, b);
}

static void row_draw(const dm_btn_stat *s, int i)
{
    const int x = 14 + i / 6 * 122, y = 57 + i % 6 * 16;
    const uint16_t c = s->chatter ? C_WARN : s->seen ? C_PASS : C_DIMMER;
    char v[24];
    if (s->down)
        ui_round(SCR_BOT, x - 5, y - 1, 116, 16, 5, C_SEL);
    ui_icon(SCR_BOT, s->chatter ? ICO_WARNING : s->seen ? ICO_OK : ICO_BUTTONS, UI_SMALL, x, y + 1, c);
    ui_text(SCR_BOT, &font_text, x + 17, y, s->seen ? C_TEXT : C_DIM, dm_btn_name(i));
    if (s->chatter)
        snprintf(v, sizeof(v), "%u (%u)", s->presses, s->chatter);
    else
        snprintf(v, sizeof(v), "%u", s->presses);
    ui_text_right(SCR_BOT, &font_text, x + 106, y, c, v);
}

static void bottom_draw(const dm_btn_test *t, int hold)
{
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    ui_text(SCR_BOT, &font_bold, 14, 9, C_ACC_L, "Press and release every button.");
    ui_text(SCR_BOT, &font_small, 14, 24, C_TEXT, "Close the lid for a moment, then open it.");
    ui_text(SCR_BOT, &font_small, 14, 37, C_DIM, "Tap quickly too: worn buttons bounce.");
    ui_hline(SCR_BOT, 14, 52, SCR_W - 28, C_LINE);
    for (int i = 0; i < DM_BTN_COUNT; i++)
        row_draw(&t->b[i], i);
    ui_para(SCR_BOT, &font_small, 6, FOOT_Y + 2, DONE_X - 12, 2, C_DIM, "Tap Done, or hold START and SELECT");
    button_draw(DONE_X, FOOT_Y + 2, DONE_W, FOOT_H - 5, NULL, "Done", true);
    if (hold > 0)
        ui_bar(SCR_BOT, DONE_X, FOOT_Y - 4, DONE_W, 5, hold, C_ACC, C_PANEL2);
}

// ---------------------------------------------------------------------------
// the test

// Changes with everything that is on the screens.
static uint32_t signature(const dm_btn_test *t, int hold)
{
    uint32_t h = t->state * 2654435761u ^ (uint32_t)t->lid_closes ^ ((uint32_t)hold << 20);
    for (int i = 0; i < DM_BTN_COUNT; i++)
        h = h * 31u + t->b[i].presses * 7u + t->b[i].chatter * 131u + (t->b[i].seen ? 1u : 0u);
    return h;
}

// Watches the buttons until the user is done.
static void watch(dm_btn_test *t)
{
    static uint16_t state[128];
    static uint32_t when[128];
    const uint32_t mask = K_ALL_BUTTONS | K_LID;
    uint64_t held_since = 0; // START and SELECT
    uint32_t drawn = 0;
    bool first = true;
    dm_btn_init(t, plat_in()->held & mask, (uint32_t)dm_time_us());
    for (;;)
    {
        const int n = plat_keys_burst(state, when, DM_ARRAY_LEN(state));
        for (int i = 0; i < n; i++)
            dm_btn_feed(t, state[i], 0x3FF, when[i]);
        plat_frame();
        const plat_input *in = plat_in();
        dm_btn_feed(t, in->held & mask, mask, (uint32_t)dm_time_us());
        const int hold = held_percent(&held_since, (in->held & (K_START | K_SELECT)) == (K_START | K_SELECT));
        if (hold >= 100 || hit(DONE_X, FOOT_Y, DONE_W, FOOT_H) || plat_quit_requested())
            return;
        const uint32_t now = signature(t, hold / 5);
        if (!first && now == drawn)
            continue;
        top_draw(t);
        bottom_draw(t, hold);
        if (first)
            plat_snapshot("buttons");
        first = false;
        drawn = now;
    }
}

// The names of the buttons that were never pressed. Returns how many there are.
static int missing_buttons(const dm_btn_test *t, char *out, size_t len)
{
    int n = 0;
    out[0] = 0;
    for (int i = 0; i < DM_BTN_COUNT; i++)
    {
        if (t->b[i].seen)
            continue;
        const size_t used = strlen(out);
        snprintf(out + used, len - used, "%s%s", n++ ? ", " : "", dm_btn_name(i));
    }
    return n;
}

static bool ask_missing(const char *names)
{
    char q[220];
    phrase(q, sizeof(q), "These buttons never registered:\n%s\n\nDid you press them during the test?", names);
    return ask_yes_no("Buttons not detected", q, "Yes, I did", "No, skip them");
}

bool test_buttons(bool deep)
{
    dm_btn_test t;
    char names[128];
    (void)deep;
    msg_box(k_title,
            "Every button is sampled hundreds of times per frame to catch worn switches that flicker "
            "(double presses).\n\nPress each button, close and open the lid once, then tap Done.");
    wait_release();
    plat_sleep_allowed(false); // closing the lid must not put the console to sleep
    const uint64_t start = dm_time_us();
    watch(&t);
    plat_sleep_allowed(true);
    const uint32_t secs = (uint32_t)((dm_time_us() - start) / 1000000);
    plat_snapshot("buttons_done");
    wait_release();

    const int missing = missing_buttons(&t, names, sizeof(names));
    if (missing == DM_BTN_COUNT && !t.lid_closes)
        return false; // nothing was pressed
    const bool dead = missing > 0 && missing < DM_BTN_COUNT && ask_missing(names);
    bool lid = t.lid_closes > 0;
    if (!lid && !t.lid_closed && missing < DM_BTN_COUNT)
        lid = ask_yes_no("Lid switch", "Closing the lid was not detected.\n\nDid you close the lid during the test?",
                         "Yes, closed it", "No, skip it");

    dm_section *s = sec_begin(SEC_INPUT);
    dm_btn_report(&t, dead, lid, s);
    sec_head(s, "Test details");
    sec_kv(s, ST_NONE, "Duration", "%lu s", (unsigned long)secs);
    sec_kv(s, ST_NONE, "Samples", "%lu", (unsigned long)t.samples);
    sec_end(s);
    return true;
}
