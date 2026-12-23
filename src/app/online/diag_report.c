// DS Medic - what goes into a diagnostics report: the results, without
// anything private (src/core/online/diag.c makes the text of it). Also the last
// errors, and what the device ID comes from.
// SPDX-License-Identifier: MIT
#include "diag_parts.h"
#include "lang.h"
#include "seal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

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
// the report

diag_data diag_now;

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
void app_device_token(uint8_t token[32], char old_id[20])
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

// Fills diag_now from the current results. The texts stay valid until the next call.
void diag_fill(const char *trigger)
{
    memset(&diag_now, 0, sizeof(diag_now));
    app_identity();
    dm_diag_input *in = &diag_now.in;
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
        snprintf(diag_now.when, sizeof(diag_now.when), "%04d-%02d-%02dT%02d:%02d:%02d", y, mo, d, hh, mi, ss);
        in->console_time = diag_now.when;
    }
    uint8_t token[32];
    app_device_token(token, NULL);
    dm_device_id(token, diag_now.devid);
    in->device_id = diag_now.devid;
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
        diag_now.secs[i] = &A.sec[i];
    in->secs = diag_now.secs;
    in->nsecs = SEC_COUNT;
    in->repairs = &A.repairs;
    uint32_t first = A.nerr > DM_ERRORS_MAX ? A.nerr - DM_ERRORS_MAX : 0;
    for (uint32_t e = first; e < A.nerr; e++)
    {
        uint32_t i = e % DM_ERRORS_MAX;
        snprintf(diag_now.errbuf[in->nerrors], sizeof(diag_now.errbuf[0]), "%lus %s", (unsigned long)A.err_t[i], A.err[i]);
        diag_now.errs[in->nerrors] = diag_now.errbuf[in->nerrors];
        in->nerrors++;
    }
    in->errors = diag_now.errs;
    add_secrets(&diag_now.secrets);
    in->secrets = &diag_now.secrets;
}

void app_scrub(const char *in, char *out, size_t len)
{
    static dm_secrets k;
    add_secrets(&k);
    dm_scrub(&k, in, out, len);
}
