// DS Medic - tests with broken data: texts from the memory card and from the server.
// SPDX-License-Identifier: MIT
#include "console.h"
#include "diag.h"
#include "fixes.h"
#include "fuzz.h"
#include "history.h"
#include "power.h"
#include "settings.h"
#include "tools.h"
#include "unlock.h"
#include "update.h"

#define ENDS(text) MUST(memchr(text, 0, sizeof(text)) != NULL)

// A text of DS Medic's own font only: no control characters.
static bool plain(const char *s, bool lines)
{
    for (; *s; s++)
        if ((unsigned char)*s >= 0x7F || ((unsigned char)*s < 0x20 && !(lines && *s == '\n')))
            return false;
    return true;
}

// ---- settings.ini, and the one of TWiLight Menu++ -----------------------------------------------------

void fuzz_settings(const uint8_t *data, size_t n)
{
    pieces d = { data, n };
    char *text = take_text(&d);
    dm_settings a, b;
    dm_settings_defaults(&a);
    dm_settings_parse(&a, text);
    char one[4096], two[4096];
    size_t len = dm_settings_format(&a, one, sizeof(one));
    MUST(len > 0 && len == strlen(one));
    // what was written is read back as the same settings
    dm_settings_defaults(&b);
    dm_settings_parse(&b, one);
    MUST(dm_settings_format(&b, two, sizeof(two)) == len && !strcmp(one, two));

    static const char k_rom[] = "sd:/DSMedic.nds";
    size_t cap = strlen(text) + 200;
    char *out = malloc(cap), got[64];
    MUST(out != NULL);
    size_t m = dm_twlm_autorun(text, k_rom, out, cap);
    MUST(m == strlen(out) && dm_twlm_autorun_on(out, k_rom));
    MUST(dm_ini_set(text, "SRLOADER", "TEST_KEY", "a value", out, cap) == strlen(out));
    MUST(dm_ini_get(out, "SRLOADER", "TEST_KEY", got, sizeof(got)) == 7 && !strcmp(got, "a value"));
    MUST(strlen(out) >= 7);
    free(out);
    free(text);
}

// ---- logs that DS Medic keeps on the card ----------------------------------------------------------------

void fuzz_logs(const uint8_t *data, size_t n)
{
    pieces d = { data, n };
    uint8_t raw = take8(&d), which = take8(&d);
    char *text = take_text(&d);

    dm_battlog *log = malloc(sizeof(*log));
    MUST(log != NULL);
    dm_batt_health h;
    memset(&h, 0, sizeof(h));
    if (dm_battlog_parse(text, log))
    {
        ENDS(log->model);
        MUST(log->n >= 0 && log->n <= DM_BATTLOG_MAX);
        dm_battlog_analyze(log, &h);
        ENDS(h.basis);
        MUST(h.health_pct >= 0 && h.health_pct <= 120);
    }
    free(log);
    dm_battery bat;
    dm_battery_decode(raw, which & 1, &bat);
    dm_hwinfo hw;
    dm_console c;
    memset(&hw, 0, sizeof(hw));
    hw.dsi_mode = which & 1;
    dm_console_identify(&hw, NULL, &c);
    dm_section s;
    sec_init(&s, "power", "Power", 10);
    dm_power_check(&bat, &h, &hw, &c, &s);
    look_at_section(&s);

    dm_hist_entry e[6], again[6];
    int k = dm_hist_parse(text, strlen(text), e, 6);
    MUST(k >= 0 && k <= 6);
    char lines[6 * 512] = "";
    size_t used = 0;
    for (int i = 0; i < k; i++)
    {
        ENDS(e[i].when);
        ENDS(e[i].check);
        MUST(e[i].score <= 100 && e[i].n <= DM_HIST_PARTS);
        size_t len = dm_hist_line(&e[i], lines + used, sizeof(lines) - used);
        MUST(len > 0);
        used += len;
    }
    // what was written is read back as the same
    MUST(dm_hist_parse(lines, used, again, 6) == k);
    for (int i = 0; i < k; i++)
        MUST(!strcmp(e[i].when, again[i].when) && e[i].score == again[i].score && e[i].n == again[i].n);
    free(text);
}

// ---- the lists from the server --------------------------------------------------------------------------------

void fuzz_help(const uint8_t *data, size_t n)
{
    static dm_fixes fx;
    pieces d = { data, n };
    char section[12] = "", line[80] = "";
    dm_status st = (dm_status)(take8(&d) % 6);
    take(&d, section, sizeof(section) - 1);
    take(&d, line, sizeof(line) - 1);
    char *text = take_text(&d);
    fx.n = 0;
    fx.updated[0] = 0;
    int added = dm_fixes_parse(&fx, text, strlen(text));
    MUST(added == fx.n && fx.n <= DM_FIX_MAX);
    ENDS(fx.updated);
    for (int i = 0; i < fx.n; i++)
    {
        ENDS(fx.f[i].section);
        ENDS(fx.f[i].contains);
        ENDS(fx.f[i].title);
        ENDS(fx.f[i].text);
        MUST(fx.f[i].title[0] && fx.f[i].text[0]);
        MUST(plain(fx.f[i].title, false) && plain(fx.f[i].text, true));
    }
    const dm_fix *f = dm_fixes_find(&fx, section, st, line);
    MUST(!f || (f >= fx.f && f < fx.f + fx.n));
    // the built-in list still goes behind it
    dm_fixes_parse(&fx, dm_fixes_builtin, dm_fixes_builtin_len);
    MUST(fx.n <= DM_FIX_MAX);
    free(text);
}

void fuzz_tools(const uint8_t *data, size_t n)
{
    static dm_tools t;
    pieces d = { data, n };
    uint8_t env = take8(&d);
    char *text = take_text(&d);
    int k = dm_tools_parse(&t, text, strlen(text));
    MUST(k == t.n && t.n <= DM_TOOLS_MAX);
    ENDS(t.first_error);
    ENDS(t.updated);
    for (int i = 0; i < t.n; i++)
    {
        const dm_tool *x = &t.t[i];
        ENDS(x->id);
        ENDS(x->name);
        ENDS(x->about);
        ENDS(x->note);
        MUST(x->id[0] && x->name[0]);
        MUST(plain(x->name, false) && plain(x->about, true) && plain(x->note, true));
        if (x->url[0])
            MUST(dm_tool_url_ok(x->url));
        else
        {
            // nothing may be written outside of what the rules allow
            MUST(dm_tool_path_ok(x->install) && dm_tool_file_ok(x->file));
            MUST(x->install[0] == '/' && !strstr(x->install, "/."));
            MUST(x->size > 0 && x->size <= DM_TOOL_MAX_SIZE);
        }
        dm_tool_env e = { env & 1, env & 2, env & 4, env & 8, "Nintendo DS Lite", "Flashcart (DLDI)" };
        char why[200] = "", size[16];
        dm_tool_verdict v = dm_tool_check(x, &e, why, sizeof(why));
        MUST(v == DM_TOOL_OK || why[0]);
        dm_tool_fixes_line(x, "BIOS files missing");
        dm_tool_size(size, sizeof(size), x->size);
    }
    free(text);
}

void fuzz_answers(const uint8_t *data, size_t n)
{
    pieces d = { data, n };
    char *text = take_text(&d);
    size_t len = strlen(text);

    static dm_update u;
    if (dm_update_parse(&u, text, len))
    {
        MUST(dm_version_ok(u.version));
        MUST(dm_version_cmp(u.version, u.version) == 0);
        MUST(u.nnotes >= 0 && u.nnotes <= DM_UPDATE_NOTES && u.nfiles >= 0 && u.nfiles <= DM_UPDATE_FILES);
        for (int i = 0; i < u.nnotes; i++)
        {
            ENDS(u.notes[i]);
            MUST(plain(u.notes[i], false));
        }
        for (int i = 0; i < u.nfiles; i++)
        {
            MUST(dm_tool_file_ok(u.files[i].file) && u.files[i].size > 0 && u.files[i].size <= DM_UPDATE_MAX_SIZE);
            MUST(dm_update_file_for(&u, u.files[i].edition) != NULL);
        }
    }
    else
        MUST(u.error[0]);
    ENDS(u.error);

    dm_unlock k;
    dm_unlock_parse(&k, text, len);
    MUST(k.features < 1u << DM_FEAT_COUNT);
    ENDS(k.msg_title);
    ENDS(k.msg);
    MUST(plain(k.msg_title, false) && plain(k.msg, true));
    char names[80];
    dm_features_text(k.features, names, sizeof(names));
    MUST(dm_features_read(names) == k.features);

    char id[33], error[100];
    if (dm_diag_answer_id(text, id, sizeof(id)))
        MUST(id[0] && strspn(id, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") == strlen(id));
    if (dm_diag_answer_error(text, error, sizeof(error)))
        MUST(error[0] && plain(error, false));
    MUST(dm_diag_answer_number(text, "deleted") >= -1);
    free(text);
}
