// DS Medic - diagnostics: the settings file, the question at the first start,
// "Upload info?" after a test, sending reports over Wi-Fi to the diagnostics
// server, the queue of reports waiting on the card, and sharing a summary by
// QR code.
//
// Nothing is sent without the user choosing to: after a test ("Upload"), or
// with "Send Device Diagnostics Info". What a report holds is in diag.h; the
// user can read the exact data before sending ("View data").
// SPDX-License-Identifier: MIT
#include "app.h"

#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "hash.h"
#include "qr.h"

// Server address built into this copy (make SERVER=http://...); the
// server= line of DSMedic/settings.ini replaces it.
#ifndef DM_SERVER_URL
#define DM_SERVER_URL ""
#endif

#define DIAG_MAX (64 * 1024)
#define RESP_MAX 2048
#define OUTBOX_MAX 10 // reports kept waiting on the card

// ---------------------------------------------------------------------------
// randomness

static dm_sha1_ctx g_pool;
static bool g_pool_ok;

void app_entropy(const void *p, size_t n)
{
    if (!g_pool_ok)
    {
        dm_sha1_init(&g_pool);
        g_pool_ok = true;
    }
    uint64_t t = dm_time_us();
    dm_sha1_update(&g_pool, &t, sizeof(t));
    if (p && n)
        dm_sha1_update(&g_pool, p, n);
}

void app_random(void *out, size_t n)
{
    int64_t now = plat_unix_time();
    uint32_t fr = plat_frames();
    app_entropy(&now, sizeof(now));
    app_entropy(&fr, sizeof(fr));
    uint8_t *o = out;
    for (uint32_t ctr = 0; n; ctr++)
    {
        dm_sha1_ctx c = g_pool;
        dm_sha1_update(&c, "out", 3);
        dm_sha1_update(&c, &ctr, sizeof(ctr));
        uint8_t h[20];
        dm_sha1_final(&c, h);
        size_t k = n < 20 ? n : 20;
        memcpy(o, h, k);
        o += k;
        n -= k;
        app_entropy(h, sizeof(h));
    }
}

// ---------------------------------------------------------------------------
// settings file (DSMedic/settings.ini)

static bool read_text(const char *path, char *buf, size_t len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return false;
    size_t n = fread(buf, 1, len - 1, f);
    fclose(f);
    buf[n] = 0;
    return true;
}

static bool write_file(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    bool ok = fwrite(data, 1, n, f) == n;
    if (fclose(f) != 0)
        ok = false;
    if (!ok)
        remove(path);
    return ok;
}

void app_settings_load(void)
{
    dm_settings_defaults(&A.set);
    char path[DM_PATH_MAX], tmp[DM_PATH_MAX];
    static char buf[2048];
    if (!repair_path("settings.ini", path, sizeof(path)) || !repair_path("settings.tmp", tmp, sizeof(tmp)))
        return;
    // settings.tmp is the new copy of an interrupted save
    if (read_text(path, buf, sizeof(buf)) || read_text(tmp, buf, sizeof(buf)))
        dm_settings_parse(&A.set, buf);
}

bool app_settings_save(void)
{
    if (!A.set.have_secret)
    {
        app_random(A.set.secret, sizeof(A.set.secret));
        A.set.have_secret = true;
    }
    char path[DM_PATH_MAX], tmp[DM_PATH_MAX], buf[1024];
    if (!repair_path("settings.ini", path, sizeof(path)) || !repair_path("settings.tmp", tmp, sizeof(tmp)))
        return false;
    size_t n = dm_settings_format(&A.set, buf, sizeof(buf));
    if (!n || !write_file(tmp, buf, n))
    {
        app_error("Settings could not be saved");
        return false;
    }
    remove(path);
    if (rename(tmp, path) != 0)
    {
        app_error("Settings could not be saved (rename)");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// errors

void app_error(const char *fmt, ...)
{
    char msg[96];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (A.nerr && strcmp(A.err[(A.nerr - 1) % DM_ERRORS_MAX], msg) == 0)
        return; // the same error again
    uint32_t i = A.nerr % DM_ERRORS_MAX;
    dm_strlcpy(A.err[i], msg, sizeof(A.err[i]));
    A.err_t[i] = (uint32_t)((dm_time_us() - A.boot_us) / 1000000);
    A.nerr++;
}

// ---------------------------------------------------------------------------
// identity

void app_identity(void)
{
    if (A.ident_done)
        return;
    A.ident_done = true;
    A.ident_region = -1;
    if (!A.hw.dsi_mode)
        return;
    if (A.nand && A.nand_done && A.nand->hwinfo_ok)
    {
        dm_strlcpy(A.ident_serial, A.nand->serial, sizeof(A.ident_serial));
        dm_strlcpy(A.ident_sysver, A.nand->sysver, sizeof(A.ident_sysver));
        A.ident_region = A.nand->region;
        return;
    }
    const dm_blockdev *bd = plat_bd_nand();
    dm_nand_ident id;
    if (bd && dm_nand_identity(bd, &id))
    {
        if (id.hwinfo_ok)
        {
            dm_strlcpy(A.ident_serial, id.serial, sizeof(A.ident_serial));
            A.ident_region = id.region;
        }
        dm_strlcpy(A.ident_sysver, id.sysver, sizeof(A.ident_sysver));
    }
    else if (bd)
        app_error("Console identity could not be read from the NAND");
    if (A.identified)
        app_board_update();
}

// ---------------------------------------------------------------------------
// the report

static struct
{
    dm_diag_input in;
    dm_secrets secrets;
    dm_section *secs[SEC_COUNT];
    const char *errs[DM_ERRORS_MAX];
    char errbuf[DM_ERRORS_MAX][112];
    char devid[20];
    char when[24];
} g_dc;

static void add_secrets(dm_secrets *k)
{
    char t[40];
    dm_secrets_init(k);
    if (A.fw_read_ok)
    {
        dm_secrets_add(k, A.fwi.us.name);
        dm_secrets_add(k, A.fwi.us.message);
        for (int i = 0; i < A.fwi.n_ap && i < 6; i++)
            dm_secrets_add(k, A.fwi.ap[i].ssid);
        const uint8_t *m = A.fwi.mac;
        snprintf(t, sizeof(t), "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
        dm_secrets_add(k, t);
    }
    if (A.scan_done)
        for (int i = 0; i < A.scan.n; i++)
            dm_secrets_add(k, A.scan.ap[i].ssid);
    dm_secrets_add(k, A.net.ap_ssid);
    // card serial numbers (in reports when privacy mode is off)
    if (A.hw.a7.sd_cid_ok)
    {
        dm_sd_cid c;
        if (dm_sd_cid_decode(A.hw.a7.sd_cid, &c))
        {
            snprintf(t, sizeof(t), "%08lX", (unsigned long)c.psn);
            dm_secrets_add(k, t);
        }
    }
    if (A.hw.a7.cid_parsed_ok)
    {
        dm_mmc_cid c;
        if (dm_cid_decode(A.hw.a7.cid_parsed, &c))
        {
            snprintf(t, sizeof(t), "%08lX", (unsigned long)c.psn);
            dm_secrets_add(k, t);
        }
    }
}

// Fills g_dc from the current results. The texts stay valid until the next call.
static void diag_fill(const char *trigger)
{
    if (!A.set.have_secret)
        app_settings_save(); // creates the secret the device ID comes from
    memset(&g_dc, 0, sizeof(g_dc));
    app_identity();
    dm_diag_input *in = &g_dc.in;
    in->app_version = DM_VERSION_STR;
    in->edition = DM_EDITION_SHORT;
    in->trigger = trigger;
    in->session = A.session;
    in->seq = A.diag_seq + 1;
    in->uptime_s = (uint32_t)((dm_time_us() - A.boot_us) / 1000000);
    int64_t now = plat_unix_time();
    if (now > 0)
    {
        int y, mo, d, hh, mi, ss;
        dm_civil_from_unix(now, &y, &mo, &d, &hh, &mi, &ss);
        snprintf(g_dc.when, sizeof(g_dc.when), "%04d-%02d-%02dT%02d:%02d:%02d", y, mo, d, hh, mi, ss);
        in->console_time = g_dc.when;
    }
    uint8_t mac[6] = { 0 };
    if (A.fw_read_ok)
        memcpy(mac, A.fwi.mac, 6);
    dm_diag_device_id(A.set.secret, mac, A.fw_read_ok ? A.fwi.console_type : 0xFF, g_dc.devid);
    in->device_id = g_dc.devid;
    in->serial = A.ident_serial[0] ? A.ident_serial : NULL;
    in->model = A.con.name;
    in->model_no = A.board.model_no[0] ? A.board.model_no : NULL;
    in->board = A.board.board[0] ? A.board.board : NULL;
    in->board_sure = dm_sureness_name(A.board.sure);
    in->mode = A.hw.dsi_mode ? "DSi" : "DS";
    in->basic = A.basic;
    in->unit = A.con.dev_unit ? "development" : A.con.retail ? "retail" : NULL;
    in->emulator = A.con.emulator;
    in->region = A.ident_region >= 0 ? dm_region_name(A.ident_region) : NULL;
    in->language = (A.fw_read_ok && A.fwi.active >= 0) ? dm_language_name(A.fwi.us.language) : NULL;
    in->system_version = A.ident_sysver[0] ? A.ident_sysver : NULL;
    in->firmware = A.fw_read_ok ? A.fwi.version : NULL;
    in->console_type = A.fw_read_ok ? A.fwi.console_type : -1;
    in->ram_mb = A.con.ram_mb;
    in->storage = plat_root_name();
    in->flashcart = (A.fc.present && !app_on_dsi_sd()) ? A.fc.name : NULL;
    dm_battery b;
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    in->battery_pct = b.valid ? b.percent_approx : -1;
    in->charging = b.valid ? b.charging : -1;
    in->heap_free_kb = plat_heap_free() / 1024;
    in->fifo_errors = A.hw.a7.fifo_errors;
    in->overall = app_overall(&in->fails);
    for (int i = 0; i < SEC_COUNT; i++)
        g_dc.secs[i] = &A.sec[i];
    in->secs = g_dc.secs;
    in->nsecs = SEC_COUNT;
    in->repairs = &A.repairs;
    uint32_t first = A.nerr > DM_ERRORS_MAX ? A.nerr - DM_ERRORS_MAX : 0;
    for (uint32_t e = first; e < A.nerr; e++)
    {
        uint32_t i = e % DM_ERRORS_MAX;
        snprintf(g_dc.errbuf[in->nerrors], sizeof(g_dc.errbuf[0]), "%lus %s", (unsigned long)A.err_t[i], A.err[i]);
        g_dc.errs[in->nerrors] = g_dc.errbuf[in->nerrors];
        in->nerrors++;
    }
    in->errors = g_dc.errs;
    add_secrets(&g_dc.secrets);
    in->secrets = &g_dc.secrets;
}

const char *app_server_base(void)
{
    return A.set.server[0] ? A.set.server : DM_SERVER_URL;
}

static void stamp(char *out, size_t len)
{
    int64_t t = plat_unix_time();
    if (t <= 0)
    {
        dm_strlcpy(out, "(clock not set)", len);
        return;
    }
    int y, mo, d, hh, mi, ss;
    dm_civil_from_unix(t, &y, &mo, &d, &hh, &mi, &ss);
    snprintf(out, len, "%04d-%02d-%02d %02d:%02d", y, mo, d, hh, mi);
}

static void diag_log(const char *fmt, ...) DM_PRINTF(1, 2);
static void diag_log(const char *fmt, ...)
{
    char msg[160], path[DM_PATH_MAX], when[24];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (!repair_path("diag_log.txt", path, sizeof(path)))
        return;
    FILE *f = fopen(path, "ab");
    if (!f)
        return;
    stamp(when, sizeof(when));
    fprintf(f, "%s  %s\r\n", when, msg);
    fclose(f);
}

// ---------------------------------------------------------------------------
// reports waiting on the card (DSMedic/outbox/report_NNNNN.json)

typedef struct
{
    char name[24];
} ob_name;

static bool outbox_dir(char *out, size_t len)
{
    if (!repair_path("outbox", out, len))
        return false;
    mkdir(out, 0777);
    return true;
}

static int ob_cmp(const void *a, const void *b)
{
    return strcmp(((const ob_name *)a)->name, ((const ob_name *)b)->name);
}

// Oldest first.
static int outbox_list(ob_name *out, int max)
{
    char dir[DM_PATH_MAX];
    if (!outbox_dir(dir, sizeof(dir)))
        return 0;
    DIR *d = opendir(dir);
    if (!d)
        return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && n < max)
    {
        size_t l = strlen(e->d_name);
        if (l < 12 || l >= sizeof(out[0].name) || strncmp(e->d_name, "report_", 7) != 0 ||
            strcmp(e->d_name + l - 5, ".json") != 0)
            continue;
        dm_strlcpy(out[n++].name, e->d_name, sizeof(out[0].name));
    }
    closedir(d);
    qsort(out, (size_t)n, sizeof(out[0]), ob_cmp);
    return n;
}

static bool outbox_path(const char *name, char *out, size_t len)
{
    char dir[DM_PATH_MAX];
    if (!outbox_dir(dir, sizeof(dir)))
        return false;
    snprintf(out, len, "%s/%s", dir, name);
    return true;
}

static int outbox_count(void)
{
    ob_name l[32];
    return outbox_list(l, 32);
}

// Deletes every waiting report. Returns how many there were.
static int outbox_clear(void)
{
    ob_name l[32];
    int n = outbox_list(l, 32), gone = 0;
    for (int i = 0; i < n; i++)
    {
        char p[DM_PATH_MAX];
        if (outbox_path(l[i].name, p, sizeof(p)) && remove(p) == 0)
            gone++;
    }
    return gone;
}

static bool outbox_add(const char *json, size_t n, char *name, size_t namelen)
{
    ob_name l[32];
    int have = outbox_list(l, 32);
    for (int i = 0; i + OUTBOX_MAX <= have; i++) // keep the newest
    {
        char p[DM_PATH_MAX];
        if (outbox_path(l[i].name, p, sizeof(p)))
            remove(p);
    }
    A.set.reports++;
    snprintf(name, namelen, "report_%05lu.json", (unsigned long)(A.set.reports % 100000));
    char p[DM_PATH_MAX];
    if (!outbox_path(name, p, sizeof(p)) || !write_file(p, json, n))
    {
        app_error("Report could not be saved on the card");
        name[0] = 0;
        return false;
    }
    app_settings_save();
    return true;
}

// ---------------------------------------------------------------------------
// screens

// Top screen: what a report holds and what it never holds.
static void top_diag_info(void)
{
    top_header();
    ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
    int y = 62;
    ui_text(SCR_TOP, &font_bold, 12, y, C_PASS, G_CHECK " Sent only when you choose to:");
    y += 14;
    static const char *const sent[] = {
        "Test results, scores and errors",
        "Model, system version, serial number",
        "An anonymous device ID",
    };
    for (unsigned i = 0; i < DM_ARRAY_LEN(sent); i++, y += 11)
        ui_textf(SCR_TOP, &font_small, 18, y, C_TEXT, G_BULLET " %s", sent[i]);
    y += 3;
    ui_text(SCR_TOP, &font_bold, 12, y, C_FAIL, G_CROSS " Never sent:");
    y += 14;
    static const char *const never[] = {
        "Wi-Fi names, passwords, IP or MAC",
        "Your nickname, birthday or message",
        "Your games, saves, photos or files",
    };
    for (unsigned i = 0; i < DM_ARRAY_LEN(never); i++, y += 11)
        ui_textf(SCR_TOP, &font_small, 18, y, C_TEXT, G_BULLET " %s", never[i]);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, y + 4, C_ACC_L, "Never shared or used against you.");
}

void diag_startup(void)
{
    if (A.set.diag_consent != DM_CONSENT_UNSET)
        return;
    top_diag_info();
    bool ok = ask_yes_no("Diagnostics",
                         "This app will collect basic diagnostic data to help improve our app.\n\n"
                         "Nothing is sent until you say so, and the data is never shared or used against you.\n\n"
                         "You can change this any time in Settings.",
                         "OK", "Opt out");
    A.set.diag_consent = ok ? DM_CONSENT_IN : DM_CONSENT_OUT;
    app_settings_save();
}

// JSON on several lines for the viewer: containers that hold no other
// containers stay on one line when short.
static void json_pretty(dm_section *s, const char *j)
{
    char line[400];
    size_t ln = 0;
    int depth = 0;
#define PUTC(ch)                                                                                                      \
    do                                                                                                                \
    {                                                                                                                 \
        if (ln == 0)                                                                                                  \
            for (int d_ = 0; d_ < (depth < 4 ? depth : 4) && ln < 8; d_++)                                           \
            {                                                                                                         \
                line[ln++] = ' ';                                                                                     \
                line[ln++] = ' ';                                                                                     \
            }                                                                                                         \
        if (ln < sizeof(line) - 1)                                                                                    \
            line[ln++] = (ch);                                                                                        \
    } while (0)
#define FLUSH()                                                                                                       \
    do                                                                                                                \
    {                                                                                                                 \
        if (ln)                                                                                                       \
        {                                                                                                             \
            line[ln] = 0;                                                                                             \
            sec_add(s, ST_NONE, LN_TEXT, "%s", line);                                                                 \
            ln = 0;                                                                                                   \
        }                                                                                                             \
    } while (0)
    for (const char *p = j; *p; p++)
    {
        char ch = *p;
        if (ch == '"')
        {
            // copy the whole string
            PUTC(ch);
            for (p++; *p && *p != '"'; p++)
            {
                PUTC(*p);
                if (*p == '\\' && p[1])
                    PUTC(*++p);
            }
            if (*p)
                PUTC('"');
            else
                break;
            continue;
        }
        if (ch == '{' || ch == '[')
        {
            // short and flat: keep on one line
            const char *q = p + 1;
            bool flat = true, in = false;
            int len = 0;
            for (; *q && len < 120; q++, len++)
            {
                if (in)
                {
                    if (*q == '\\' && q[1])
                        q++;
                    else if (*q == '"')
                        in = false;
                    continue;
                }
                if (*q == '"')
                    in = true;
                else if (*q == '{' || *q == '[')
                    flat = false;
                else if (*q == '}' || *q == ']')
                    break;
                if (!flat)
                    break;
            }
            if (flat && (*q == '}' || *q == ']') && len < 120)
            {
                bool str = false;
                for (; p <= q; p++)
                {
                    PUTC(*p);
                    if (str)
                    {
                        if (*p == '\\' && p[1])
                            PUTC(*++p);
                        else if (*p == '"')
                            str = false;
                    }
                    else if (*p == '"')
                        str = true;
                    else if (*p == ',' || *p == ':')
                        PUTC(' '); // spaces only between items, never inside a value
                }
                p--;
                continue;
            }
            PUTC(ch);
            FLUSH();
            depth++;
            continue;
        }
        if (ch == '}' || ch == ']')
        {
            FLUSH();
            depth--;
            PUTC(ch);
            continue;
        }
        if (ch == ',')
        {
            PUTC(ch);
            FLUSH();
            continue;
        }
        PUTC(ch);
        if (ch == ':')
            PUTC(' ');
    }
    FLUSH();
#undef PUTC
#undef FLUSH
}

static void diag_view(const char *trigger)
{
    char *json = malloc(DIAG_MAX);
    if (!json)
    {
        msg_box("Diagnostics data", "Not enough memory to show the data.");
        return;
    }
    diag_fill(trigger);
    size_t n = dm_diag_payload(&g_dc.in, json, DIAG_MAX);
    dm_section s;
    sec_init(&s, "data", "Diagnostics data", 0);
    sec_unscored(&s);
    sec_note(&s, "This is exactly what is sent (%lu bytes). Wi-Fi names, addresses and personal info are "
                 "removed before it is built.",
             (unsigned long)n);
    json_pretty(&s, json);
    sec_finish(&s);
    dm_strlcpy(s.summary, "What a report holds", sizeof(s.summary));
    free(json);
    view_section(&s, NULL);
    sec_free(&s);
}

// Connects with the saved Wi-Fi settings (see app.h).
int app_wifi_connect(char *err, size_t len)
{
    work_tick(-1, "Starting Wi-Fi...");
    if (!plat_wifi_init())
    {
        dm_strlcpy(err, "Wi-Fi did not start", len);
        return -1;
    }
    if (plat_wifi_wfc_count() <= 0)
    {
        dm_strlcpy(err, "No saved Wi-Fi connection was found", len);
        return -1;
    }
    if (plat_net_connect_start() < 0)
    {
        dm_strlcpy(err, "The Wi-Fi connection could not start", len);
        return -1;
    }
    dm_net_result r;
    memset(&r, 0, sizeof(r));
    r.ap_signal_pct = -1;
    uint64_t t0 = dm_time_us();
    for (;;)
    {
        int rc = plat_net_connect_poll(&r);
        if (rc > 0)
            return 0;
        if (rc < 0)
        {
            snprintf(err, len, "%s", r.error[0] ? r.error
                                     : r.associated ? "The access point gave no address"
                                                    : "Could not connect to the access point");
            return -1;
        }
        if (!work_tick(-1, r.associated ? "Getting an address from the access point..."
                                        : "Connecting to your access point..."))
            return -2;
        plat_frame();
        if (plat_in()->down & K_B)
            return -2;
        if (dm_time_us() - t0 > 60ull * 1000000)
        {
            dm_strlcpy(err, "The access point did not answer in time", len);
            return -1;
        }
    }
}

static bool post_json(const dm_url *u, const char *body, size_t n, char *resp, const char *server, char *id,
                      size_t idlen, char *why, size_t whylen)
{
    char head[512];
    id[0] = 0;
    if (!dm_http_post_head(u, n, DM_USER_AGENT, head, sizeof(head)))
    {
        dm_strlcpy(why, "The server address is too long", whylen);
        return false;
    }
    int32_t got = plat_net_request(u->host, u->port, head, body, (uint32_t)n, resp, RESP_MAX, 20000);
    if (got < 0)
    {
        snprintf(why, whylen, "%s did not answer", server);
        return false;
    }
    int st = dm_http_status(resp);
    if (st < 200 || st > 299)
    {
        snprintf(why, whylen, "%s answered with error %d", server, st);
        return false;
    }
    dm_diag_answer_id(dm_http_body(resp), id, idlen);
    return true;
}

static bool post_report(const dm_url *u, const char *body, size_t n, char *resp, char *id, size_t idlen, char *why,
                        size_t whylen)
{
    return post_json(u, body, n, resp, "The diagnostics server", id, idlen, why, whylen);
}

bool app_post_json(const dm_url *u, const char *body, size_t n, char *id, size_t idlen, char *why, size_t whylen)
{
    char *resp = malloc(RESP_MAX);
    if (!resp)
    {
        id[0] = 0;
        dm_strlcpy(why, "Not enough memory", whylen);
        return false;
    }
    bool ok = post_json(u, body, n, resp, "The DS Medic server", id, idlen, why, whylen);
    free(resp);
    return ok;
}

void app_scrub(const char *in, char *out, size_t len)
{
    static dm_secrets k;
    add_secrets(&k);
    dm_scrub(&k, in, out, len);
}

// Builds a report and sends it with the reports waiting on the card (once:
// only this report, nothing is queued). Returns true when it arrived.
static bool diag_send(const char *trigger, bool once)
{
    char *json = malloc(DIAG_MAX), *resp = malloc(RESP_MAX), *file = NULL;
    char t[400], name[24] = "", why[96] = "", id[40] = "", once_path[DM_PATH_MAX] = "";
    bool ok = false;
    int cr = -1, sent = 0, waiting = 0;
    if (!json || !resp)
    {
        free(json);
        free(resp);
        msg_box("Send Diagnostics", "Not enough memory to build the report.");
        return false;
    }
    diag_fill(trigger);
    size_t n = dm_diag_payload(&g_dc.in, json, DIAG_MAX);
    if (!n)
    {
        app_error("Report did not fit in memory");
        msg_box("Send Diagnostics", "The report could not be built.");
        goto out;
    }
    A.diag_seq++;

    // A copy stays on the card: in the queue, or (sent once) as a single file.
    if (once)
    {
        if (!repair_path("diagnostics_report.json", once_path, sizeof(once_path)) ||
            !write_file(once_path, json, n))
            once_path[0] = 0;
    }
    else
        outbox_add(json, n, name, sizeof(name));

    dm_url u;
    int rc = dm_url_join(app_server_base(), "upload", &u);
    if (rc != DM_URL_OK)
    {
        if (rc == DM_URL_EMPTY)
            snprintf(t, sizeof(t),
                     "No diagnostics server is set up in this copy of DS Medic yet, so the report was saved on the "
                     "card:\n%s%s\n\n%s",
                     once ? "DSMedic/" : "DSMedic/outbox/", once ? "diagnostics_report.json" : name,
                     once ? "Nothing was sent."
                          : "It will be sent once a server is set: add server=http://... to DSMedic/settings.ini.");
        else
            snprintf(t, sizeof(t), "%s\n\nThe report was saved on the card and was not sent.",
                     rc == DM_URL_HTTPS ? "The server address starts with https://, which the DS cannot use. "
                                          "Use an http:// address."
                                        : "The server address in DSMedic/settings.ini is not valid.");
        diag_log("report %s saved, not sent (%s)", once ? "(once)" : name,
                 rc == DM_URL_EMPTY ? "no server set" : "bad server address");
        msg_box(rc == DM_URL_EMPTY ? "Report saved" : "Not sent", t);
        goto out;
    }

    work_begin_net("Send Diagnostics", "Starting Wi-Fi...");
    cr = app_wifi_connect(why, sizeof(why));
    if (cr == 0)
    {
        bool cur_sent = false, direct = false;
        if (!once)
        {
            // the queue, oldest first (this report is the newest)
            ob_name l[OUTBOX_MAX + 4];
            int nl = outbox_list(l, OUTBOX_MAX + 4);
            bool failed = false;
            file = malloc(DIAG_MAX);
            for (int i = 0; i < nl && file && !failed; i++)
            {
                char p[DM_PATH_MAX], msg[48], rid[40];
                snprintf(msg, sizeof(msg), "Sending report %d of %d...", i + 1, nl);
                work_tick(i * 100 / nl, msg);
                if (!outbox_path(l[i].name, p, sizeof(p)) || !read_text(p, file, DIAG_MAX))
                    continue;
                if (!post_report(&u, file, strlen(file), resp, rid, sizeof(rid), why, sizeof(why)))
                {
                    failed = true;
                    break;
                }
                remove(p);
                sent++;
                dm_strlcpy(id, rid, sizeof(id));
                if (!strcmp(l[i].name, name))
                    cur_sent = true;
                diag_log("sent %s (%lu bytes), upload ID %s", l[i].name, (unsigned long)strlen(file),
                         rid[0] ? rid : "-");
            }
            waiting = outbox_count();
            if (!name[0] && !failed)
                direct = true; // could not be queued: send it from memory
        }
        if ((once || direct) && !cur_sent)
        {
            work_tick(50, "Sending the report...");
            char rid[40];
            if (post_report(&u, json, n, resp, rid, sizeof(rid), why, sizeof(why)))
            {
                sent++;
                cur_sent = true;
                dm_strlcpy(id, rid, sizeof(id));
                diag_log("sent a report (%lu bytes), upload ID %s", (unsigned long)n, rid[0] ? rid : "-");
            }
        }
        ok = cur_sent && waiting == 0;
        work_tick(100, "Done");
    }
    plat_net_disconnect();
    work_end();

    if (sent)
    {
        A.set.uploads += (uint32_t)sent;
        app_settings_save();
        char last[DM_PATH_MAX];
        if (repair_path("diagnostics_last.json", last, sizeof(last)))
            write_file(last, json, n);
    }
    if (ok)
    {
        char more[64] = "";
        if (sent > 1)
            snprintf(more, sizeof(more), "\n%d reports were sent (%d had been waiting).", sent, sent - 1);
        snprintf(t, sizeof(t),
                 "Thank you! Your report was received.%s\n\nUpload ID: %s\nKeep this ID if you ask for help: it finds "
                 "your report.\n\nYour data is never shared or used against you.",
                 more, id[0] ? id : "(none given)");
        msg_box("Diagnostics sent", t);
    }
    else
    {
        if (cr == -2)
            dm_strlcpy(why, "Cancelled", sizeof(why));
        else if (cr == 0 && !why[0])
            dm_strlcpy(why, "The report could not be read back from the card", sizeof(why));
        app_error("Upload: %s", why);
        diag_log("not sent: %s", why);
        if (once)
            snprintf(t, sizeof(t), "%s.\n\nNothing was sent.%s", why,
                     once_path[0] ? " A copy is on the card: DSMedic/diagnostics_report.json." : "");
        else if (sent)
            snprintf(t, sizeof(t),
                     "%d report%s sent, then: %s.\n\n%d report%s still waiting on the card. They will be sent "
                     "next time.",
                     sent, sent == 1 ? " was" : "s were", why, waiting, waiting == 1 ? " is" : "s are");
        else
            snprintf(t, sizeof(t),
                     "%s.\n\nThe report is saved on the card and will be sent the next time you send "
                     "diagnostics.%s",
                     why,
                     cr == -1 && plat_wifi_wfc_count() <= 0
                         ? (A.hw.dsi_mode ? "\n\nSet up a connection in System Settings > Internet."
                                          : "\n\nDS mode needs a connection saved from a DS Wi-Fi game (open or "
                                            "WEP networks only).")
                         : "");
        msg_box(cr == -2 ? "Cancelled" : "Not sent", t);
    }
out:
    free(file);
    free(json);
    free(resp);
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
    int nres = dm_diag_count_lines(&g_dc.in, &prob);
    if (!nres)
        return;
    top_diag_info();
    char t[300];
    snprintf(t, sizeof(t),
             "Upload info? (this won't be shared)\n\nSends these test results (%d line%s, %d problem%s) and basic "
             "console info to help improve DS Medic. No personal info is sent.",
             nres, nres == 1 ? "" : "s", prob, prob == 1 ? "" : "s");
    int c = ask_choice3("Upload info?", t, "Upload", "Don't ask again", "Not now");
    if (c == 0)
        diag_send(trig, false);
    else if (c == 1)
    {
        A.set.ask_after_tests = false;
        app_settings_save();
        msg_box("Upload info?", "DS Medic will not ask after tests any more.\n\nYou can still send a report with "
                                "Send Device Diagnostics Info in the main menu, and turn the question back on in "
                                "Settings.");
    }
}

// The confirmation screen. 0 = send, 1 = view data, 2 = QR code, -1 = cancel.
static int send_confirm(int nres, int nprob)
{
    top_diag_info();
    ui_clear(SCR_BOT, C_BG);
    bot_title("Send Diagnostics", "");
    char t[400];
    bool server = app_server_base()[0] != 0;
    snprintf(t, sizeof(t),
             "Send device diagnostics info?\n\n%d result%s (%d problem%s), and the console's model, system "
             "version and serial number, over your saved Wi-Fi.%s",
             nres, nres == 1 ? "" : "s", nprob, nprob == 1 ? "" : "s",
             server ? "" : "\n\nNo server is set up yet: the report will be saved on the card.");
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
    int nres = dm_diag_count_lines(&g_dc.in, &prob);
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
        nres = dm_diag_count_lines(&g_dc.in, &prob);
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

void diag_settings_toggle(void)
{
    if (A.set.diag_consent == DM_CONSENT_IN)
    {
        A.set.diag_consent = DM_CONSENT_OUT;
        int gone = outbox_clear();
        app_settings_save();
        if (gone)
        {
            char t[160];
            snprintf(t, sizeof(t), "Diagnostics are off.\n\n%d report%s waiting to be sent %s deleted from the card.",
                     gone, gone == 1 ? "" : "s", gone == 1 ? "was" : "were");
            msg_box("Diagnostics", t);
        }
    }
    else
    {
        A.set.diag_consent = DM_CONSENT_IN;
        app_settings_save();
    }
}

void diag_details(void)
{
    diag_fill("details");
    dm_url u;
    const char *base = app_server_base();
    int rc = dm_url_parse(base, &u);
    char server[80];
    if (rc == DM_URL_OK)
        snprintf(server, sizeof(server), "%s", u.host);
    else
        dm_strlcpy(server, rc == DM_URL_EMPTY ? "not set up yet" : "address not usable", sizeof(server));
    char t[600];
    snprintf(t, sizeof(t),
             "Device ID: %s\nServer: %s\nReports sent: %lu\nWaiting on the card: %d\n\nThe device ID comes from a "
             "random number kept on this card, so it cannot be turned back into your console's MAC address. Reports "
             "hold test results, errors, the model, system version and serial number.",
             g_dc.devid, server, (unsigned long)A.set.uploads, outbox_count());
    msg_box("Diagnostics details", t);
}

// ---------------------------------------------------------------------------
// QR code

void diag_share_qr(void)
{
    diag_fill("qr");
    static char text[480];
    size_t n = dm_diag_summary(&g_dc.in, text, sizeof(text));
    char info[48];
    snprintf(info, sizeof(info), "%lu characters", (unsigned long)n);
    if (!n || !qr_screen("Share with a phone", text,
                         "Point your phone's camera at the top screen: it reads a short summary of the results, "
                         "with no Wi-Fi needed.\n\nThe summary holds the model, system version, serial number, "
                         "device ID, health score and the problems found. No Wi-Fi names, addresses or personal "
                         "info.",
                         info))
        msg_box("Share with a phone", "The summary could not be turned into a QR code.");
}
