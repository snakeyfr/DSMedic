// DS Medic - the colours. Three looks were put together by hand: Ocean, Mint
// and Pink. Every other colour is made from Mint (light) or Pink (dark) by
// turning the hue; the colours that mean something (good, look at this, bad)
// stay as they are.
// SPDX-License-Identifier: MIT
#include "ui.h"

#include <string.h>

// Every text has a contrast of 4.5 to 1 or more with what it stands on, as WCAG 2.2 asks for
// (https://www.w3.org/TR/WCAG22/#contrast-minimum). tests/unit/test_look.c checks that for every colour theme.
static const uint16_t k_ocean[P_COUNT] = {
    [P_BG] = RGB15C(0xEC, 0xF3, 0xFA),     [P_BG2] = RGB15C(0xD2, 0xE2, 0xF2),
    [P_PANEL] = RGB15C(0xFF, 0xFF, 0xFF),  [P_PANEL2] = RGB15C(0xDC, 0xE8, 0xF5),
    [P_LINE] = RGB15C(0xB2, 0xC8, 0xE0),   [P_BAR] = RGB15C(0x12, 0x2E, 0x58),
    [P_ON_BAR] = RGB15C(0xFF, 0xFF, 0xFF), [P_TEXT] = RGB15C(0x12, 0x22, 0x3C),
    [P_DIM] = RGB15C(0x38, 0x4C, 0x68),    [P_DIMMER] = RGB15C(0x50, 0x64, 0x80),
    [P_ACC] = RGB15C(0x0C, 0x5C, 0xBC),    [P_ACC_L] = RGB15C(0x0A, 0x50, 0xA6),
    [P_ACC_D] = RGB15C(0x0A, 0x3C, 0x80),  [P_ON_ACC] = RGB15C(0xFF, 0xFF, 0xFF),
    [P_SEL] = RGB15C(0xB4, 0xE2, 0xF4),    [P_ON_SEL] = RGB15C(0x0C, 0x1C, 0x34),
    [P_PASS] = RGB15C(0x0C, 0x74, 0x2C),   [P_WARN] = RGB15C(0x92, 0x52, 0x00),
    [P_FAIL] = RGB15C(0xBC, 0x20, 0x18),   [P_INFO] = RGB15C(0x08, 0x64, 0x7C),
    [P_SKIP] = RGB15C(0x58, 0x64, 0x74),
};
#define LIGHT_HUE 152
static const uint16_t k_light[P_COUNT] = {
    [P_BG] = RGB15C(0xF0, 0xF8, 0xF4),     [P_BG2] = RGB15C(0xD8, 0xEC, 0xE3),
    [P_PANEL] = RGB15C(0xFF, 0xFF, 0xFF),  [P_PANEL2] = RGB15C(0xDF, 0xF0, 0xE8),
    [P_LINE] = RGB15C(0xB8, 0xD8, 0xCA),   [P_BAR] = RGB15C(0x08, 0x7C, 0x50),
    [P_ON_BAR] = RGB15C(0xFF, 0xFF, 0xFF), [P_TEXT] = RGB15C(0x18, 0x2B, 0x24),
    [P_DIM] = RGB15C(0x3C, 0x54, 0x4A),    [P_DIMMER] = RGB15C(0x56, 0x6C, 0x62),
    [P_ACC] = RGB15C(0x08, 0x7C, 0x50),    [P_ACC_L] = RGB15C(0x07, 0x6B, 0x46),
    [P_ACC_D] = RGB15C(0x05, 0x5E, 0x3D),  [P_ON_ACC] = RGB15C(0xFF, 0xFF, 0xFF),
    [P_SEL] = RGB15C(0xC4, 0xE8, 0xD8),    [P_ON_SEL] = RGB15C(0x10, 0x24, 0x1C),
    [P_PASS] = RGB15C(0x0C, 0x74, 0x2C),   [P_WARN] = RGB15C(0x92, 0x52, 0x00),
    [P_FAIL] = RGB15C(0xBC, 0x20, 0x18),   [P_INFO] = RGB15C(0x18, 0x5C, 0xAC),
    [P_SKIP] = RGB15C(0x5C, 0x6A, 0x64),
};
#define DARK_HUE 331
static const uint16_t k_dark[P_COUNT] = {
    [P_BG] = RGB15C(0x20, 0x12, 0x1C),     [P_BG2] = RGB15C(0x10, 0x08, 0x0E),
    [P_PANEL] = RGB15C(0x2C, 0x1A, 0x26),  [P_PANEL2] = RGB15C(0x3C, 0x24, 0x34),
    [P_LINE] = RGB15C(0x5A, 0x34, 0x4C),   [P_BAR] = RGB15C(0x38, 0x18, 0x2C),
    [P_ON_BAR] = RGB15C(0xFF, 0xF0, 0xF8), [P_TEXT] = RGB15C(0xF8, 0xEC, 0xF4),
    [P_DIM] = RGB15C(0xC4, 0xA8, 0xBA),    [P_DIMMER] = RGB15C(0xA0, 0x84, 0x96),
    [P_ACC] = RGB15C(0xFF, 0x4F, 0xA3),    [P_ACC_L] = RGB15C(0xFF, 0xA8, 0xD4),
    [P_ACC_D] = RGB15C(0xB8, 0x1E, 0x6E),  [P_ON_ACC] = RGB15C(0x18, 0x04, 0x10),
    [P_SEL] = RGB15C(0x60, 0x28, 0x4C),    [P_ON_SEL] = RGB15C(0xFF, 0xFF, 0xFF),
    [P_PASS] = RGB15C(0x4C, 0xE0, 0x7A),   [P_WARN] = RGB15C(0xFF, 0xC2, 0x3D),
    [P_FAIL] = RGB15C(0xFF, 0x78, 0x70),   [P_INFO] = RGB15C(0x7C, 0xCC, 0xFF),
    [P_SKIP] = RGB15C(0xA4, 0xA0, 0xA4),
};
uint16_t ui_pal[P_COUNT];
static bool g_light;

bool ui_is_light(void)
{
    return g_light;
}

uint16_t ui_mix(uint16_t a, uint16_t b, int t)
{
    if (t <= 0)
        return a | 0x8000;
    if (t >= 256)
        return b | 0x8000;
    // All three channels in one multiplication: with green moved up by 16 bits, each of them has five free bits above
    // it. That is enough for 32 steps, as many as a channel has itself.
    enum { SPREAD = 0x03E07C1F, HALF = 0x02004010 };
    const uint32_t n = (uint32_t)(t + 4) >> 3;
    const uint32_t from = (a | (uint32_t)a << 16) & SPREAD, to = (b | (uint32_t)b << 16) & SPREAD;
    const uint32_t mixed = ((from * (32 - n) + to * n + HALF) >> 5) & SPREAD;
    return (uint16_t)(0x8000 | mixed | mixed >> 16);
}

typedef struct
{
    int h, s, v; // the hue in 1536ths of a turn, the others 0 to 255
} hsv;

static hsv to_hsv(uint16_t c)
{
    const int r = (c & 31) * 255 / 31, g = (c >> 5 & 31) * 255 / 31, b = (c >> 10 & 31) * 255 / 31;
    const int max = DM_MAX(r, DM_MAX(g, b)), min = DM_MIN(r, DM_MIN(g, b)), d = max - min;
    if (!d)
        return (hsv){ 0, 0, max };
    const int h = max == r ? (g - b) * 256 / d : max == g ? 512 + (b - r) * 256 / d : 1024 + (r - g) * 256 / d;
    return (hsv){ (h + 1536) % 1536, d * 255 / max, max };
}

static uint16_t from_hsv(hsv c)
{
    const int sector = c.h / 256, part = c.h % 256;
    const int p = c.v * (255 - c.s) / 255;
    const int q = c.v * (255 - c.s * part / 256) / 255, t = c.v * (255 - c.s * (255 - part) / 256) / 255;
    switch (sector)
    {
        case 0:
            return RGB15C(c.v, t, p);
        case 1:
            return RGB15C(q, c.v, p);
        case 2:
            return RGB15C(p, c.v, t);
        case 3:
            return RGB15C(p, q, c.v);
        case 4:
            return RGB15C(t, p, c.v);
        default:
            return RGB15C(c.v, p, q);
    }
}

// How much light a colour gives, 0 to 3844: the weights of Rec. 709, and squares because the numbers of a colour are
// not even steps of light (WCAG counts it a little finer).
static int light_of(uint16_t c)
{
    const int r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;
    return (r * r * 54 + g * g * 183 + b * b * 19) / 64;
}

// The same colour in another hue. Green looks brighter than blue: the brightness is put right afterwards, so that a
// text can be read as well as in the colour it was drawn in.
static uint16_t turned(uint16_t c, int degrees, int strength)
{
    hsv h = to_hsv(c);
    if (!h.s)
        return c;
    const int want = light_of(c), off = want / 24 + 1;
    h.h = ((h.h + degrees * 1536 / 360) % 1536 + 1536) % 1536;
    h.s = DM_MIN(h.s * strength / 100, 255);
    uint16_t out = from_hsv(h);
    for (int i = 0; i < 80 && light_of(out) < want - off; i++) // too dark: brighter, and paler once it can't be
    {
        if (h.v < 252)
            h.v += 4;
        else
            h.s = DM_MAX(h.s - 6, 0);
        out = from_hsv(h);
    }
    for (int i = 0; i < 80 && light_of(out) > want + off && h.v > 8; i++)
    {
        h.v -= 4;
        out = from_hsv(h);
    }
    return out;
}

void ui_look(ui_base from_look, int hue, int strength, int accent)
{
    g_light = from_look != BASE_DARK;
    if (from_look == BASE_OCEAN)
    {
        memcpy(ui_pal, k_ocean, sizeof(ui_pal));
        return;
    }
    const uint16_t *base = g_light ? k_light : k_dark;
    const int from = g_light ? LIGHT_HUE : DARK_HUE;
    for (int i = 0; i < P_COUNT; i++)
    {
        const bool is_accent = i == P_ACC || i == P_ACC_L || i == P_ACC_D || i == P_BAR || i == P_ON_ACC;
        const int by = (is_accent ? accent : hue) - from;
        ui_pal[i] = i >= P_PASS || (by == 0 && strength == 100) ? base[i] : turned(base[i], by, strength);
    }
}
