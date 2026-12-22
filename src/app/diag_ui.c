// DS Medic - diagnostics: the settings file, the question at the first start,
// "Upload info?" after a test, sending reports over Wi-Fi to the DS Medic
// server (server.c), the queue of reports waiting on the card, "Delete my
// data", and sharing a summary by QR code.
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

#include "qr.h"
#include "seal.h"

#define DIAG_MAX (44 * 1024) // a report; the DS Medic server takes up to 48 KB
#define FILE_MAX (64 * 1024) // one that waits on the card, maybe from an older version
#define ANSWER_MAX 2048
#define OUTBOX_MAX 10 // reports kept waiting on the card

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
    for (int i = 0; i < A.scan.n; i++) // also those of a scan that was stopped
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

// What the device ID comes from (seal.h). Makes the card's secret when it has
// none yet.
static void device_token(uint8_t token[32], char old_id[20])
{
    if (!A.set.have_secret)
        app_settings_save();
    uint8_t mac[6] = { 0 }, type = 0xFF;
    if (A.fw_read_ok)
    {
        memcpy(mac, A.fwi.mac, 6);
        type = A.fwi.console_type;
    }
    dm_device_token(A.set.secret, mac, type, token);
    if (old_id)
        dm_diag_old_id(A.set.secret, mac, type, old_id);
}

// Fills g_dc from the current results. The texts stay valid until the next call.
static void diag_fill(const char *trigger)
{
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
    uint8_t token[32];
    device_token(token, NULL);
    dm_device_id(token, g_dc.devid);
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

// Top screen: what a report holds, what it never holds, and where it goes.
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
        "A random device ID",
    };
    for (unsigned i = 0; i < DM_ARRAY_LEN(sent); i++, y += 11)
        ui_textf(SCR_TOP, &font_small, 18, y, C_TEXT, G_BULLET " %s", sent[i]);
    y += 3;
    ui_text(SCR_TOP, &font_bold, 12, y, C_FAIL, G_CROSS " Never sent:");
    y += 14;
    static const char *const never[] = {
        "Wi-Fi names, passwords, MAC address",
        "Your nickname, birthday or message",
        "Your games, saves, photos or files",
    };
    for (unsigned i = 0; i < DM_ARRAY_LEN(never); i++, y += 11)
        ui_textf(SCR_TOP, &font_small, 18, y, C_TEXT, G_BULLET " %s", never[i]);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, y + 3, C_ACC_L, "Never shared or used against you.");
    app_server_info s;
    char why[200];
    const char *where = !app_server(&s, why, sizeof(why)) ? "No server to use: kept on the card."
                        : !s.sealed                       ? "To your own server, not encrypted."
                        : s.own                           ? "Encrypted, to your own server."
                                                          : "Encrypted. Deleted after 180 days.";
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, y + 14, C_ACC_L, where);
}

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
                             pub ? "This app will collect basic diagnostic data to help improve our app.\n\n"
                                   "Nothing is sent until you say so. It then goes encrypted to the DS Medic server, "
                                   "which deletes it after 180 days. It is never shared or used against you.\n\n"
                                   "You can change this any time in Settings."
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
        snprintf(t, sizeof(t),
                 "DS Medic has its own server now. Reports you choose to send go to it encrypted, and are deleted "
                 "after 180 days.\n\n%d report%s waiting on this card. Send %s with your next one?",
                 waiting, waiting == 1 ? " is" : "s are", waiting == 1 ? "it" : "them");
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
        app_entropy(&r, sizeof(r)); // when it answered, and what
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

typedef enum
{
    POST_OK,
    POST_REFUSED, // the server will never take this report
    POST_FAILED,  // not now: it stays on the card
} post_rc;

static post_rc post_report(const char *body, size_t n, char *id, size_t idlen, char *why, size_t wl)
{
    size_t len;
    int st;
    char *answer = app_server_call("upload", body, n, ANSWER_MAX, &len, &st, why, wl);
    dm_diag_answer_id(answer, id, idlen);
    free(answer);
    return st >= 200 && st <= 299 ? POST_OK : st == 400 || st == 413 ? POST_REFUSED : POST_FAILED;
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
    char *json = malloc(DIAG_MAX), *file = NULL;
    char t[480], name[24] = "", why[96] = "", refused[96] = "", id[40] = "", once_path[DM_PATH_MAX] = "", to[200];
    bool ok = false, cur_sent = false, cur_refused = false;
    int cr = -1, sent = 0, waiting = 0, dropped = 0;
    if (!json)
    {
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

    if (!app_server_where(to, sizeof(to)))
    {
        if (once ? once_path[0] : name[0])
            snprintf(t, sizeof(t), "%s\n\nThe report is saved on the card:\n%s%s\n\n%s", to,
                     once ? "DSMedic/" : "DSMedic/outbox/", once ? "diagnostics_report.json" : name,
                     once ? "Nothing was sent."
                          : "Nothing was sent. It goes with the next report you send from a DS Medic with a server.");
        else
            snprintf(t, sizeof(t), "%s\n\nNothing was sent, and the report could not be saved on the card.", to);
        diag_log("report %s not sent: %s", once ? "(once)" : name, to);
        msg_box("Not sent", t);
        goto out;
    }

    work_begin_net("Send Diagnostics", "Starting Wi-Fi...");
    cr = app_wifi_connect(why, sizeof(why));
    if (cr == 0)
    {
        post_rc rc = POST_OK;
        if (!once)
        {
            // the queue, oldest first (this report is the newest)
            ob_name l[OUTBOX_MAX + 4];
            int nl = outbox_list(l, OUTBOX_MAX + 4);
            char old_id[20];
            uint8_t token[32];
            device_token(token, old_id);
            file = malloc(FILE_MAX);
            for (int i = 0; i < nl && file && rc != POST_FAILED; i++)
            {
                char p[DM_PATH_MAX], msg[48], rid[40];
                bool cur = !strcmp(l[i].name, name);
                snprintf(msg, sizeof(msg), "Sending report %d of %d...", i + 1, nl);
                work_tick(i * 100 / nl, msg);
                if (!outbox_path(l[i].name, p, sizeof(p)) || !read_text(p, file, FILE_MAX))
                    continue;
                // DS Medic 1.2.0 made another device ID, which "Delete my data" could not find
                char *at = strstr(file, old_id);
                if (at)
                    memcpy(at, g_dc.devid, strlen(g_dc.devid));
                rc = post_report(file, strlen(file), rid, sizeof(rid), why, sizeof(why));
                if (rc == POST_FAILED)
                    break;
                remove(p);
                if (rc == POST_OK)
                {
                    sent++;
                    cur_sent |= cur;
                    dm_strlcpy(id, rid, sizeof(id));
                    diag_log("sent %s (%lu bytes), upload ID %s", l[i].name, (unsigned long)strlen(file),
                             rid[0] ? rid : "-");
                    continue;
                }
                dropped++;
                cur_refused |= cur;
                dm_strlcpy(refused, why, sizeof(refused));
                why[0] = 0;
                diag_log("the server refused %s, deleted: %s", l[i].name, refused);
            }
            waiting = outbox_count();
        }
        if ((once || !name[0]) && rc != POST_FAILED)
        {
            // not in the queue: straight from memory
            char rid[40];
            work_tick(50, "Sending the report...");
            rc = post_report(json, n, rid, sizeof(rid), why, sizeof(why));
            if (rc == POST_OK)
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
        char more[128] = "";
        if (sent > 1)
            snprintf(more, sizeof(more), "\n%d reports were sent (%d had been waiting).", sent, sent - 1);
        if (dropped)
            snprintf(more + strlen(more), sizeof(more) - strlen(more), "\n%d old one%s could not be used.", dropped,
                     dropped == 1 ? "" : "s");
        snprintf(t, sizeof(t),
                 "Thank you! Your report was received.%s\n\nUpload ID: %s\nKeep this ID if you ask for help: it finds "
                 "your report.\n\nYour data is never shared or used against you.",
                 more, id[0] ? id : "(none given)");
        msg_box("Diagnostics sent", t);
    }
    else if (cur_refused)
    {
        app_error("Upload refused: %s", refused);
        snprintf(t, sizeof(t), "The server could not use this report: %s.\n\nIt was deleted from the card.", refused);
        msg_box("Not sent", t);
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
        else if (sent && name[0])
            snprintf(t, sizeof(t),
                     "%d report%s sent, then: %s.\n\n%d report%s still waiting on the card. They will be sent "
                     "next time.",
                     sent, sent == 1 ? " was" : "s were", why, waiting, waiting == 1 ? " is" : "s are");
        else
            snprintf(t, sizeof(t), "%s.\n\n%s%s", why,
                     name[0] ? "The report is saved on the card and will be sent the next time you send diagnostics."
                             : "This report was not sent, and it could not be saved on the card.",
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
    char t[480], to[200];
    bool server = app_server_where(to, sizeof(to));
    snprintf(t, sizeof(t),
             "Send device diagnostics info?\n\n%d result%s (%d problem%s), and the console's model, system "
             "version and serial number%s%s%s",
             nres, nres == 1 ? "" : "s", nprob, nprob == 1 ? "" : "s", server ? ", go " : ".\n\n",
             server ? to : "There is no server to use: the report will be saved on the card.",
             server ? " over your saved Wi-Fi." : "");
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
        top_refresh();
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
            snprintf(t, sizeof(t), "Diagnostics are off.\n\n%d report%s waiting to be sent %s deleted from the card.",
                     gone, gone == 1 ? "" : "s", gone == 1 ? "was" : "were");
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
        snprintf(t, sizeof(t), "Reports stay on this card: %s", to);
    else if (app_server(&s, why, sizeof(why)) && s.own)
        snprintf(t, sizeof(t), "Reports you send go %s, as set in DSMedic/settings.ini.", to);
    else
        snprintf(t, sizeof(t), "Reports you send go %s and are deleted after 180 days. Its address:\n%s", to, s.host);
    size_t n = strlen(t);
    snprintf(t + n, sizeof(t) - n,
             "\n\nDevice ID: %s\nReports sent: %lu, waiting here: %d\n\nThe ID is made from a random number on this "
             "card. It does not tell your MAC address.",
             g_dc.devid, (unsigned long)A.set.uploads, outbox_count());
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
    snprintf(here, sizeof(here), "%d report%s waiting", waiting, waiting == 1 ? "" : "s");
    top_diag_info();
    if (!server || !s.sealed)
    {
        // only a server that takes sealed requests can delete reports
        snprintf(t, sizeof(t), "%s\n\nDelete the reports on this card (%s, and the copy of the last one)?",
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
    snprintf(t, sizeof(t),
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
        device_token(token, NULL);
        for (int i = 0; i < 32; i++)
            snprintf(hex + 2 * i, 3, "%02x", token[i]);
        size_t len;
        int st;
        char *answer = app_server_call("forget", hex, 64, ANSWER_MAX, &len, &st, err, sizeof(err));
        if (st == 200)
        {
            gone = dm_diag_answer_number(answer, "deleted");
            if (gone < 0)
                dm_strlcpy(err, "The server's answer could not be read", sizeof(err));
        }
        free(answer);
        work_tick(100, "Done");
    }
    plat_net_disconnect();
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
        snprintf(t, sizeof(t), "%s.\n\nNothing was deleted. Please try again.", err);
        msg_box("Not deleted", t);
        return;
    }
    waiting = forget_card();
    A.set.uploads = 0;
    app_settings_save();
    diag_log("deleted %ld reports on the server and %d waiting on the card", gone, waiting);
    if (gone)
        snprintf(t, sizeof(t),
                 "Deleted: %ld report%s on the server, and what was on this card.\n\nFeedback holds no device ID, so it "
                 "is not deleted here. It goes by itself after 180 days, or sooner if you ask on the GitHub page with "
                 "its ID.",
                 gone, gone == 1 ? "" : "s");
    else
        snprintf(t, sizeof(t),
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
        bool on = A.set.diag_consent == DM_CONSENT_IN;
        char l0[40], l1[40];
        snprintf(l0, sizeof(l0), "Diagnostics: %s", on ? "ON" : "OFF");
        snprintf(l1, sizeof(l1), "Ask after tests: %s", A.set.ask_after_tests && on ? "ON" : "OFF");
        const menu_item items[] = {
            { l0,
              "ON: DS Medic may ask to upload results after a test, to help improve the app. Nothing is sent "
              "without your OK, and the data is never shared or used against you.",
              -1, false, NULL },
            { l1, "ON: after a test, DS Medic asks \"Upload info?\". OFF: send reports yourself from the main menu.",
              -1, !on, "Turn Diagnostics on first." },
            { "Where your data goes",
              "The server, your device ID, how many reports were sent and how many wait on the card.", -1,
              false, NULL },
            { "View data", "Everything a report holds right now, exactly as it is sent.", -1, false, NULL },
            { "Delete my data",
              "Deletes every report this console sent to the DS Medic server, and the ones waiting on this card.", -1,
              false, NULL },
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
