// DS Medic - the looks to choose from. "console" follows the favourite colour
// in the console's own settings, the others have a fixed colour.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

#define HUE_CONSOLE (-1) // the console's favourite colour

typedef struct
{
    const char *id, *name;
    ui_base base;
    int hue;      // in degrees, or HUE_CONSOLE
    int strength; // in percent
    int accent;   // the hue of the accent
    bool tester;  // only while DM_FEAT_THEME is unlocked
} theme_def;

static const theme_def k_themes[] = {
    { "ocean", "Ocean (default 2)", BASE_OCEAN, 0, 100, 0, false }, // the first one is the default
    { "mint", "Mint (default 1)", BASE_LIGHT, 152, 100, 152, false }, // was it in 1.4 and 1.5
    { "sky", "Sky (light)", BASE_LIGHT, 208, 100, 208, false },
    { "lavender", "Lavender (light)", BASE_LIGHT, 262, 90, 262, false },
    { "rose", "Rose (light)", BASE_LIGHT, 338, 100, 338, false },
    { "sand", "Sand (light)", BASE_LIGHT, 36, 90, 28, false },
    { "console", "Console colour", BASE_DARK, HUE_CONSOLE, 100, 0, false },
    { "forest", "Forest", BASE_DARK, 155, 100, 155, false },
    { "pink", "Pink (classic)", BASE_DARK, 331, 100, 331, false },
    { "red", "Red", BASE_DARK, 355, 100, 355, false },
    { "orange", "Orange", BASE_DARK, 28, 100, 28, false },
    { "gold", "Gold", BASE_DARK, 47, 100, 47, false },
    { "green", "Green", BASE_DARK, 135, 90, 135, false },
    { "teal", "Teal", BASE_DARK, 175, 100, 175, false },
    { "blue", "Blue", BASE_DARK, 212, 100, 212, false },
    { "purple", "Purple", BASE_DARK, 275, 100, 275, false },
    { "graphite", "Graphite", BASE_DARK, 210, 15, 210, false },
    { "aurora", "Aurora", BASE_DARK, 190, 100, 318, true },
    { "sunset", "Sunset", BASE_DARK, 275, 100, 28, true },
};
#define NTHEMES ((int)DM_ARRAY_LEN(k_themes))

// The 16 favourite colours of the DS firmware settings, as hue and strength.
static const struct
{
    int16_t hue, strength;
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
    if (t->hue != HUE_CONSOLE)
    {
        ui_look(t->base, t->hue, t->strength, t->accent);
        return;
    }
    const int c = A.identified ? fav_color() : early_color();
    if (c >= 0)
        ui_look(BASE_DARK, k_fav[c].hue, k_fav[c].strength, k_fav[c].hue);
    else
        ui_look(BASE_DARK, 212, 100, 212); // no settings to follow: blue
}

void theme_label(char *out, size_t len)
{
    const theme_def *t = &k_themes[theme_index()];
    const int c = fav_color();
    if (t->hue == HUE_CONSOLE && c >= 0)
        phrase(out, len, "%s (%s)", t->name, dm_color_name((uint8_t)c));
    else
        phrase(out, len, "%s", t->name);
}

// ---------------------------------------------------------------------------
// Settings > Colours

static char g_console[40]; // "Console colour (Blue)"
static menu_item g_items[DM_ARRAY_LEN(k_themes)];

// The theme under the cursor is in use while the list is open.
static void show_theme(int idx)
{
    static const uint8_t k_icons[] = { ICO_HEART, ICO_BATTERY, ICO_CHIP, ICO_SD, ICO_WIFI, ICO_GEAR };
    dm_strlcpy(A.set.theme, k_themes[idx].id, sizeof(A.set.theme));
    theme_apply();
    top_page("Colours");
    ui_card(SCR_TOP, 8, 28, SCR_W - 16, 154);
    ui_text(SCR_TOP, &font_big, 18, 36, C_TEXT, g_items[idx].label);
    ui_text(SCR_TOP, &font_text, 18, 60, C_DIM, "This is how DS Medic looks with it.");
    for (int i = 0; i < (int)DM_ARRAY_LEN(k_icons); i++)
    {
        const int x = 18 + i * 37;
        ui_round(SCR_TOP, x, 84, 32, 32, 8, i ? C_PANEL2 : C_ACC);
        ui_icon(SCR_TOP, (ui_icon_id)k_icons[i], UI_BIG, x + 4, 88, i ? C_ACC_L : C_ON_ACC);
    }
    ui_bar(SCR_TOP, 18, 128, SCR_W - 36, 9, 70, C_ACC, C_PANEL2);
    static const dm_status k_marks[] = { ST_PASS, ST_WARN, ST_FAIL, ST_INFO };
    for (int i = 0; i < (int)DM_ARRAY_LEN(k_marks); i++)
        ui_icon(SCR_TOP, ui_status_icon(k_marks[i]), UI_BIG, 18 + i * 32, 148, ui_status_color(k_marks[i]));
}

void theme_menu(void)
{
    char old[sizeof(A.set.theme)];
    dm_strlcpy(old, A.set.theme, sizeof(old));
    int sel = theme_index(), n = 0;
    const int c = fav_color();
    phrase(g_console, sizeof(g_console), c >= 0 ? "%s (%s)" : "%s", "Console colour",
           c >= 0 ? dm_color_name((uint8_t)c) : "");
    for (int i = 0; i < NTHEMES; i++) // the tester colours are the last ones
        if (!k_themes[i].tester || unlocked(DM_FEAT_THEME))
            g_items[n++] = (menu_item){ .label = k_themes[i].hue == HUE_CONSOLE ? g_console : k_themes[i].name,
                                        .icon = k_themes[i].base == BASE_DARK ? ICO_MOON : ICO_SUN, .sec = -1 };
    if (menu_pick("Colours", g_items, n, &sel, show_theme) >= 0)
        app_settings_save();
    else
        dm_strlcpy(A.set.theme, old, sizeof(A.set.theme));
    theme_apply();
}
