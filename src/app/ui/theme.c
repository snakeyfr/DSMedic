// DS Medic - how the app looks. The first one is light and is the default. The
// others are dark: "console" follows the favourite colour chosen in the
// console's own settings, the rest have a fixed colour.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

typedef struct
{
    const char *id, *name;
    int hue, sat; // hue in degrees, or one of these two; saturation in percent
    int accent;   // the hue of the accent colours, 0 = the same
    bool tester;  // only while DM_FEAT_THEME is unlocked
} theme_def;

enum
{
    HUE_LIGHT = -2,   // the light look
    HUE_CONSOLE = -1, // the console's favourite colour
};

static const theme_def k_themes[] = {
    { "mint", "Mint (light)", HUE_LIGHT, 100, 0, false },
    { "console", "Console colour", HUE_CONSOLE, 100, 0, false },
    { "pink", "Pink (classic)", 331, 100, 0, false },
    { "red", "Red", 355, 100, 0, false },               { "orange", "Orange", 28, 100, 0, false },
    { "gold", "Gold", 47, 100, 0, false },              { "green", "Green", 135, 90, 0, false },
    { "teal", "Teal", 175, 100, 0, false },             { "blue", "Blue", 212, 100, 0, false },
    { "purple", "Purple", 275, 100, 0, false },         { "graphite", "Graphite", 210, 15, 0, false },
    { "aurora", "Aurora", 190, 100, 318, true },        { "sunset", "Sunset", 275, 100, 28, true },
};
#define NTHEMES ((int)DM_ARRAY_LEN(k_themes))

// The 16 favourite colours of the DS firmware settings, as hue and saturation.
static const struct
{
    int16_t hue, sat;
} k_fav[16] = {
    { 210, 15 },  // gray
    { 24, 70 },   // brown
    { 354, 100 }, // red
    { 331, 100 }, // pink
    { 32, 100 },  // orange
    { 52, 100 },  // yellow
    { 82, 100 },  // lime
    { 125, 100 }, // green
    { 145, 85 },  // dark green
    { 155, 75 },  // sea green
    { 195, 100 }, // light blue
    { 218, 100 }, // blue
    { 238, 100 }, // dark blue
    { 275, 100 }, // dark purple
    { 292, 100 }, // purple
    { 320, 100 }, // magenta
};

static int theme_index(void)
{
    for (int i = 0; i < NTHEMES; i++)
        if (!strcmp(A.set.theme, k_themes[i].id) && (!k_themes[i].tester || unlocked(DM_FEAT_THEME)))
            return i;
    return 0; // unknown names, and those not unlocked (any more): the default
}

// The console's favourite colour, -1 if its settings were not read.
static int fav_color(void)
{
    if (A.ident_settings)
        return A.ident_color; // a DSi keeps them in the NAND
    return A.fw_read_ok && A.fwi.active >= 0 && A.fwi.us.color < 16 ? A.fwi.us.color : -1;
}

// A quick read (under 1 KB), so that the console's colour and language show
// from the first frame.
bool app_early_settings(uint8_t us[0x200])
{
    uint8_t hdr[0x40];
    if (!plat_firmware_read(0, hdr, sizeof(hdr)))
        return false;
    uint32_t off = dm_fw_user_offset(hdr);
    return off != 0 && plat_firmware_read(off, us, 0x200);
}

static int early_color(void)
{
    uint8_t us[0x200];
    return app_early_settings(us) ? dm_fw_quick_color(us) : -1;
}

void theme_apply(void)
{
    const theme_def *t = &k_themes[theme_index()];
    if (t->hue == HUE_LIGHT)
    {
        ui_theme_light();
        return;
    }
    if (t->hue >= 0)
    {
        ui_theme(t->hue, t->sat, t->accent ? t->accent : t->hue);
        return;
    }
    int c = A.identified ? fav_color() : early_color();
    if (c >= 0)
        ui_theme(k_fav[c].hue, k_fav[c].sat, k_fav[c].hue);
    else
        ui_theme(212, 100, 212); // no settings to follow: blue
}

void theme_label(char *out, size_t len)
{
    const theme_def *t = &k_themes[theme_index()];
    int c = fav_color();
    if (t->hue == HUE_CONSOLE && c >= 0)
        phrase(out, len, "%s (%s)", t->name, dm_color_name((uint8_t)c));
    else
        snprintf(out, len, "%s", t->name);
}

// ---------------------------------------------------------------------------
// Settings > Colours

static char g_console[40]; // "Console colour (Blue)"
static menu_item g_items[DM_ARRAY_LEN(k_themes)];

// The theme under the cursor is in use while the list is open.
static void show_theme(int idx)
{
    dm_strlcpy(A.set.theme, k_themes[idx].id, sizeof(A.set.theme));
    theme_apply();
    top_header();
    top_identity(58);
    ui_round_rect(SCR_TOP, 6, 88, SCR_W - 12, 98, C_PANEL);
    ui_text(SCR_TOP, &font_bold, 14, 93, C_ACC_L, g_items[idx].label);
    ui_text(SCR_TOP, &font_small, 14, 110, C_TEXT, "This is how DS Medic looks with it.");
    for (int i = 0; i < 6; i++)
    {
        static const uint8_t k_ico[] = { ICO_HEART, ICO_BATTERY, ICO_CHIP, ICO_SD, ICO_WIFI, ICO_GEAR };
        ui_round_rect(SCR_TOP, 14 + i * 38, 126, 32, 26, i ? C_PANEL2 : C_ACC_D);
        ui_icon(SCR_TOP, k_ico[i], 22 + i * 38, 131, i ? C_ACC_L : C_WHITE, i ? C_PANEL2 : C_ACC_D);
    }
    ui_bar(SCR_TOP, 14, 158, SCR_W - 28, 8, 70, C_ACC, C_PANEL2);
    ui_text(SCR_TOP, &font_small, 14, 171, C_DIM, "A: keep it  B: back to the old one");
}

void theme_menu(void)
{
    char old[sizeof(A.set.theme)];
    dm_strlcpy(old, A.set.theme, sizeof(old));
    int sel = theme_index(), n = 0;
    int c = fav_color();
    phrase(g_console, sizeof(g_console), c >= 0 ? "%s (%s)" : "%s", "Console colour",
           c >= 0 ? dm_color_name((uint8_t)c) : "");
    for (int i = 0; i < NTHEMES; i++) // the tester colours are the last ones
        if (!k_themes[i].tester || unlocked(DM_FEAT_THEME))
            g_items[n++] = (menu_item){ k_themes[i].hue == HUE_CONSOLE ? g_console : k_themes[i].name, NULL, -1, false,
                                        NULL };
    if (menu_pick("Colours", g_items, n, &sel, show_theme) >= 0)
        app_settings_save();
    else
        dm_strlcpy(A.set.theme, old, sizeof(A.set.theme));
    theme_apply();
}
