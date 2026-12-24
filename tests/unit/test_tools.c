// DS Medic - Install Tools: the tools list, install paths, where a tool may
// go, and downloads checked against the list.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include "tools.h"

static const char k_list[] =
    "; DS Medic tools list\n"
    "[tools]\n"
    "updated = 2026-12-21\n"
    "\n"
    "[tool]\n"
    "id = nds-bootstrap-release\n"
    "name = nds-bootstrap (release)\n"
    "version = 0.70.0\n"
    "file = nds-bootstrap-release.nds\n"
    "size = 524288\n"
    "sha1 = 0123456789abcdef0123456789ABCDEF01234567\n"
    "install = /_nds/nds-bootstrap-release.nds\n"
    "where = any\n"
    "console = any\n"
    "fixes = nds-bootstrap | DS games won't run\n"
    "about = The loader TWiLight Menu++ uses\n"
    "about = to start DS games.\n"
    "\r\n"
    "[tool]\n"
    "id = unlaunch\n"
    "name = Unlaunch installer\n"
    "file = unlaunch/UNLAUNCH.DSI\n"
    "size = 300000\n"
    "sha1 = ffffffffffffffffffffffffffffffffffffffff\n"
    "install = /UNLAUNCH.DSI\n"
    "where = sd\n"
    "console = dsi\n"
    "kind = installer\n"
    "note = Run it from TWiLight Menu++.\n"
    "future_key = ignored\n"
    "\n"
    "[tool]\n"
    "id = evil\n"
    "name = Path escape\n"
    "file = x.nds\n"
    "size = 10\n"
    "sha1 = ffffffffffffffffffffffffffffffffffffffff\n"
    "install = /_nds/../sys/HWINFO_S.dat\n"
    "\n"
    "[tool]\n"
    "id = nosha\n"
    "name = No checksum\n"
    "file = y.nds\n"
    "size = 10\n"
    "install = /y.nds\n"
    "\n"
    "[tool]\n"
    "id = pico\n"
    "name = Pico Loader ARM7\n"
    "file = pico/picoLoader7.bin\n"
    "size = 4096\n"
    "sha1 = 1111111111111111111111111111111111111111\n"
    "install = /_pico/picoLoader7.bin\n"
    "where = card\n"
    "\n"
    "[tool]\n"
    "id = pico-launcher\n"
    "name = Pico Launcher\n"
    "card = DSpico | Ace3DS+\n"
    "where = any\n"
    "file = pico/_picoboot.nds\n"
    "size = 65536\n"
    "sha1 = 2222222222222222222222222222222222222222\n"
    "install = /_picoboot.nds\n";

static void test_tools_parse(void)
{
    static dm_tools l;
    CHECK_EQ(dm_tools_parse(&l, k_list, sizeof(k_list) - 1), 4);
    CHECK_EQ(l.skipped, 2);
    CHECK_STR(l.first_error, "evil: install path not allowed");
    CHECK_STR(l.updated, "2026-12-21");
    const dm_tool *b = &l.t[0];
    CHECK_STR(b->id, "nds-bootstrap-release");
    CHECK_STR(b->version, "0.70.0");
    CHECK_EQ(b->size, 524288);
    CHECK_EQ(b->sha1[0], 0x01);
    CHECK_EQ(b->sha1[13], 0xAB);
    CHECK_EQ(b->sha1[19], 0x67);
    CHECK_STR(b->about, "The loader TWiLight Menu++ uses to start DS games.");
    CHECK(!b->installer);
    const dm_tool *u = &l.t[1];
    CHECK(u->installer);
    CHECK(u->writes_nand); // a DSi installer: taken to change the NAND
    CHECK(!b->writes_nand);
    CHECK_EQ(u->where, DM_TW_SD);
    CHECK_EQ(u->console, DM_TC_DSI);
    CHECK_STR(u->file, "unlaunch/UNLAUNCH.DSI");
    CHECK_STR(u->note, "Run it from TWiLight Menu++.");
    CHECK_EQ(l.t[2].where, DM_TW_CARD);
    CHECK_STR(l.t[3].card, "DSpico | Ace3DS+");
    CHECK_EQ(l.t[3].where, DM_TW_CARD); // card = ... wins over an earlier or later where

    // nand = yes / no wins over the default
    static const char nandl[] = "[tool]\nid = a\nname = A\nfile = a\nsize = 9\nsha1 = "
                                "ffffffffffffffffffffffffffffffffffffffff\ninstall = /a\nnand = yes\n"
                                "[tool]\nid = b\nname = B\nfile = b\nsize = 9\nsha1 = "
                                "ffffffffffffffffffffffffffffffffffffffff\ninstall = /b\nkind = installer\n"
                                "console = dsi\nnand = no\n"
                                "[tool]\nid = c\nname = C\nfile = c\nsize = 9\nsha1 = "
                                "ffffffffffffffffffffffffffffffffffffffff\ninstall = /c\nnand = maybe\n";
    CHECK_EQ(dm_tools_parse(&l, nandl, sizeof(nandl) - 1), 2);
    CHECK(l.t[0].writes_nand);
    CHECK(!l.t[1].writes_nand);
    CHECK_STR(l.first_error, "c: nand must be yes or no");

    // nothing usable
    CHECK_EQ(dm_tools_parse(&l, "<html>Not found</html>", 22), 0);
    static const char big[] = "[tool]\nid = a\nname = A\nfile = a\nsize = 99999999999\nsha1 = "
                              "ffffffffffffffffffffffffffffffffffffffff\ninstall = /a\n";
    CHECK_EQ(dm_tools_parse(&l, big, sizeof(big) - 1), 0);
    CHECK_STR(l.first_error, "a: bad size");
}

static void test_tools_paths(void)
{
    CHECK(dm_tool_path_ok("/_nds/nds-bootstrap-release.nds"));
    CHECK(dm_tool_path_ok("/BOOT.NDS"));
    CHECK(dm_tool_path_ok("/private/ds/app/484E494A/pit.bin"));
    CHECK(dm_tool_path_ok("/_pico/picoLoader7.bin"));
    CHECK(!dm_tool_path_ok("BOOT.NDS"));         // not absolute
    CHECK(!dm_tool_path_ok("/"));
    CHECK(!dm_tool_path_ok("/_nds/"));           // a folder
    CHECK(!dm_tool_path_ok("/_nds//x.nds"));
    CHECK(!dm_tool_path_ok("/_nds/../x.nds"));
    CHECK(!dm_tool_path_ok("/./x.nds"));
    CHECK(!dm_tool_path_ok("/.hidden"));
    CHECK(!dm_tool_path_ok("/a b.nds"));         // plain characters only
    CHECK(!dm_tool_path_ok("/a\\b.nds"));
    CHECK(!dm_tool_path_ok("/DSMedic/settings.ini")); // DS Medic's own folder
    CHECK(!dm_tool_path_ok("/dsmedic/x"));
    CHECK(!dm_tool_path_ok("/sys/HWINFO_S.dat")); // hiyaCFW SD NAND
    CHECK(!dm_tool_path_ok("/title/00030004/x"));
    CHECK(!dm_tool_path_ok("/shared1/TWLCFG0.dat"));
    CHECK(dm_tool_path_ok("/system.nds"));       // only the folder named sys is off limits
    CHECK(dm_tool_path_ok("/titles/x.nds"));
    CHECK(dm_tool_file_ok("nds-bootstrap-release.nds"));
    CHECK(dm_tool_file_ok("unlaunch/UNLAUNCH.DSI"));
    CHECK(!dm_tool_file_ok("/etc/passwd"));
    CHECK(!dm_tool_file_ok("../secret"));
    CHECK(!dm_tool_file_ok("a/../../b"));
    CHECK(!dm_tool_file_ok("a?b=c"));
    CHECK(!dm_tool_file_ok(""));
    char t[16];
    dm_tool_size(t, sizeof(t), 524288);
    CHECK_STR(t, "512 KB");
    dm_tool_size(t, sizeof(t), 4404019);
    CHECK_STR(t, "4.2 MB");
}

static void test_tools_check(void)
{
    static dm_tools l;
    dm_tools_parse(&l, k_list, sizeof(k_list) - 1);
    const dm_tool *boot = &l.t[0], *unl = &l.t[1], *pico = &l.t[2];
    char why[400];
    dm_tool_env dsi_sd = { true, false, true, true, "Nintendo DSi", "DSi SD card" };
    dm_tool_env dsi_fc = { true, false, false, true, "Nintendo DSi", "R4i Gold" };
    dm_tool_env lite = { false, false, false, true, "Nintendo DS Lite", "R4i Gold" };
    dm_tool_env n3ds = { true, true, true, true, "Nintendo 3DS/2DS family", "SD card" };
    dm_tool_env none = { true, false, true, false, "Nintendo DSi", "" };

    CHECK_EQ(dm_tool_check(boot, &dsi_sd, why, sizeof(why)), DM_TOOL_OK);
    CHECK_EQ(dm_tool_check(boot, &lite, why, sizeof(why)), DM_TOOL_OK);
    CHECK_EQ(dm_tool_check(unl, &dsi_sd, why, sizeof(why)), DM_TOOL_OK);
    // Unlaunch from a flashcart: the DSi's SD card is out of reach
    CHECK_EQ(dm_tool_check(unl, &dsi_fc, why, sizeof(why)), DM_TOOL_NEEDS_DSI_SD);
    CHECK(strstr(why, "can't reach while running from R4i Gold") != NULL);
    CHECK(strstr(why, "Use a supported card: the console's SD card, with DS Medic's TWiLight Menu++ build") != NULL);
    // ... on a DS Lite or a 3DS: never
    CHECK_EQ(dm_tool_check(unl, &lite, why, sizeof(why)), DM_TOOL_WRONG_CONSOLE);
    CHECK(strstr(why, "This console is a Nintendo DS Lite") != NULL);
    CHECK_EQ(dm_tool_check(unl, &n3ds, why, sizeof(why)), DM_TOOL_NOT_ON_3DS);
    CHECK(strstr(why, "never be used on a 3DS") != NULL);
    // a tool for the SD card that fits every console: a 3DS has an SD card of its own, a DS Lite does not
    static dm_tool any;
    any = *unl;
    any.console = DM_TC_ANY;
    dm_tool_env n3ds_fc = { true, true, false, true, "Nintendo 3DS/2DS family", "R4i Gold" };
    CHECK_EQ(dm_tool_check(&any, &n3ds_fc, why, sizeof(why)), DM_TOOL_NEEDS_DSI_SD);
    CHECK(strstr(why, "goes on the console's own SD card, which DS Medic can't reach") != NULL);
    CHECK_EQ(dm_tool_check(&any, &lite, why, sizeof(why)), DM_TOOL_NEEDS_DSI_SD);
    CHECK(strstr(why, "A Nintendo DS Lite has no SD card slot") != NULL);
    // flashcart files from the DSi's SD card
    CHECK_EQ(dm_tool_check(pico, &dsi_sd, why, sizeof(why)), DM_TOOL_NEEDS_CARD);
    CHECK(strstr(why, "with DS Medic's Flashcart build") != NULL);
    CHECK_EQ(dm_tool_check(pico, &dsi_fc, why, sizeof(why)), DM_TOOL_OK);
    CHECK_EQ(dm_tool_check(boot, &none, why, sizeof(why)), DM_TOOL_NO_STORAGE);
    // a tool for some flashcarts only
    const dm_tool *pl = &l.t[3];
    dm_tool_env dspico = { false, false, false, true, "Nintendo DS Lite", "DSpico" };
    dm_tool_env ace = { true, false, false, true, "Nintendo DSi", "Ace3DS+ / R4i Gold Pro" };
    CHECK_EQ(dm_tool_check(pl, &dspico, why, sizeof(why)), DM_TOOL_OK);
    CHECK_EQ(dm_tool_check(pl, &ace, why, sizeof(why)), DM_TOOL_OK);
    CHECK_EQ(dm_tool_check(pl, &lite, why, sizeof(why)), DM_TOOL_NEEDS_CARD);
    CHECK(strstr(why, "Pico Launcher is for a DSpico or Ace3DS+ only, and DS Medic is running from R4i Gold") != NULL);
    CHECK(strstr(why, "Use a supported card: a DSpico or Ace3DS+.") != NULL);
    CHECK_EQ(dm_tool_check(pl, &dsi_sd, why, sizeof(why)), DM_TOOL_NEEDS_CARD);
    CHECK(strstr(why, "Use a supported card: a DSpico or Ace3DS+, with DS Medic's DSpico build") != NULL);
    CHECK_EQ(dm_tool_check(pico, &dsi_sd, why, sizeof(why)), DM_TOOL_NEEDS_CARD);
    CHECK(strstr(why, "Use a supported card: a flashcart, with") != NULL);

    // which result lines a tool fixes
    CHECK(dm_tool_fixes_line(boot, "nds-bootstrap not found - DS games won't run"));
    CHECK(dm_tool_fixes_line(boot, "NDS-BOOTSTRAP release is damaged (bad header)"));
    CHECK(dm_tool_fixes_line(pico, "Pico Loader ARM7 missing (/_pico/picoLoader7.bin)"));
    CHECK(!dm_tool_fixes_line(pico, "Pico Loader ARM9 missing (/_pico/picoLoader9.bin)"));
    CHECK(!dm_tool_fixes_line(unl, "TWiLight main menu missing (/_nds/TWiLightMenu/main.srldr)"));
}

typedef struct
{
    uint8_t buf[256];
    uint32_t n;
    bool fail;
} sink;

static bool sink_write(void *ctx, const void *d, uint32_t n)
{
    sink *s = ctx;
    if (s->fail || s->n + n > sizeof(s->buf))
        return false;
    memcpy(s->buf + s->n, d, n);
    s->n += n;
    return true;
}

// Feeds an answer in pieces of `step` bytes.
static bool feed(dm_dl *d, const char *resp, size_t len, size_t step)
{
    for (size_t i = 0; i < len; i += step)
        if (!dm_dl_feed(d, resp + i, (uint32_t)(len - i < step ? len - i : step)))
            return !d->error; // it stops by itself when everything is here
    return true;
}

// [link]: something with a page of its own instead of a file
static void test_tools_links(void)
{
    static const char text[] =
        "[tools]\n[link]\nid = unlaunch\nname = Unlaunch (the official guide)\n"
        "url = https://dsi.cfw.guide/installing-unlaunch.html\nconsole = dsi\nnand = yes\nabout = Follow the guide.\n"
        "[tool]\nid = a\nname = A\nfile = a\nurl = https://example.com/\nsize = 9\nsha1 = "
        "0123456789012345678901234567890123456789\ninstall = /a.nds\n"
        "[link]\nid = pico\nname = Pico Loader\nurl = https://example.com/pico\ncard = DSpico\nfixes = Pico Loader\n"
        "[link]\nid = nourl\nname = N\n"
        "[link]\nid = plain\nname = P\nurl = http://example.com/\n";
    static dm_tools l;
    CHECK_EQ(dm_tools_parse(&l, text, sizeof(text) - 1), 3);
    CHECK_EQ(l.skipped, 2);
    CHECK_STR(l.first_error, "nourl: no url");
    const dm_tool *u = &l.t[0], *a = &l.t[1], *p = &l.t[2];
    CHECK_STR(u->url, "https://dsi.cfw.guide/installing-unlaunch.html");
    CHECK(u->writes_nand && !u->installer);
    CHECK_EQ(u->console, DM_TC_DSI);
    CHECK_STR(a->url, ""); // a tool has a file, never a page
    CHECK_STR(p->url, "https://example.com/pico");
    CHECK(!p->writes_nand);
    CHECK(dm_tool_fixes_line(p, "Pico Loader ARM9 missing (/_pico/picoLoader9.bin)"));
    CHECK(!dm_tool_fixes_line(u, "Pico Loader ARM9 missing (/_pico/picoLoader9.bin)"));

    // which console and card it is for
    char why[420];
    dm_tool_env dsi_sd = { true, false, true, true, "Nintendo DSi", "DSi SD card" };
    dm_tool_env n3ds = { true, true, true, true, "Nintendo 3DS/2DS family", "SD card" };
    dm_tool_env lite = { false, false, false, true, "Nintendo DS Lite", "R4i Gold" };
    dm_tool_env dspico = { false, false, false, false, "Nintendo DS Lite", "DSpico" };
    CHECK_EQ(dm_tool_check(u, &dsi_sd, why, sizeof(why)), DM_TOOL_OK);
    CHECK_EQ(dm_tool_check(u, &n3ds, why, sizeof(why)), DM_TOOL_NOT_ON_3DS);
    CHECK_EQ(dm_tool_check(u, &lite, why, sizeof(why)), DM_TOOL_WRONG_CONSOLE);
    CHECK_EQ(dm_tool_check(p, &dspico, why, sizeof(why)), DM_TOOL_OK); // needs no card to write to
    CHECK_EQ(dm_tool_check(p, &lite, why, sizeof(why)), DM_TOOL_NEEDS_CARD);
    CHECK_STR(why, "Pico Loader is for a DSpico only, and DS Medic is running from R4i Gold.");
    CHECK_EQ(dm_tool_check(p, &dsi_sd, why, sizeof(why)), DM_TOOL_NEEDS_CARD);
    CHECK_STR(why, "Pico Loader goes on a flashcart's microSD card (DSpico), not on the console's SD card.");

    // addresses
    CHECK(dm_tool_url_ok("https://github.com/DS-Homebrew/TWiLightMenu/releases/latest"));
    CHECK(!dm_tool_url_ok("http://example.com/"));
    CHECK(!dm_tool_url_ok("https://"));
    CHECK(!dm_tool_url_ok("https:///x"));
    CHECK(!dm_tool_url_ok("https://example.com/a b"));
    CHECK(!dm_tool_url_ok("https://example.com/\"x"));
    CHECK(!dm_tool_url_ok("javascript:alert(1)"));
    CHECK(!dm_tool_url_ok(""));
    char longurl[140];
    memset(longurl, 'a', sizeof(longurl));
    memcpy(longurl, "https://", 8);
    longurl[96] = 0;
    CHECK(!dm_tool_url_ok(longurl));
    longurl[95] = 0;
    CHECK(dm_tool_url_ok(longurl));
}

static void test_tools_download(void)
{
    static const char ok[] = "HTTP/1.1 200 OK\r\nContent-Length: 11\r\nContent-Type: application/octet-stream\r\n\r\n"
                             "hello world";
    uint8_t want[20], sha[20];
    dm_sha1("hello world", 11, want);
    // every split of the head and body gives the same result
    for (size_t step = 1; step <= sizeof(ok); step += 7)
    {
        sink s = { { 0 }, 0, false };
        static dm_dl d;
        dm_dl_init(&d, 11, sink_write, &s);
        CHECK(feed(&d, ok, sizeof(ok) - 1, step));
        CHECK(d.http.done);
        CHECK(dm_dl_finish(&d, sha));
        CHECK_EQ(d.http.status, 200);
        CHECK_EQ(d.http.body, 11);
        CHECK(s.n == 11 && !memcmp(s.buf, "hello world", 11));
        CHECK(!memcmp(sha, want, 20));
    }

    sink s = { { 0 }, 0, false };
    static dm_dl d;
    // cut off
    dm_dl_init(&d, 11, sink_write, &s);
    CHECK(feed(&d, ok, sizeof(ok) - 4, 5));
    CHECK(!dm_dl_finish(&d, sha));
    CHECK_STR(d.error, "The connection was cut off");
    // bigger than the list says
    s.n = 0;
    dm_dl_init(&d, 5, sink_write, &s);
    CHECK(!feed(&d, ok, sizeof(ok) - 1, 64));
    CHECK_STR(d.error, "The file is bigger than the list says");
    // ... also without a Content-Length
    static const char nolen[] = "HTTP/1.0 200 OK\r\n\r\nhello world";
    s.n = 0;
    dm_dl_init(&d, 5, sink_write, &s);
    CHECK(!feed(&d, nolen, sizeof(nolen) - 1, 3));
    CHECK_STR(d.error, "The file is bigger than the list says");
    // 404
    static const char nf[] = "HTTP/1.1 404 Not Found\r\nContent-Length: 9\r\n\r\nNot found";
    s.n = 0;
    dm_dl_init(&d, 100, sink_write, &s);
    CHECK(!feed(&d, nf, sizeof(nf) - 1, 10));
    CHECK_EQ(d.http.status, 404);
    CHECK_EQ(s.n, 0); // an error page never reaches the file
    CHECK(!dm_dl_finish(&d, sha));
    CHECK_STR(d.error, "The server does not have it (error 404)");
    // ... also when it has no body
    static const char nf0[] = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n";
    dm_dl_init(&d, 100, sink_write, &s);
    CHECK(feed(&d, nf0, sizeof(nf0) - 1, 10));
    CHECK(!dm_dl_finish(&d, sha));
    CHECK_STR(d.error, "The server does not have it (error 404)");
    static const char busy[] = "HTTP/1.1 429 Too Many Requests\r\nContent-Length: 0\r\n\r\n";
    dm_dl_init(&d, 100, sink_write, &s);
    CHECK(feed(&d, busy, sizeof(busy) - 1, 10));
    CHECK(!dm_dl_finish(&d, sha));
    CHECK(strstr(d.error, "Too many downloads") != NULL);
    // something on the way answers with a page of its own
    static const char page[] = "HTTP/1.1 403 Forbidden\r\nContent-Length: 15\r\n\r\nJust a moment..";
    dm_dl_init(&d, 100, sink_write, &s);
    CHECK(!feed(&d, page, sizeof(page) - 1, 10));
    CHECK(!dm_dl_finish(&d, sha));
    CHECK_STR(d.error, DM_HTTP_BLOCKED);
    static const char login[] = "HTTP/1.1 302 Found\r\nLocation: http://login.example/\r\nContent-Length: 2\r\n\r\nHi";
    dm_dl_init(&d, 100, sink_write, &s);
    CHECK(!feed(&d, login, sizeof(login) - 1, 10));
    CHECK(!dm_dl_finish(&d, sha));
    CHECK_STR(d.error, DM_HTTP_OTHER_PAGE);
    // an answer in chunks
    static const char ch[] = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nb\r\nhello world\r\n0\r\n\r\n";
    s.n = 0;
    dm_dl_init(&d, 11, sink_write, &s);
    CHECK(feed(&d, ch, sizeof(ch) - 1, 10));
    CHECK(dm_dl_finish(&d, sha));
    CHECK(s.n == 11 && !memcmp(sha, want, 20));
    s.n = 0;
    dm_dl_init(&d, 5, sink_write, &s);
    CHECK(!feed(&d, ch, sizeof(ch) - 1, 10));
    CHECK_STR(d.error, "The file is bigger than the list says");
    // nothing at all
    dm_dl_init(&d, 100, sink_write, &s);
    CHECK(!dm_dl_finish(&d, sha));
    CHECK_STR(d.error, "The server sent nothing");
    // the card refuses the data
    s.n = 0;
    s.fail = true;
    dm_dl_init(&d, 11, sink_write, &s);
    CHECK(!feed(&d, ok, sizeof(ok) - 1, 64));
    CHECK_STR(d.error, "Stopped");
}

// The example texts of the SHA-1 standard (FIPS 180), fed in pieces of every size.
static void test_sha1(void)
{
    static const struct
    {
        const char *text;
        int times;
        const char *sha1;
    } k[] = {
        { "", 1, "da39a3ee5e6b4b0d3255bfef95601890afd80709" },
        { "abc", 1, "a9993e364706816aba3e25717850c26c9cd0d89d" },
        { "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 1, "84983e441c3bd26ebaae4aa1f95129e5e54670f1" },
        { "0123456701234567012345670123456701234567012345670123456701234567", 10,
          "dea356a2cddd90c7a7ecedc5ebb563934f460452" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        static char text[700];
        size_t n = 0, one = strlen(k[i].text);
        for (int j = 0; j < k[i].times; j++, n += one)
            memcpy(text + n, k[i].text, one);
        for (size_t step = 1; step <= 130; step++)
        {
            dm_sha1_ctx c;
            dm_sha1_init(&c);
            for (size_t at = 0; at < n; at += step)
                dm_sha1_update(&c, text + at, DM_MIN(step, n - at));
            uint8_t h[20];
            dm_sha1_final(&c, h);
            char hex[41];
            for (int j = 0; j < 20; j++)
                snprintf(hex + j * 2, 3, "%02x", h[j]);
            if (step == 1 || strcmp(hex, k[i].sha1) != 0)
                CHECK_STR(hex, k[i].sha1);
        }
    }
}

const tt_case tools_tests[] = {
    TT_CASE(test_sha1),
    TT_CASE(test_tools_parse),
    TT_CASE(test_tools_paths),
    TT_CASE(test_tools_check),
    TT_CASE(test_tools_links),
    TT_CASE(test_tools_download),
    { NULL, NULL },
};
