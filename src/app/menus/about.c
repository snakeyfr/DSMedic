// DS Medic - About: what DS Medic is, the AI notice, what is new, and the
// project's pages as QR codes for a phone.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

// The website that belongs to the server built into this copy; false when it has none.
static bool website(char *url, size_t len, const char *page)
{
    app_server_info s;
    char why[200];
    if (!app_server(&s, why, sizeof(why)) || s.own)
        return false;
    snprintf(url, len, "https://%s%s", s.host, page);
    return true;
}

static void page_qr(const char *title, const char *url, const char *what)
{
    const char *shown = strstr(url, "://");
    qr_screen(title, url, what, shown ? shown + 3 : url);
}

static void about(void)
{
    dm_section s;
    sec_init(&s, "about", "About DS Medic");
    s.about = "Version, how it keeps your console safe, where its files are, and thanks.";
    sec_head(&s, "DS Medic %s", DM_VERSION_FULL);
    sec_add(&s, ST_NONE, LN_TEXT, "A health checker and repair tool for the DS, DS Lite, DSi and DSi XL, inspired by "
                                  "WiiMedic. Free and open source.");
    sec_head(&s, "%s", DM_EDITION_NAME);
    sec_add(&s, ST_NONE, LN_TEXT,
#if defined(DM_EDITION_DSPICO)
            "It is for a DSpico: every check on a DSi in DSi mode, the Basic Health Check in DS mode, and the "
            "Pico Launcher files on the card.");
#elif defined(DM_EDITION_FLASHCART)
            "It is for flashcarts: it checks what a DS and a DS Lite have, on a DSi too, and which card you use. It is "
            "without the parts for a DSi's NAND and cameras, which leaves more memory free.");
#else
            "It is for a console's own SD card, started from TWiLight Menu++ or Unlaunch: every check, with "
            "the NAND, the cameras and the TWiLight Menu++ files.");
#endif
    sec_head(&s, "It keeps getting better");
    sec_add(&s, ST_NONE, LN_TEXT, "What people report from their consoles is what the next version fixes first. More > "
                                  "Feedback takes a minute.");
    sec_head(&s, "How it keeps your console safe");
    sec_add(&s, ST_NONE, LN_TEXT, "The checks only read. Repair Mode explains and asks before every change, keeps "
                                  "undo data, checks its work and undoes a repair that fails. What nobody has tried "
                                  "on a real console yet is marked EXPERIMENTAL. Use it at your own risk.");
    sec_head(&s, "Where its files are");
    sec_add(&s, ST_NONE, LN_TEXT, "In the DSMedic folder on your card: settings, reports, logs and backups. Test "
                                  "results are not kept: every start of DS Medic begins from nothing, and every check "
                                  "looks again.");
    sec_head(&s, "Your privacy");
    sec_add(&s, ST_NONE, LN_TEXT, "Reports go out only when you say so, encrypted, and are never shared or used against "
                                  "you. Settings has a switch for everything that goes online.");
    sec_head(&s, "The source code");
    sec_add(&s, ST_NONE, LN_TEXT, "It is public, and written so that other developers can follow it: small files, each "
                                  "with a comment that says what it does. Anybody can build the same app from it.");
    sec_head(&s, "Thanks to");
    sec_add(&s, ST_NONE, LN_TEXT, "Everybody who tests DS Medic and tells us what is wrong with it.");
    sec_add(&s, ST_NONE, LN_TEXT, "%s with libnds and DSWiFi, the font Nunito, the Phosphor icons, and the people who "
                                  "documented these consoles.",
            DM_SDK_VERSION);
    sec_finish(&s);
    view_section(&s, NULL);
    sec_free(&s);
}

// ---------------------------------------------------------------------------
// AI notice

static const char *ai_label(void)
{
    return "Open on your phone";
}

static bool ai_open(int page)
{
    char url[100];
    (void)page;
    if (website(url, sizeof(url), "/ai"))
        page_qr("AI notice", url,
                "Point your phone's camera at the top screen to read about AI in DS Medic, or to show it to somebody.");
    return false;
}

static void ai_notice(void)
{
    dm_section s;
    sec_init(&s, "ai", "AI notice");
    s.about = "How AI helped to make DS Medic, how it is tested, and what is still experimental.";
    sec_head(&s, "DS Medic was made with the help of AI");
    sec_add(&s, ST_NONE, LN_TEXT, "Claude, an AI assistant, helped write the code, the tests, and the website. A "
                                  "person decides what DS Medic does, and puts out every version.");
    sec_head(&s, "How it is tested");
    sec_add(&s, ST_NONE, LN_TEXT, "More than " DM_CHECKS_TEXT " automatic checks run before a version comes out: on "
                                  "simulated consoles with healthy and broken parts, and with the real files in an "
                                  "emulator. The tests of the repairs cut the power at every single write.");
    sec_head(&s, "What is still experimental");
    sec_add(&s, ST_NONE, LN_TEXT, "The repairs that write to the NAND of a DSi, to the file system of the card or to "
                                  "the firmware chip. As of December 23, 2026 they have only run on simulated "
                                  "consoles and in an emulator, not on a real one. They stay hidden until you turn "
                                  "them on in Settings.");
    sec_head(&s, "Inside the app");
    sec_add(&s, ST_NONE, LN_TEXT, "There is no AI in it. The results come from fixed rules, and the checks need no "
                                  "internet.");
    sec_head(&s, "Look for yourself");
    sec_add(&s, ST_NONE, LN_TEXT, "The source code is public. Each change that Claude helped with says so.");
    sec_head(&s, "Something wrong?");
    sec_add(&s, ST_NONE, LN_TEXT, "Please tell us with More > Feedback: what DS Medic said, and what you expected.");
    sec_finish(&s);
    static const view_extra k_phone = { ai_label, ai_open };
    char url[100];
    dm_section *list[1] = { &s };
    view_sections_ex(list, 1, 0, NULL, website(url, sizeof(url), "") ? &k_phone : NULL);
    sec_free(&s);
}

// ---------------------------------------------------------------------------

void about_menu(void)
{
    static int sel;
    for (;;)
    {
        char site[100] = "";
        const bool has_site = website(site, sizeof(site), "");
        const menu_item items[] = {
            { .label = "About DS Medic", .icon = ICO_ABOUT, .sec = -1,
              .desc = "Version, how it keeps your console safe, where its files are, and thanks." },
            { .label = "AI notice", .icon = ICO_ROBOT, .sec = -1,
              .desc = "How AI helped to make DS Medic, how it is tested, and what is still experimental." },
            { .label = "What's New / Changelog", .icon = ICO_LIST, .sec = -1,
              .desc = "What changed in each version of DS Medic." },
            { .label = "Website on your phone", .icon = ICO_QR, .sec = -1,
              .desc = "A QR code that opens the DS Medic website: news, downloads, answers and what happens to your data.",
              .why = has_site ? NULL : "This copy of DS Medic was built without a server, so it does not know the website." },
            { .label = "GitHub page on your phone", .icon = ICO_QR, .sec = -1,
              .desc = "A QR code that opens the project's page: every version, the source code and a place to report "
                      "problems." },
        };
        switch (menu_pick("About", items, DM_ARRAY_LEN(items), &sel, NULL))
        {
        case 0:
            about();
            break;
        case 1:
            ai_notice();
            break;
        case 2:
            changelog_screen();
            break;
        case 3:
            page_qr("Website", site,
                    "Point your phone's camera at the top screen to open the DS Medic website: news, downloads, "
                    "answers and what happens to your data.");
            break;
        case 4:
            page_qr("GitHub page", DM_PROJECT_URL,
                    "Point your phone's camera at the top screen to open DS Medic's page on GitHub: every version, the "
                    "source code and a place to report problems.");
            break;
        default:
            return;
        }
    }
}
