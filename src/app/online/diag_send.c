// DS Medic - sending diagnostics reports: "Upload info?" after a test, and
// "Send Device Diagnostics Info".
//
// Nothing is sent without the user choosing to. The user can read the exact
// data before that (diag_view.c). A report that cannot be sent waits on the
// card.
// SPDX-License-Identifier: MIT
#include "diag_parts.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Top screen: what a report holds, what it never holds, and where it goes.
void top_diag_info(void)
{
    top_header();
    ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
    int y = 62;
    ui_text(SCR_TOP, &font_bold, 12, y, C_PASS, G_CHECK " Sent only when you choose to:");
    y += 14;
    static const char *const sent[] = {
        "Test results and errors",
        "Model, system version, serial number",
        "A random device ID",
    };
    for (unsigned i = 0; i < DM_ARRAY_LEN(sent); i++, y += 11)
        ui_textf(SCR_TOP, &font_small, 18, y, C_TEXT, G_BULLET " %s", sent[i]);
    y += 3;
    ui_text(SCR_TOP, &font_bold, 12, y, C_FAIL, G_CROSS " Never sent:");
    y += 14;
    static const char *const never[] = {
        "Wi-Fi names, passwords, MAC address",
        "Your nickname, birthday or message",
        "Your games, saves, photos or files",
    };
    for (unsigned i = 0; i < DM_ARRAY_LEN(never); i++, y += 11)
        ui_textf(SCR_TOP, &font_small, 18, y, C_TEXT, G_BULLET " %s", never[i]);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, y + 3, C_ACC_L, "Never shared or used against you.");
    app_server_info s;
    char why[200];
    const char *where = !app_server(&s, why, sizeof(why)) ? "No server to use: kept on the card."
                        : !s.sealed                       ? "To your own server, not encrypted."
                        : s.own                           ? "Encrypted, to your own server."
                                                          : "Encrypted. Deleted after 180 days.";
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, y + 14, C_ACC_L, where);
}

typedef enum
{
    POST_OK,
    POST_REFUSED, // the server will never take this report
    POST_FAILED,  // not now: it stays on the card
} post_rc;

static post_rc post_report(const char *body, size_t n, char *id, size_t idlen, char *why, size_t wl)
{
    size_t len;
    int st;
    char *answer = app_server_call("upload", body, n, DIAG_ANSWER_MAX, &len, &st, why, wl);
    dm_diag_answer_id(answer, id, idlen);
    free(answer);
    return st >= 200 && st <= 299 ? POST_OK : st == 400 || st == 413 ? POST_REFUSED : POST_FAILED;
}

// One "Send": the report, where its copy is, and what came of it.
typedef struct
{
    char *json; // this report
    size_t n;
    bool once;                   // not kept in the queue
    char name[24];               // its file in the queue, or ""
    char once_path[DM_PATH_MAX]; // once: its file on the card, or ""
    int cr;                      // what app_wifi_connect said
    int sent, waiting, dropped;  // reports, older ones included
    bool cur_sent, cur_refused;  // this report
    char id[40];                 // the upload ID of the last one sent
    char why[96], refused[96];
} sending;

// A copy stays on the card: in the queue, or (sent once) as a single file.
static void keep_copy(sending *s)
{
    if (!s->once)
        outbox_add(s->json, s->n, s->name, sizeof(s->name));
    else if (!repair_path("diagnostics_report.json", s->once_path, sizeof(s->once_path)) ||
             !app_write_file(s->once_path, s->json, s->n))
        s->once_path[0] = 0;
}

static void say_no_server(const sending *s, const char *reason)
{
    char t[480];
    if (s->once ? s->once_path[0] : s->name[0])
        phrase(t, sizeof(t), "%s\n\nThe report is saved on the card:\n%s%s\n\n%s", reason,
               s->once ? "DSMedic/" : "DSMedic/outbox/", s->once ? "diagnostics_report.json" : s->name,
               s->once ? "Nothing was sent."
                       : "Nothing was sent. It goes with the next report you send from a DS Medic with a server.");
    else
        phrase(t, sizeof(t), "%s\n\nNothing was sent, and the report could not be saved on the card.", reason);
    diag_log("report %s not sent: %s", s->once ? "(once)" : s->name, reason);
    msg_box("Not sent", t);
}

// Sends one report of the queue, and takes it off the card once the server has it or refused it. file: room for it.
static post_rc send_from_queue(sending *s, const char *name, const char *old_id, char *file)
{
    char p[DM_PATH_MAX], id[40];
    if (!outbox_path(name, p, sizeof(p)) || !app_read_text(p, file, DIAG_FILE_MAX))
        return POST_OK; // the next one may be fine
    // DS Medic 1.2.0 made another device ID, which "Delete my data" could not find
    char *at = strstr(file, old_id);
    if (at)
        memcpy(at, diag_now.devid, strlen(diag_now.devid));

    bool cur = !strcmp(name, s->name);
    post_rc rc = post_report(file, strlen(file), id, sizeof(id), s->why, sizeof(s->why));
    if (rc == POST_FAILED)
        return rc;
    remove(p);
    if (rc == POST_OK)
    {
        s->sent++;
        s->cur_sent |= cur;
        dm_strlcpy(s->id, id, sizeof(s->id));
        diag_log("sent %s (%lu bytes), upload ID %s", name, (unsigned long)strlen(file), id[0] ? id : "-");
        return rc;
    }
    s->dropped++;
    s->cur_refused |= cur;
    dm_strlcpy(s->refused, s->why, sizeof(s->refused));
    s->why[0] = 0;
    diag_log("the server refused %s, deleted: %s", name, s->refused);
    return rc;
}

// The queue, oldest first. This report is the newest.
static post_rc send_queue(sending *s)
{
    ob_name l[DIAG_WAITING_MAX + 4];
    int nl = outbox_list(l, DIAG_WAITING_MAX + 4);
    char old_id[20];
    uint8_t token[32];
    app_device_token(token, old_id);
    post_rc rc = POST_OK;
    char *file = malloc(DIAG_FILE_MAX);
    if (!file)
    {
        phrase(s->why, sizeof(s->why), "Not enough memory");
        rc = POST_FAILED;
    }
    for (int i = 0; i < nl && rc != POST_FAILED; i++)
    {
        char msg[48];
        phrase(msg, sizeof(msg), "Sending report %d of %d...", i + 1, nl);
        work_tick(i * 100 / nl, msg);
        rc = send_from_queue(s, l[i].name, old_id, file);
    }
    free(file);
    s->waiting = outbox_count();
    return rc;
}

// Not in the queue: straight from memory.
static void send_from_memory(sending *s)
{
    char id[40];
    work_tick(50, "Sending the report...");
    if (post_report(s->json, s->n, id, sizeof(id), s->why, sizeof(s->why)) != POST_OK)
        return;
    s->sent++;
    s->cur_sent = true;
    dm_strlcpy(s->id, id, sizeof(s->id));
    diag_log("sent a report (%lu bytes), upload ID %s", (unsigned long)s->n, id[0] ? id : "-");
}

// Goes online and sends what there is. true: all of it is sent.
static bool send_all(sending *s)
{
    work_begin_net("Send Diagnostics", "Starting Wi-Fi...");
    s->cr = app_wifi_connect(s->why, sizeof(s->why));
    if (s->cr == 0)
    {
        post_rc rc = s->once ? POST_OK : send_queue(s);
        if ((s->once || !s->name[0]) && rc != POST_FAILED)
            send_from_memory(s);
        work_tick(100, "Done");
    }
    app_wifi_off();
    work_end();

    if (s->sent)
    {
        A.set.uploads += (uint32_t)s->sent;
        app_settings_save();
        char last[DM_PATH_MAX];
        if (repair_path("diagnostics_last.json", last, sizeof(last)))
            app_write_file(last, s->json, s->n);
    }
    return s->cur_sent && s->waiting == 0;
}

static void say_sent(const sending *s)
{
    char t[480], more[128] = "";
    if (s->sent > 1)
        phrase(more, sizeof(more), "\n%d reports were sent (%d had been waiting).", s->sent, s->sent - 1);
    if (s->dropped)
        phrase_add(more, sizeof(more), "\n%d old {1?one|ones} could not be used.", s->dropped);
    phrase(t, sizeof(t),
           "Thank you! Your report was received.%s\n\nUpload ID: %s\nKeep this ID if you ask for help: it finds "
           "your report.\n\nYour data is never shared or used against you.",
           more, s->id[0] ? s->id : "(none given)");
    msg_box("Diagnostics sent", t);
}

static void say_refused(const sending *s)
{
    char t[480];
    app_error("Upload refused: %s", s->refused);
    phrase(t, sizeof(t), "The server could not use this report: %s.\n\nIt was deleted from the card.", s->refused);
    msg_box("Not sent", t);
}

// What helps when there is no saved connection.
static const char *wifi_hint(const sending *s)
{
    if (s->cr != -1 || plat_wifi_wfc_count() > 0)
        return "";
    return A.hw.dsi_mode ? "\n\nSet up a connection in System Settings > Internet."
                         : "\n\nDS mode needs a connection saved from a DS Wi-Fi game (open or WEP networks only).";
}

static void say_not_sent(sending *s)
{
    char t[480];
    if (s->cr == -2)
        dm_strlcpy(s->why, "Cancelled", sizeof(s->why));
    else if (s->cr == 0 && !s->why[0])
        dm_strlcpy(s->why, "The report could not be read back from the card", sizeof(s->why));
    app_error("Upload: %s", s->why);
    diag_log("not sent: %s", s->why);
    if (s->once)
        phrase(t, sizeof(t), "%s.\n\nNothing was sent.%s", s->why,
               s->once_path[0] ? " A copy is on the card: DSMedic/diagnostics_report.json." : "");
    else if (s->sent && s->name[0])
        phrase(t, sizeof(t),
               "%d {1?report was|reports were} sent, then: %s.\n\n%d {3?report is|reports are} still waiting on the "
               "card and will be sent next time.",
               s->sent, s->why, s->waiting);
    else
        phrase(t, sizeof(t), "%s.\n\n%s%s", s->why,
               s->name[0] ? "The report is saved on the card and will be sent the next time you send diagnostics."
                          : "This report was not sent, and it could not be saved on the card.",
               wifi_hint(s));
    msg_box(s->cr == -2 ? "Cancelled" : "Not sent", t);
}

// Builds a report and sends it with the reports waiting on the card (once:
// only this report, nothing is queued). Returns true when it arrived.
static bool diag_send(const char *trigger, bool once)
{
    sending s = { .once = once, .cr = -1 };
    bool ok = false;
    s.json = malloc(DIAG_MAX);
    if (!s.json)
    {
        msg_box("Send Diagnostics", "Not enough memory to build the report.");
        return false;
    }
    diag_fill(trigger);
    s.n = dm_diag_payload(&diag_now.in, s.json, DIAG_MAX);
    if (!s.n)
    {
        app_error("Report did not fit in memory");
        msg_box("Send Diagnostics", "The report could not be built.");
        goto out;
    }
    A.diag_seq++;
    keep_copy(&s);

    char reason[200];
    if (!app_server_where(reason, sizeof(reason)))
    {
        say_no_server(&s, reason);
        goto out;
    }
    ok = send_all(&s);
    if (ok)
        say_sent(&s);
    else if (s.cur_refused)
        say_refused(&s);
    else
        say_not_sent(&s);
out:
    free(s.json);
    return ok;
}

void diag_after_test(const char *key)
{
    if (A.set.diag_consent != DM_CONSENT_IN || !A.set.ask_after_tests)
        return;
    char trig[48];
    snprintf(trig, sizeof(trig), "after-test:%s", key);
    diag_fill(trig);
    int prob = 0;
    int nres = dm_diag_count_lines(&diag_now.in, &prob);
    if (!nres)
        return;
    top_diag_info();
    char t[300];
    phrase(t, sizeof(t),
           "Upload info? (this won't be shared)\n\nSends these test results (%d {1?line|lines}, %d {2?problem|problems}) and basic "
           "console info to help improve DS Medic. No personal info is sent.",
           nres, prob);
    int c = ask_choice3("Upload info?", t, "Upload", "Don't ask again", "Not now");
    if (c == 0)
        diag_send(trig, false);
    else if (c == 1)
    {
        A.set.ask_after_tests = false;
        app_settings_save();
        msg_box("Upload info?", "DS Medic will not ask after tests any more.\n\nYou can still send a report with "
                                "Send Device Diagnostics Info in Reports, and turn the question back on in "
                                "Settings.");
    }
}

// The confirmation screen. 0 = send, 1 = view data, 2 = QR code, -1 = cancel.
static int send_confirm(int nres, int nprob)
{
    top_diag_info();
    ui_clear(SCR_BOT, C_BG);
    bot_title("Send Diagnostics", "");
    char t[480], to[200];
    bool server = app_server_where(to, sizeof(to));
    phrase(t, sizeof(t),
           "Send device diagnostics info?\n\n%d {1?result|results} (%d {2?problem|problems}), and the console's model, system "
           "version and serial number%s%s%s",
           nres, nprob, server ? ", go " : ".\n\n",
           server ? to : "There is no server to use: the report will be saved on the card.",
           server ? " over your saved Wi-Fi." : "");
    char lines[9][64];
    int nl = ui_wrap(t, 40, lines, 8);
    for (int i = 0; i < nl; i++)
        ui_text(SCR_BOT, &font_small, 8, 24 + i * 11, C_TEXT, lines[i]);
    bot_button(8, 120, 118, 24, "A: Send", true);
    bot_button(130, 120, 118, 24, "Y: View data", false);
    bot_button(8, 148, 118, 24, "X: Phone (QR)", false);
    bot_button(130, 148, 118, 24, "B: Cancel", false);
    bot_footer("Never shared or used against you");
    plat_snapshot("ask Send Diagnostics");
    wait_release();
    for (;;)
    {
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down)
            app_entropy(in, sizeof(*in));
        int c = -2;
        if ((in->down & K_A) || hit(8, 120, 118, 24))
            c = 0;
        else if ((in->down & K_Y) || hit(130, 120, 118, 24))
            c = 1;
        else if ((in->down & K_X) || hit(8, 148, 118, 24))
            c = 2;
        else if ((in->down & K_B) || hit(130, 148, 118, 24))
            c = -1;
        if (c != -2)
        {
            wait_release();
            return c;
        }
    }
}

void diag_menu(void)
{
    bool once = false;
    if (A.set.diag_consent != DM_CONSENT_IN)
    {
        top_diag_info();
        int c = ask_choice3("Send Diagnostics",
                            "Diagnostics are off, so DS Medic does not ask to upload after tests.\n\nSend this one "
                            "report anyway, or turn diagnostics on?",
                            "Send this report once", "Turn diagnostics on", "Cancel");
        if (c < 0)
            return;
        if (c == 1)
        {
            A.set.diag_consent = DM_CONSENT_IN;
            app_settings_save();
        }
        else
            once = true;
    }
    diag_fill("menu");
    int prob = 0;
    int nres = dm_diag_count_lines(&diag_now.in, &prob);
    if (!nres)
    {
        top_diag_info();
        int c = ask_choice3("Send Diagnostics",
                            "No tests have been run yet, so the report would only hold basic console info.\n\nRun "
                            "the health check first?",
                            A.basic ? "Run the Basic Health Check" : "Run the Quick Health Check",
                            "Send basic info only", "Cancel");
        if (c < 0)
            return;
        if (c == 0)
            quick_check();
        diag_fill("menu");
        nres = dm_diag_count_lines(&diag_now.in, &prob);
    }
    for (;;)
    {
        int c = send_confirm(nres, prob);
        if (c < 0)
            return;
        if (c == 1)
            diag_view("menu");
        else if (c == 2)
            diag_share_qr();
        else
        {
            diag_send("menu", once);
            return;
        }
    }
}
