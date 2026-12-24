// DS Medic - More > Updates: which branch this copy follows, what is new
// there, and the questions before anything is installed. update.c does the
// asking and the installing.
// SPDX-License-Identifier: MIT
#include "install.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

#define CHECK "Check for Updates"

// ---------------------------------------------------------------------------
// what there is for this copy

// What changed, on the top screen, while the bottom screen asks.
static void top_notes(const dm_update *up)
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

typedef enum
{
    LEAVE_IT,
    REPLACE, // this copy, wherever it is on the card
    SAVE,    // in DSMedic/Downloads
} answer;

// The branch has a newer version. path: where this copy is, "" when that is
// not known.
static answer ask_update(const dm_update *up, const char *path, const char *size)
{
    static const char *const k_is[DM_BRANCH_COUNT] = {
        "DS Medic %-s is out.",
        "DS Medic %-s is a beta: parts of it may not work yet.",
        "DS Medic %-s is a test version, only for testers so far.",
    };
    char version[40], is[120], q[420];
    snprintf(version, sizeof(version), up->date[0] ? "%s (%s)" : "%s", up->version, up->date);
    phrase(is, sizeof(is), k_is[up->branch], version);
    top_notes(up);
    if (!path[0])
    {
        phrase(q, sizeof(q),
               "%s You have %-s; what changes is on the top screen.\n\nDS Medic cannot tell which file it was started "
               "from, so it can save that version (%-s) in DSMedic/Downloads for you to copy over.",
               is, DM_VERSION_FULL, size);
        return ask_yes_no("Update available", q, "Save it", "Not now") ? SAVE : LEAVE_IT;
    }
    phrase(q, sizeof(q),
           "%s You have %-s; what changes is above.\n\nUpdate puts it over %-s (%-s, checked first; the old copy is "
           "kept as .bak) and counts as one download.",
           is, DM_VERSION_FULL, path, size);
    int c = ask_choice3("Update available", q, "Update", "Save in DSMedic/Downloads", "Not now");
    return c < 0 ? LEAVE_IT : c ? SAVE : REPLACE;
}

// This copy is newer than anything on the branch, as after a switch from Beta
// to Main.
static answer ask_back(const dm_update *up, const char *path, const char *size)
{
    char older[160], q[420];
    phrase(older, sizeof(older), "You have DS Medic %-s. The newest version on %s is %-s, which is older.",
           DM_VERSION_FULL, dm_branch_name(update_branch()), up->version);
    if (!path[0])
    {
        phrase(q, sizeof(q),
               "%s\n\nDS Medic cannot tell which file it was started from, so it can save that version (%-s) in "
               "DSMedic/Downloads for you to copy over.",
               older, size);
        return ask_yes_no("Older version", q, "Save it", "Keep this one") ? SAVE : LEAVE_IT;
    }
    phrase(q, sizeof(q), "%s\n\nGo back puts it over %-s (%-s, checked first; this copy is kept as .bak).", older, path,
           size);
    return ask_yes_no("Older version", q, "Go back", "Keep this one") ? REPLACE : LEAVE_IT;
}

static void say_result(inst_rc rc, answer how, const char *version, const char *msg)
{
    char t[600];
    switch (rc)
    {
    case INST_OK:
        if (how == REPLACE)
            phrase(t, sizeof(t), "%s\n\nExit and start DS Medic again to use it.", msg);
        else
            phrase(t, sizeof(t), "%s\n\nCopy it over your DS Medic file with a PC, or start it from there.", msg);
        msg_box(how == REPLACE ? "Updated" : "Saved", t);
        break;
    case INST_SAME:
        phrase(t, sizeof(t), "%s\n\nStart DS Medic again from it to use version %s.", msg, version);
        msg_box("Already downloaded", t);
        break;
    case INST_CANCEL:
        msg_box("Cancelled", "Nothing was changed.");
        break;
    default:
        app_error("Update to %s: %s", version, msg);
        phrase(t, sizeof(t), "%s.\n\nNothing on the card was changed: this version of DS Medic stays.", msg);
        msg_box("Not updated", t);
        break;
    }
}

// Asks about the version that the server has for this copy, and installs it.
static void offer(const dm_update *up, const dm_update_file *f)
{
    char path[DM_PATH_MAX], size[16], why[200], msg[400];
    bool back = dm_version_cmp(up->version, DM_VERSION_FULL) < 0;
    dm_tool_size(size, sizeof(size), f->size);
    if (!self_path(path, sizeof(path)))
        path[0] = 0;
    answer how = back ? ask_back(up, path, size) : ask_update(up, path, size);
    top_update();
    bool cannot = how != LEAVE_IT && app_cannot(DM_NEED_WRITE, why, sizeof(why));
    if (how == LEAVE_IT || cannot)
    {
        app_wifi_off();
        if (cannot)
            msg_box("Can't update here", why);
        return;
    }
    if (how == SAVE)
        snprintf(path, sizeof(path), "/DSMedic/Downloads/%s", base_name(f->file));
    inst_rc rc = update_install(CHECK, up, f, path, back, msg, sizeof(msg));
    if (rc == INST_OK && how == REPLACE && !back) // going back is no update
        update_tell(up->version, DM_EDITION_KEY);
    net_down();
    top_update();
    say_result(rc, how, up->version, msg);
}

// Asks the server for the newest version on the branch of this copy.
static void check(void)
{
    static dm_update up;
    char why[480], t[240];
    top_update();
    if (!update_server(CHECK))
        return;
    bool ok = fetch_update(&up, CHECK, DM_EDITION_KEY, why, sizeof(why));
    const dm_update_file *f = ok ? dm_update_file_for(&up, DM_EDITION_KEY) : NULL;
    top_update();
    if (!ok)
        update_failed(CHECK, why);
    else if (dm_version_cmp(up.version, DM_VERSION_FULL) == 0)
    {
        phrase(t, sizeof(t), "You have the newest version on %s: DS Medic %s.", dm_branch_name(update_branch()),
               DM_VERSION_FULL);
        msg_box("Up to date", t);
    }
    else if (!f)
    {
        phrase(t, sizeof(t),
               "DS Medic %s is out, but the server does not have its %s, so this copy cannot update from it.",
               up.version, DM_EDITION_NAME);
        msg_box("No file for this build", t);
    }
    else
        offer(&up, f);
}

// ---------------------------------------------------------------------------
// the list

static const struct
{
    const char *about, *question; // the question comes before the first switch to it
} k_branches[DM_BRANCH_COUNT] = {
    [DM_BRANCH_MAIN] = { "Finished versions. The right choice for almost everybody.",
                         "Main has the finished versions of DS Medic.\n\nIf this copy is newer than the newest one there, "
                         "you can keep it or go back." },
    [DM_BRANCH_BETA] = { "What comes next, before it is finished. Something in it may not work yet, and you can go back "
                         "to Main at any time.",
                         "Beta has the next version of DS Medic before it is finished. Fewer people have tried it, so "
                         "something in it may not work yet.\n\nYou can go back to Main here at any time." },
    [DM_BRANCH_TESTER] = { "Test versions, for the consoles on the list of testers, before anybody else gets them.",
                           "Tester has versions that hardly anybody has tried yet. Please tell us with More > Feedback "
                           "what does not work.\n\nYou can go back to Main here at any time." },
};

static dm_branch g_follow; // the one that was chosen in the list

static void open_branch(void)
{
    dm_branch now = update_branch();
    if (g_follow != now)
    {
        char title[40], stay[40];
        phrase(title, sizeof(title), "Switch to %s", dm_branch_name(g_follow));
        phrase(stay, sizeof(stay), "Stay with %s", dm_branch_name(now));
        top_update();
        if (!ask_yes_no(title, k_branches[g_follow].question, "Switch", stay))
            return;
        A.set.branch = (int)g_follow;
        app_settings_save();
    }
    check();
}

static void open_better(void)
{
    const char *name, *better = build_better(&name);
    if (better)
        build_get(better, name);
}

// One line of the list.
typedef struct
{
    char label[40];
    const char *about, *sent; // sent: what the server gets to know, for the lines that ask it
    void (*open)(void);
    dm_branch branch;
} entry;

static entry g_list[DM_BRANCH_COUNT + 2];

static void top_list(int i)
{
    const entry *e = &g_list[i];
    char t[64];
    top_header();
    phrase(t, sizeof(t), "You have DS Medic %s", DM_VERSION_FULL);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 55, C_TEXT, t);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 67, C_DIM, DM_EDITION_NAME);
    phrase(t, sizeof(t), "Updates come from %s", dm_branch_name(update_branch()));
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 77, C_DIM, t);
    top_panel(e->label, e->about);
    if (e->sent)
    {
        ui_hline(SCR_TOP, 12, 158, SCR_W - 24, C_LINE);
        draw_wrapped(SCR_TOP, 14, 162, 39, 2, C_DIM, e->sent);
    }
}

static const char *what_is_sent(dm_branch b)
{
    if (b == DM_BRANCH_TESTER)
        return "Asks the DS Medic server over Wi-Fi, and says which console this is.";
    if (A.set.unlock == DM_CONSENT_IN)
        return "Asks the DS Medic server over Wi-Fi, also for unlocked features.";
    return "Asks the DS Medic server over Wi-Fi. Only the version and build are sent.";
}

static int fill_list(void)
{
    int n = 0;
    for (int b = 0; b < DM_BRANCH_COUNT; b++)
    {
        if (b == DM_BRANCH_TESTER && !unlocked(DM_FEAT_UPDATES))
            continue;
        entry *e = &g_list[n++];
        *e = (entry){ "", k_branches[b].about, what_is_sent((dm_branch)b), open_branch, (dm_branch)b };
        phrase(e->label, sizeof(e->label), (dm_branch)b == update_branch() ? "%s " G_CHECK : "%s",
               dm_branch_name((dm_branch)b));
    }
    const char *name;
    if (build_better(&name))
    {
        entry *e = &g_list[n++];
        *e = (entry){ "",
                      app_on_dsi_sd()   ? "For the console's own SD card there is the TWiLight Menu++ build of DS Medic, "
                                          "which checks more here."
                      : A.fc.dsi_mode ? "Your card is a DSpico. It has its own build of DS Medic, which checks more here."
                                      : "If your card is a DSpico, it has its own build of DS Medic, which checks more here.",
                      what_is_sent(update_branch()), open_better, DM_BRANCH_MAIN };
        phrase(e->label, sizeof(e->label), "Get the %s", name);
    }
    g_list[n++] = (entry){ "All versions", "The releases page on GitHub, as a QR code for your phone: every version, what "
                                           "changed in it, and the files.",
                           NULL, releases_qr, DM_BRANCH_MAIN };
    return n;
}

void update_menu(void)
{
    int sel = (int)update_branch(); // the branches stand first, in their order
    while (!A.leave)
    {
        menu_item items[DM_ARRAY_LEN(g_list)];
        int n = fill_list();
        for (int i = 0; i < n; i++)
            items[i] = (menu_item){ g_list[i].label, g_list[i].about, -1, false, NULL };
        int c = menu_pick("Updates", items, n, &sel, top_list);
        if (c < 0)
            return;
        g_follow = g_list[c].branch;
        menu_open(g_list[c].open, NULL);
    }
}
