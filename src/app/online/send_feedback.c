// DS Medic - Send Feedback: what kind of feedback, a rating, a short message
// typed on the touch screen, then (after the user has read it) to the DS
// Medic server, as a QR code that opens a new GitHub issue on a phone, or into
// a file on the card.
//
// Feedback is anonymous: no serial number, MAC address, network or user name
// goes with it, and the message itself is scrubbed of them. The DS Medic ID is
// only in what the user posts on GitHub (the QR code and the file on the card).
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "feedback.h"
#include "lang.h"
#include "seal.h"

static char g_text[DM_FB_TEXT_MAX + 1]; // the draft, kept until it is sent or saved
static int g_kind_sel, g_rate_sel;

static const menu_item k_kinds[DM_FB_KINDS] = {
    { .label = "Report a problem", .icon = ICO_BUG, .sec = -1,
      .desc = "Something did not work, froze, or gave a result that looks wrong.\n\nNext you rate DS Medic and type a "
              "short message on the touch screen. You read it before anything is sent." },
    { .label = "Suggest an idea", .icon = ICO_LED, .sec = -1,
      .desc = "A test, a repair or a feature you would like DS Medic to have." },
    { .label = "Something was confusing", .icon = ICO_QUESTION, .sec = -1,
      .desc = "A screen, a word or a step that was hard to understand." },
    { .label = "Say what you like", .icon = ICO_HEART, .sec = -1, .desc = "What works well for you. Thank you!" },
};

static const char *const k_prompts[DM_FB_KINDS] = {
    "What went wrong? Say which test or screen, and what you expected to happen.",
    "What would you like DS Medic to do?",
    "What was hard to understand, and where?",
    "What do you like about DS Medic?",
};

static const menu_item k_rates[] = {
    { .label = "Great", .value = G_HEART G_HEART G_HEART G_HEART G_HEART, .icon = ICO_HEART, .sec = -1,
      .desc = "5 of 5: DS Medic did what you needed." },
    { .label = "Good", .value = G_HEART G_HEART G_HEART G_HEART, .icon = ICO_HEART, .sec = -1,
      .desc = "4 of 5: it helped, with a few rough edges." },
    { .label = "OK", .value = G_HEART G_HEART G_HEART, .icon = ICO_HEART, .sec = -1,
      .desc = "3 of 5: some of it helped." },
    { .label = "Poor", .value = G_HEART G_HEART, .icon = ICO_HEART, .sec = -1, .desc = "2 of 5: it did not help much." },
    { .label = "Bad", .value = G_HEART, .icon = ICO_HEART, .sec = -1,
      .desc = "1 of 5: it did not help, or something went wrong." },
    { .label = "Skip the rating", .icon = ICO_SKIPPED, .sec = -1, .desc = "Send your message without a rating." },
};

// 1..5, 0 = no rating, -1 = back
static int pick_rating(void)
{
    int c = menu_pick("How is DS Medic?", k_rates, (int)DM_ARRAY_LEN(k_rates), &g_rate_sel, NULL);
    if (c < 0)
        return -1;
    return c == 5 ? 0 : 5 - c;
}

static int tests_ran(void)
{
    int n = 0;
    for (int i = 0; i < SEC_COUNT; i++)
        n += A.sec[i].ran;
    return n;
}

// The review: the message as it will be sent, with what goes with it.
static void top_review(const dm_feedback *f)
{
    enum { X = 14, W = SCR_W - 2 * X, MESSAGE_Y = 45, END = 185 };
    // what goes with the message, at the bottom (up to 3 lines); the message gets the rest
    char info[200], below[3][UI_LINE], lines[12][UI_LINE], tests[32] = "";
    if (f->nresults)
        phrase(tests, sizeof(tests), ", %d test {1?result|results}", f->nresults);
    phrase(info, sizeof(info), "Also sent: DS Medic %s %s, %s%s%s (%s mode)%s%s%s", DM_VERSION_FULL,
           DM_EDITION_SHORT, f->model ? f->model : "console", f->system_version ? " " : "",
           f->system_version ? f->system_version : "", f->mode, f->flashcart ? ", " : "",
           f->flashcart ? f->flashcart : "", tests);
    top_page("Send Feedback");
    ui_card(SCR_TOP, 6, 24, SCR_W - 12, 164);
    ui_text(SCR_TOP, &font_bold, X, 28, C_ACC_L, dm_fb_kind_name(f->kind));
    for (int i = 0; i < f->rating; i++)
        ui_icon(SCR_TOP, ICO_HEART, UI_SMALL, SCR_W - 27 - i * 14, 29, C_FAIL);
    const int nbelow = ui_wrap_clip(&font_small, info, W, below, 3), y = END - nbelow * font_small.step;
    const int room = DM_MIN((y - 4 - MESSAGE_Y) / font_small.step, (int)DM_ARRAY_LEN(lines));
    const int n = ui_wrap_clip_raw(&font_small, f->text[0] ? f->text : tr("(no message)"), W, lines, room);
    for (int i = 0; i < n; i++)
        ui_text_raw(SCR_TOP, &font_small, X, MESSAGE_Y + i * font_small.step, f->text[0] ? C_TEXT : C_DIM, lines[i]);
    ui_hline(SCR_TOP, X, y - 3, W, C_LINE);
    for (int i = 0; i < nbelow; i++)
        ui_text_raw(SCR_TOP, &font_small, X, y + i * font_small.step, C_DIM, below[i]);
}

static void when_now(char *out, size_t len)
{
    int64_t t = plat_unix_time();
    if (t <= 0)
    {
        out[0] = 0;
        return;
    }
    int y, mo, d, hh, mi, ss;
    dm_civil_from_unix(t, &y, &mo, &d, &hh, &mi, &ss);
    snprintf(out, len, "%04d-%02d-%02d %02d:%02d", y, mo, d, hh, mi);
}

// A copy on the card: DSMedic/feedback/feedback_NNNN.txt (name gets the file name).
static bool fb_save(const dm_feedback *f, char *name, size_t nl)
{
    static char text[4096];
    char dir[DM_PATH_MAX], path[DM_PATH_MAX], when[24];
    name[0] = 0;
    if (!repair_path("feedback", dir, sizeof(dir)))
        return false;
    mkdir(dir, 0777);
    when_now(when, sizeof(when));
    size_t n = dm_fb_text(f, when, DM_PROJECT_URL, text, sizeof(text));
    if (!n)
        return false;
    for (int i = 1; i < 10000; i++)
    {
        snprintf(name, nl, "feedback_%04d.txt", i);
        snprintf(path, sizeof(path), "%s/%s", dir, name);
        FILE *x = fopen(path, "rb");
        if (x)
        {
            fclose(x);
            continue;
        }
        FILE *o = fopen(path, "wb");
        if (!o)
            break;
        bool ok = fwrite(text, 1, n, o) == n;
        if (fclose(o) != 0)
            ok = false;
        if (ok)
            return true;
        remove(path);
        break;
    }
    app_error("Feedback could not be saved on the card");
    name[0] = 0;
    return false;
}

static bool fb_send(const dm_feedback *f, char *id, size_t idlen, char *why, size_t wl)
{
    static char json[4096];
    id[0] = 0;
    size_t n = dm_fb_json(f, json, sizeof(json));
    if (!n)
    {
        dm_strlcpy(why, "The feedback could not be built", wl);
        return false;
    }
    work_begin_net("Send Feedback", "Starting Wi-Fi...");
    bool ok = false;
    int cr = app_wifi_connect(why, wl);
    if (cr == 0)
    {
        size_t len;
        int st;
        work_tick(50, "Sending your feedback...");
        char *answer = app_server_call("feedback", json, n, 2048, &len, &st, why, wl);
        ok = st >= 200 && st <= 299;
        dm_diag_answer_id(answer, id, idlen);
        free(answer);
        work_tick(100, ok ? "Sent" : "Not sent");
    }
    else if (cr == -2)
        dm_strlcpy(why, "Cancelled", wl);
    app_wifi_off();
    work_end();
    if (!ok)
        app_error("Feedback: %s", why);
    return ok;
}

// The QR code for a new GitHub issue. True when it was shown.
static bool fb_qr(const dm_feedback *f)
{
    static char url[640];
    bool cut = false;
    size_t n = dm_fb_issue_url(f, DM_PROJECT_URL, QR_MAX_BYTES, url, sizeof(url), &cut);
    char explain[480];
    phrase(explain, sizeof(explain),
           "Point your phone's camera at the top screen. It opens a new issue on DS Medic's GitHub page with your "
           "feedback filled in: read it and post it (a free GitHub account is needed).%s\n\nYour DS Medic ID is in it, "
           "to find reports from this console. It is made from a random number. Nothing is sent from the DS.",
           cut ? "\n\nYour message is too long for the code, so its end is cut: finish it on your phone." : "");
    if (!n || !qr_screen("Feedback QR code", url, explain, NULL))
    {
        msg_box("Feedback QR code", "Your feedback could not be turned into a QR code. Save it on the card instead.");
        return false;
    }
    return true;
}

// 1 = sent, saved or posted from a phone; 0 = back to editing.
static int fb_review(int kind, int rating, const char *clean, bool with_results)
{
    static char text[DM_FB_TEXT_MAX * 3];
    static dm_fb_result res[SEC_COUNT];
    app_scrub(clean, text, sizeof(text));
    bool hidden = strcmp(text, clean) != 0;
    int nres = 0;
    for (int i = 0; with_results && i < SEC_COUNT; i++)
        if (A.sec[i].ran)
            res[nres++] = (dm_fb_result){ A.sec[i].id, (int)A.sec[i].status };

    dm_feedback f;
    memset(&f, 0, sizeof(f));
    f.app_version = DM_VERSION_FULL;
    f.edition = DM_EDITION_SHORT;
    f.kind = kind;
    f.rating = rating;
    f.text = text;
    f.model = A.con.name[0] ? A.con.name : NULL;
    f.system_version = A.ident_sysver[0] ? A.ident_sysver : NULL;
    f.mode = A.hw.dsi_mode ? "DSi" : "DS";
    f.flashcart = (A.fc.present && !app_on_dsi_sd()) ? A.fc.name : NULL;
    f.results = nres ? res : NULL;
    f.nresults = nres;
    uint8_t token[32];
    char device[20];
    app_device_token(token, NULL);
    dm_device_id(token, device);
    f.device = device;

    char t[480], why[96], id[40], name[24], to[200];
    bool server = app_server_where(to, sizeof(to));
    for (;;)
    {
        top_review(&f);
        if (server)
            phrase(t, sizeof(t),
                   "Read it on the top screen first.%s\n\nIt goes %s over your saved Wi-Fi. It is never shared or used "
                   "against you.",
                   hidden ? " Names, networks and serial numbers are hidden." : "", to);
        else
            phrase(t, sizeof(t),
                   "Read it on the top screen first.%s\n\n%s",
                   hidden ? " Names, networks and serial numbers are hidden." : "", to);
        int c = ask_choice3("Send Feedback", t, server ? "Send now" : "QR code (GitHub issue)",
                            server ? "QR code (GitHub issue)" : "Save on the card", "Edit");
        if (c < 0)
            return 0;
        if (server && c == 0)
        {
            if (fb_send(&f, id, sizeof(id), why, sizeof(why)))
            {
                phrase(t, sizeof(t),
                       "Your feedback was received.%s%s\n\nThank you for helping to make DS Medic better. It is "
                       "never shared or used against you.",
                       id[0] ? "\n\nFeedback ID: " : "", id);
                top_review(&f);
                msg_box("Thank you", t);
                return 1;
            }
            bool saved = fb_save(&f, name, sizeof(name));
            phrase(t, sizeof(t), "%s.\n\n%s%s%s\n\nYou can also send it with a QR code: Y on the next screen.", why,
                   saved ? "A copy is saved on the card: DSMedic/feedback/" : "It could not be saved on the card.",
                   saved ? name : "", saved ? "." : "");
            top_review(&f);
            msg_box(strcmp(why, "Cancelled") ? "Not sent" : "Cancelled", t);
            continue;
        }
        if (server ? c == 1 : c == 0)
        {
            if (fb_qr(&f) &&
                ask_yes_no("Send Feedback",
                           "Did your phone open the new issue?\n\nPost it there and you are done. Thank you!\n\nIf "
                           "the code did not work, go back to try again or save your feedback on the card.",
                           "Done", "Back"))
                return 1;
            continue;
        }
        // no server: save on the card
        if (fb_save(&f, name, sizeof(name)))
        {
            const char *page = strstr(DM_PROJECT_URL, "://") ? strstr(DM_PROJECT_URL, "://") + 3 : DM_PROJECT_URL;
            phrase(t, sizeof(t),
                   "Your feedback is saved on the card:\nDSMedic/feedback/%s\n\nTo send it, open %s/issues/new on "
                   "a computer or phone and paste it in, or use the QR code.",
                   name, page);
            msg_box("Feedback saved", t);
            return 1;
        }
        msg_box("Not saved", "Your feedback could not be saved on the card. Use the QR code instead.");
    }
}

// 1 = finished, 0 = back to the rating.
static int fb_write(int kind, int rating)
{
    for (;;)
    {
        if (!kbd_edit("Your feedback", k_prompts[kind], g_text, sizeof(g_text)))
            return 0;
        char clean[DM_FB_TEXT_MAX + 1];
        dm_fb_clean(g_text, clean, sizeof(clean));
        if (!clean[0] && !rating)
        {
            msg_box("Send Feedback", "Type a message first, or go back and choose a rating.");
            continue;
        }
        int nran = tests_ran();
        bool with = false;
        if (nran)
        {
            char t[300];
            phrase(t, sizeof(t),
                   "Add how the %d {1?test|tests} you ran ended (PASS, WARN or FAIL)?\n\nIt helps to "
                   "understand a problem. Nothing else from the results is added.",
                   nran);
            with = ask_yes_no("Add test results?", t, "Add them", "Leave out");
        }
        if (fb_review(kind, rating, clean, with))
        {
            g_text[0] = 0;
            return 1;
        }
    }
}

void feedback_menu(void)
{
    for (;;)
    {
        int kind = menu_pick("Send Feedback", k_kinds, DM_FB_KINDS, &g_kind_sel, NULL);
        if (kind < 0)
            return;
        for (;;)
        {
            int rating = pick_rating();
            if (rating < 0)
                break;
            if (fb_write(kind, rating))
                return;
        }
    }
}
