// DS Medic - what is behind More > Updates: asks the DS Medic server for the
// newest version on a branch, puts it in the place of this copy, and tells the
// server's download counter. update_menu.c has the screens.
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
        const char *what = strstr(line, "  dsmedic " DM_VERSION_FULL " -> ");
        if (!what)
            continue;
        if (strstr(what, "-> " COUNTER ":"))
            untold = false;
        else if (strstr(what, ": installed\r\n"))
            untold = true;
    }
    fclose(f);
    if (untold)
        update_tell(DM_VERSION_FULL, DM_EDITION_KEY);
}

// ---------------------------------------------------------------------------
// what is new

#define UPDATE_LIST_MAX (16 * 1024)

static dm_update g_found; // a newer version that update_along() found; version "": none
static bool g_looked;     // the server was asked since the start
static bool g_asked;      // and so was the user

dm_branch update_branch(void)
{
    if (A.set.branch == DM_BRANCH_TESTER && !unlocked(DM_FEAT_UPDATES))
        return DM_BRANCH_MAIN; // this console is not on the testers' list any more
    return (dm_branch)A.set.branch;
}

void top_update(void)
{
    char t[200];
    phrase(t, sizeof(t), "You have DS Medic %s", DM_VERSION_FULL);
    phrase_add(t, sizeof(t), "\n%s\n\n", DM_EDITION_NAME);
    phrase_add(t, sizeof(t), "Updates come from %s", dm_branch_name(update_branch()));
    top_describe("Updates", ICO_UPDATE, "Updates", t, -1);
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
           DM_VERSION_FULL, DM_EDITION_NAME);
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

// Whether this copy of DS Medic can become the version that the server has. An
// older one is fine too: that is how to go back from Beta to Main. For another
// build of DS Medic it has to be this version or a newer one.
bool can_update(const dm_update *up, const char *edition)
{
    int cmp = dm_version_cmp(up->version, DM_VERSION_FULL);
    bool same_build = !strcmp(edition, DM_EDITION_KEY);
    return (same_build ? cmp != 0 : cmp >= 0) && dm_update_file_for(up, edition) != NULL;
}

// Asks the server for the list of this copy's branch, with the network up. NULL: why says why not.
static char *ask_list(app_again tries, size_t *len, int *st, char *why, size_t wl)
{
    static const char *const k_lists[DM_BRANCH_COUNT] = { "get update.txt", "get beta.txt", "get tester.txt" };
    const dm_branch branch = update_branch();
    char who[320];
    // only testers have to say who they are
    const size_t n = branch == DM_BRANCH_TESTER ? unlock_hello(who, sizeof(who)) : 0;
    char *text = tries == AGAIN_NEVER
                     ? app_server_ask(k_lists[branch], n ? who : NULL, n, UPDATE_LIST_MAX, tries, len, st, why, wl)
                     : app_server_call(k_lists[branch], n ? who : NULL, n, UPDATE_LIST_MAX, len, st, why, wl);
    return text;
}

// Asks what is new on the branch of this copy. false: why says why not. When
// there is something for this copy, the connection stays up for its download.
bool fetch_update(dm_update *up, const char *title, const char *edition, char *why, size_t wl)
{
    size_t len = 0;
    int st = 0;
    char *text = NULL;
    g_looked = true; // the user sees what comes out
    if (net_up(title, why, wl))
    {
        work_tick(-1, "Asking the DS Medic server...");
        text = ask_list(AGAIN_ALWAYS, &len, &st, why, wl);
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

// ---------------------------------------------------------------------------
// a newer version, found on the way
//
// Once after each start, when DS Medic is online for something else, it asks along what is new on its branch. The
// request for Main and Beta does not say which console asks.

const char *update_found(void)
{
    return g_found.version[0] ? g_found.version : NULL;
}

const dm_update *update_unasked(void)
{
    return g_found.version[0] && !g_asked ? &g_found : NULL;
}

void update_asked(void)
{
    g_asked = true;
}

void update_installed(void)
{
    g_found.version[0] = 0;
}

void update_along(const char *op)
{
    app_server_info s;
    char what[80], why[200];
    if (g_looked || !A.set.ask_updates || A.set.blocked || !app_server(&s, why, sizeof(why)) || s.own)
        return;
    // Feedback has no name on it, and a tester's question for updates has.
    if (update_branch() == DM_BRANCH_TESTER && (!strcmp(op, "feedback") || !strcmp(op, "forget")))
        return;
    g_looked = true; // also when it does not work: the user is waiting for something else
    dm_strlcpy(what, work_what(), sizeof(what));
    if (work_tick(-1, "Looking for a newer DS Medic..."))
    {
        size_t len = 0;
        int st = 0;
        char *text = ask_list(AGAIN_NEVER, &len, &st, why, sizeof(why));
        if (st != 200 || !dm_update_parse(&g_found, text, len) || dm_version_cmp(g_found.version, DM_VERSION_FULL) <= 0 ||
            !dm_update_file_for(&g_found, DM_EDITION_KEY))
            g_found.version[0] = 0;
        free(text);
    }
    work_tick(-1, what);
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

// Downloads f, a file of up, to path. back: it is older than this copy.
inst_rc update_install(const char *title, const dm_update *up, const dm_update_file *f, const char *path, bool back,
                       char *msg, size_t ml)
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
    return rc;
}
