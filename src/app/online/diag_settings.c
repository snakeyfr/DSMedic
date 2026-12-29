// DS Medic - the question about diagnostics at the first start, and Settings >
// Diagnostics: on or off, where the data goes, and "Delete my data".
// SPDX-License-Identifier: MIT
#include "diag_parts.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>

// Whether reports go to the public server built into this copy.
static bool public_server(void)
{
    app_server_info s;
    char why[200];
    return app_server(&s, why, sizeof(why)) && !s.own;
}

void diag_startup(void)
{
    bool pub = public_server();
    if (A.set.diag_consent == DM_CONSENT_UNSET)
    {
        top_diag_info();
        bool ok = ask_yes_no("Diagnostics",
                             pub ? "This app will collect basic diagnostic data to help improve our app. It is "
                                   "never shared or used against you.\n\n"
                                   "Nothing is sent until you say so. It goes encrypted to the DS Medic server, "
                                   "which deletes it after 180 days.\n\n"
                                   "Online, it also looks for features unlocked for this console. See Settings."
                                 : "This app will collect basic diagnostic data to help improve our app.\n\n"
                                   "Nothing is sent until you say so, and the data is never shared or used against "
                                   "you.\n\nYou can change this any time in Settings.",
                             "OK", "Opt out");
        A.set.diag_consent = ok ? DM_CONSENT_IN : DM_CONSENT_OUT;
        A.set.told_server = pub;
        app_settings_save();
        return;
    }
    if (A.set.diag_consent != DM_CONSENT_IN || A.set.told_server || !pub)
        return;

    // "OK" was said to a DS Medic that had no server: say once where reports
    // go now, and ask about the ones that waited for it.
    top_diag_info();
    int waiting = outbox_count(), c;
    if (waiting)
    {
        char t[300];
        phrase(t, sizeof(t),
               "DS Medic has its own server now. Reports you choose to send go to it encrypted, and are deleted "
               "after 180 days.\n\n%d {1?report is|reports are} waiting on this card. Send {1?it|them} with your next one?",
               waiting);
        c = ask_choice3("Diagnostics", t, "Yes, with the next one", waiting == 1 ? "No, delete it" : "No, delete them",
                        "Turn diagnostics off");
    }
    else
        c = ask_yes_no("Diagnostics",
                       "DS Medic has its own server now.\n\nReports you choose to send go to it encrypted, are deleted "
                       "after 180 days, and are never shared or used against you.\n\nAs before, nothing is sent until "
                       "you say so.",
                       "OK", "Opt out")
                ? 0
                : -1;
    if (c != 0)
        outbox_clear();
    if (c < 0)
        A.set.diag_consent = DM_CONSENT_OUT;
    A.set.told_server = true;
    app_settings_save();
}

// ---------------------------------------------------------------------------
// Settings > Diagnostics

static void toggle(void)
{
    if (A.set.diag_consent == DM_CONSENT_IN)
    {
        A.set.diag_consent = DM_CONSENT_OUT;
        int gone = outbox_clear();
        app_settings_save();
        if (gone)
        {
            char t[160];
            phrase(t, sizeof(t),
                   "Diagnostics are off.\n\n%d {1?report|reports} waiting to be sent {1?was|were} deleted from the card.",
                   gone);
            msg_box("Diagnostics", t);
        }
        return;
    }
    A.set.diag_consent = DM_CONSENT_IN;
    A.set.told_server = A.set.told_server || public_server(); // the top screen says where reports go
    app_settings_save();
}

static void where_screen(void)
{
    diag_fill("details");
    app_server_info s;
    char t[600], to[200], why[200];
    if (!app_server_where(to, sizeof(to)))
        phrase(t, sizeof(t), "Reports stay on this card: %s", to);
    else if (app_server(&s, why, sizeof(why)) && s.own)
        phrase(t, sizeof(t), "Reports you send go %s, as set in DSMedic/settings.ini.", to);
    else
        phrase(t, sizeof(t), "Reports you send go %s and are deleted after 180 days. Its address:\n%s", to, s.host);
    phrase_add(t, sizeof(t),
               "\n\nDevice ID: %s\nReports sent: %lu, waiting here: %d\n\nThe ID is made from a random number on "
               "this card. It does not tell your MAC address.",
               diag_now.devid, (unsigned long)A.set.uploads, outbox_count());
    top_diag_info();
    msg_box("Where your data goes", t);
}

// The copies of reports on this card. Returns how many had been waiting.
static int forget_card(void)
{
    static const char *const k_copies[] = { "diagnostics_last.json", "diagnostics_report.json" };
    char p[DM_PATH_MAX];
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_copies); i++)
        if (repair_path(k_copies[i], p, sizeof(p)))
            remove(p);
    return outbox_clear();
}

// Deletes what this console sent. The server finds it with the token that
// only this card and console can make.
static void delete_my_data(void)
{
    app_server_info s;
    char t[480], why[200], here[60];
    bool server = app_server(&s, why, sizeof(why));
    int waiting = outbox_count();
    phrase(here, sizeof(here), "%d {1?report|reports} waiting", waiting);
    top_diag_info();
    if (!server || !s.sealed)
    {
        // only a server that takes sealed requests can delete reports
        phrase(t, sizeof(t), "%s\n\nDelete the reports on this card (%s, and the copy of the last one)?",
               server ? "Reports on your own server can only be deleted there."
                      : "There is no server to use, so only this card can be cleaned.",
               here);
        if (ask_yes_no("Delete my data", t, "Delete", "Back"))
        {
            forget_card();
            msg_box("Deleted", "The reports on this card are deleted.");
        }
        return;
    }
    phrase(t, sizeof(t),
           "This deletes every report this console sent to the server, at once, and the ones on this card (%s).\n\n"
           "Reports sent with another card have another device ID: delete them from that card.",
           here);
    if (!ask_yes_no("Delete my data", t, "Delete", "Back"))
        return;
    char err[96] = "";
    long gone = -1;
    work_begin_net("Delete my data", "Starting Wi-Fi...");
    int cr = app_wifi_connect(err, sizeof(err));
    if (cr == 0)
    {
        work_tick(50, "Asking the server...");
        uint8_t token[32];
        char hex[65];
        app_device_token(token, NULL);
        for (int i = 0; i < 32; i++)
            snprintf(hex + 2 * i, 3, "%02x", token[i]);
        size_t len;
        int st;
        char *answer = app_server_call("forget", hex, 64, DIAG_ANSWER_MAX, &len, &st, err, sizeof(err));
        if (st == 200)
        {
            gone = dm_diag_answer_number(answer, "deleted");
            if (gone < 0)
                dm_strlcpy(err, "The server's answer could not be read", sizeof(err));
        }
        free(answer);
        work_tick(100, "Done");
    }
    app_wifi_off();
    work_end();
    top_diag_info();
    if (gone < 0)
    {
        if (cr == -2)
        {
            msg_box("Cancelled", "Nothing was deleted.");
            return;
        }
        app_error("Delete my data: %s", err);
        diag_log("reports not deleted: %s", err);
        phrase(t, sizeof(t), "%s.\n\nNothing was deleted. Please try again.", err);
        msg_box("Not deleted", t);
        return;
    }
    waiting = forget_card();
    A.set.uploads = 0;
    app_settings_save();
    diag_log("deleted %ld reports on the server and %d waiting on the card", gone, waiting);
    if (gone)
        phrase(t, sizeof(t),
               "Deleted: %ld {1?report|reports} on the server, and what was on this card.\n\nFeedback holds no device ID, so it "
               "is not deleted here. It goes by itself after 180 days, or sooner if you ask on the GitHub page with "
               "its ID.",
               gone);
    else
        phrase(t, sizeof(t),
               "The server has no reports from this console and card. What was on this card is deleted.\n\nIf you sent "
               "some and DSMedic/settings.ini was lost since, ask on the GitHub page with their Upload IDs "
               "(DSMedic/diag_log.txt lists them).");
    msg_box("Deleted", t);
}

void diag_settings_menu(void)
{
    static int sel;
    for (;;)
    {
        const bool on = A.set.diag_consent == DM_CONSENT_IN;
        const menu_item items[] = {
            { .label = "Diagnostics", .icon = ICO_SEND, .sec = -1, .toggle = on ? LIST_ON : LIST_OFF,
              .desc = "ON: DS Medic may ask to upload results after a test, to help improve the app. Nothing is sent "
                      "without your OK, and the data is never shared or used against you." },
            { .label = "Ask after tests", .icon = ICO_BELL, .sec = -1,
              .toggle = on && A.set.ask_after_tests ? LIST_ON : LIST_OFF, .why = on ? NULL : "Turn Diagnostics on first.",
              .desc = "ON: after the first test, DS Medic asks \"Upload info?\", once each time you start it. OFF: send "
                      "them yourself, with SELECT on the Check tab." },
            { .label = "Where your data goes", .icon = ICO_QUESTION, .sec = -1,
              .desc = "The server, your device ID, how many reports were sent and how many wait on the card." },
            { .label = "View data", .icon = ICO_EYE, .sec = -1,
              .desc = "Everything a report holds right now, exactly as it is sent." },
            { .label = "Delete my data", .icon = ICO_TRASH, .sec = -1,
              .desc = "Deletes every report this console sent to the DS Medic server, and the ones waiting on this "
                      "card." },
        };
        switch (menu_pick("Diagnostics", items, (int)DM_ARRAY_LEN(items), &sel, NULL))
        {
        case 0:
            toggle();
            break;
        case 1:
            A.set.ask_after_tests = !A.set.ask_after_tests;
            app_settings_save();
            break;
        case 2:
            where_screen();
            break;
        case 3:
            diag_view("settings");
            break;
        case 4:
            delete_my_data();
            break;
        default:
            return;
        }
    }
}
