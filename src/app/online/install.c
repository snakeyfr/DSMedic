// DS Medic - files from the DS Medic server onto the card, for Install Tools
// and Updates.
//
// Every file is checked against the server's list (size and SHA-1) before it
// goes on the card, an older copy is kept as .bak, and the result is read
// back. Each install is written to DSMedic/install_log.txt.
// SPDX-License-Identifier: MIT
#include "install.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LIST_MAX (48 * 1024)

dm_tools *tool_list; // the list last downloaded in this session

// ---------------------------------------------------------------------------
// paths and files

bool card_path(const char *install, char *out, size_t len)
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

const char *base_name(const char *path)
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

on_card card_state(const char *install, uint32_t size)
{
    char full[DM_PATH_MAX];
    struct stat st;
    if (!card_path(install, full, sizeof(full)) || stat(full, &st) != 0)
        return ON_CARD_NO;
    return (uint32_t)st.st_size == size ? ON_CARD_SAME_SIZE : ON_CARD_OTHER;
}

// The file at `path` is exactly the tool (size and SHA-1).
bool same_on_card(const dm_tool *t, const char *path)
{
    char full[DM_PATH_MAX];
    struct stat st;
    if (!card_path(path, full, sizeof(full)) || stat(full, &st) != 0 || S_ISDIR(st.st_mode) ||
        (uint32_t)st.st_size != t->size)
        return false;
    uint8_t sha[20];
    uint32_t sz = 0;
    return file_sha1(full, sha, &sz) && sz == t->size && !memcmp(sha, t->sha1, 20);
}

void install_log_line(const char *id, const char *version, const char *path, const char *result)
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

void install_log(const dm_tool *t, const char *path, const char *result)
{
    install_log_line(t->id, t->version, path, result);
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
    phrase(t, sizeof(t), "%s: %lu of %lu KB", c->what, (unsigned long)(got / 1024u),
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
        phrase(why, wl, "The server address is not valid");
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
bool have_server(char *why, size_t wl)
{
    app_server_info s;
    if (app_server(&s, why, wl))
        return true;
    if (!A.set.server[0])
        phrase_add(why, wl, "\n\nA server of your own can be set with a line server=http://... in "
                            "DSMedic/settings.ini on the card: tools/diag_server.py in DS Medic's source is one.");
    return false;
}

// Downloads and reads tools.txt (Wi-Fi already connected).
bool fetch_list(char *why, size_t wl)
{
    size_t len;
    int st;
    work_tick(-1, "Downloading the tools list...");
    char *text = app_server_call("get tools.txt", NULL, 0, LIST_MAX, &len, &st, why, wl);
    bool ok = st == 200;
    if (ok)
    {
        if (!tool_list)
            tool_list = malloc(sizeof(dm_tools));
        if (!tool_list || dm_tools_parse(tool_list, text, len) <= 0)
        {
            if (!tool_list)
                phrase(why, wl, "Not enough memory");
            else if (tool_list->first_error[0])
                phrase(why, wl, "The server's tools list has no tool DS Medic can use (%s)", tool_list->first_error);
            else
                phrase(why, wl, "The server's answer is not a tools list");
            if (tool_list)
                tool_list->n = 0;
            ok = false;
        }
    }
    free(text);
    if (ok)
        update_tell_late();
    return ok;
}

// Connects to Wi-Fi on the work screen. false: why says why (or cancelled).
bool net_up(const char *title, char *why, size_t wl)
{
    work_begin_net(title, "Starting Wi-Fi...");
    char err[96] = "";
    int cr = app_wifi_connect(err, sizeof(err));
    if (cr == 0)
        return true;
    snprintf(why, wl, "%s", cr == -2 ? "Cancelled" : (err[0] ? err : "Could not connect"));
    return false;
}

void net_down(void)
{
    app_wifi_off();
    work_end();
}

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
        phrase(msg, ml, "A file could not be made on the card (is it write-protected?)");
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
        phrase(msg, ml, "The file could not be written to the card");
        return GOT_NOTHING;
    }
    if (st == 404)
    {
        phrase(msg, ml, "The server lists %s, but does not have the file %s", t->name, name);
        return GOT_NOTHING;
    }
    if (!ok)
    {
        snprintf(msg, ml, "%s", c->dl.error ? c->dl.error : "The download failed");
        return st >= 500 || c->dl.error == c->dl.http.error ? GOT_OTHER : GOT_NOTHING;
    }
    if (c->dl.http.body != t->size)
    {
        phrase(msg, ml, "The download has %lu bytes, but the list says %lu: it was cut off or is another version",
               (unsigned long)c->dl.http.body, (unsigned long)t->size);
        return GOT_OTHER;
    }
    if (memcmp(sha, t->sha1, 20))
    {
        phrase(msg, ml, "The download does not match the list (its SHA-1 differs): it is damaged or another "
                        "version, so it was not used");
        return GOT_OTHER;
    }
    return GOT_FILE;
}

// Downloads one tool from <server><dir>/<file> to `path` (on DS Medic's card)
// and puts it in place.
inst_rc install_one(const dm_tool *t, const char *dir, const char *path, char *msg, size_t ml)
{
    char full[DM_PATH_MAX], tmp[DM_PATH_MAX + 8], bak[DM_PATH_MAX + 8];
    if (!card_path(path, full, sizeof(full)) || strlen(full) + 7 >= sizeof(tmp))
    {
        phrase(msg, ml, "The install path is too long");
        return INST_FAIL;
    }
    snprintf(tmp, sizeof(tmp), "%s.dmtmp", full);
    snprintf(bak, sizeof(bak), "%s.bak", full);
    struct stat st;
    bool exists = stat(full, &st) == 0;
    if (exists && S_ISDIR(st.st_mode))
    {
        phrase(msg, ml, "A folder called %s is in the way", base_name(path));
        return INST_FAIL;
    }
    uint8_t sha[20];
    uint32_t sz = 0;
    if (exists && same_on_card(t, path))
    {
        phrase(msg, ml, "%s is already on the card, exactly as the server has it. Nothing was changed.", t->name);
        return INST_SAME;
    }
    uint64_t free_b;
    if (plat_card_free(&free_b) && free_b < (uint64_t)t->size + 65536u)
    {
        char need[16];
        dm_tool_size(need, sizeof(need), t->size);
        phrase(msg, ml, "Not enough free space on the card: %s needs %s", t->name, need);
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
            phrase(msg, ml, "Cancelled. Nothing was changed.");
        return got == GOT_CANCEL ? INST_CANCEL : INST_FAIL;
    }
    // put it in place, keeping the old copy
    if (exists)
    {
        remove(bak);
        if (rename(full, bak) != 0)
        {
            remove(tmp);
            phrase(msg, ml, "The copy on the card could not be moved aside, so nothing was changed");
            return INST_FAIL;
        }
    }
    if (rename(tmp, full) != 0)
    {
        if (exists)
            rename(bak, full);
        remove(tmp);
        phrase(msg, ml, "The new file could not be put in place. Nothing was changed");
        return INST_FAIL;
    }
    // read it back
    if (!file_sha1(full, sha, &sz) || sz != t->size || memcmp(sha, t->sha1, 20))
    {
        remove(full);
        if (exists)
            rename(bak, full);
        phrase(msg, ml, "The file read back wrong from the card, so it was taken out again%s. The card may be "
                        "failing: check it with All Tests",
               exists ? " and the old copy put back" : "");
        return INST_FAIL;
    }
    if (exists)
        phrase(msg, ml, "%s is installed at %s and checked. The old copy is kept as %s.bak.", t->name, path,
               base_name(path));
    else
        phrase(msg, ml, "%s is installed at %s and checked.", t->name, path);
    return INST_OK;
}
