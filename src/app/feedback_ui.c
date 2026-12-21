// DS Medic - Send Feedback: what kind of feedback, a rating, a short message
// typed on the touch screen, then (after the user has read it) to the DS
// Medic server, as a QR code that opens a new GitHub issue on a phone, or into
// a file on the card.
//
// Feedback is anonymous: no serial number, device ID, MAC address, network
// or user name goes with it, and the message itself is scrubbed of them.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "feedback.h"
#include "qr.h"

static char g_text[DM_FB_TEXT_MAX + 1]; // the draft, kept until it is sent or saved
static int g_kind_sel, g_rate_sel;

static const menu_item k_kinds[DM_FB_KINDS] = {
    { "Report a problem",
      "Something did not work, froze, or gave a result that looks wrong.\n\nNext you rate DS Medic and type a short "
      "message on the touch screen. You read it before anything is sent.",
      -1, false, NULL },
    { "Suggest an idea", "A test, a repair or a feature you would like DS Medic to have.", -1, false, NULL },
    { "Something was confusing", "A screen, a word or a step that was hard to understand.", -1, false, NULL },
    { "Say what you like", "What works well for you. Thank you!", -1, false, NULL },
};

static const char *const k_prompts[DM_FB_KINDS] = {
    "What went wrong? Say which test or screen, and what you expected to happen.",
    "What would you like DS Medic to do?",
    "What was hard to understand, and where?",
    "What do you like about DS Medic?",
};

static const menu_item k_rates[] = {
    { G_HEART G_HEART G_HEART G_HEART G_HEART "  Great", "5 of 5: DS Medic did what you needed.", -1, false, NULL },
    { G_HEART G_HEART G_HEART G_HEART "  Good", "4 of 5: it helped, with a few rough edges.", -1, false, NULL },
    { G_HEART G_HEART G_HEART "  OK", "3 of 5: some of it helped.", -1, false, NULL },
    { G_HEART G_HEART "  Poor", "2 of 5: it did not help much.", -1, false, NULL },
    { G_HEART "  Bad", "1 of 5: it did not help, or something went wrong.", -1, false, NULL },
    { "Skip the rating", "Send your message without a rating.", -1, false, NULL },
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
    top_header();
    ui_round_rect(SCR_TOP, 6, 56, SCR_W - 12, 134, C_PANEL);
    ui_text(SCR_TOP, &font_bold, 10, 58, C_ACC_L, dm_fb_kind_name(f->kind));
    if (f->rating)
    {
        char h[8] = "";
        for (int i = 0; i < f->rating && i < 5; i++)
            h[i] = G_HEART[0];
        h[f->rating < 5 ? f->rating : 5] = 0;
        ui_text_right(SCR_TOP, &font_small, SCR_W - 10, 60, C_FAIL, h);
    }
    // what goes with the message, at the bottom (up to 3 lines); the message gets the rest
    char info[200], il[3][64], lines[9][64];
    char tests[32] = "";
    if (f->nresults)
        snprintf(tests, sizeof(tests), ", %d test result%s", f->nresults, f->nresults == 1 ? "" : "s");
    snprintf(info, sizeof(info), "Also sent: DS Medic %s %s, %s%s%s (%s mode)%s%s%s", DM_VERSION_STR,
             DM_EDITION_SHORT, f->model ? f->model : "console", f->system_version ? " " : "",
             f->system_version ? f->system_version : "", f->mode, f->flashcart ? ", " : "",
             f->flashcart ? f->flashcart : "", tests);
    int ni = ui_wrap_clip(info, 39, il, 3);
    int yi = 188 - ni * 11;
    int room = (yi - 3 - 72) / 11;
    int n = ui_wrap_clip(f->text[0] ? f->text : "(no message)", 39, lines, room < 9 ? room : 9);
    for (int i = 0; i < n; i++)
        ui_text(SCR_TOP, &font_small, 10, 72 + i * 11, f->text[0] ? C_TEXT : C_DIM, lines[i]);
    ui_hline(SCR_TOP, 10, yi - 3, SCR_W - 20, C_LINE);
    for (int i = 0; i < ni; i++)
        ui_text(SCR_TOP, &font_small, 10, yi + i * 11, C_DIM, il[i]);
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
    dm_url u;
    if (dm_url_join(app_server_base(), "feedback", &u) != DM_URL_OK)
    {
        dm_strlcpy(why, "The server address cannot be used", wl);
        return false;
    }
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
        work_tick(50, "Sending your feedback...");
        ok = app_post_json(&u, json, n, id, idlen, why, wl);
        work_tick(100, ok ? "Sent" : "Not sent");
    }
    else if (cr == -2)
        dm_strlcpy(why, "Cancelled", wl);
    plat_net_disconnect();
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
    size_t n = dm_fb_issue_url(f, DM_PROJECT_URL, (size_t)dm_qr_capacity(DM_QR_MAX_VERSION, DM_QR_ECC_L), url,
                               sizeof(url), &cut);
    char explain[480];
    snprintf(explain, sizeof(explain),
             "Point your phone's camera at the top screen. It opens a new issue on DS Medic's GitHub page with your "
             "feedback filled in: read it and post it (a free GitHub account is needed).%s\n\nNothing is sent from "
             "the DS.",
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
            res[nres++] = (dm_fb_result){ A.sec[i].id, (int)A.sec[i].status, A.sec[i].scored ? A.sec[i].score : -1 };

    dm_feedback f;
    memset(&f, 0, sizeof(f));
    f.app_version = DM_VERSION_STR;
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

    dm_url u;
    int rc = dm_url_join(app_server_base(), "feedback", &u);
    bool server = rc == DM_URL_OK;
    char t[400], why[96], id[40], name[24];
    for (;;)
    {
        top_review(&f);
        if (server)
            snprintf(t, sizeof(t),
                     "Read your feedback on the top screen.%s\n\nA: send it to the DS Medic server over your saved "
                     "Wi-Fi. It is never shared or used against you.\nY: a QR code that opens it on your phone.",
                     hidden ? " Names, networks and serial numbers in it are hidden." : "");
        else
            snprintf(t, sizeof(t),
                     "Read your feedback on the top screen.%s\n\n%s A QR code opens it on your phone as a new "
                     "GitHub issue, or save it on the card.",
                     hidden ? " Names, networks and serial numbers in it are hidden." : "",
                     rc == DM_URL_EMPTY ? "This copy of DS Medic has no server to send it to."
                                        : "The server address in DSMedic/settings.ini cannot be used.");
        int c = ask_choice3("Send Feedback", t, server ? "Send now" : "Show the QR code",
                            server ? "QR code (GitHub issue)" : "Save on the card", "Edit");
        if (c < 0)
            return 0;
        if (server && c == 0)
        {
            if (fb_send(&f, id, sizeof(id), why, sizeof(why)))
            {
                snprintf(t, sizeof(t),
                         "Your feedback was received.%s%s\n\nThank you for helping to make DS Medic better. It is "
                         "never shared or used against you.",
                         id[0] ? "\n\nFeedback ID: " : "", id);
                top_review(&f);
                msg_box("Thank you", t);
                return 1;
            }
            bool saved = fb_save(&f, name, sizeof(name));
            snprintf(t, sizeof(t), "%s.\n\n%s%s%s\n\nYou can also send it with a QR code: Y on the next screen.", why,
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
            snprintf(t, sizeof(t),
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
            snprintf(t, sizeof(t),
                     "Add how the %d test%s you ran ended (PASS, WARN or FAIL, and the score)?\n\nIt helps to "
                     "understand a problem. Nothing else from the results is added.",
                     nran, nran == 1 ? "" : "s");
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
