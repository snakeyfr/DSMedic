// DS Medic - Install Tools: homebrew tools and replacement files from the DS
// Medic server (tools.txt), and Check for Updates (update.txt). Every file is
// checked against the list (size and SHA-1) before it goes on the card, an
// older copy is kept as .bak, and the result is read back. Each install is
// written to DSMedic/install_log.txt. What DS Medic cannot put on the card
// itself, such as a guide, opens on a phone with a QR code. DS Medic never
// writes the NAND here: an installer such as Unlaunch's does that itself,
// when the user runs it.
// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/stat.h>

#include "app.h"
#include "tools.h"
#include "update.h"

#define LIST_MAX (48 * 1024)

static dm_tools *g_list; // the list last downloaded in this session
static int g_sel;

// ---------------------------------------------------------------------------
// paths and files

static bool full_path(const char *install, char *out, size_t len)
{
    if (!plat_root()[0] || install[0] != '/')
        return false;
    int n = snprintf(out, len, "%s%s", plat_root(), install + 1);
    return n > 0 && (size_t)n < len;
}

static void make_dirs(const char *full)
{
    char p[DM_PATH_MAX];
    dm_strlcpy(p, full, sizeof(p));
    for (char *c = p + strlen(plat_root()); *c; c++)
    {
        if (*c != '/')
            continue;
        *c = 0;
        mkdir(p, 0777); // a folder that is already there is fine
        *c = '/';
    }
}

static const char *base_name(const char *path)
{
    const char *s = strrchr(path, '/');
    return s ? s + 1 : path;
}

// SHA-1 and size of a file on the card.
static bool file_sha1(const char *full, uint8_t out[20], uint32_t *size)
{
    FILE *f = fopen(full, "rb");
    if (!f)
        return false;
    static uint8_t buf[8192];
    dm_sha1_ctx c;
    dm_sha1_init(&c);
    uint32_t total = 0;
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
    {
        dm_sha1_update(&c, buf, n);
        total += (uint32_t)n;
        if ((total & 0x3FFFF) < sizeof(buf))
            work_tick(-1, "Checking the file on the card...");
    }
    bool ok = !ferror(f);
    fclose(f);
    dm_sha1_final(&c, out);
    *size = total;
    return ok;
}

typedef enum
{
    ON_CARD_NO = 0,
    ON_CARD_SAME_SIZE,
    ON_CARD_OTHER,
} on_card;

static on_card card_state(const char *install, uint32_t size)
{
    char full[DM_PATH_MAX];
    struct stat st;
    if (!full_path(install, full, sizeof(full)) || stat(full, &st) != 0)
        return ON_CARD_NO;
    return (uint32_t)st.st_size == size ? ON_CARD_SAME_SIZE : ON_CARD_OTHER;
}

// The file at `path` is exactly the tool (size and SHA-1).
static bool same_on_card(const dm_tool *t, const char *path)
{
    char full[DM_PATH_MAX];
    struct stat st;
    if (!full_path(path, full, sizeof(full)) || stat(full, &st) != 0 || S_ISDIR(st.st_mode) ||
        (uint32_t)st.st_size != t->size)
        return false;
    uint8_t sha[20];
    uint32_t sz = 0;
    return file_sha1(full, sha, &sz) && sz == t->size && !memcmp(sha, t->sha1, 20);
}

static void log_line(const char *id, const char *version, const char *path, const char *result)
{
    char p[DM_PATH_MAX];
    if (!repair_path("install_log.txt", p, sizeof(p)))
        return;
    FILE *f = fopen(p, "ab");
    if (!f)
        return;
    char when[24];
    app_now_string(when, sizeof(when));
    fprintf(f, "%s  %s %s -> %s: %s\r\n", when, id, version[0] ? version : "-", path, result);
    fclose(f);
}

static void install_log(const dm_tool *t, const char *path, const char *result)
{
    log_line(t->id, t->version, path, result);
}

// ---------------------------------------------------------------------------
// downloads

typedef struct
{
    dm_dl dl;
    bool cancelled;
    uint32_t expect; // bytes the file has
    const char *what;
} stream_ctx;

static stream_ctx g_dl; // more than 4 KB: too much for the stack

static bool stream_sink(void *ctx, const void *data, uint32_t len)
{
    stream_ctx *c = ctx;
    if (len && !dm_dl_feed(&c->dl, data, len))
        return false;
    char t[80];
    uint32_t got = c->dl.http.body;
    snprintf(t, sizeof(t), "%s: %lu of %lu KB", c->what, (unsigned long)(got / 1024u),
             (unsigned long)((c->expect + 1023u) / 1024u));
    if (!work_tick((int)((uint64_t)got * 100u / c->expect), t))
    {
        c->cancelled = true;
        return false;
    }
    return true;
}

// GET <server><name>; the answer goes through c->dl. Returns false when the
// server could not be reached (why says so).
static bool http_get(const char *name, stream_ctx *c, char *why, size_t wl)
{
    dm_url u;
    char head[400];
    if (!app_server_url(name, &u) || !dm_http_head(&u, NULL, 0, DM_USER_AGENT, head, sizeof(head)))
    {
        snprintf(why, wl, "The server address is not valid");
        return false;
    }
    if (app_exchange(&u, head, NULL, 0, AGAIN_ALWAYS, stream_sink, c, why, wl) >= 0)
        return true;
    c->cancelled |= !work_tick(-1, NULL);
    return c->cancelled;
}

static bool file_write(void *ctx, const void *d, uint32_t n)
{
    return fwrite(d, 1, n, (FILE *)ctx) == n;
}

// Whether there is a server to ask; if not, why says so and what to do.
static bool have_server(char *why, size_t wl)
{
    app_server_info s;
    if (app_server(&s, why, wl))
        return true;
    size_t n = strlen(why);
    if (!A.set.server[0])
        snprintf(why + n, wl - n, "\n\nA server of your own can be set with a line server=http://... in "
                                  "DSMedic/settings.ini on the card: tools/diag_server.py in DS Medic's source is one.");
    return false;
}

// Downloads and reads tools.txt (Wi-Fi already connected).
static bool fetch_list(char *why, size_t wl)
{
    size_t len;
    int st;
    work_tick(-1, "Downloading the tools list...");
    char *text = app_server_call("get tools.txt", NULL, 0, LIST_MAX, &len, &st, why, wl);
    bool ok = st == 200;
    if (ok)
    {
        if (!g_list)
            g_list = malloc(sizeof(dm_tools));
        if (!g_list || dm_tools_parse(g_list, text, len) <= 0)
        {
            if (g_list && g_list->first_error[0])
                snprintf(why, wl, "The server's tools list has no tool DS Medic can use (%s)", g_list->first_error);
            else
                snprintf(why, wl, "The server's answer is not a tools list");
            if (g_list)
                g_list->n = 0;
            ok = false;
        }
    }
    free(text);
    if (ok)
        update_tell_late();
    return ok;
}

// Connects to Wi-Fi on the work screen. false: why says why (or cancelled).
static bool net_up(const char *title, char *why, size_t wl)
{
    work_begin_net(title, "Starting Wi-Fi...");
    char err[96] = "";
    int cr = app_wifi_connect(err, sizeof(err));
    if (cr == 0)
        return true;
    snprintf(why, wl, "%s", cr == -2 ? "Cancelled" : (err[0] ? err : "Could not connect"));
    return false;
}

static void net_down(void)
{
    app_wifi_off();
    work_end();
}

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
static void update_tell(const char *version, const char *edition)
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
        log_line("dsmedic", version, COUNTER, "told");
    else if (st == 400 || st == 404) // a server that does not count this: it would say so every time
        log_line("dsmedic", version, COUNTER, why);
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

typedef enum
{
    INST_OK = 0,
    INST_SAME,   // that exact file is already there
    INST_FAIL,   // nothing was changed
    INST_CANCEL, // nothing was changed
} inst_rc;

typedef enum
{
    GOT_FILE = 0, // whole, and the one on the list
    GOT_OTHER,    // not whole, or not that one: asking once more may help
    GOT_NOTHING,
    GOT_CANCEL,
} got_rc;

// Downloads a tool from <server><name> to the file tmp and checks it.
static got_rc download(const dm_tool *t, const char *name, const char *tmp, char *msg, size_t ml)
{
    FILE *f = fopen(tmp, "wb");
    if (!f)
    {
        snprintf(msg, ml, "A file could not be made on the card (is it write-protected?)");
        return GOT_NOTHING;
    }
    static char fbuf[16384];
    setvbuf(f, fbuf, _IOFBF, sizeof(fbuf));
    stream_ctx *c = &g_dl;
    memset(c, 0, sizeof(*c));
    c->what = t->name;
    c->expect = t->size ? t->size : 1;
    dm_dl_init(&c->dl, t->size, file_write, f);
    char why[96] = "";
    uint8_t sha[20];
    bool reached = http_get(name, c, why, sizeof(why));
    bool wrote = fclose(f) == 0;
    bool ok = reached && dm_dl_finish(&c->dl, sha);
    int st = c->dl.http.status;
    if (c->cancelled)
        return GOT_CANCEL;
    if (!reached)
    {
        snprintf(msg, ml, "%s", why);
        return GOT_NOTHING;
    }
    if (!wrote || (c->dl.error && !strcmp(c->dl.error, "Stopped")))
    {
        snprintf(msg, ml, "The file could not be written to the card");
        return GOT_NOTHING;
    }
    if (st == 404)
    {
        snprintf(msg, ml, "The server lists %s, but does not have the file %s", t->name, name);
        return GOT_NOTHING;
    }
    if (!ok)
    {
        snprintf(msg, ml, "%s", c->dl.error ? c->dl.error : "The download failed");
        return st >= 500 || c->dl.error == c->dl.http.error ? GOT_OTHER : GOT_NOTHING;
    }
    if (c->dl.http.body != t->size)
    {
        snprintf(msg, ml, "The download has %lu bytes, but the list says %lu: it was cut off or is another version",
                 (unsigned long)c->dl.http.body, (unsigned long)t->size);
        return GOT_OTHER;
    }
    if (memcmp(sha, t->sha1, 20))
    {
        snprintf(msg, ml, "The download does not match the list (its SHA-1 differs): it is damaged or another "
                          "version, so it was not used");
        return GOT_OTHER;
    }
    return GOT_FILE;
}

// Downloads one tool from <server><dir>/<file> to `path` (on DS Medic's card)
// and puts it in place.
static inst_rc install_one(const dm_tool *t, const char *dir, const char *path, char *msg, size_t ml)
{
    char full[DM_PATH_MAX], tmp[DM_PATH_MAX + 8], bak[DM_PATH_MAX + 8];
    if (!full_path(path, full, sizeof(full)) || strlen(full) + 7 >= sizeof(tmp))
    {
        snprintf(msg, ml, "The install path is too long");
        return INST_FAIL;
    }
    snprintf(tmp, sizeof(tmp), "%s.dmtmp", full);
    snprintf(bak, sizeof(bak), "%s.bak", full);
    struct stat st;
    bool exists = stat(full, &st) == 0;
    if (exists && S_ISDIR(st.st_mode))
    {
        snprintf(msg, ml, "A folder called %s is in the way", base_name(path));
        return INST_FAIL;
    }
    uint8_t sha[20];
    uint32_t sz = 0;
    if (exists && same_on_card(t, path))
    {
        snprintf(msg, ml, "%s is already on the card, exactly as the server has it. Nothing was changed.", t->name);
        return INST_SAME;
    }
    uint64_t free_b;
    if (plat_card_free(&free_b) && free_b < (uint64_t)t->size + 65536u)
    {
        char need[16];
        dm_tool_size(need, sizeof(need), t->size);
        snprintf(msg, ml, "Not enough free space on the card: %s needs %s", t->name, need);
        return INST_FAIL;
    }
    make_dirs(full);
    char name[96];
    snprintf(name, sizeof(name), "%s/%s", dir, t->file);
    got_rc got = download(t, name, tmp, msg, ml);
    if (got == GOT_OTHER)
        got = app_try_again() ? download(t, name, tmp, msg, ml) : GOT_CANCEL;
    if (got != GOT_FILE)
    {
        remove(tmp);
        if (got == GOT_CANCEL)
            snprintf(msg, ml, "Cancelled. Nothing was changed.");
        return got == GOT_CANCEL ? INST_CANCEL : INST_FAIL;
    }
    // put it in place, keeping the old copy
    if (exists)
    {
        remove(bak);
        if (rename(full, bak) != 0)
        {
            remove(tmp);
            snprintf(msg, ml, "The copy on the card could not be moved aside, so nothing was changed");
            return INST_FAIL;
        }
    }
    if (rename(tmp, full) != 0)
    {
        if (exists)
            rename(bak, full);
        remove(tmp);
        snprintf(msg, ml, "The new file could not be put in place. Nothing was changed");
        return INST_FAIL;
    }
    // read it back
    if (!file_sha1(full, sha, &sz) || sz != t->size || memcmp(sha, t->sha1, 20))
    {
        remove(full);
        if (exists)
            rename(bak, full);
        snprintf(msg, ml, "The file read back wrong from the card, so it was taken out again%s. The card may be "
                          "failing: run the SD card check",
                 exists ? " and the old copy put back" : "");
        return INST_FAIL;
    }
    if (exists)
        snprintf(msg, ml, "%s is installed at %s and checked. The old copy is kept as %s.bak.", t->name, path,
                 base_name(path));
    else
        snprintf(msg, ml, "%s is installed at %s and checked.", t->name, path);
    return INST_OK;
}

// ---------------------------------------------------------------------------
// the menu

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

static void top_tools(void)
{
    top_header();
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 66, C_ACC_L, "Install Tools");
    char lines[6][64];
    int n = ui_wrap("Tools and replacement files from the DS Medic server. Each file is checked (size and SHA-1) "
                    "before it goes on the card, and an older copy is kept as .bak.",
                    38, lines, 6);
    for (int i = 0; i < n; i++)
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 88 + i * 11, C_TEXT, lines[i]);
}

// A tool that changes the NAND when it runs: DS Medic's strongest warning,
// accepted only with L+R+A. DS Medic itself only puts the file on the card,
// but the user runs it next, so the risk is said before it is installed.
static bool nand_warning(const dm_tool *t)
{
    if (!t->writes_nand)
        return true;
    bool page = t->url[0] != 0;
    char risk[420];
    snprintf(risk, sizeof(risk),
             "%s changes the DSi's NAND (its internal memory)%s. If that goes wrong, or the power goes off while it "
             "runs, the console may never start again (a brick). Only a NAND backup made before can bring it back.%s",
             t->name, page ? "" : " when you run it", A.con.is_3ds ? "" : " Never run it on a 3DS.");
    char own[120];
    snprintf(own, sizeof(own), page ? "You follow and run %s at your own risk." : "You install and run %s at your own risk.",
             t->name);
    bool ok = app_warning(true, "Before you install", risk, own);
    top_tools();
    return ok;
}

// A tool that writes the NAND when it runs: offer a NAND backup first.
static bool backup_first(const dm_tool *t)
{
    if (!(t->writes_nand && app_dsi() && !A.con.is_3ds && plat_bd_nand()))
        return true;
    char bp[DM_PATH_MAX];
    if (nand_backup_find(bp, sizeof(bp)))
        return true;
    char q[360];
    snprintf(q, sizeof(q),
             "%s changes the DSi's NAND%s. Make a NAND backup first: with it, the console can be brought back if "
             "anything goes wrong.\n\nDS Medic can make one now (about 241 MB of free space, a few minutes).",
             t->name, t->url[0] ? "" : " when you run it");
    int c = ask_choice3("NAND backup first", q, "Make backup", "Skip", "Cancel");
    if (c < 0)
        return false;
    if (c == 0)
        return nand_backup_make(bp, sizeof(bp));
    return true;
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
    if (!nand_warning(t) || !backup_first(t))
        return;
    snprintf(explain, sizeof(explain),
             "Point your phone's camera at the top screen to open the page.\n\n%s%s%s\n\nDS Medic cannot put it on the "
             "card itself.",
             t->about, v != DM_TOOL_OK ? "\n" : "", v != DM_TOOL_OK ? why : "");
    if (!qr_screen(t->name, t->url, explain, t->url + strlen("https://")))
    {
        char m[200];
        snprintf(m, sizeof(m), "Its page is:\n%s", t->url);
        msg_box(t->name, m);
    }
    top_tools();
}

static void tool_open(const dm_tool *t)
{
    if (t->url[0])
    {
        link_open(t);
        return;
    }
    dm_tool_env env;
    tool_env(&env);
    char why[420];
    char path[DM_PATH_MAX];
    dm_strlcpy(path, t->install, sizeof(path));
    dm_tool_verdict v = dm_tool_check(t, &env, why, sizeof(why));
    if (v == DM_TOOL_NEEDS_DSI_SD || v == DM_TOOL_NEEDS_CARD)
    {
        // the [supported card] way: keep it on this card to copy over with a PC
        if (!ask_yes_no("Not for this card", why, "Save it here", "Back"))
            return;
        snprintf(path, sizeof(path), "/DSMedic/Downloads/%s", base_name(t->install));
    }
    else if (v != DM_TOOL_OK)
    {
        msg_box("Can't install here", why);
        return;
    }
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        msg_box("Can't install here", why);
        return;
    }
    char sz[16], q[700];
    dm_tool_size(sz, sizeof(sz), t->size);
    on_card oc = card_state(path, t->size);
    if (oc == ON_CARD_SAME_SIZE)
    {
        // no need for Wi-Fi when the card already has this exact file
        work_begin("Install Tools", "Checking the file on the card...");
        bool same = same_on_card(t, path);
        work_end();
        top_tools();
        if (same)
        {
            install_log(t, path, "already there");
            snprintf(q, sizeof(q), "%s%s%s is already on the card at %s, exactly as the server has it (same size and "
                                   "SHA-1). Nothing to do.",
                     t->name, t->version[0] ? " " : "", t->version, path);
            msg_box("Already installed", q);
            return;
        }
    }
    bool there = oc != ON_CARD_NO;
    snprintf(q, sizeof(q), "%s%s%s\n\n%s\n\nSize %s. It goes to %s%s.%s%s", t->name, t->version[0] ? " " : "",
             t->version, t->about[0] ? t->about : "(no description)", sz, path,
             there ? "; the copy there now is kept as .bak" : "",
             t->installer ? "\nIt is an installer: you run it yourself afterwards." : "",
             t->writes_nand ? " It changes the NAND when it runs." : "");
    if (!ask_yes_no("Install?", q, "Install", "Back"))
        return;
    if (!nand_warning(t) || !backup_first(t))
        return;
    char msg[400];
    inst_rc rc = INST_FAIL;
    if (net_up("Install Tools", why, sizeof(why)))
        rc = install_one(t, "tools", path, msg, sizeof(msg));
    else
    {
        rc = strcmp(why, "Cancelled") ? INST_FAIL : INST_CANCEL;
        snprintf(msg, sizeof(msg), "%s.", why);
    }
    net_down();
    top_tools();
    static const char *const k_log[] = { "installed", "already there", "FAILED", "cancelled" };
    install_log(t, path, rc == INST_FAIL ? msg : k_log[rc]);
    char out[700];
    switch (rc)
    {
    case INST_OK:
        A.result_gen++;
        snprintf(out, sizeof(out), "%s%s%s", msg, t->note[0] ? "\n\n" : "", t->note);
        msg_box("Installed", out);
        break;
    case INST_SAME:
        msg_box("Already installed", msg);
        break;
    case INST_CANCEL:
        msg_box("Cancelled", "Nothing was changed.");
        break;
    default:
        app_error("Install %s: %s", t->id, msg);
        snprintf(out, sizeof(out), "%s.\n\nNothing on the card was changed.", msg);
        msg_box("Not installed", out);
        break;
    }
}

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
            snprintf(t, sizeof(t), "%s.\n\nNothing was downloaded.", why);
            msg_box("No tools list", t);
        }
    }
    return ok;
}

void tools_menu(void)
{
    char why[480];
    if (!have_server(why, sizeof(why)))
    {
        top_tools();
        msg_box("Install Tools", why);
        return;
    }
    if (!g_list || g_list->n <= 0)
    {
        top_tools();
        if (!ask_yes_no("Install Tools",
                        A.set.unlock == DM_CONSENT_IN
                            ? "DS Medic downloads the list of tools from its server, with your Wi-Fi settings, and "
                              "looks for features unlocked for this console.\n\nEvery file is checked against the "
                              "list before it goes on the card, and an older copy is kept as .bak."
                            : "DS Medic downloads the list of tools from its server, with your Wi-Fi settings. Only "
                              "the app's version and build are sent.\n\nEvery file is checked against the list "
                              "before it goes on the card, and an older copy is kept as .bak.",
                        "Get the list", "Back"))
            return;
        if (!get_list())
            return;
    }
    static menu_item items[DM_TOOLS_MAX + 1];
    static char labels[DM_TOOLS_MAX][48], descs[DM_TOOLS_MAX][420];
    for (;;)
    {
        dm_tool_env env;
        tool_env(&env);
        int n = g_list->n;
        for (int i = 0; i < n; i++)
        {
            const dm_tool *t = &g_list->t[i];
            char sz[16], cant[300];
            dm_tool_size(sz, sizeof(sz), t->size);
            dm_tool_verdict v = dm_tool_check(t, &env, cant, sizeof(cant));
            if (t->url[0])
            {
                bool wrong = v == DM_TOOL_WRONG_CONSOLE || v == DM_TOOL_NOT_ON_3DS;
                dm_strlcpy(labels[i], t->name, sizeof(labels[i]));
                snprintf(descs[i], sizeof(descs[i]), "%s%s\n%s", t->about, t->writes_nand ? " It changes the NAND." : "",
                         wrong ? "Not for this console." : "Opens on your phone with a QR code.");
                items[i] = (menu_item){ labels[i], descs[i], -1, false, NULL };
                continue;
            }
            on_card oc = card_state(t->install, t->size);
            const char *state = v == DM_TOOL_WRONG_CONSOLE || v == DM_TOOL_NOT_ON_3DS ? "Not for this console"
                                : v != DM_TOOL_OK                                       ? "For another card"
                                : oc == ON_CARD_SAME_SIZE                              ? "On the card"
                                : oc == ON_CARD_OTHER                                  ? "The card has another version"
                                                                                       : "Not on the card yet";
            snprintf(labels[i], sizeof(labels[i]), "%s%s", t->name,
                     oc == ON_CARD_SAME_SIZE && v == DM_TOOL_OK ? " *" : "");
            // the box has 6 lines of 39 characters; "Install?" says where the file goes
            snprintf(descs[i], sizeof(descs[i]), "%s\n%s%s. %s.", t->about,
                     t->writes_nand ? "Changes the NAND when you run it.\n"
                     : t->installer ? "An installer: you run it afterwards.\n"
                                    : "",
                     sz, state);
            items[i] = (menu_item){ labels[i], descs[i], -1, false, NULL };
        }
        items[n] = (menu_item){ "Get the list again", "Downloads the tools list from the server again.", -1, false,
                                NULL };
        int c = menu_pick("Install Tools", items, n + 1, &g_sel, NULL);
        if (c < 0)
            return;
        if (c == n)
        {
            if (!get_list() || g_list->n <= 0)
                return;
            continue;
        }
        tool_open(&g_list->t[c]);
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
        snprintf(res, rl, "%s. Nothing was changed.", why);
        return -1;
    }
    if (!fetch_list(why, sizeof(why)))
    {
        net_down();
        snprintf(res, rl, "%s. Nothing was changed.", why);
        return -1;
    }
    dm_tool_env env;
    tool_env(&env);
    int todo[DM_TOOLS_MAX], n = 0;
    const dm_tool *page = NULL; // fixes it too, but not something to download here
    for (int i = 0; i < g_list->n; i++)
    {
        const dm_tool *t = &g_list->t[i];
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
            snprintf(res, rl, "%s fixes this, but DS Medic cannot put it on the card itself. Install tools (in Repair "
                              "Mode) has its page as a QR code for your phone. Nothing was changed.",
                     page->name);
        else
            snprintf(res, rl, "The DS Medic server has no file for these problems (or none for this card). Nothing "
                              "was changed.");
        return -1;
    }
    int done = 0;
    char msg[400];
    size_t w = 0;
    for (int k = 0; k < n; k++)
    {
        const dm_tool *t = &g_list->t[todo[k]];
        inst_rc rc = install_one(t, "tools", t->install, msg, sizeof(msg));
        static const char *const k_log[] = { "installed", "already there", "FAILED", "cancelled" };
        install_log(t, t->install, rc == INST_FAIL ? msg : k_log[rc]);
        if (rc == INST_OK || rc == INST_SAME)
            done++;
        else
            (*failed)++;
        if (w < rl)
            w += (size_t)snprintf(res + w, rl - w, "%s%s: %s", w ? "\n" : "", t->name,
                                  rc == INST_OK     ? "new copy installed"
                                  : rc == INST_SAME ? "already the right file"
                                  : rc == INST_CANCEL ? "cancelled"
                                                      : msg);
        if (rc == INST_CANCEL)
            break;
    }
    net_down();
    if (page && w < rl)
        snprintf(res + w, rl - w, "\n%s: its page is in Install tools", page->name);
    if (done)
        A.result_gen++;
    return done;
}

// ---------------------------------------------------------------------------
// Check for Updates: update.txt on the same server

#define UPDATE_LIST_MAX (16 * 1024)

static void top_update(void)
{
    top_header();
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 66, C_ACC_L, "Check for Updates");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 90, C_TEXT, "This is DS Medic " DM_VERSION_STR ",");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 102, C_TEXT, DM_EDITION_NAME ".");
    if (unlocked(DM_FEAT_UPDATES))
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 122, C_ACC_L, "Test versions are unlocked.");
}

// What changed, on the top screen, while the bottom screen asks.
static void top_update_notes(const dm_update *up)
{
    top_header();
    char t[48];
    snprintf(t, sizeof(t), "What's new in %s", up->version);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 58, C_ACC_L, t);
    int y = 78;
    for (int i = 0; i < up->nnotes && y <= 172; i++)
    {
        char b[112], lines[4][64];
        snprintf(b, sizeof(b), G_BULLET " %s", up->notes[i]);
        int n = ui_wrap(b, 38, lines, 4);
        for (int j = 0; j < n && y <= 172; j++, y += 11)
            ui_text(SCR_TOP, &font_small, 10 + (j ? 8 : 0), y, C_TEXT, lines[j]);
    }
    if (!up->nnotes)
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 84, C_DIM, "(the server gives no notes)");
}

// The releases page as a QR code, for the phone.
static void releases_qr(void)
{
    const char *url = DM_PROJECT_URL "/releases";
    const char *shown = strncmp(url, "https://", 8) == 0 ? url + 8 : url;
    qr_screen("Releases", url,
              "Point your phone's camera at the top screen to open DS Medic's releases page: every version, what "
              "changed, and the files to download.\n\nThis is " DM_VERSION_STR ", " DM_EDITION_NAME ".",
              shown);
}

// Where this copy of DS Medic is on the card ("/DSMedic_TWL.nds"), from the
// path it was started with. false: not known, not on this card, or a name
// with characters the updater does not write to.
static bool self_path(char *out, size_t len)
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
static bool can_update(const dm_update *up, const char *edition)
{
    int cmp = dm_version_cmp(up->version, DM_VERSION_STR);
    if (cmp == 0 ? !strcmp(edition, DM_EDITION_KEY) : cmp < 0 && !is_test_copy())
        return false;
    return dm_update_file_for(up, edition) != NULL;
}

// Downloads update.txt and reads it. false: why says why. When it has
// something for this copy, the connection stays up for its download.
static bool fetch_update(dm_update *up, const char *title, const char *edition, char *why, size_t wl)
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
        snprintf(why, wl, "The server's update list cannot be used: %s", up->error);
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
static bool update_server(const char *title)
{
    char why[480];
    app_server_info s;
    if (app_server(&s, why, sizeof(why)))
        return true;
    size_t n = strlen(why);
    snprintf(why + n, sizeof(why) - n,
             "\n\nYour phone can look for updates: the releases page lists every version and what changed.");
    if (ask_yes_no(title, why, "Show QR code", "Back"))
        releases_qr();
    return false;
}

// fetch_update() did not work.
static void update_failed(const char *title, const char *why)
{
    if (!strcmp(why, "Cancelled"))
    {
        msg_box("Cancelled", "Nothing was downloaded.");
        return;
    }
    app_error("%s: %s", title, why);
    char t[600];
    snprintf(t, sizeof(t), "%s.\n\nNothing was downloaded. The releases page on your phone lists every version too.",
             why);
    if (ask_yes_no("No update information", t, "Show QR code", "Back"))
        releases_qr();
}

// Downloads f, a file of up, to path. back: from a test version to an older one.
static inst_rc update_install(const char *title, const dm_update *up, const dm_update_file *f, const char *path,
                              bool back, char *msg, size_t ml)
{
    char why[480];
    dm_tool t;
    memset(&t, 0, sizeof(t));
    dm_strlcpy(t.id, "dsmedic", sizeof(t.id));
    snprintf(t.name, sizeof(t.name), "DS Medic %s", up->version);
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
        snprintf(msg, ml, "%s.", why);
    }
    static const char *const k_log[] = { "installed", "already there", "FAILED", "cancelled" };
    install_log(&t, path, rc == INST_FAIL ? msg : rc == INST_OK && back ? "put back" : k_log[rc]);
    if (up->test && rc == INST_OK)
        log_line(t.id, t.version, TEST_VERSION, "only for testers so far");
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
        snprintf(q, sizeof(q),
                 "%s DS Medic, which checks more here.\n\nGet that one, or look for a newer Flashcart build?",
                 app_on_dsi_sd() ? "For the console's own SD card there is the TWiLight Menu++ build of"
                 : A.fc.dsi_mode ? "Your card is a DSpico. It has its own build of"
                                 : "If your card is a DSpico, it has its own build of");
        snprintf(get, sizeof(get), "Get the %s", name);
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
            snprintf(t, sizeof(t), "You have the newest version: DS Medic %s.", DM_VERSION_STR);
        else
            snprintf(t, sizeof(t), "You have the newest version: DS Medic %s. The server offers %s, which is older.",
                     DM_VERSION_STR, up.version);
        msg_box("Up to date", t);
        return;
    }
    const dm_update_file *f = dm_update_file_for(&up, DM_EDITION_KEY);
    if (!f)
    {
        char t[240];
        snprintf(t, sizeof(t),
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
        snprintf(q, sizeof(q),
                 "You have DS Medic %s, a test version. The newest one for everyone is %s.\n\nThis puts %s back over "
                 "%s (%s, checked first; the test version is kept as .bak).",
                 DM_VERSION_STR, up.version, up.version, path, sz);
        c = ask_choice3("Test version", q, "Go back", "Save in DSMedic/Downloads", "Keep the test version");
    }
    else if (up.test && self)
    {
        snprintf(q, sizeof(q),
                 "DS Medic %s is a test version, only for testers so far. You have %s; what changes is above.\n\n"
                 "Update puts it over %s (%s, checked first; the old copy is kept as .bak) and counts as one "
                 "download.",
                 up.version, DM_VERSION_STR, path, sz);
        c = ask_choice3("Test version available", q, "Update", "Save in DSMedic/Downloads", "Not now");
    }
    else if (self)
    {
        snprintf(q, sizeof(q),
                 "DS Medic %s is out%s%s%s. You have %s; what changed is above.\n\nUpdate puts it over %s (%s, "
                 "checked first; the old copy is kept as .bak) and counts as one download.",
                 up.version, up.date[0] ? " (" : "", up.date, up.date[0] ? ")" : "", DM_VERSION_STR, path, sz);
        c = ask_choice3("Update available", q, "Update", "Save in DSMedic/Downloads", "Not now");
    }
    else
    {
        snprintf(q, sizeof(q),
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
            snprintf(out, sizeof(out), "%s\n\nExit and start DS Medic again to use the new version.", msg);
        else
            snprintf(out, sizeof(out), "%s\n\nCopy it over your DS Medic file with a PC, or start it from there.",
                     msg);
        msg_box(c == 0 ? "Updated" : "Saved", out);
        break;
    case INST_SAME:
        snprintf(out, sizeof(out), "%s\n\nStart DS Medic again from it to use version %s.", msg, up.version);
        msg_box("Already downloaded", out);
        break;
    case INST_CANCEL:
        msg_box("Cancelled", "Nothing was changed.");
        break;
    default:
        app_error("Update to %s: %s", up.version, msg);
        snprintf(out, sizeof(out), "%s.\n\nNothing on the card was changed: this version of DS Medic stays.", msg);
        msg_box("Not updated", out);
        break;
    }
}

// ---------------------------------------------------------------------------
// another build of DS Medic, for the console or card it runs on

const char *build_better(const char **name)
{
    if (!DM_DS_ONLY)
        return NULL;
    bool sd = app_on_dsi_sd();
    if (!sd && !A.hw.dsi_mode && !A.fc.dsi_mode)
        return NULL;
    *name = sd ? "TWiLight Menu++ build" : "DSpico build";
    return sd ? "twl" : "dspico";
}

// Where it goes: this copy's place. A copy with the usual name of its build
// makes room for one with the usual name of the other build. *self: this copy,
// "" when it is not known where that is.
static void build_place(const char *file, char *path, size_t pl, char *self, size_t sl)
{
    if (!self_path(self, sl))
    {
        self[0] = 0;
        snprintf(path, pl, "/DSMedic/Downloads/%s", file);
        return;
    }
    const char *name = base_name(self);
    if (strcasecmp(name, DM_EDITION_FILE) == 0)
        snprintf(path, pl, "%.*s%s", (int)(name - self), self, file);
    else
        dm_strlcpy(path, self, pl);
}

// The other build is in place under its own name: this copy steps aside.
static bool step_aside(const char *self)
{
    char full[DM_PATH_MAX], bak[DM_PATH_MAX + 8];
    if (!full_path(self, full, sizeof(full)))
        return false;
    snprintf(bak, sizeof(bak), "%s.bak", full);
    remove(bak);
    return rename(full, bak) == 0;
}

void build_get(const char *edition, const char *name)
{
    char why[480], path[DM_PATH_MAX], self[DM_PATH_MAX], sz[16], msg[400], t[600];
    top_update();
    if (!update_server(name))
        return;
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        msg_box(name, why);
        return;
    }
    static dm_update up;
    bool ok = fetch_update(&up, name, edition, why, sizeof(why));
    top_update();
    if (!ok)
    {
        update_failed(name, why);
        return;
    }
    if (!can_update(&up, edition))
    {
        snprintf(t, sizeof(t),
                 "The DS Medic server does not have the %s yet.\n\nThe releases page on your phone lists every file.",
                 name);
        if (ask_yes_no(name, t, "Show QR code", "Back"))
            releases_qr();
        return;
    }
    const dm_update_file *f = dm_update_file_for(&up, edition);
    dm_tool_size(sz, sizeof(sz), f->size);
    build_place(base_name(f->file), path, sizeof(path), self, sizeof(self));
    snprintf(t, sizeof(t),
             "DS Medic %s, %s (%s).\n\nIt goes to %s and is checked first. %s\n\nIt counts as one download.", up.version,
             name, sz, path, self[0] ? "This copy is kept as .bak." : "Copy it over your DS Medic file later.");
    if (!ask_yes_no(name, t, "Get it", "Not now"))
    {
        app_wifi_off();
        return;
    }
    inst_rc rc = update_install(name, &up, f, path, false, msg, sizeof(msg));
    bool moved = strcmp(path, self) != 0;
    if (rc == INST_OK || rc == INST_SAME)
    {
        moved = moved && self[0] && step_aside(self);
        if (rc == INST_OK && self[0])
            update_tell(up.version, edition);
    }
    net_down();
    top_update();
    switch (rc)
    {
    case INST_OK:
    case INST_SAME:
        if (!self[0])
        {
            snprintf(t, sizeof(t), "%s\n\nCopy it over your DS Medic file with a PC, or start it from there.", msg);
            msg_box("Saved", t);
            return;
        }
        snprintf(t, sizeof(t), "%s%s%s%s\n\nLeave DS Medic now and start %s?", msg, moved ? " This copy is now " : "",
                 moved ? base_name(self) : "", moved ? ".bak." : "", base_name(path));
        A.leave = ask_yes_no(name, t, "Leave", "Stay");
        break;
    case INST_CANCEL:
        msg_box("Cancelled", "Nothing was changed.");
        break;
    default:
        app_error("%s %s: %s", name, up.version, msg);
        snprintf(t, sizeof(t), "%s.\n\nNothing on the card was changed: this copy of DS Medic stays.", msg);
        msg_box("Not updated", t);
        break;
    }
}
