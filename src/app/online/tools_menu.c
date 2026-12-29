// DS Medic - More > Install Tools: homebrew tools from the DS Medic server
// (tools.txt), and new copies of damaged files for Repair Mode.
//
// What DS Medic cannot put on the card itself, such as a guide, opens on a
// phone with a QR code. DS Medic never writes the NAND here: an installer such
// as Unlaunch's does that itself, when the user runs it.
// SPDX-License-Identifier: MIT
#include "install.h"
#include "lang.h"

#include <string.h>

// ---------------------------------------------------------------------------
// a tool

static void tool_env(dm_tool_env *e)
{
    memset(e, 0, sizeof(*e));
    e->dsi_family = A.con.dsi_family;
    e->is_3ds = A.con.is_3ds;
    e->on_dsi_sd = app_on_dsi_sd();
    e->has_storage = plat_root()[0] != 0;
    e->model = A.con.name;
    e->storage_name = (A.fc.present && !app_on_dsi_sd()) ? A.fc.name : plat_root_name();
}

// What a tool is. The server puts its licence and its source behind the text:
// taken apart here, so that both parts can be shown in the console's language.
static const char *about(const dm_tool *t)
{
    static char text[sizeof(t->about) + 40];
    static const char k_free[] = " Free software (", k_from[] = "), source: ";
    const char *licence = strstr(t->about, k_free), *from = licence ? strstr(licence, k_from) : NULL;
    if (!from)
        return t->about;
    char what[sizeof(t->about)], name[40];
    snprintf(what, sizeof(what), "%.*s", (int)(licence - t->about), t->about);
    licence += strlen(k_free);
    snprintf(name, sizeof(name), "%.*s", (int)(from - licence), licence);
    phrase(text, sizeof(text), "%s Free software (%-s), source: %-s", what, name, from + strlen(k_from));
    return text;
}

static void top_tools(void)
{
    top_describe("Install Tools", ICO_TOOLBOX, "Install Tools",
                 "Tools and replacement files from the DS Medic server. Each file is checked (size and SHA-1) before it "
                 "goes on the card, and an older copy is kept as .bak.", -1);
}

// A tool that changes the NAND: DS Medic only puts the file on the card (or
// shows its page), but the user runs it next. So the battery and a checked
// NAND backup come first, and then one page with the risk and what will
// happen (text). go: the button that goes on.
static bool nand_agreed(const dm_tool *t, const char *title, const char *text, const char *go)
{
    char risk[420];
    phrase(risk, sizeof(risk),
           "%s changes the DSi's NAND, its internal storage. If that goes wrong, or the power fails while it runs, the DSi "
           "may never start again. Only a NAND backup can bring it back then.\n\nDS Medic has not been tested with it on a "
           "real DSi. Never run it on a 3DS.",
           t->name);
    bool ok = nand_guard() && app_warning(true, title, risk, text, go);
    top_tools();
    return ok;
}

// A guide, or an archive for a PC: its page opens on the phone.
static void link_open(const dm_tool *t)
{
    dm_tool_env env;
    tool_env(&env);
    char why[420], explain[700];
    dm_tool_verdict v = dm_tool_check(t, &env, why, sizeof(why));
    if (v == DM_TOOL_NOT_ON_3DS || v == DM_TOOL_WRONG_CONSOLE)
    {
        msg_box("Not for this console", why);
        return;
    }
    if (t->writes_nand && !nand_agreed(t, t->name, "Its page opens on your phone. Follow it step by step, and read what it "
                                                   "says about your DSi's version first.", "Open page"))
        return;
    phrase(explain, sizeof(explain),
           "Point your phone's camera at the top screen to open the page.\n\n%s%s%s\n\nDS Medic cannot put it on the "
           "card itself.",
           about(t), v != DM_TOOL_OK ? "\n" : "", v != DM_TOOL_OK ? why : "");
    if (!qr_screen(t->name, t->url, explain, t->url + strlen("https://")))
    {
        char m[200];
        phrase(m, sizeof(m), "Its page is:\n%s", t->url);
        msg_box(t->name, m);
    }
    top_tools();
}

// Where the file goes. false: it cannot go on this card, or the user does not want it there.
static bool place(const dm_tool *t, char *path, size_t len)
{
    dm_tool_env env;
    char why[420];
    tool_env(&env);
    dm_strlcpy(path, t->install, len);
    const dm_tool_verdict v = dm_tool_check(t, &env, why, sizeof(why));
    if (v == DM_TOOL_NEEDS_DSI_SD || v == DM_TOOL_NEEDS_CARD)
    {
        // it can wait on this card, to be copied over with a PC
        if (!ask_yes_no("Not for this card", why, "Save it here", "Back"))
            return false;
        snprintf(path, len, "/DSMedic/Downloads/%s", base_name(t->install));
    }
    else if (v != DM_TOOL_OK)
    {
        msg_box("Can't install here", why);
        return false;
    }
    if (!app_cannot(DM_NEED_WRITE, why, sizeof(why)))
        return true;
    msg_box("Can't install here", why);
    return false;
}

// Whether the card has exactly this file. Then Wi-Fi is not needed.
static bool already_there(const dm_tool *t, const char *path)
{
    char m[700];
    work_begin("Install Tools", "Checking the file on the card...");
    const bool same = same_on_card(t, path);
    work_end();
    top_tools();
    if (!same)
        return false;
    install_log(t, path, "already there");
    phrase(m, sizeof(m), "%s%s%s is already on the card at %s, exactly as the server has it (same size and SHA-1). "
                         "Nothing to do.",
           t->name, t->version[0] ? " " : "", t->version, path);
    msg_box("Already installed", m);
    return true;
}

// there: the card has another version of it.
static bool agreed(const dm_tool *t, const char *path, bool there)
{
    char size[16], q[700], what[260] = "";
    dm_tool_size(size, sizeof(size), t->size);
    if (!t->writes_nand) // the page with the warning has no room for it: the list shows it
        phrase(what, sizeof(what), "%s\n\n", t->about[0] ? about(t) : "(no description)");
    phrase(q, sizeof(q), "%s%s%s\n\n%sSize %s. It goes to %s%s.%s", t->name, t->version[0] ? " " : "", t->version, what,
           size, path, there ? "; the copy there now is kept as .bak" : "",
           t->installer ? "\nIt is an installer: you run it yourself afterwards." : "");
    return t->writes_nand ? nand_agreed(t, "Install?", q, "Install") : ask_yes_no("Install?", q, "Install", "Back");
}

static void say_installed(const dm_tool *t, inst_rc rc, const char *msg)
{
    char m[700];
    switch (rc)
    {
        case INST_OK:
            A.result_gen++;
            phrase(m, sizeof(m), "%s%s%s", msg, t->note[0] ? "\n\n" : "", t->note);
            msg_box("Installed", m);
            break;
        case INST_SAME:
            msg_box("Already installed", msg);
            break;
        case INST_CANCEL:
            msg_box("Cancelled", "Nothing was changed.");
            break;
        default:
            app_error("Install %s: %s", t->id, msg);
            phrase(m, sizeof(m), "%s.\n\nNothing on the card was changed.", msg);
            msg_box("Not installed", m);
            break;
    }
}

static void install(const dm_tool *t)
{
    static const char *const k_log[] = { "installed", "already there", "FAILED", "cancelled" };
    char path[DM_PATH_MAX], why[420], msg[400];
    if (!place(t, path, sizeof(path)))
        return;
    const on_card now = card_state(path, t->size);
    if (now == ON_CARD_SAME_SIZE && already_there(t, path))
        return;
    if (!agreed(t, path, now != ON_CARD_NO))
        return;
    inst_rc rc;
    if (net_up("Install Tools", why, sizeof(why)))
        rc = install_one(t, "tools", path, msg, sizeof(msg));
    else
    {
        rc = strcmp(why, "Cancelled") ? INST_FAIL : INST_CANCEL;
        phrase(msg, sizeof(msg), "%s.", why);
    }
    net_down();
    top_tools();
    install_log(t, path, rc == INST_FAIL ? msg : k_log[rc]);
    say_installed(t, rc, msg);
}

// ---------------------------------------------------------------------------
// the list

static bool get_list(void)
{
    char why[400];
    bool ok = false;
    if (net_up("Install Tools", why, sizeof(why)))
        ok = fetch_list(why, sizeof(why));
    net_down();
    if (!ok)
    {
        top_tools();
        if (strcmp(why, "Cancelled") == 0)
            msg_box("Cancelled", "Nothing was downloaded.");
        else
        {
            app_error("Install Tools: %s", why);
            char t[480];
            phrase(t, sizeof(t), "%s.\n\nNothing was downloaded.", why);
            msg_box("No tools list", t);
        }
    }
    return ok;
}

static struct
{
    menu_item item[DM_TOOLS_MAX + 1];
    int tool[DM_TOOLS_MAX + 1]; // which one each row is, -1: "Get the list again"
    char size[DM_TOOLS_MAX][16], desc[DM_TOOLS_MAX + 1][420];
    int n, hidden;
} L;

// How a file is doing: on this card, or not for it.
static const char *state_of(const dm_tool *t, dm_tool_verdict v)
{
    if (v == DM_TOOL_WRONG_CONSOLE || v == DM_TOOL_NOT_ON_3DS)
        return "Not for this console";
    if (v != DM_TOOL_OK)
        return "For another card";
    const on_card now = card_state(t->install, t->size);
    return now == ON_CARD_SAME_SIZE ? "On the card"
           : now == ON_CARD_OTHER   ? "The card has another version"
                                    : "Not on the card yet";
}

static void add_tool(int k, const dm_tool_env *env)
{
    const dm_tool *t = &tool_list->t[k];
    char cant[300];
    const dm_tool_verdict v = dm_tool_check(t, env, cant, sizeof(cant));
    const bool wrong = v == DM_TOOL_WRONG_CONSOLE || v == DM_TOOL_NOT_ON_3DS;
    char *desc = L.desc[L.n], *size = L.size[L.n];
    const char *nand = t->writes_nand ? "\nEXPERIMENTAL: it changes the NAND." : "";
    menu_item it = { .label = t->name, .desc = desc, .sec = -1 };
    if (t->url[0])
    {
        phrase(desc, sizeof(L.desc[0]), "%s%s\n%s", about(t), nand,
               wrong ? "Not for this console." : "Opens on your phone with a QR code.");
        it.note = wrong ? "Not for this console" : "Opens on your phone";
        it.icon = ICO_QR;
    }
    else
    {
        dm_tool_size(size, sizeof(L.size[0]), t->size);
        phrase(desc, sizeof(L.desc[0]), "%s%s%s", about(t), nand,
               !t->writes_nand && t->installer ? "\nAn installer: you run it afterwards." : "");
        it.note = state_of(t, v);
        it.value = size;
        it.icon = t->writes_nand ? ICO_RISK : t->installer ? ICO_TOOLBOX : ICO_FILE;
        it.icon_color = t->writes_nand ? C_WARN : 0;
    }
    L.tool[L.n] = k;
    L.item[L.n++] = it;
}

// Tools that change the NAND are only listed when they can be used.
static void list_make(void)
{
    dm_tool_env env;
    tool_env(&env);
    L.n = L.hidden = 0;
    for (int k = 0; k < tool_list->n; k++)
        if (tool_list->t[k].writes_nand && !nand_tools_on())
            L.hidden++;
        else
            add_tool(k, &env);
    const char *more = "";
    if (L.hidden && nand_here())
        more = "\n\nTools that change the NAND are hidden: Settings > Experimental tools.";
    else if (L.hidden && A.con.dsi_family && !A.con.is_3ds && !DM_DS_ONLY)
        more = "\n\nTools that change the NAND are only listed in DSi mode.";
    phrase(L.desc[L.n], sizeof(L.desc[0]), "Downloads the tools list from the server again.%s", more);
    L.tool[L.n] = -1;
    L.item[L.n] = (menu_item){ .label = "Get the list again", .desc = L.desc[L.n], .icon = ICO_REPEAT, .sec = -1 };
    L.n++;
}

// The list from the server, asked for once per session. false: there is none.
static bool have_list(void)
{
    char why[480];
    if (tool_list && tool_list->n > 0)
        return true;
    top_tools();
    if (!have_server(why, sizeof(why)))
    {
        msg_box("Install Tools", why);
        return false;
    }
    return ask_yes_no("Install Tools",
                      A.set.unlock == DM_CONSENT_IN
                          ? "DS Medic downloads the list of tools from its server, with your Wi-Fi settings, and "
                            "looks for features unlocked for this console.\n\nEvery file is checked against the "
                            "list before it goes on the card, and an older copy is kept as .bak."
                          : "DS Medic downloads the list of tools from its server, with your Wi-Fi settings. Only "
                            "the app's version and build are sent.\n\nEvery file is checked against the list "
                            "before it goes on the card, and an older copy is kept as .bak.",
                      "Get the list", "Back") &&
           get_list() && tool_list->n > 0;
}

void tools_menu(void)
{
    static int sel;
    while (have_list())
    {
        list_make();
        const int c = menu_pick("Install Tools", L.item, L.n, &sel, NULL);
        if (c < 0)
            return;
        if (L.tool[c] < 0)
        {
            if (!get_list())
                return;
            continue;
        }
        const dm_tool *t = &tool_list->t[L.tool[c]];
        if (t->url[0])
            link_open(t);
        else
            install(t);
    }
}

// ---------------------------------------------------------------------------
// Repair Mode: replacement files

int tools_fix_files(const char *const *lines, int nlines, int *failed, char *res, size_t rl)
{
    *failed = 0;
    res[0] = 0;
    if (!have_server(res, rl))
        return -1;
    char why[400];
    if (!net_up("Getting files", why, sizeof(why)))
    {
        net_down();
        phrase(res, rl, "%s. Nothing was changed.", why);
        return -1;
    }
    if (!fetch_list(why, sizeof(why)))
    {
        net_down();
        phrase(res, rl, "%s. Nothing was changed.", why);
        return -1;
    }
    dm_tool_env env;
    tool_env(&env);
    int todo[DM_TOOLS_MAX], n = 0;
    const dm_tool *page = NULL; // fixes it too, but not something to download here
    for (int i = 0; i < tool_list->n; i++)
    {
        const dm_tool *t = &tool_list->t[i];
        char cant[300];
        // a tool that changes the NAND is never installed without its own warning
        if (t->writes_nand || dm_tool_check(t, &env, cant, sizeof(cant)) != DM_TOOL_OK)
            continue;
        for (int l = 0; l < nlines; l++)
            if (dm_tool_fixes_line(t, lines[l]))
            {
                if (t->url[0])
                    page = t;
                else
                    todo[n++] = i;
                break;
            }
    }
    if (!n)
    {
        net_down();
        if (page)
            phrase(res, rl, "%s fixes this, but DS Medic cannot put it on the card itself. More > Install Tools has "
                            "its page as a QR code for your phone. Nothing was changed.",
                   page->name);
        else
            phrase(res, rl, "The DS Medic server has no file for these problems (or none for this card). Nothing "
                            "was changed.");
        return -1;
    }
    int done = 0;
    char msg[400];
    res[0] = 0;
    for (int k = 0; k < n; k++)
    {
        const dm_tool *t = &tool_list->t[todo[k]];
        inst_rc rc = install_one(t, "tools", t->install, msg, sizeof(msg));
        static const char *const k_log[] = { "installed", "already there", "FAILED", "cancelled" };
        install_log(t, t->install, rc == INST_FAIL ? msg : k_log[rc]);
        if (rc == INST_OK || rc == INST_SAME)
            done++;
        else
            (*failed)++;
        phrase_add(res, rl, "%s%s: %s", res[0] ? "\n" : "", t->name,
                   rc == INST_OK       ? "new copy installed"
                   : rc == INST_SAME   ? "already the right file"
                   : rc == INST_CANCEL ? "cancelled"
                                       : msg);
        if (rc == INST_CANCEL)
            break;
    }
    net_down();
    if (page)
        phrase_add(res, rl, "\n%s: its page is in More > Install Tools", page->name);
    if (done)
        A.result_gen++;
    return done;
}
