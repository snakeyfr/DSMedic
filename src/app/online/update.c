// DS Medic - More > Updates: asks the DS Medic server for a newer version
// (update.txt), puts it in the place of this copy, and tells the server's
// download counter.
// SPDX-License-Identifier: MIT
#include "install.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------------------
// the download counter
//
// The DS Medic server counts the updates that were installed. DS Medic tells
// it once the new version is on the card and was read back: the version and
// the edition, nothing about the console. 1.3.0 cannot do that yet, so the
// version it installed does, the first time it asks the server for something.
// install_log.txt says what was told, so that nothing counts twice.

#define COUNTER "download counter"

// Tells the server, with the network up. When that fails, the new version
// tries again (update_tell_late), so nobody has to read about it.
void update_tell(const char *version, const char *edition)
{
    app_server_info s;
    char body[32], why[160];
    if (A.con.emulator[0] || !app_server(&s, why, sizeof(why)) || !s.sealed)
        return; // an emulator is no DS, and a small server at home does not count
    work_tick(-1, "Adding one to the download counter...");
    snprintf(body, sizeof(body), "%s %s", version, edition);
    size_t len;
    int st;
    free(app_server_call("updated", body, strlen(body), 512, &len, &st, why, sizeof(why)));
    if (st == 200)
        install_log_line("dsmedic", version, COUNTER, "told");
    else if (st == 400 || st == 404) // a server that does not count this: it would say so every time
        install_log_line("dsmedic", version, COUNTER, why);
}

void update_tell_late(void)
{
    char p[DM_PATH_MAX], line[400];
    if (!repair_path("install_log.txt", p, sizeof(p)))
        return;
    FILE *f = fopen(p, "rb");
    if (!f)
        return;
    bool untold = false;
    while (fgets(line, sizeof(line), f))
    {
        const char *what = strstr(line, "  dsmedic " DM_VERSION_STR " -> ");
        if (!what)
            continue;
        if (strstr(what, "-> " COUNTER ":"))
            untold = false;
        else if (strstr(what, ": installed\r\n"))
            untold = true;
    }
    fclose(f);
    if (untold)
        update_tell(DM_VERSION_STR, DM_EDITION_KEY);
}

// ---------------------------------------------------------------------------
// Check for Updates: update.txt on the same server

#define UPDATE_LIST_MAX (16 * 1024)

void top_update(void)
{
    top_header();
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 66, C_ACC_L, "Check for Updates");
    char t[48];
    phrase(t, sizeof(t), "You have DS Medic %s", DM_VERSION_STR);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 90, C_TEXT, t);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 102, C_TEXT, DM_EDITION_NAME);
    if (unlocked(DM_FEAT_UPDATES))
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 122, C_ACC_L, "Test versions are unlocked.");
}

// What changed, on the top screen, while the bottom screen asks.
static void top_update_notes(const dm_update *up)
{
    top_header();
    char t[48];
    phrase(t, sizeof(t), "What's new in %s", up->version);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 58, C_ACC_L, t);
    int y = 78;
    for (int i = 0; i < up->nnotes && y <= 172; i++)
    {
        char b[112], lines[4][64];
        phrase(b, sizeof(b), G_BULLET " %s", up->notes[i]);
        int n = ui_wrap(b, 38, lines, 4);
        for (int j = 0; j < n && y <= 172; j++, y += 11)
            ui_text(SCR_TOP, &font_small, 10 + (j ? 8 : 0), y, C_TEXT, lines[j]);
    }
    if (!up->nnotes)
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 84, C_DIM, "(the server gives no notes)");
}

// The releases page as a QR code, for the phone.
void releases_qr(void)
{
    const char *url = DM_PROJECT_URL "/releases";
    const char *shown = strncmp(url, "https://", 8) == 0 ? url + 8 : url;
    char t[400];
    phrase(t, sizeof(t),
           "Point your phone's camera at the top screen to open DS Medic's releases page: every version, what "
           "changed, and the files to download.\n\nThis is %s, %s.",
           DM_VERSION_STR, DM_EDITION_NAME);
    qr_screen("Releases", url, t, shown);
}

// Where this copy of DS Medic is on the card ("/DSMedic_TWL.nds"), from the
// path it was started with. false: not known, not on this card, or a name
// with characters the updater does not write to.
bool self_path(char *out, size_t len)
{
    if (!plat_self_path(out, len))
        return false;
    size_t n = strlen(out);
    return n >= 6 && strcasecmp(out + n - 4, ".nds") == 0 && dm_tool_file_ok(out + 1);
}

#define TEST_VERSION "test version"

// Whether this copy of DS Medic was installed as a test version.
static bool is_test_copy(void)
{
    char p[DM_PATH_MAX], line[400];
    FILE *f = repair_path("install_log.txt", p, sizeof(p)) ? fopen(p, "rb") : NULL;
    if (!f)
        return false;
    bool test = false;
    while (!test && fgets(line, sizeof(line), f))
        test = strstr(line, "  dsmedic " DM_VERSION_STR " -> " TEST_VERSION ":") != NULL;
    fclose(f);
    return test;
}

// Whether this copy of DS Medic can become the version that the server has: a
// newer one, or the one for everyone after a test version that was taken back.
// The same version will do when it becomes another build.
bool can_update(const dm_update *up, const char *edition)
{
    int cmp = dm_version_cmp(up->version, DM_VERSION_STR);
    if (cmp == 0 ? !strcmp(edition, DM_EDITION_KEY) : cmp < 0 && !is_test_copy())
        return false;
    return dm_update_file_for(up, edition) != NULL;
}

// Downloads update.txt and reads it. false: why says why. When it has
// something for this copy, the connection stays up for its download.
bool fetch_update(dm_update *up, const char *title, const char *edition, char *why, size_t wl)
{
    size_t len = 0;
    int st = 0;
    char *text = NULL, who[300];
    if (net_up(title, why, wl))
    {
        work_tick(-1, "Asking the DS Medic server...");
        size_t n = unlock_hello(who, sizeof(who)); // a tester is offered test versions too
        text = app_server_call("get update.txt", n ? who : NULL, n, UPDATE_LIST_MAX, &len, &st, why, wl);
        if (st == 200)
            update_tell_late();
    }
    bool ok = st == 200;
    if (ok && !dm_update_parse(up, text, len))
    {
        phrase(why, wl, "The server's update list cannot be used: %s", up->error);
        ok = false;
    }
    free(text);
    if (ok && can_update(up, edition))
    {
        app_wifi_keep();
        work_end();
    }
    else
        net_down();
    return ok;
}

// Whether there is a server to ask. If not, the phone can look instead.
bool update_server(const char *title)
{
    char why[480];
    app_server_info s;
    if (app_server(&s, why, sizeof(why)))
        return true;
    phrase_add(why, sizeof(why),
               "\n\nYour phone can look for updates: the releases page lists every version and what changed.");
    if (ask_yes_no(title, why, "Show QR code", "Back"))
        releases_qr();
    return false;
}

// fetch_update() did not work.
void update_failed(const char *title, const char *why)
{
    if (!strcmp(why, "Cancelled"))
    {
        msg_box("Cancelled", "Nothing was downloaded.");
        return;
    }
    app_error("%s: %s", title, why);
    char t[600];
    phrase(t, sizeof(t), "%s.\n\nNothing was downloaded. The releases page on your phone lists every version too.",
           why);
    if (ask_yes_no("No update information", t, "Show QR code", "Back"))
        releases_qr();
}

// Downloads f, a file of up, to path. back: from a test version to an older one.
inst_rc update_install(const char *title, const dm_update *up, const dm_update_file *f, const char *path,
                              bool back, char *msg, size_t ml)
{
    char why[480];
    dm_tool t;
    memset(&t, 0, sizeof(t));
    dm_strlcpy(t.id, "dsmedic", sizeof(t.id));
    phrase(t.name, sizeof(t.name), "DS Medic %s", up->version);
    dm_strlcpy(t.version, up->version, sizeof(t.version));
    dm_strlcpy(t.file, f->file, sizeof(t.file));
    t.size = f->size;
    memcpy(t.sha1, f->sha1, sizeof(t.sha1));
    inst_rc rc;
    if (net_up(title, why, sizeof(why)))
        rc = install_one(&t, "update", path, msg, ml);
    else
    {
        rc = strcmp(why, "Cancelled") ? INST_FAIL : INST_CANCEL;
        phrase(msg, ml, "%s.", why);
    }
    static const char *const k_log[] = { "installed", "already there", "FAILED", "cancelled" };
    install_log(&t, path, rc == INST_FAIL ? msg : rc == INST_OK && back ? "put back" : k_log[rc]);
    if (up->test && rc == INST_OK)
        install_log_line(t.id, t.version, TEST_VERSION, "only for testers so far");
    return rc;
}

void update_check(void)
{
    top_update();
    char why[480];
    if (!update_server("Check for Updates"))
        return;
    const char *name, *better = build_better(&name);
    if (better)
    {
        char q[300], get[40];
        phrase(q, sizeof(q),
               "%s DS Medic, which checks more here.\n\nGet that one, or look for a newer Flashcart build?",
               app_on_dsi_sd() ? "For the console's own SD card there is the TWiLight Menu++ build of"
               : A.fc.dsi_mode ? "Your card is a DSpico. It has its own build of"
                               : "If your card is a DSpico, it has its own build of");
        phrase(get, sizeof(get), "Get the %s", name);
        int c = ask_choice3("Check for Updates", q, get, "Look for a newer Flashcart build", "Back");
        if (c == 0)
            build_get(better, name);
        if (c != 1)
            return;
    }
    if (!ask_yes_no("Check for Updates",
                    A.set.unlock == DM_CONSENT_IN
                        ? "DS Medic asks its server for the newest version, with your Wi-Fi settings, and looks for "
                          "features unlocked for this console.\n\nNothing is installed until you say so."
                        : "DS Medic asks its server for the newest version, with your Wi-Fi settings. Only the app's "
                          "version and build are sent.\n\nNothing is installed until you say so.",
                    "Check now", "Back"))
        return;
    static dm_update up;
    bool ok = fetch_update(&up, "Check for Updates", DM_EDITION_KEY, why, sizeof(why));
    top_update();
    if (!ok)
    {
        update_failed("Check for Updates", why);
        return;
    }
    int cmp = dm_version_cmp(up.version, DM_VERSION_STR);
    bool back = cmp < 0 && can_update(&up, DM_EDITION_KEY); // from a test version
    if (cmp <= 0 && !back)
    {
        char t[200];
        if (cmp == 0)
            phrase(t, sizeof(t), "You have the newest version: DS Medic %s.", DM_VERSION_STR);
        else
            phrase(t, sizeof(t), "You have the newest version: DS Medic %s. The server offers %s, which is older.",
                   DM_VERSION_STR, up.version);
        msg_box("Up to date", t);
        return;
    }
    const dm_update_file *f = dm_update_file_for(&up, DM_EDITION_KEY);
    if (!f)
    {
        char t[240];
        phrase(t, sizeof(t),
               "DS Medic %s is out, but the server does not have its %s, so this copy cannot update from it.",
               up.version, DM_EDITION_NAME);
        msg_box("No file for this build", t);
        return;
    }
    char path[DM_PATH_MAX], sz[16], q[420];
    dm_tool_size(sz, sizeof(sz), f->size);
    bool self = self_path(path, sizeof(path));
    int c;
    top_update_notes(&up);
    if (back && self)
    {
        phrase(q, sizeof(q),
               "You have DS Medic %s, a test version. The newest one for everyone is %s.\n\nThis puts %s back over "
               "%s (%s, checked first; the test version is kept as .bak).",
               DM_VERSION_STR, up.version, up.version, path, sz);
        c = ask_choice3("Test version", q, "Go back", "Save in DSMedic/Downloads", "Keep the test version");
    }
    else if (up.test && self)
    {
        phrase(q, sizeof(q),
               "DS Medic %s is a test version, only for testers so far. You have %s; what changes is above.\n\n"
               "Update puts it over %s (%s, checked first; the old copy is kept as .bak) and counts as one "
               "download.",
               up.version, DM_VERSION_STR, path, sz);
        c = ask_choice3("Test version available", q, "Update", "Save in DSMedic/Downloads", "Not now");
    }
    else if (self)
    {
        phrase(q, sizeof(q),
               "DS Medic %s is out%s%s%s. You have %s; what changed is above.\n\nUpdate puts it over %s (%s, "
               "checked first; the old copy is kept as .bak) and counts as one download.",
               up.version, up.date[0] ? " (" : "", up.date, up.date[0] ? ")" : "", DM_VERSION_STR, path, sz);
        c = ask_choice3("Update available", q, "Update", "Save in DSMedic/Downloads", "Not now");
    }
    else
    {
        phrase(q, sizeof(q),
               "DS Medic %s is %s. You have %s; what changed is on the top screen.\n\nDS Medic cannot tell which "
               "file it was started from, so it can save that version (%s) in DSMedic/Downloads for you to "
               "copy over.",
               up.version, up.test ? "a test version" : back ? "the newest one for everyone" : "out", DM_VERSION_STR,
               sz);
        c = ask_yes_no("Update available", q, "Save it", "Not now") ? 1 : -1;
    }
    top_update();
    if (c < 0)
    {
        app_wifi_off();
        return;
    }
    if (c == 1)
        snprintf(path, sizeof(path), "/DSMedic/Downloads/%s", base_name(f->file));
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        app_wifi_off();
        msg_box("Can't update here", why);
        return;
    }
    char msg[400];
    inst_rc rc = update_install("Check for Updates", &up, f, path, back, msg, sizeof(msg));
    if (rc == INST_OK && c == 0 && !back) // going back is no update
        update_tell(up.version, DM_EDITION_KEY);
    net_down();
    top_update();
    char out[600];
    switch (rc)
    {
    case INST_OK:
        if (c == 0)
            phrase(out, sizeof(out), "%s\n\nExit and start DS Medic again to use the new version.", msg);
        else
            phrase(out, sizeof(out), "%s\n\nCopy it over your DS Medic file with a PC, or start it from there.",
                   msg);
        msg_box(c == 0 ? "Updated" : "Saved", out);
        break;
    case INST_SAME:
        phrase(out, sizeof(out), "%s\n\nStart DS Medic again from it to use version %s.", msg, up.version);
        msg_box("Already downloaded", out);
        break;
    case INST_CANCEL:
        msg_box("Cancelled", "Nothing was changed.");
        break;
    default:
        app_error("Update to %s: %s", up.version, msg);
        phrase(out, sizeof(out), "%s.\n\nNothing on the card was changed: this version of DS Medic stays.", msg);
        msg_box("Not updated", out);
        break;
    }
}
