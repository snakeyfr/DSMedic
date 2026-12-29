// DS Medic - Settings > Ask to be a tester: a name and a few words, typed on the
// touch screen. Whoever runs the DS Medic server says yes or no, and the answer
// comes as a message, like what is unlocked (unlocked_features.c). They can also
// ask something back: then the message has a button that comes back here.
//
// Testers go by the serial number of a DSi and by the DS Medic ID, so both go
// with it. This is the only place where DS Medic sends them for something other
// than a report. server/PROTOCOL.md has the request ("apply").
// SPDX-License-Identifier: MIT
#include "app.h"
#include "feedback.h"
#include "lang.h"
#include "seal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TITLE "Ask to be a tester"
#define WORDS_MAX 240 // what fits on the top screen, where all of it is shown before it goes

static struct
{
    char name[41], text[WORDS_MAX + 1]; // as typed, kept until it is sent
    char clean_name[41], clean[WORDS_MAX * 2];
    char id[20];
    bool sent; // since the start
} T;

const char *tester_state(void)
{
    return unlock_is_tester() ? "you are one" : T.sent ? "sent" : NULL;
}

// Top screen: everything that goes out.
static void top_request(void)
{
    enum { X = 14, W = SCR_W - 2 * X, WORDS_Y = 45 };
    char lines[8][UI_LINE], also[120];
    int y = A.ident_serial[0] ? 136 : 148;
    top_page(TITLE);
    ui_card(SCR_TOP, 6, 24, SCR_W - 12, 164);
    ui_text_raw(SCR_TOP, &font_bold, X, 28, C_ACC_L, T.clean_name);
    const int n = ui_wrap_clip_raw(&font_small, T.clean, W, lines, A.ident_serial[0] ? 7 : 8);
    for (int i = 0; i < n; i++)
        ui_text_raw(SCR_TOP, &font_small, X, WORDS_Y + i * font_small.step, C_TEXT, lines[i]);
    ui_hline(SCR_TOP, X, y - 3, W, C_LINE);
    phrase(also, sizeof(also), "Also sent: DS Medic %-s %-s, %-s", DM_VERSION_FULL, DM_EDITION_SHORT, A.con.name);
    ui_para(SCR_TOP, &font_small, X, y, W, 2, C_DIM, also);
    ui_textf(SCR_TOP, &font_small, X, y += 2 * font_small.step, C_DIM, "DS Medic ID: %s", T.id);
    if (A.ident_serial[0])
        ui_textf(SCR_TOP, &font_small, X, y + font_small.step, C_DIM, "Serial number: %s", A.ident_serial);
}

// The request: who this console is, as it says in every hello, and what was typed.
static size_t request_text(char *out, size_t len)
{
    size_t n = unlock_hello(out, len);
    if (!n)
        return 0;
    const bool known = A.ident_serial[0] != 0;
    const int m = snprintf(out + n, len - n, "%s%s%smodel = %s\nname = %s\ntext = %s\n", known ? "number = " : "",
                           A.ident_serial, known ? "\n" : "", A.con.name, T.clean_name, T.clean);
    return m > 0 && (size_t)m < len - n ? n + (size_t)m : 0;
}

static bool send_it(char *why, size_t wl)
{
    static char body[1400];
    // the answer comes with what is unlocked, so that has to be on
    A.set.unlock = DM_CONSENT_IN;
    app_settings_save();
    const size_t n = request_text(body, sizeof(body));
    if (!n)
    {
        phrase(why, wl, "There is no server to ask");
        return false;
    }
    int st = 0;
    work_begin_net(TITLE, "Starting Wi-Fi...");
    const int cr = app_wifi_connect(why, wl);
    if (cr == 0)
    {
        size_t len;
        work_tick(50, "Sending your request...");
        free(app_server_call("apply", body, n, 2048, &len, &st, why, wl));
    }
    else if (cr == -2)
        phrase(why, wl, "Cancelled");
    app_wifi_off();
    work_end();
    return st == 200;
}

// Shows what goes out, and sends it. False: back to the keyboard.
static bool review(void)
{
    char t[480], why[200];
    dm_fb_clean(T.text, t, sizeof(t));
    app_scrub(t, T.clean, sizeof(T.clean));
    top_request();
    if (!ask_yes_no(TITLE,
                    "Read it on the top screen first.\n\nIt goes encrypted to the DS Medic server. Only the people who "
                    "run it can read it, and it is deleted after their answer, or after 180 days.",
                    "Send now", "Edit"))
        return false;
    if (send_it(why, sizeof(why)))
    {
        T.sent = true;
        top_request();
        msg_box("Thank you!", "Your request was received.\n\nThe answer comes as a message in DS Medic, when it is online "
                              "the next time after somebody has read it. Settings > Unlocked features > Check now "
                              "asks for it at once.");
        return true;
    }
    top_request();
    if (strcmp(why, "Cancelled"))
        app_error("Ask to be a tester: %s", why);
    phrase(t, sizeof(t), "%s.\n\nNothing was sent. What you typed is still here.", why);
    msg_box(strcmp(why, "Cancelled") ? "Not sent" : "Cancelled", t);
    return true;
}

static void introduce(char *t, size_t len)
{
    phrase(t, len, "%s",
           "Testers get new tools and versions before everybody else, and say how they do with Send Feedback. Something "
           "in them can go wrong, so keep a backup of your card.\n\nYou type a name and a few words, and read all of it "
           "before it goes.");
    if (A.set.unlock != DM_CONSENT_IN)
        phrase_add(t, len, "\n\n%s", "This also turns on Unlocked features: the answer comes with them.");
}

// Both keyboards, until it is sent or left.
static void type_it(const char *title, const char *prompt)
{
    uint8_t token[32];
    app_identity();
    app_device_token(token, NULL);
    dm_device_id(token, T.id);
    while (kbd_edit("Your name", "A nickname is fine.", T.name, sizeof(T.name)))
    {
        if (!dm_fb_clean(T.name, T.clean_name, sizeof(T.clean_name)))
        {
            msg_box(TITLE, "Please type a name first. A nickname is fine.");
            continue;
        }
        while (kbd_edit(title, prompt, T.text, sizeof(T.text)))
        {
            if (!dm_fb_clean(T.text, T.clean, sizeof(T.clean)))
                msg_box(TITLE, "Please type a few words first.");
            else if (review())
                return;
        }
    }
}

void tester_answer(void)
{
    T.text[0] = 0; // the server still has what was said before
    type_it("Your answer", "It goes below what you wrote before.");
}

void tester_ask(void)
{
    char t[480], why[200];
    app_server_info s;
    top_describe(TITLE, ICO_FLASK, TITLE, "New things first, and your word on how they do", -1);
    if (unlock_is_tester())
    {
        msg_box(TITLE, "This console is on the list of testers already. Thank you for helping!\n\nTest versions are under "
                       "More > Updates > Tester.");
        return;
    }
    if (!app_server(&s, why, sizeof(why)) || s.own)
    {
        phrase(t, sizeof(t), "%s\n\nOn the website you can ask as well: DS Medic's GitHub page has the link.",
               why[0] ? why : "DSMedic/settings.ini names a server of your own, and only the DS Medic server has testers.");
        msg_box(TITLE, t);
        return;
    }
    introduce(t, sizeof(t));
    if (ask_yes_no(TITLE, t, "Go on", "Back"))
        type_it("About you", "Which consoles and flashcarts do you have, and what would you like to try?");
}
