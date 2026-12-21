// DS Medic - colour themes. The default, "console", follows the favourite
// colour chosen in the console's own settings; the others are fixed.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <string.h>

typedef struct
{
    const char *id, *name;
    int hue, sat; // hue in degrees, saturation in percent; hue -1 = the console's colour
} theme_def;

static const theme_def k_themes[] = {
    { "console", "Console colour", -1, 100 }, { "pink", "Pink (classic)", 331, 100 },
    { "red", "Red", 355, 100 },               { "orange", "Orange", 28, 100 },
    { "gold", "Gold", 47, 100 },              { "green", "Green", 135, 90 },
    { "teal", "Teal", 175, 100 },             { "blue", "Blue", 212, 100 },
    { "purple", "Purple", 275, 100 },         { "graphite", "Graphite", 210, 15 },
};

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
    for (size_t i = 0; i < DM_ARRAY_LEN(k_themes); i++)
        if (!strcmp(A.set.theme, k_themes[i].id))
            return (int)i;
    return 0; // unknown names: the default
}

// The console's favourite colour, -1 if the firmware settings were not read.
static int fav_color(void)
{
    return A.fw_read_ok && A.fwi.active >= 0 && A.fwi.us.color < 16 ? A.fwi.us.color : -1;
}

// Before the console is identified: a quick read of the firmware's user
// settings (under 1 KB), so the console's colour shows from the first frame.
static int early_color(void)
{
    uint8_t hdr[0x40], us[0x200];
    if (!plat_firmware_read(0, hdr, sizeof(hdr)))
        return -1;
    uint32_t off = dm_fw_user_offset(hdr);
    if (off == 0 || !plat_firmware_read(off, us, sizeof(us)))
        return -1;
    return dm_fw_quick_color(us);
}

void theme_apply(void)
{
    const theme_def *t = &k_themes[theme_index()];
    if (t->hue >= 0)
    {
        ui_theme(t->hue, t->sat);
        return;
    }
    int c = A.identified ? fav_color() : early_color();
    if (c >= 0)
        ui_theme(k_fav[c].hue, k_fav[c].sat);
    else
        ui_theme(212, 100); // no settings to follow: blue
}

void theme_label(char *out, size_t len)
{
    const theme_def *t = &k_themes[theme_index()];
    int c = fav_color();
    if (t->hue < 0 && c >= 0)
        snprintf(out, len, "%s (%s)", t->name, dm_color_name((uint8_t)c));
    else
        snprintf(out, len, "%s", t->name);
}

void theme_next(void)
{
    int i = (theme_index() + 1) % (int)DM_ARRAY_LEN(k_themes);
    dm_strlcpy(A.set.theme, k_themes[i].id, sizeof(A.set.theme));
    theme_apply();
    app_settings_save();
}
