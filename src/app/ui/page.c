// DS Medic - the bar at the top with the clock and the battery, the five tabs,
// the buttons at the bottom of a page, and taps.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// the top screen's bar

#define BAR_H 18
#define STATUS_X (SCR_W - 66) // the clock and the battery are right of this
static struct
{
    bool known;   // read at least once
    uint64_t at;  // when
    char clock[8];
    dm_battery battery;
    bool shown;   // a bar with them is on the screen
    uint32_t sum; // of its pixels
} T;

// Reads the clock and the battery, at most once a second. True when what they show changed.
static bool status_read(void)
{
    const uint64_t now = dm_time_us();
    if (T.known && now - T.at < 1000000)
        return false;
    char clock[8] = "";
    dm_battery b;
    dm_rtc_sample r;
    dm_datetime d;
    if (app_rtc_time(&r) && r.ok && dm_rtc_to_datetime(&r, &d))
        snprintf(clock, sizeof(clock), "%02d:%02d", d.hour, d.min);
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    const bool changed =
        !T.known || strcmp(clock, T.clock) != 0 || b.bars != T.battery.bars || b.charging != T.battery.charging;
    T.known = true;
    T.at = now;
    dm_strlcpy(T.clock, clock, sizeof(T.clock));
    T.battery = b;
    return changed;
}

// Of the bar's right end: another screen may have taken its place without a word.
static uint32_t status_sum(void)
{
    const uint16_t *fb = ui_fb(SCR_TOP);
    uint32_t h = 2166136261u;
    for (int y = 2; y < BAR_H - 2; y++)
        for (int x = STATUS_X; x < SCR_W; x++)
            h = (h ^ fb[y * SCR_W + x]) * 16777619u;
    return h;
}

static void battery_draw(int x, int y)
{
    const uint16_t c = C_ON_BAR;
    ui_round_edge(SCR_TOP, x, y, 18, 9, 2, c, C_BAR);
    ui_rect(SCR_TOP, x + 18, y + 3, 1, 3, c);
    const int bars = T.battery.bars;
    for (int i = 0; i < bars; i++)
        ui_rect(SCR_TOP, x + 2 + i * 4 - (i > 2), y + 2, 3, 5, c);
    if (T.battery.charging)
        ui_icon(SCR_TOP, ICO_POWER, UI_SMALL, x + (bars < 0 ? 3 : -11), y - 1, c);
}

static void status_draw(void)
{
    ui_rect(SCR_TOP, STATUS_X, 0, SCR_W - STATUS_X, BAR_H, C_BAR);
    if (T.known)
        battery_draw(SCR_W - 25, 4);
    if (T.clock[0])
        ui_text_right(SCR_TOP, &font_bold, SCR_W - (T.battery.charging && T.battery.bars >= 0 ? 38 : 30),
                      ui_middle(&font_bold, 0, BAR_H), C_ON_BAR, T.clock);
    T.shown = true;
    T.sum = status_sum();
}

void top_page(const char *title)
{
    ui_page(SCR_TOP);
    ui_rect(SCR_TOP, 0, 0, SCR_W, BAR_H, C_BAR);
    ui_hline(SCR_TOP, 0, BAR_H, SCR_W, ui_mix(C_BG, C_BAR, 100));
    ui_round(SCR_TOP, 5, 3, 12, 12, 3, C_ON_BAR); // the logo in small
    ui_rect(SCR_TOP, 10, 5, 2, 8, C_BAR);
    ui_rect(SCR_TOP, 7, 8, 8, 2, C_BAR);
    ui_text_fit(SCR_TOP, &font_bold, 22, ui_middle(&font_bold, 0, BAR_H), STATUS_X - 24, C_ON_BAR,
                title ? title : "DS Medic");
    T.shown = false;
    if (A.identified)
    {
        status_read();
        status_draw();
    }
}

void top_refresh(void)
{
    if (!T.shown || !status_read())
        return;
    if (status_sum() != T.sum)
        T.shown = false; // another screen is there now
    else
        status_draw();
}

void bot_page(void)
{
    ui_page(SCR_BOT);
}

// ---------------------------------------------------------------------------
// taps

bool hit(int x, int y, int w, int h)
{
    const plat_input *in = plat_in();
    if (!(in->down & K_TOUCH))
        return false;
    return in->px >= x && in->px < x + w && in->py >= y && in->py < y + h;
}

void wait_release(void)
{
    for (int i = 0; i < 600; i++)
    {
        plat_frame();
        if ((plat_in()->held & (K_ALL_BUTTONS | K_TOUCH)) == 0)
            return;
    }
}

int held_percent(uint64_t *since, bool held)
{
    if (!held)
        *since = 0;
    else if (!*since)
        *since = dm_time_us();
    return held ? (int)((dm_time_us() - *since) / 20000) : 0;
}

// ---------------------------------------------------------------------------
// tabs

static const struct
{
    const char *label;
    uint8_t icon;
} k_tabs[TAB_COUNT] = {
    [TAB_CHECK] = { "Check", ICO_HEART }, [TAB_TESTS] = { "Tests", ICO_TESTS }, [TAB_FIX] = { "Fix", ICO_WRENCH },
    [TAB_INFO] = { "Info", ICO_CONSOLE }, [TAB_MORE] = { "More", ICO_MORE },
};
#define TAB_W (SCR_W / TAB_COUNT)

void tabs_draw(page_tab open)
{
    ui_rect(SCR_BOT, 0, FOOT_Y, SCR_W, FOOT_H, C_PANEL);
    ui_hline(SCR_BOT, 0, FOOT_Y - 1, SCR_W, C_LINE);
    for (int i = 0; i < TAB_COUNT; i++)
    {
        const int x = i * TAB_W + (SCR_W % TAB_COUNT) / 2;
        const bool on = i == (int)open;
        if (on)
        {
            ui_round(SCR_BOT, x + 9, FOOT_Y + 1, TAB_W - 18, 16, 8, C_SEL);
            ui_rect(SCR_BOT, x + 9, FOOT_Y - 1, TAB_W - 18, 2, C_ACC);
        }
        ui_icon(SCR_BOT, k_tabs[i].icon, UI_NORMAL, x + (TAB_W - 16) / 2, FOOT_Y + 1, on ? C_ACC_L : C_DIMMER);
        ui_text_inside(SCR_BOT, &font_small, x, FOOT_Y + 16, TAB_W, 12, on ? C_ACC_L : C_DIM, k_tabs[i].label);
    }
}

int tabs_input(page_tab open)
{
    const plat_input *in = plat_in();
    if (in->down & K_R)
        return (open + 1) % TAB_COUNT;
    if (in->down & K_L)
        return (open + TAB_COUNT - 1) % TAB_COUNT;
    if (!hit(0, FOOT_Y - 1, SCR_W, FOOT_H + 1))
        return -1;
    const int i = DM_MIN(in->px / TAB_W, TAB_COUNT - 1);
    return i == (int)open ? -1 : i;
}

// ---------------------------------------------------------------------------
// buttons

static const char *key_name(uint32_t key)
{
    switch (key)
    {
        case K_A:
            return "A";
        case K_B:
            return "B";
        case K_X:
            return "X";
        case K_Y:
            return "Y";
        case K_L:
            return "L";
        case K_R:
            return "R";
        case K_START:
            return "START";
        case K_SELECT:
            return "SELECT";
        case K_L | K_R | K_A:
            return "L+R+A";
        default:
            return "";
    }
}

static int button_width(const ui_font *f, const char *key, const char *label)
{
    return (key ? ui_key_width(key) + 4 : 0) + ui_width(f, label);
}

static void button_font(int x, int y, int w, int h, const ui_font *f, const char *key, const char *label, bool main)
{
    if (ui_is_light())
        ui_round(SCR_BOT, x, y + 1, w, h, 7, ui_mix(C_BG2, main ? C_ACC_D : C_LINE, 160));
    ui_round_edge(SCR_BOT, x, y, w, h, 7, main ? C_ACC_D : C_LINE, main ? C_ACC : C_PANEL);
    const uint16_t text = main ? C_ON_ACC : C_TEXT;
#ifdef DM_SIM
    if (button_width(f, key, label) > w - 4)
        plat_text_issue("wider than its button", SCR_BOT, x, y, tr(label));
#endif
    int tx = x + (w - button_width(f, key, label)) / 2;
    if (key)
        tx = ui_key(SCR_BOT, tx, y + (h - 13) / 2, key, main ? C_ON_ACC : C_ACC_L, main ? C_ACC : C_PANEL) + 4;
    ui_text(SCR_BOT, f, tx, ui_middle(f, y, h), text, label);
}

void button_draw(int x, int y, int w, int h, const char *key, const char *label, bool main)
{
    button_font(x, y, w, h, button_width(&font_bold, key, label) > w - 8 ? &font_small : &font_bold, key, label, main);
}

#define BUTTON_GAP 4
#define BUTTON_Y (FOOT_Y + 2)
#define BUTTON_H (FOOT_H - 5)
#define BUTTONS_MAX 5

// Each button is as wide as its words need, and shares what is left with the others. Returns the font they fit in.
static const ui_font *buttons_place(const page_button *b, int n, int *x, int *w)
{
    static const ui_font *const k_fonts[] = { &font_bold, &font_small };
    const int room = SCR_W - 8 - (n - 1) * BUTTON_GAP;
    const ui_font *f = k_fonts[0];
    int need = 0;
    for (unsigned k = 0; k < DM_ARRAY_LEN(k_fonts); k++)
    {
        f = k_fonts[k];
        need = 0;
        for (int i = 0; i < n; i++)
            need += w[i] = button_width(f, key_name(b[i].key), b[i].label) + 8;
        if (need <= room)
            break;
    }
    int at = 4;
    for (int i = 0; i < n; i++)
    {
        w[i] += (room - need) / n;
        x[i] = at;
        at += w[i] + BUTTON_GAP;
    }
    return f;
}

void buttons_draw(const page_button *b, int n)
{
    int x[BUTTONS_MAX], w[BUTTONS_MAX];
    const ui_font *f = buttons_place(b, n, x, w);
    ui_page_part(SCR_BOT, FOOT_Y - 2, FOOT_H + 2);
    for (int i = 0; i < n; i++)
        button_font(x[i], BUTTON_Y, w[i], BUTTON_H, f, key_name(b[i].key), b[i].label, b[i].main);
}

uint32_t buttons_input(const page_button *b, int n)
{
    int x[BUTTONS_MAX], w[BUTTONS_MAX];
    buttons_place(b, n, x, w);
    for (int i = 0; i < n; i++)
        if ((plat_in()->down & b[i].key) || hit(x[i], BUTTON_Y, w[i], BUTTON_H))
            return b[i].key;
    return 0;
}
