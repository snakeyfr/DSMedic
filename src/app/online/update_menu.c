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
    char t[48], lines[4][UI_LINE];
    int y = 50;
    top_page("Updates");
    ui_card(SCR_TOP, 6, 25, SCR_W - 12, 162);
    phrase(t, sizeof(t), "What's new in %s", up->version);
    ui_text(SCR_TOP, &font_bold, 16, 30, C_ACC_L, t);
    ui_hline(SCR_TOP, 16, 47, SCR_W - 32, C_LINE);
    for (int i = 0; i < up->nnotes; i++, y += 3)
    {
        const int n = ui_wrap(&font_small, up->notes[i], SCR_W - 44, lines, 4);
        if (y + n * font_small.step > 184)
            break;
        ui_disc(SCR_TOP, 19, y + 6, 2, C_ACC);
        for (int j = 0; j < n; j++, y += font_small.step)
            ui_text_raw(SCR_TOP, &font_small, 27, y, C_TEXT, lines[j]);
    }
    if (!up->nnotes)
        ui_text(SCR_TOP, &font_small, 16, y, C_DIM, "(the server gives no notes)");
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
               "%s You have %-s.\n\nDS Medic cannot tell which file it was started "
               "from, so it can save that version (%-s) in DSMedic/Downloads for you to copy over.",
               is, DM_VERSION_FULL, size);
        return ask_yes_no("Update available", q, "Save it", "Not now") ? SAVE : LEAVE_IT;
    }
    phrase(q, sizeof(q),
           "%s You have %-s.\n\nUpdate puts it over %-s (%-s, checked first; the old copy is "
           "kept as .bak) and counts as one download.",
           is, DM_VERSION_FULL, path, size);
    int c = ask_choice3("Update available", q, "Update", "Save in DSMedic/Downloads", "Not now");
    return c < 0 ? LEAVE_IT : c ? SAVE : REPLACE;
}

// The same, when DS Medic was online for something else and found it by itself.
static answer ask_by_itself(const dm_update *up, const char *path, const char *size)
{
    char q[480];
    phrase(q, sizeof(q), "DS Medic %-s is out. You have %-s.\n\nUpdate now?", up->version, DM_VERSION_FULL);
    if (path[0])
        phrase_add(q, sizeof(q), " It takes the place of %-s (%-s, checked first). The old copy is kept as .bak.", path, size);
    else
        phrase_add(q, sizeof(q), " DS Medic cannot tell which file it was started from, so it saves the new one (%-s) in "
                                 "DSMedic/Downloads for you to copy over.", size);
    top_notes(up);
    const int c = ask_choice3("Update available", q, "Yes", "Don't ask again", "No");
    if (c == 1)
    {
        A.set.ask_updates = false;
        app_settings_save();
        msg_box("Update available", "DS Medic will not ask about updates any more.\n\nMore > Updates still has them, and "
                                    "can turn the question back on.");
    }
    return c ? LEAVE_IT : path[0] ? REPLACE : SAVE;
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

// Asks about the version that the server has for this copy, and installs it. by_itself: nobody had looked for it.
static void offer(const dm_update *up, const dm_update_file *f, bool by_itself)
{
    char path[DM_PATH_MAX], size[16], why[200], msg[400];
    bool back = dm_version_cmp(up->version, DM_VERSION_FULL) < 0;
    dm_tool_size(size, sizeof(size), f->size);
    if (!self_path(path, sizeof(path)))
        path[0] = 0;
    answer how = by_itself ? ask_by_itself(up, path, size) : back ? ask_back(up, path, size) : ask_update(up, path, size);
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
    if (rc == INST_OK)
        update_installed(); // up may be what was found: not before its last use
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
        offer(&up, f, false);
}

void update_offer(void)
{
    const dm_update *up = update_unasked();
    if (!up || A.leave)
        return;
    update_asked();
    offer(up, dm_update_file_for(up, DM_EDITION_KEY), true);
}

static void switch_question(void)
{
    A.set.ask_updates = !A.set.ask_updates;
    app_settings_save();
}

// ---------------------------------------------------------------------------
// the list

static const struct
{
    ui_icon_id icon;
    const char *note, *about, *question; // the question comes before the first switch to it
} k_branches[DM_BRANCH_COUNT] = {
    [DM_BRANCH_MAIN] = { ICO_SHIELD, "finished versions", "Finished versions. The right choice for almost everybody.",
                         "Main has the finished versions of DS Medic.\n\nIf this copy is newer than the newest one there, "
                         "you can keep it or go back." },
    [DM_BRANCH_BETA] = { ICO_FLASK, "what comes next", "What comes next, before it is finished. Something in it may not work yet, and you can go back "
                         "to Main at any time.",
                         "Beta has the next version of DS Medic before it is finished. Fewer people have tried it, so "
                         "something in it may not work yet.\n\nYou can go back to Main here at any time." },
    [DM_BRANCH_TESTER] = { ICO_BUG, "test versions", "Test versions, for the consoles on the list of testers, before anybody else gets them.",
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

#define ROWS (DM_BRANCH_COUNT + 4) // the heading, another build, all versions, the question

static struct
{
    menu_item item[ROWS];
    char desc[ROWS][420];
    void (*open[ROWS])(void);
    dm_branch branch[ROWS];
    int n;
} L;

static const char *what_is_sent(dm_branch b)
{
    if (b == DM_BRANCH_TESTER)
        return "Asks the DS Medic server over Wi-Fi, and says which console this is.";
    if (A.set.unlock == DM_CONSENT_IN)
        return "Asks the DS Medic server over Wi-Fi, also for unlocked features.";
    return "Asks the DS Medic server over Wi-Fi. Only the version and build are sent.";
}

// sent: what the server gets to know, NULL when it is not asked.
static void add(menu_item it, const char *about, const char *sent, void (*open)(void), dm_branch branch)
{
    char *desc = L.desc[L.n];
    phrase(desc, sizeof(L.desc[0]), sent ? "%s\n\n%s" : "%s", about, sent);
    it.sec = -1;
    it.desc = desc;
    L.item[L.n] = it;
    L.open[L.n] = open;
    L.branch[L.n++] = branch;
}

static void list_make(void)
{
    static char have[64], get[40];
    const char *name;
    L.n = 0;
    phrase(have, sizeof(have), "You have DS Medic %s", DM_VERSION_FULL);
    add((menu_item){ .label = have, .head = true }, "", NULL, NULL, DM_BRANCH_MAIN);
    for (dm_branch b = DM_BRANCH_MAIN; b < DM_BRANCH_COUNT; b++)
        if (b != DM_BRANCH_TESTER || unlocked(DM_FEAT_UPDATES))
            add((menu_item){ .label = dm_branch_name(b), .note = k_branches[b].note, .icon = k_branches[b].icon,
                             .value = b == update_branch() ? "in use " G_CHECK : NULL },
                k_branches[b].about, what_is_sent(b), open_branch, b);
    if (build_better(&name))
    {
        phrase(get, sizeof(get), "Get the %s", name);
        add((menu_item){ .label = get, .icon = ICO_DOWNLOAD },
            app_on_dsi_sd() ? "For the console's own SD card there is the TWiLight Menu++ build of DS Medic, which "
                              "checks more here."
            : A.fc.dsi_mode ? "Your card is a DSpico. It has its own build of DS Medic, which checks more here."
                            : "If your card is a DSpico, it has its own build of DS Medic, which checks more here.",
            what_is_sent(update_branch()), open_better, DM_BRANCH_MAIN);
    }
    add((menu_item){ .label = "All versions", .icon = ICO_QR },
        "The releases page on GitHub, as a QR code for your phone: every version, what changed in it, and the files.",
        NULL, releases_qr, DM_BRANCH_MAIN);
    add((menu_item){ .label = "Ask about updates", .icon = ICO_BELL, .toggle = A.set.ask_updates ? LIST_ON : LIST_OFF },
        "ON: when DS Medic is online for something else and there is a newer version, it asks whether you want it. Once "
        "each time you start it, at most.",
        NULL, switch_question, update_branch());
}

void update_menu(void)
{
    int sel = 1 + (int)update_branch(); // below the heading, in their order
    while (!A.leave)
    {
        list_make();
        const int c = menu_pick("Updates", L.item, L.n, &sel, NULL);
        if (c < 0)
            return;
        g_follow = L.branch[c];
        menu_open(L.open[c], NULL);
    }
}
