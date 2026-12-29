// DS Medic - unit tests: settings file, INI editor, diagnostics payload,
// privacy scrubber, NARC / Version Data.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "diag.h"
#include "net.h"
#include "dsinand.h"
#include "settings.h"
#include "unlock.h"
#include "tt.h"

static void test_settings_file(void)
{
    dm_settings s;
    dm_settings_defaults(&s);
    CHECK_EQ(s.diag_consent, DM_CONSENT_UNSET);
    CHECK(s.ask_after_tests);
    CHECK(s.ask_updates && s.ask_thorough && !s.thorough);
    CHECK_STR(s.theme, "ocean");
    CHECK_STR(s.language, "console");
    CHECK_EQ(s.unlock, DM_CONSENT_UNSET);
    CHECK(!s.last_message && !s.blocked);

    CHECK(!s.no_build_notice && !s.experimental);
    CHECK_EQ(s.branch, DM_BRANCH_MAIN);
    char first[800];
    CHECK(dm_settings_format(&s, first, sizeof(first)) > 0 && !strstr(first, "dsi_mode_notice"));
    CHECK(!strstr(first, "experimental")); // hidden tools are not named in the file
    dm_settings_parse(&s, "; comment\r\ndiagnostics = on\r\nask_after_tests=off\ntheme=teal\r\nresults=scores\r\n"
                          "device_secret=00112233445566778899aabbccddeeff\r\nuploads=7\r\nreports=12\r\n"
                          "server=http://example.com/dsm/\r\nlast_version=1.2.0\r\nbogus line\r\nunknown=1\r\n"
                          "language=de\r\ntold_server=yes\r\nunlocked_features=on\r\ntester=yes\r\nlast_message=12\r\nblocked=yes\r\n"
                          "updates=beta\r\nask_updates=off\r\nthorough=on\r\nask_thorough=off\r\n"
                          "unlocked=history later files\r\ndsi_mode_notice=off\r\nexperimental=on\r\n"
                          "server_key=13be4feaeaf204c7fd3358fc9c00721881d174278128227ec674f37f7fe97b6d\r\n");
    CHECK_EQ(s.diag_consent, DM_CONSENT_IN);
    CHECK(!s.ask_after_tests);
    CHECK(!s.ask_updates && !s.ask_thorough && s.thorough);
    CHECK_STR(s.theme, "teal");
    CHECK_STR(s.language, "de");
    CHECK(s.have_secret);
    CHECK_EQ(s.secret[0], 0x00);
    CHECK_EQ(s.secret[15], 0xFF);
    CHECK_EQ(s.uploads, 7);
    CHECK_EQ(s.reports, 12);
    CHECK_STR(s.server, "http://example.com/dsm/");
    CHECK_STR(s.server_key, "13be4feaeaf204c7fd3358fc9c00721881d174278128227ec674f37f7fe97b6d");
    CHECK(s.told_server);
    CHECK_STR(s.last_version, "1.2.0");
    CHECK_EQ(s.unlock, DM_CONSENT_IN);
    CHECK_EQ(s.last_message, 12);
    CHECK(s.blocked);
    CHECK(s.no_build_notice);
    CHECK(s.experimental);
    CHECK_EQ(s.branch, DM_BRANCH_BETA);

    // the features of DS Medic 1.4 are only remembered for a hint, and not written again
    CHECK(s.had_unlocked);
    s.had_unlocked = false;

    // round trip
    char buf[800];
    size_t n = dm_settings_format(&s, buf, sizeof(buf));
    CHECK(n > 0);
    dm_settings t;
    dm_settings_defaults(&t);
    dm_settings_parse(&t, buf);
    CHECK(memcmp(&s, &t, sizeof(s)) == 0);
    CHECK(!strstr(buf, "tester=") && !strstr(buf, "unlocked="));

    // opted out survives; bad secret and control characters are ignored
    dm_settings_defaults(&t);
    dm_settings_parse(&t, "diagnostics=off\ndevice_secret=xyz\ntheme=a\x01" "b\nexperimental=maybe\n");
    CHECK(!t.experimental); // only a clear "on" turns them on
    CHECK_EQ(t.diag_consent, DM_CONSENT_OUT);
    CHECK(!t.have_secret);
    CHECK_STR(t.theme, "ocean");
    CHECK(!t.told_server && !t.server_key[0]);
    CHECK_EQ(t.unlock, DM_CONSENT_UNSET);
    dm_settings_parse(&t, "unlocked_features=off\nunlocked=\nupdates=nightly\n");
    CHECK(!t.had_unlocked);
    CHECK_EQ(t.branch, DM_BRANCH_MAIN); // there is no such branch
    CHECK_EQ(t.unlock, DM_CONSENT_OUT);
    // a server key that cannot be right is kept, so that DS Medic says so
    // instead of sending unsealed requests
    dm_settings_parse(&t, "server_key=a\x01" "b\n");
    CHECK_STR(t.server_key, "?");
    dm_settings_parse(&t, "server_key=13be4feaeaf204c7fd3358fc9c00721881d174278128227ec674f37f7fe97b6d00000000\n");
    CHECK_STR(t.server_key, "?"); // too long is wrong too
    // a damaged one is no secret, also when it only has letters that a char may see as negative
    dm_settings_parse(&t, "device_secret=\xFF\xB8" "000000000000000000000000000000\n");
    CHECK(!t.have_secret);
    // too small a buffer
    CHECK_EQ(dm_settings_format(&s, buf, 20), 0);
}

static void test_ini_edit(void)
{
    const char *twl = "[SRLOADER]\r\nAUTORUNGAME = 0\r\nROM_PATH = sd:/roms/nds/game.nds\r\nTHEME = 1\r\n\r\n"
                      "[OTHER]\r\nKEY = v\r\n";
    char v[64], out[512];
    CHECK_EQ(dm_ini_get(twl, "SRLOADER", "AUTORUNGAME", v, sizeof(v)), 1);
    CHECK_STR(v, "0");
    CHECK(dm_ini_get(twl, "srloader", "rom_path", v, sizeof(v)) > 0);
    CHECK_STR(v, "sd:/roms/nds/game.nds");
    CHECK_EQ(dm_ini_get(twl, "SRLOADER", "KEY", v, sizeof(v)), -1);
    CHECK_EQ(dm_ini_get(twl, "OTHER", "KEY", v, sizeof(v)), 1);

    // replace keeps spacing and line endings
    size_t n = dm_ini_set(twl, "SRLOADER", "AUTORUNGAME", "1", out, sizeof(out));
    CHECK(n == strlen(twl));
    CHECK(strstr(out, "AUTORUNGAME = 1\r\n") != NULL);
    CHECK(strstr(out, "THEME = 1\r\n\r\n[OTHER]") != NULL);

    // new key goes at the end of its section, before the blank line's section
    char out2[512];
    n = dm_ini_set(out, "SRLOADER", "LAUNCH_TYPE", "2", out2, sizeof(out2));
    CHECK(n > 0);
    CHECK(strstr(out2, "LAUNCH_TYPE = 2\r\n[OTHER]") != NULL);
    CHECK_EQ(dm_ini_get(out2, "SRLOADER", "LAUNCH_TYPE", v, sizeof(v)), 1);
    CHECK_EQ(dm_ini_get(out2, "OTHER", "LAUNCH_TYPE", v, sizeof(v)), -1);

    // new section; files without the final newline; "KEY=VALUE" style
    const char *plain = "[A]\nX=1";
    n = dm_ini_set(plain, "B", "Y", "2", out, sizeof(out));
    CHECK_STR(out, "[A]\nX=1\n[B]\nY=2\n");
    n = dm_ini_set(plain, "A", "Z", "3", out, sizeof(out));
    CHECK_STR(out, "[A]\nX=1\nZ=3\n");
    n = dm_ini_set(plain, "A", "X", "9", out, sizeof(out));
    CHECK_STR(out, "[A]\nX=9");
    // empty file and overflow
    // a last line with only half a line break gets the other half
    n = dm_ini_set("[S]\r", "S", "K", "V", out, sizeof(out));
    CHECK_STR(out, "[S]\r\nK=V\n");
    CHECK_EQ(n, strlen(out));
    dm_ini_set("[A]\r", "S", "K", "V", out, sizeof(out));
    CHECK_STR(out, "[A]\r\n[S]\nK=V\n");
    dm_ini_set("[S]", "S", "K", "V", out, sizeof(out));
    CHECK_STR(out, "[S]\nK=V\n");
    n = dm_ini_set("", "S", "K", "V", out, sizeof(out));
    CHECK_STR(out, "[S]\nK=V\n");
    CHECK_EQ(dm_ini_set(twl, "SRLOADER", "AUTORUNGAME", "1", out, 10), 0);
    // a key in another section with the same name is not touched
    n = dm_ini_set(twl, "OTHER", "THEME", "5", out, sizeof(out));
    CHECK(strstr(out, "[SRLOADER]\r\nAUTORUNGAME = 0\r\nROM_PATH = sd:/roms/nds/game.nds\r\nTHEME = 1\r\n") != NULL);
    CHECK(strstr(out, "[OTHER]\r\nKEY = v\r\nTHEME = 5\r\n") != NULL);
}

static void test_answers(void)
{
    CHECK_EQ(dm_http_status("HTTP/1.1 200 OK\r\n\r\n"), 200);
    CHECK_EQ(dm_http_status("HTTP/1.0 404 Not Found\r\n"), 404);
    CHECK_EQ(dm_http_status("<html>"), 0);
    CHECK_EQ(dm_http_status(""), 0);

    char t[60];
    CHECK(dm_diag_answer_error("{\"ok\":false,\"error\":\"The report is too large.\"}", t, sizeof(t)));
    CHECK_STR(t, "The report is too large");
    CHECK(dm_diag_answer_error("{ \"error\" : \"say \\\"hi\\\" \xc3\xa9\\/\"}", t, sizeof(t)));
    CHECK_STR(t, "say \"hi\" /");
    CHECK(dm_diag_answer_error("{\"error\":\"a very long text that does not fit\"}", t, 12));
    CHECK_STR(t, "a very long");
    CHECK(!dm_diag_answer_error("{\"error\":\"\"}", t, sizeof(t)));
    CHECK(!dm_diag_answer_error("{\"error\":5}", t, sizeof(t)));
    CHECK(!dm_diag_answer_error("{\"ok\":true}", t, sizeof(t)));
    CHECK(!dm_diag_answer_error("", t, sizeof(t)));
    CHECK(!dm_diag_answer_error(NULL, t, sizeof(t)));
    CHECK_EQ(dm_diag_answer_number("{\"ok\":true,\"deleted\":12}", "deleted"), 12);
    CHECK_EQ(dm_diag_answer_number("{\"ok\":true, \"deleted\" : 0 }", "deleted"), 0);
    CHECK_EQ(dm_diag_answer_number("{\"ok\":true}", "deleted"), -1);
    CHECK_EQ(dm_diag_answer_number("{\"deleted\":\"3\"}", "deleted"), -1);
    CHECK_EQ(dm_diag_answer_number("{\"deleted\":99999999999}", "deleted"), -1);

    char id[40];
    CHECK(dm_diag_answer_id("HTTP/1.1 200 OK\r\n\r\n{\"ok\":true, \"id\" : \"A1B2-c3_d\"}", id, sizeof(id)));
    CHECK_STR(id, "A1B2-c3_d");
    CHECK(!dm_diag_answer_id("{\"id\":\"bad id\"}", id, sizeof(id)));
    CHECK(!dm_diag_answer_id("{\"id\":\"\"}", id, sizeof(id)));
    CHECK(!dm_diag_answer_id("{\"ok\":true}", id, sizeof(id)));
    CHECK(!dm_diag_answer_id("{\"id\":\"0123456789012345678901234567890123\"}", id, sizeof(id)));
}

static void test_scrub(void)
{
    dm_secrets k;
    dm_secrets_init(&k);
    dm_secrets_add(&k, "HomeNet");
    dm_secrets_add(&k, "My Very Long Network Name");
    dm_secrets_add(&k, "Medic"); // a nickname that is part of the app's name
    dm_secrets_add(&k, "ab");    // too short: ignored
    dm_secrets_add(&k, "12345678");
    CHECK_EQ(k.n, 5); // HomeNet, the long name + its 16-character cut, Medic, 12345678
    char o[200];

    dm_scrub(&k, "Connected to HomeNet in 120 ms", o, sizeof(o));
    CHECK_STR(o, "Connected to (hidden) in 120 ms");
    dm_scrub(&k, "homenet-Guest and HomeNetwork", o, sizeof(o));
    CHECK_STR(o, "(hidden)-Guest and HomeNetwork");
    dm_scrub(&k, "My Very Long Net  c6", o, sizeof(o)); // 16-character cut as a list shows it
    CHECK_STR(o, "(hidden)  c6");
    dm_scrub(&k, "DS Medic rewrote it; Medic said hi", o, sizeof(o));
    CHECK_STR(o, "DS Medic rewrote it; (hidden) said hi");
    // a name that is only a word of its own once the serial number next to it is hidden
    dm_scrub(&k, "TWM12345678HomeNet and HomeNet192.168.1.50", o, sizeof(o));
    CHECK_STR(o, "(hidden) and (hidden)");
    dm_scrub(&k, "ab cd", o, sizeof(o));
    CHECK_STR(o, "ab cd");
    dm_scrub(&k, "SD serial 12345678 and 123456789", o, sizeof(o));
    CHECK_STR(o, "SD serial (hidden) and 123456789");

    // patterns, no secrets needed
    dm_scrub(NULL, "MAC 00:09:BF:12:34:56, also 00-09-bf-12-34-56.", o, sizeof(o));
    CHECK_STR(o, "MAC (hidden), also (hidden).");
    dm_scrub(NULL, "BSSID:00:09:BF:12:34:56 and 01:00:09:bf:12:34:56:02:x", o, sizeof(o));
    CHECK_STR(o, "BSSID:(hidden) and (hidden):x");
    dm_scrub(NULL, "ID0x0123456789AB, x00:09:BF:12:34:56h, SerialTWM12345678x", o, sizeof(o));
    CHECK_STR(o, "ID0x(hidden), x(hidden)h, Serial(hidden)x");
    dm_scrub(NULL, "at 192.168.1.50TWM12345678 or 10.0.0.1ms", o, sizeof(o));
    CHECK_STR(o, "at (hidden) or (hidden)ms");
    dm_scrub(NULL, "masked 00:09:BF:xx:xx:xx", o, sizeof(o));
    CHECK_STR(o, "masked 00:09:BF:xx:xx:xx");
    dm_scrub(NULL, "IP 192.168.1.50. Gateway 10.0.0.1 version 1.4.5 v2.3.0.108x", o, sizeof(o));
    CHECK_STR(o, "IP (hidden). Gateway (hidden) version 1.4.5 v2.3.0.108x");
    dm_scrub(NULL, "Connecting...192.168.1.50... 1.192.168.1.50 192.168.1.50.1", o, sizeof(o));
    CHECK_STR(o, "Connecting...(hidden)... 1.192.168.1.50 192.168.1.50.1");
    dm_scrub(NULL, "CID 0123456789abcdef0123456789abcdef launcher 484E4145 id 08A20123456789AB", o, sizeof(o));
    CHECK_STR(o, "CID (hidden) launcher 484E4145 id (hidden)");
    dm_scrub(NULL, "Serial TW1234567890 / TWJ12345678, model ABC1234", o, sizeof(o));
    CHECK_STR(o, "Serial (hidden) / (hidden), model ABC1234");
    dm_scrub(NULL, "62.8 MB free of 62.9 MB (99%) 2026-12-20 10:00:04", o, sizeof(o));
    CHECK_STR(o, "62.8 MB free of 62.9 MB (99%) 2026-12-20 10:00:04");
    // runs of hidden parts collapse; output is bounded
    dm_scrub(NULL, "1.2.3.4 5.6.7.8", o, sizeof(o));
    CHECK_STR(o, "(hidden) (hidden)");
    char tiny[6];
    dm_scrub(NULL, "10.0.0.1", tiny, sizeof(tiny));
    CHECK_STR(tiny, "(hidd");
}

static void test_device_id(void)
{
    uint8_t sec[16] = { 1, 2, 3 }, mac[6] = { 0x00, 0x09, 0xBF, 0x12, 0x34, 0x56 };
    char a[20], b[20], c[20];
    dm_diag_old_id(sec, mac, 0x57, a);
    dm_diag_old_id(sec, mac, 0x57, b);
    CHECK_STR(a, b);
    CHECK_EQ(strlen(a), 19);
    CHECK(a[4] == '-' && a[9] == '-' && a[14] == '-');
    mac[5] ^= 1;
    dm_diag_old_id(sec, mac, 0x57, c);
    CHECK(strcmp(a, c) != 0);
    mac[5] ^= 1;
    sec[0] ^= 1;
    dm_diag_old_id(sec, mac, 0x57, c);
    CHECK(strcmp(a, c) != 0);
}

// A minimal JSON checker: balanced brackets outside strings, valid escapes,
// no raw control characters, only ASCII.
static bool json_ok(const char *s)
{
    int depth = 0;
    bool in = false;
    for (const char *p = s; *p; p++)
    {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c >= 0x7F)
            return false;
        if (in)
        {
            if (c == '\\')
            {
                p++;
                if (!*p || !strchr("\"\\/bfnrtu", *p))
                    return false;
            }
            else if (c == '"')
                in = false;
            continue;
        }
        if (c == '"')
            in = true;
        else if (c == '{' || c == '[')
            depth++;
        else if (c == '}' || c == ']')
        {
            if (--depth < 0)
                return false;
        }
    }
    return depth == 0 && !in;
}

static void fill_input(dm_diag_input *in, dm_section *secs[], int nsecs, dm_section *rep, dm_secrets *k,
                       const char **errs, int nerrs)
{
    memset(in, 0, sizeof(*in));
    in->app_version = "1.2.0";
    in->edition = "TWiLight Menu++ build";
    in->trigger = "menu";
    in->session = 0x1A2B3C4D;
    in->seq = 1;
    in->uptime_s = 42;
    in->device_id = "3F2A-9C1B-77E0-4D21";
    in->serial = "TW1234567890";
    in->model = "Nintendo DSi / DSi XL";
    in->mode = "DSi";
    in->unit = "retail";
    in->region = "USA";
    in->language = "English";
    in->system_version = "1.4.5U";
    in->firmware = "DSi/3DS (TWL)";
    in->console_type = 0x57;
    in->ram_mb = 16;
    in->storage = "DSi SD card";
    in->battery = "3 of 4 bars";
    in->charging = 0;
    in->secs = secs;
    in->nsecs = nsecs;
    in->repairs = rep;
    in->errors = errs;
    in->nerrors = nerrs;
    in->secrets = k;
}

static void test_payload(void)
{
    dm_section net, sto, notrun, rep;
    sec_init(&net, "network", "Network");
    sec_pass(&net, "Connected to %s in %d ms", "HomeNet", 1830);
    sec_kv(&net, ST_PASS, "IP address", "%s", "192.168.1.50");
    sec_kv(&net, ST_NONE, "Gateway", "%s", "192.168.1.1"); // plain data: not sent
    sec_note(&net, "a note \"quoted\"");                    // notes: not sent
    sec_fail(&net, "DNS lookup failed\t(timeout) \x86 retry");
    sec_finish(&net);
    sec_init(&sto, "storage", "Storage / SD Card");
    sec_kv(&sto, ST_NONE, "SD serial", "8BADF00D");
    sec_warn(&sto, "FAT32 with only 2013 clusters");
    for (int i = 0; i < 60; i++)
        sec_pass(&sto, "check %d ok", i);
    sec_finish(&sto);
    sec_init(&notrun, "nand", "NAND Health");
    sec_init(&rep, "repairs", "Repair Mode");
    sec_add(&rep, ST_PASS, LN_TEXT, "Card: FAT copies made identical");
    sec_finish(&rep);

    dm_secrets k;
    dm_secrets_init(&k);
    dm_secrets_add(&k, "HomeNet");
    dm_secrets_add(&k, "8BADF00D");
    dm_section *secs[3] = { &net, &sto, &notrun };
    const char *errs[2] = { "Report could not be saved", "Wi-Fi: joined HomeNet then lost it" };
    dm_diag_input in;
    fill_input(&in, secs, 3, &rep, &k, errs, 2);

    static char big[32768];
    size_t n = dm_diag_payload(&in, big, sizeof(big));
    CHECK(n > 0 && n == strlen(big));
    CHECK(json_ok(big));
    CHECK(strstr(big, "\"schema\":\"dsmedic-diag/1\"") != NULL);
    CHECK(strstr(big, "\"serial\":\"TW1234567890\"") != NULL);
    CHECK(strstr(big, "\"system_version\":\"1.4.5U\"") != NULL);
    CHECK(strstr(big, "\"console_type\":\"57\"") != NULL);
    CHECK(strstr(big, "\"session\":\"1A2B3C4D\"") != NULL);
    CHECK(strstr(big, "\"emulator\":null") != NULL);
    CHECK(strstr(big, "\"battery\":\"3 of 4 bars\"") != NULL);
    CHECK(strstr(big, "\"overall\":{\"fails\":1,\"warns\":1,\"good\":0}") != NULL);
    CHECK(strstr(big, "score") == NULL);
    // privacy: no network name, IP, card serial; notes and plain data lines left out
    CHECK(strstr(big, "HomeNet") == NULL);
    CHECK(strstr(big, "192.168") == NULL);
    CHECK(strstr(big, "8BADF00D") == NULL);
    CHECK(strstr(big, "SD serial") == NULL);
    CHECK(strstr(big, "quoted") == NULL);
    CHECK(strstr(big, "Gateway") == NULL);
    CHECK(strstr(big, "Connected to (hidden) in 1830 ms") != NULL);
    CHECK(strstr(big, "[\"PASS\",\"IP address: (hidden)\"]") != NULL);
    CHECK(strstr(big, "DNS lookup failed\\t(timeout) \\u2022 retry") != NULL);
    CHECK(strstr(big, "Wi-Fi: joined (hidden) then lost it") != NULL);
    CHECK(strstr(big, "\"id\":\"nand\"") == NULL); // not run: not sent
    CHECK(strstr(big, "Card: FAT copies made identical") != NULL);
    // 61 result lines in storage: 40 sent, 21 cut
    CHECK(strstr(big, "check 38 ok") != NULL);
    CHECK(strstr(big, "check 39 ok") == NULL);
    CHECK(strstr(big, "\"cut\":21") != NULL);

    // a small buffer: problems kept first, then only problems
    static char small[1500];
    n = dm_diag_payload(&in, small, sizeof(small));
    CHECK(n > 0);
    CHECK(json_ok(small));
    CHECK(strstr(small, "FAT32 with only 2013 clusters") != NULL);
    CHECK(strstr(small, "DNS lookup failed") != NULL);
    char tiny[100];
    CHECK_EQ(dm_diag_payload(&in, tiny, sizeof(tiny)), 0);
    CHECK_STR(tiny, "");

    int probs = 0;
    CHECK_EQ(dm_diag_count_lines(&in, &probs), 3 + 61);
    CHECK_EQ(probs, 2);

    char sum[300];
    n = dm_diag_summary(&in, sum, sizeof(sum));
    CHECK(n > 0 && n < sizeof(sum));
    CHECK(strstr(sum, "DS Medic 1.2.0") == sum);
    CHECK(strstr(sum, "Serial TW1234567890") != NULL);
    CHECK(strstr(sum, "network F storage W") != NULL);
    CHECK(strstr(sum, "- storage: FAT32 with only 2013 clusters") != NULL);
    CHECK(strstr(sum, "HomeNet") == NULL);
    // only whole lines when it does not fit
    char sum2[120];
    n = dm_diag_summary(&in, sum2, sizeof(sum2));
    CHECK(n < sizeof(sum2));
    CHECK(n == 0 || sum2[n - 1] == '\n');

    sec_free(&net);
    sec_free(&sto);
    sec_free(&notrun);
    sec_free(&rep);
}

// Builds Version Data content: RSA block + NARC with a few files.
static size_t make_verdata(uint8_t *o, const char *ver)
{
    memset(o, 0, 0x1000);
    uint8_t *n = o + 0x80;
    static const char *names[3] = { "eula_url.bin", "time_stamp.bin", "version.bin" };
    uint8_t vb[0x20] = { 1, 0, 4, 0 };
    for (int i = 0; ver[i]; i++)
        vb[4 + i * 2] = (uint8_t)ver[i];
    const uint8_t *data[3] = { (const uint8_t *)"https://x/", (const uint8_t *)"00281108", vb };
    uint32_t lens[3] = { 10, 8, 0x20 };
    // header
    memcpy(n, "NARC", 4);
    dm_wr16le(n + 4, 0xFFFE);
    dm_wr16le(n + 6, 0x0100);
    dm_wr16le(n + 12, 0x10);
    dm_wr16le(n + 14, 3);
    uint8_t *fat = n + 0x10;
    memcpy(fat, "BTAF", 4);
    uint32_t fat_size = 12 + 3 * 8;
    dm_wr32le(fat + 4, fat_size);
    dm_wr16le(fat + 8, 3);
    uint32_t pos = 0;
    for (int i = 0; i < 3; i++)
    {
        dm_wr32le(fat + 12 + i * 8, pos);
        dm_wr32le(fat + 16 + i * 8, pos + lens[i]);
        pos += (lens[i] + 3) & ~3u;
    }
    uint8_t *fnt = fat + fat_size;
    memcpy(fnt, "BTNF", 4);
    uint8_t *tab = fnt + 8;
    dm_wr32le(tab, 8);
    dm_wr16le(tab + 4, 0);
    dm_wr16le(tab + 6, 2);
    uint32_t p = 8;
    // a sub-folder first, then the files
    tab[p++] = 0x80 | 3;
    memcpy(tab + p, "dir", 3);
    p += 3;
    dm_wr16le(tab + p, 0xF001);
    p += 2;
    for (int i = 0; i < 3; i++)
    {
        size_t l = strlen(names[i]);
        tab[p++] = (uint8_t)l;
        memcpy(tab + p, names[i], l);
        p += (uint32_t)l;
    }
    tab[p++] = 0;
    uint32_t fnt_size = (8 + p + 3) & ~3u;
    dm_wr32le(fnt + 4, fnt_size);
    uint8_t *img = fnt + fnt_size;
    memcpy(img, "GMIF", 4);
    dm_wr32le(img + 4, 8 + pos);
    pos = 0;
    for (int i = 0; i < 3; i++)
    {
        memcpy(img + 8 + pos, data[i], lens[i]);
        pos += (lens[i] + 3) & ~3u;
    }
    size_t total = (size_t)(img + 8 + pos - o);
    dm_wr32le(n + 8, (uint32_t)(total - 0x80));
    return total;
}

static void test_verdata(void)
{
    static uint8_t buf[0x1000];
    size_t n = make_verdata(buf, "1.4.5U");
    char v[16];
    int ma = 0, mi = 0;
    CHECK(dm_verdata_parse(buf, (uint32_t)n, v, sizeof(v), &ma, &mi));
    CHECK_STR(v, "1.4.5U");
    CHECK_EQ(ma, 1);
    CHECK_EQ(mi, 4);
    uint32_t off, len;
    CHECK(dm_narc_find(buf + 0x80, (uint32_t)n - 0x80, "time_stamp.bin", &off, &len));
    CHECK_EQ(len, 8);
    CHECK(memcmp(buf + 0x80 + off, "00281108", 8) == 0);
    CHECK(!dm_narc_find(buf + 0x80, (uint32_t)n - 0x80, "missing.bin", &off, &len));
    CHECK(!dm_narc_find(buf + 0x80, (uint32_t)n - 0x80, "dir", &off, &len));
    // without the signature block
    CHECK(dm_verdata_parse(buf + 0x80, (uint32_t)n - 0x80, v, sizeof(v), NULL, NULL));
    CHECK_STR(v, "1.4.5U");
    // damaged: places and lengths so large that adding to them starts again at 0
    static const uint16_t k_place[] = { 0x80 + 0x10 + 4, 0x80 + 0x10 + 12 + 3 * 8 + 4, 0x80 + 0x10 + 16 + 2 * 8 };
    for (int i = 0; i < 3; i++)
        for (uint32_t back = 1; back <= 0x200; back += 3)
        {
            make_verdata(buf, "1.4.5U");
            dm_wr32le(buf + k_place[i], 0u - back);
            CHECK(!dm_narc_find(buf + 0x80, (uint32_t)n - 0x80, "version.bin", &off, &len));
        }
    n = make_verdata(buf, "1.4.5U");
    // truncated, wrong magic, garbage version string
    CHECK(!dm_verdata_parse(buf, 0x90, v, sizeof(v), NULL, NULL));
    CHECK_STR(v, "");
    buf[0x80] = 'X';
    CHECK(!dm_verdata_parse(buf, (uint32_t)n, v, sizeof(v), NULL, NULL));
    n = make_verdata(buf, "zz");
    CHECK(!dm_verdata_parse(buf, (uint32_t)n, v, sizeof(v), NULL, NULL));
}

__attribute__((unused)) static void test_nand_identity(void)
{
    tt_img img;
    if (!tt_img_open(&img, tt_path("dsinand.img"), true))
    {
        CHECK(!"dsinand.img missing (make testimg)");
        return;
    }
    dm_blockdev bd;
    tt_img_bd(&img, &bd);
    dm_nand_ident id;
    CHECK(dm_nand_identity(&bd, &id));
    CHECK(id.hwinfo_ok);
    CHECK_STR(id.serial, "TW1234567890");
    CHECK_STR(id.sysver, "1.4.5U");
    CHECK(id.settings_ok);
    CHECK_EQ(id.language, 1);
    CHECK_EQ(id.color, 11);
    tt_img_close(&img);
    // one of its settings files is blank: the other one counts
    if (tt_img_open(&img, tt_path("dsinand_unl.img"), true))
    {
        tt_img_bd(&img, &bd);
        CHECK(dm_nand_identity(&bd, &id));
        CHECK(id.hwinfo_ok && id.settings_ok);
        CHECK_EQ(id.color, 11);
        tt_img_close(&img);
    }
    CHECK(!dm_nand_identity(NULL, &id));
}

// TWiLight Menu++ autorun for the boot protection of NAND repairs
static void test_twlm_autorun(void)
{
    const char *self = "sd:/_nds/DSMedic_TWL.nds";
    CHECK(dm_twlm_path_ok(self));
    CHECK(dm_twlm_path_ok("sd:/Homebrew/DS Medic.NDS"));
    CHECK(!dm_twlm_path_ok("fat:/DSMedic.nds"));
    CHECK(!dm_twlm_path_ok("sd:/x.txt"));
    CHECK(!dm_twlm_path_ok("sd:/a;b.nds"));
    CHECK(!dm_twlm_path_ok("sd:/a\nb.nds"));
    CHECK(!dm_twlm_path_ok(""));
    CHECK(!dm_twlm_path_ok(NULL));

    // a real-looking file: other keys and sections and CRLF line ends are kept
    const char *ini = "[SRLOADER]\r\nTHEME = 1\r\nAUTORUNGAME = 0\r\nROM_PATH = sd:/roms/nds/Game.nds\r\n"
                      "LAUNCH_TYPE = 1\r\nPREVIOUS_USED_DEVICE = 1\r\n\r\n[OTHER]\r\nROM_PATH = keep\r\n";
    char out[1024];
    size_t n = dm_twlm_autorun(ini, self, out, sizeof(out));
    CHECK(n == strlen(out));
    CHECK(strstr(out, "AUTORUNGAME = 1\r\n") != NULL);
    CHECK(strstr(out, "ROM_PATH = sd:/_nds/DSMedic_TWL.nds\r\n") != NULL);
    CHECK(strstr(out, "LAUNCH_TYPE = 2\r\n") != NULL);
    CHECK(strstr(out, "PREVIOUS_USED_DEVICE = 0\r\n") != NULL);
    CHECK(strstr(out, "THEME = 1\r\n") != NULL);
    CHECK(strstr(out, "[OTHER]\r\nROM_PATH = keep\r\n") != NULL);
    CHECK(dm_twlm_autorun_on(out, self));
    CHECK(!dm_twlm_autorun_on(ini, self));
    CHECK(!dm_twlm_autorun_on(out, "sd:/other.nds"));

    // missing keys and a missing section are added
    n = dm_twlm_autorun("[SRLOADER]\nTHEME = 0\n", self, out, sizeof(out));
    CHECK(n > 0 && dm_twlm_autorun_on(out, self));
    CHECK(strncmp(out, "[SRLOADER]\nTHEME = 0\n", 21) == 0);
    n = dm_twlm_autorun("", self, out, sizeof(out));
    CHECK(n > 0 && dm_twlm_autorun_on(out, self));

    // does not fit, or a bad path: nothing
    CHECK(dm_twlm_autorun(ini, self, out, 40) == 0);
    CHECK(dm_twlm_autorun(ini, "fat:/x.nds", out, sizeof(out)) == 0);
}

const tt_case diag_tests[] = {
    TT_CASE(test_settings_file), TT_CASE(test_ini_edit), TT_CASE(test_twlm_autorun), TT_CASE(test_answers),
    TT_CASE(test_scrub),         TT_CASE(test_device_id), TT_CASE(test_payload),     TT_CASE(test_verdata),
#ifndef ARM9 // it needs a disk image, which tests/arm does not have
    TT_CASE(test_nand_identity),
#endif
    { NULL, NULL },
};
