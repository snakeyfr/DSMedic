// DS Medic - unit tests: every text can be read in every colour theme.
// SPDX-License-Identifier: MIT
#include <math.h>
#include <stdlib.h>

#include "tt.h"
#include "ui.h"

// The contrast of two colours after WCAG 2.2 (https://www.w3.org/TR/WCAG22/#dfn-contrast-ratio): 1 to 21
static double linear(int v5)
{
    const double c = v5 / 31.0;
    return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
}

static double luminance(uint16_t c)
{
    return 0.2126 * linear(c & 31) + 0.7152 * linear(c >> 5 & 31) + 0.0722 * linear(c >> 10 & 31);
}

static double contrast(uint16_t a, uint16_t b)
{
    const double la = luminance(a), lb = luminance(b);
    return (DM_MAX(la, lb) + 0.05) / (DM_MIN(la, lb) + 0.05);
}

// What stands on what
static const struct
{
    int text, on;
} k_pairs[] = {
    { P_TEXT, P_BG },      { P_TEXT, P_BG2 },    { P_TEXT, P_PANEL }, { P_TEXT, P_PANEL2 }, { P_DIM, P_BG },
    { P_DIM, P_BG2 },      { P_DIM, P_PANEL },   { P_DIM, P_PANEL2 }, { P_DIMMER, P_BG },   { P_DIMMER, P_PANEL },
    { P_ON_BAR, P_BAR },   { P_ON_ACC, P_ACC },  { P_ACC_L, P_BG },   { P_ACC_L, P_PANEL }, { P_ACC_L, P_PANEL2 },
    { P_ON_SEL, P_SEL },   { P_PASS, P_PANEL },  { P_WARN, P_PANEL }, { P_FAIL, P_PANEL },  { P_INFO, P_PANEL },
    { P_SKIP, P_PANEL },   { P_PASS, P_BG },     { P_WARN, P_BG },    { P_FAIL, P_BG },
};

static void check_look(const char *what, int hue)
{
    for (size_t i = 0; i < DM_ARRAY_LEN(k_pairs); i++)
    {
        const double c = contrast(ui_pal[k_pairs[i].text], ui_pal[k_pairs[i].on]);
        if (c < 4.5)
            fprintf(stderr, "  %s, hue %d: colour %d on %d has %.2f\n", what, hue, k_pairs[i].text, k_pairs[i].on, c);
        CHECK(c >= 4.5);
    }
}

static void test_contrast(void)
{
    ui_look(BASE_OCEAN, 0, 100, 0);
    CHECK(ui_is_light());
    check_look("ocean", 0);
    // the console's favourite colour can be any of 16, so every hue has to do
    static const int k_strengths[] = { 15, 70, 90, 100 };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_strengths); i++)
        for (int hue = 0; hue < 360; hue += 5)
        {
            ui_look(BASE_DARK, hue, k_strengths[i], hue);
            check_look("dark", hue);
            CHECK(!ui_is_light());
            ui_look(BASE_LIGHT, hue, k_strengths[i], hue);
            check_look("light", hue);
        }
}

static void test_mixing(void)
{
    const uint16_t a = RGB15C(255, 0, 80), b = RGB15C(0, 255, 80);
    CHECK_EQ(ui_mix(a, b, 0), a | 0x8000);
    CHECK_EQ(ui_mix(a, b, 256), b | 0x8000);
    CHECK_EQ(ui_mix(a, b, -5), a | 0x8000);
    for (int t = 0; t <= 256; t++)
    {
        const uint16_t m = ui_mix(a, b, t);
        CHECK_EQ(m >> 10 & 31, a >> 10 & 31); // the same in both: it stays
        CHECK(abs((m & 31) - 31 * (256 - t) / 256) <= 1);
        CHECK(abs((m >> 5 & 31) - 31 * t / 256) <= 1);
    }
}

const tt_case look_tests[] = {
    TT_CASE(test_contrast), TT_CASE(test_mixing), { NULL, NULL },
};
