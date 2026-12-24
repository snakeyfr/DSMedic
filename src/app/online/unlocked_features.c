// DS Medic - unlocked features: asking the DS Medic server what this console
// may use before everybody else, saying what changed, and Settings > Unlocked
// features.
//
// The server is asked when DS Medic is online anyway, once in each connection,
// right after it answered what the user wanted from it. Its answer is kept in
// DSMedic/settings.ini, so a feature stays unlocked without a connection, and
// is gone after the first answer that does not name it any more. With the
// setting off nothing is asked, and nothing that was unlocked is shown.
// SPDX-License-Identifier: MIT
#include "install.h"
#include "lang.h"
#include "seal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ANSWER_MAX 4096
#define ASKING "Looking for unlocked features..."

static uint32_t g_asked;    // the connection that needs no question (any more)
static uint32_t g_shown;    // the features that the user knows of
static dm_unlock g_message; // from the server, not shown yet (msg_id 0: none)
static bool g_tell_block;   // this console was blocked, and the user does not know yet

static uint32_t usable(void)
{
    return A.set.unlock == DM_CONSENT_IN ? A.set.features : 0;
}

bool unlocked(dm_feature f)
{
    return usable() >> f & 1;
}

void unlock_startup(void)
{
    if (A.set.unlock == DM_CONSENT_UNSET && A.set.diag_consent != DM_CONSENT_UNSET)
    {
        // whoever opted out of diagnostics is not asked about by default either
        A.set.unlock = A.set.diag_consent;
        app_settings_save();
    }
    g_shown = usable();
}

// ---------------------------------------------------------------------------
// asking

size_t unlock_hello(char *out, size_t len)
{
    app_server_info s;
    char why[200];
    if (A.set.unlock != DM_CONSENT_IN || !app_server(&s, why, sizeof(why)) || !s.sealed)
        return 0; // who this is only ever goes out encrypted
    uint8_t token[32];
    app_identity();
    app_device_token(token, NULL);
    return dm_hello(out, len, DM_EDITION_KEY, update_branch(), token, A.ident_serial);
}

// Asks the server, with the network up. False: why says why there is no
// answer, and everything stays as it was.
static bool ask(app_again tries, char *why, size_t wl)
{
    char body[320];
    size_t n = unlock_hello(body, sizeof(body)), len = 0;
    int st = 0;
    if (!n)
    {
        phrase(why, wl, "There is no server to ask");
        return false;
    }
    char *text = app_server_ask("hello", body, n, ANSWER_MAX, tries, &len, &st, why, wl);
    static dm_unlock u;
    bool ok = st == 200 && dm_unlock_parse(&u, text, len);
    free(text);
    if (st == 404)
        phrase(why, wl, "This server does not unlock features");
    else if (st == 200 && !ok)
        phrase(why, wl, "The server's answer could not be read");
    if (!ok)
        return false;
    if (A.set.features != u.features || A.set.tester != u.tester || A.set.blocked != u.blocked)
    {
        if (A.set.blocked != u.blocked)
            g_tell_block = u.blocked;
        A.set.blocked = u.blocked;
        A.set.features = u.features;
        A.set.tester = u.tester;
        app_settings_save();
    }
    if (u.msg_id > A.set.last_message)
        g_message = u;
    return true;
}

void unlock_along(const char *op)
{
    if (g_asked == app_wifi_nth())
        return;
    g_asked = app_wifi_nth(); // also when it does not work: the user is waiting for something else
    // Feedback has no name on it, and gets none by what follows it. After
    // "Delete my data", nothing about this console goes to the server again.
    if (!strcmp(op, "feedback") || !strcmp(op, "forget"))
        return;
    char what[80], why[200];
    dm_strlcpy(what, work_what(), sizeof(what));
    if (A.set.unlock == DM_CONSENT_IN && work_tick(-1, ASKING))
        ask(AGAIN_NEVER, why, sizeof(why));
    work_tick(-1, what);
}

bool unlock_blocked(const char *op, char *why, size_t wl)
{
    char no[200];
    // It may have changed. Without an answer it stays. Feedback has no name on it, so nothing says who this is before it.
    if (A.set.blocked && strcmp(op, "feedback") && g_asked != app_wifi_nth())
    {
        g_asked = app_wifi_nth();
        ask(AGAIN_NEVER, no, sizeof(no));
    }
    if (A.set.blocked)
        phrase(why, wl, "This console is blocked from the DS Medic server");
    return A.set.blocked;
}

// ---------------------------------------------------------------------------
// saying what changed

// The list of what is unlocked. Returns where the space below it starts.
static int top_unlocked(const char *title)
{
    int n = 0;
    for (int i = 0; i < DM_FEAT_COUNT; i++)
        n += unlocked(i);
    const int top = n > 5 ? 58 : 92, h = DM_MAX(62, 23 + n * 10); // many: they need the console's place, too
    top_header();
    if (n <= 5)
        top_identity(58);
    ui_round_rect(SCR_TOP, 6, top, SCR_W - 12, h, C_PANEL);
    ui_text(SCR_TOP, &font_bold, 14, top + 4, C_ACC_L, title);
    int y = top + 20;
    for (int i = 0; i < DM_FEAT_COUNT; i++)
        if (unlocked(i))
        {
            ui_text(SCR_TOP, &font_small, 14, y, C_PASS, G_CHECK);
            ui_text(SCR_TOP, &font_small, 24, y, C_TEXT, dm_feature_name(i));
            ui_text_right(SCR_TOP, &font_small, SCR_W - 14, y, C_DIM, dm_feature_where(i));
            y += 10;
        }
    if (n == 0)
        ui_text(SCR_TOP, &font_small, 14, y, C_DIM,
                A.set.blocked                   ? "Blocked from the DS Medic server."
                : A.set.unlock != DM_CONSENT_IN ? "Off: nothing is asked or shown."
                : A.set.tester                  ? "Nothing new at the moment."
                                                : "Nothing at the moment.");
    return top + h;
}

// One line for each, or one paragraph if there are many: a message has room for 11 lines. The top screen has the list,
// too, with the places.
static void list_features(char *t, size_t len, uint32_t which, bool where)
{
    const bool many = __builtin_popcount(which) > 5;
    const char *between = "";
    for (int i = 0; i < DM_FEAT_COUNT; i++)
    {
        if (!(which >> i & 1))
            continue;
        if (many)
            phrase_add(t, len, "%-s%s", between, dm_feature_name(i));
        else
            phrase_add(t, len, G_BULLET " %s%s%s\n", dm_feature_name(i), where ? ", " : "",
                       where ? dm_feature_where(i) : "");
        between = ", ";
    }
    if (many)
        phrase_add(t, len, "%-s", ".\n");
}

bool unlock_tell(void)
{
    uint32_t now = usable(), come = now & ~g_shown, gone = g_shown & ~now;
    bool said = come || gone || g_message.msg_id || g_tell_block;
    char t[480];
    g_shown = now;
    if ((come | gone) >> DM_FEAT_THEME & 1)
        theme_apply();
    if (g_tell_block)
    {
        g_tell_block = false;
        top_unlocked("Unlocked on this console");
        msg_box("Blocked", "This console is blocked from the DS Medic server. Updates, tips, tools, reports and feedback "
                           "do not work here.\n\nThe checks and repairs still do. If you think this is a mistake, open an "
                           "issue on the GitHub page.");
    }
    else if (gone)
    {
        phrase(t, sizeof(t), "Not unlocked for this console any more:\n\n");
        list_features(t, sizeof(t), gone, false);
        phrase_add(t, sizeof(t), "\nFiles that they made stay on the card.");
        top_unlocked("Unlocked on this console");
        msg_box("Unlocked features", t);
    }
    if (come)
    {
        phrase(t, sizeof(t), "New for this console:\n\n");
        list_features(t, sizeof(t), come, true);
        phrase_add(t, sizeof(t), "\nNot everybody has them yet, so they may still change. You can turn them off in "
                                 "Settings.");
        top_unlocked("Unlocked on this console");
        msg_box("Features unlocked", t);
    }
    if (g_message.msg_id)
    {
        A.set.last_message = g_message.msg_id;
        app_settings_save();
        top_header();
        top_identity(62);
        ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 110, C_ACC_L, "A message from the makers");
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 126, C_DIM, "of DS Medic");
        g_message.msg_id = 0;
        msg_box(g_message.msg_title, g_message.msg);
    }
    return said;
}

// ---------------------------------------------------------------------------
// Settings > Unlocked features

static void check_now(void)
{
    char why[200] = "", t[480];
    app_server_info s;
    if (!app_server(&s, why, sizeof(why)) || !s.sealed)
    {
        phrase(t, sizeof(t), "%s\n\nSo there is nobody to ask what is unlocked for this console.",
               why[0] ? why
                      : "Your own server in DSMedic/settings.ini has no server_key, and DS Medic only says encrypted "
                        "which console it is.");
        msg_box("Unlocked features", t);
        return;
    }
    bool ok = false;
    work_begin_net("Unlocked features", "Starting Wi-Fi...");
    int cr = app_wifi_connect(why, sizeof(why));
    if (cr == 0)
    {
        g_asked = app_wifi_nth();
        work_tick(-1, "Asking the DS Medic server...");
        ok = ask(AGAIN_ALWAYS, why, sizeof(why));
        if (ok)
            update_tell_late();
    }
    app_wifi_off();
    work_end();
    if (ok)
    {
        g_tell_block = A.set.blocked; // said each time that somebody asks
        if (unlock_tell())
            return;
        top_unlocked("Unlocked on this console");
        msg_box("Checked", usable() ? "Nothing has changed since the last time."
                           : A.set.tester
                               ? "This console is on the list of testers. There is nothing new to try at the moment."
                               : "Nothing is unlocked for this console at the moment.\n\nWhoever runs the DS Medic "
                                 "server can unlock features for it. They need the number under \"Serial number and "
                                 "ID\".");
        return;
    }
    top_unlocked("Unlocked on this console");
    if (cr == -2 || !strcmp(why, "Cancelled"))
    {
        msg_box("Cancelled", "What is unlocked stays as it was.");
        return;
    }
    app_error("Unlocked features: %s", why);
    phrase(t, sizeof(t), "%s.\n\nWhat is unlocked stays as it was.", why);
    msg_box("Not checked", t);
}

// The number that whoever runs the server needs, to read out or to copy.
static void who_screen(void)
{
    uint8_t token[32];
    char id[20], t[480], qr[120];
    app_identity();
    app_device_token(token, NULL);
    dm_device_id(token, id);
    if (A.ident_serial[0])
    {
        snprintf(qr, sizeof(qr), "DS Medic\nSerial number: %s\nDS Medic ID: %s", A.ident_serial, id);
        phrase(t, sizeof(t),
               "Serial number: %s\nDS Medic ID: %s\n\nFeatures are unlocked for this serial number. DS Medic only "
               "sends a code made from it.\n\nThe QR code holds both, to copy them on your phone.",
               A.ident_serial, id);
    }
    else
    {
        snprintf(qr, sizeof(qr), "DS Medic\nDS Medic ID: %s", id);
        phrase(t, sizeof(t), "DS Medic ID: %s\n\n%s\n\nThe QR code holds it, to copy it on your phone.", id,
               A.hw.dsi_mode ? "The serial number could not be read from the NAND, so features are unlocked for this "
                               "ID. With another card it is another one."
               : A.con.dsi_family
                   ? "In DS mode, DS Medic cannot read the serial number. Start it in DSi mode to see it. Without "
                     "it, features are unlocked for this ID."
                   : "This console has its serial number on the label only, where no program can read it. So features "
                     "are unlocked for this ID. With another card it is another one.");
    }
    top_unlocked("Unlocked on this console");
    if (ask_yes_no("Serial number and ID", t, "QR code", "Back"))
        qr_screen("Serial number and ID", qr,
                  "Point your phone's camera at the top screen, then copy the text.\n\nWhoever runs the DS Medic server "
                  "can unlock features for this console with it. Give it only to them.",
                  "");
}

static const char *g_labels[3], *g_descs[3];

static void draw_top(int idx)
{
    int y = top_unlocked("Unlocked on this console");
    char lines[2][64];
    int n = ui_wrap(g_descs[idx], 40, lines, 2);
    for (int i = 0; i < n; i++)
        ui_text(SCR_TOP, &font_small, 8, y + 4 + i * 11, C_DIM, lines[i]);
}

void unlock_menu(void)
{
    static int sel;
    for (;;)
    {
        bool on = A.set.unlock == DM_CONSENT_IN;
        g_labels[0] = on ? "Unlocked features: ON" : "Unlocked features: OFF";
        g_descs[0] = "ON: when DS Medic is online anyway, it asks what is unlocked for this console.";
        g_labels[1] = "Check now";
        g_descs[1] = "Goes online and asks the DS Medic server what is unlocked here.";
        g_labels[2] = "Serial number and ID";
        g_descs[2] = "What features are unlocked for. Whoever runs the DS Medic server needs it.";
        menu_item items[3];
        for (int i = 0; i < 3; i++)
            items[i] = (menu_item){ g_labels[i], g_descs[i], -1, false, NULL };
        items[1].disabled = !on;
        items[1].why = "Turn Unlocked features on first.";
        switch (menu_pick("Unlocked features", items, 3, &sel, draw_top))
        {
        case 0:
            A.set.unlock = on ? DM_CONSENT_OUT : DM_CONSENT_IN;
            app_settings_save();
            g_shown = usable(); // the top screen says what that changes
            theme_apply();
            break;
        case 1:
            check_now();
            break;
        case 2:
            who_screen();
            break;
        default:
            return;
        }
    }
}
