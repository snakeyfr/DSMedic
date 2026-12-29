// DS Medic - the language of its texts: the console's own, or the one chosen
// in Settings > Language. lang.h says how a text gets translated.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

// The language number of the console's own settings (firmware.h), -1 when they
// could not be read.
static int console_language(void)
{
    if (A.ident_settings)
        return A.ident_language; // a DSi keeps them in the NAND
    if (A.identified)
        return A.fw_read_ok && A.fwi.active >= 0 ? A.fwi.us.language : -1;
    uint8_t us[0x200];
    return app_early_settings(us) ? dm_fw_quick_language(us) : -1;
}

// The language chosen in Settings; DM_LANG_COUNT = the console's.
static dm_lang chosen(void)
{
    int l = 0;
    while (l < DM_LANG_COUNT && strcmp(A.set.language, dm_lang_id((dm_lang)l)))
        l++;
    return (dm_lang)l;
}

void lang_apply(void)
{
    dm_lang l = chosen(), now = dm_lang_now();
    dm_lang_set(l < DM_LANG_COUNT ? l : dm_lang_for_console(console_language()));
    if (dm_lang_now() == now)
        return;
    for (int i = 0; i < SEC_COUNT; i++)
        sec_forget_shown(&A.sec[i]);
    for (int i = 0; i < INFO_COUNT; i++)
        sec_forget_shown(&A.info[i]);
    sec_forget_shown(&A.repairs);
}

void lang_label(char *out, size_t len)
{
    if (chosen() == DM_LANG_COUNT)
        phrase(out, len, "Console (%-s)", dm_lang_name(dm_lang_now()));
    else
        snprintf(out, len, "%s", dm_lang_name(dm_lang_now()));
}

// ---------------------------------------------------------------------------
// Settings > Language

void lang_menu(void)
{
    char own[48];
    phrase(own, sizeof(own), "The console's language (%-s)",
           dm_lang_name(dm_lang_for_console(console_language())));
    static const char k_about[] = "All of DS Medic in this language, whatever the console is set to. The translations "
                                  "were made with the help of AI. Something wrong? Tell us with More > Feedback.";
    menu_item items[1 + DM_LANG_COUNT] = {
        { .label = own, .icon = ICO_CONSOLE, .sec = -1,
          .desc = "DS Medic follows the console's own settings: English, French, German, Italian and Spanish. For any "
                  "other language it uses English." },
    };
    for (int l = 0; l < DM_LANG_COUNT; l++)
        items[1 + l] = (menu_item){ .label = dm_lang_name((dm_lang)l), .icon = ICO_LANGUAGE, .sec = -1,
                                    .desc = l == DM_LANG_EN
                                                ? "All of DS Medic in English, whatever the console is set to."
                                                : k_about };
    int sel = chosen() == DM_LANG_COUNT ? 0 : 1 + (int)chosen();
    if (menu_pick("Language", items, 1 + DM_LANG_COUNT, &sel, NULL) < 0)
        return;
    dm_strlcpy(A.set.language, sel ? dm_lang_id((dm_lang)(sel - 1)) : "console", sizeof(A.set.language));
    app_settings_save();
    lang_apply();
}
