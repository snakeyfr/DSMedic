// DS Medic - fixes list tests: parser, matching, and the list built into the
// app (it must match tools/fixes.txt and fit the Repair Mode screen).
// SPDX-License-Identifier: MIT
#include "tt.h"

#include <stdlib.h>

#include "fixes.h"

static dm_fixes g_fx;

static int parse(const char *text)
{
    memset(&g_fx, 0, sizeof(g_fx));
    return dm_fixes_parse(&g_fx, text, strlen(text));
}

static const char *find_title(const char *sec, dm_status st, const char *line)
{
    const dm_fix *f = dm_fixes_find(&g_fx, sec, st, line);
    return f ? f->title : "(none)";
}

static void test_fixes_parse(void)
{
    const char *list = "\xEF\xBB\xBF; a comment\r\n"
                       "# another\r\n"
                       "[fixes]\r\n"
                       "updated = 2027-01-02\r\n"
                       "name = ignored\r\n"
                       "\r\n"
                       "[fix]\r\n"
                       "section = Storage\r\n"
                       "status = warn, FAIL\r\n"
                       "contains = exFAT | NTFS\r\n"
                       "title =   Reformat   \r\n"
                       "text = First part,\r\n"
                       "text =   second part.\\n\r\n"
                       "text = New line \xE2\x80\x9Cquoted\xE2\x80\x9D \xE2\x80\x93 it\xE2\x80\x99s \xE2\x80\xA6\r\n"
                       "colour = pink\r\n"
                       "[other]\r\n"
                       "title = not a fix\r\n"
                       "text = skipped\r\n"
                       "[fix]\r\n"
                       "text = no title, skipped\r\n"
                       "[fix]\r\n"
                       "title = Defaults\r\n"
                       "text = Tab\there, \xC3\xA9, \x01 ctrl";
    CHECK_EQ(parse(list), 2);
    CHECK_EQ(g_fx.n, 2);
    CHECK_STR(g_fx.updated, "2027-01-02");
    const dm_fix *f = &g_fx.f[0];
    CHECK_STR(f->section, "storage");
    CHECK_EQ(f->status_mask, (1 << ST_WARN) | (1 << ST_FAIL));
    CHECK_STR(f->contains, "exFAT | NTFS");
    CHECK_STR(f->title, "Reformat");
    CHECK_STR(f->text, "First part, second part.\nNew line \"quoted\" - it's ...");
    f = &g_fx.f[1];
    CHECK_STR(f->section, "*");
    CHECK_EQ(f->status_mask, (1 << ST_WARN) | (1 << ST_FAIL));
    CHECK_STR(f->contains, "");
    CHECK_STR(f->text, "Tab here, ?,   ctrl");

    // a second list adds to the first; the first list's date stays
    const char *more = "[fixes]\nupdated = 1999\n[fix]\ntitle = B\ntext = b\n";
    CHECK_EQ(dm_fixes_parse(&g_fx, more, strlen(more)), 1);
    CHECK_EQ(g_fx.n, 3);
    CHECK_STR(g_fx.updated, "2027-01-02");
    CHECK_STR(g_fx.f[2].title, "B");

    // status words
    CHECK_EQ(parse("[fix]\nstatus = any\ntitle = t\ntext = x"), 1);
    CHECK_EQ(g_fx.f[0].status_mask, 0x1E);
    CHECK_EQ(parse("[fix]\nstatus = PASS|info\ntitle = t\ntext = x"), 1);
    CHECK_EQ(g_fx.f[0].status_mask, (1 << ST_PASS) | (1 << ST_INFO));
    CHECK_EQ(parse("[fix]\nstatus = nonsense\ntitle = t\ntext = x"), 1);
    CHECK_EQ(g_fx.f[0].status_mask, (1 << ST_WARN) | (1 << ST_FAIL));
    CHECK_EQ(parse("[fix]\nsection = any\ntitle = t\ntext = x"), 1);
    CHECK_STR(g_fx.f[0].section, "*");
    // no date without fixes
    CHECK_EQ(parse("[fixes]\nupdated = 2027\n"), 0);
    CHECK_STR(g_fx.updated, "");
}

static void test_fixes_not_a_list(void)
{
    CHECK_EQ(parse(""), 0);
    CHECK_EQ(parse("<html><body><h1>404 Not Found</h1></body></html>"), 0);
    CHECK_EQ(parse("title = x\ntext = y\n"), 0);   // outside a [fix] block
    CHECK_EQ(parse("[fix]\ntitle = only a title"), 0);
    CHECK_EQ(parse("[fix"), 0);
    CHECK_EQ(parse("[fix]\n=\n= x\ntitle\ntext"), 0);
    // stops at a NUL even if len is longer
    memset(&g_fx, 0, sizeof(g_fx));
    CHECK_EQ(dm_fixes_parse(&g_fx, "[fix]\ntitle = a\0text = b\n", 24), 0);
    CHECK_EQ(dm_fixes_parse(NULL, "x", 1), 0);
    CHECK_EQ(dm_fixes_parse(&g_fx, NULL, 1), 0);
    CHECK(dm_fixes_find(NULL, "nand", ST_FAIL, "x") == NULL);
}

static void test_fixes_clip(void)
{
    char buf[3000];
    char longw[700];
    memset(longw, 'w', sizeof(longw) - 1);
    longw[sizeof(longw) - 1] = 0;
    snprintf(buf, sizeof(buf),
             "[fix]\ntitle = A very long title that goes on and on and on and on\n"
             "text = %s\n[fix]\ntitle = Words\n", longw);
    size_t n = strlen(buf);
    for (int i = 0; i < 60; i++)
        n += (size_t)snprintf(buf + n, sizeof(buf) - n, "text = word%02d and more words here\n", i);
    CHECK_EQ(parse(buf), 2);
    const dm_fix *f = &g_fx.f[0];
    CHECK(strlen(f->title) <= DM_FIX_TITLE - 1);
    CHECK(strcmp(f->title + strlen(f->title) - 3, "...") == 0);
    CHECK(strlen(f->text) <= DM_FIX_TEXT - 1);
    CHECK(strcmp(f->text + strlen(f->text) - 3, "...") == 0);
    f = &g_fx.f[1];
    size_t tl = strlen(f->text);
    CHECK(tl <= DM_FIX_TEXT - 1 && tl > DM_FIX_TEXT / 2);
    CHECK(strcmp(f->text + tl - 3, "...") == 0);
    CHECK(f->text[tl - 4] != ' '); // cut at a word break, no space before "..."

    // a full list: later fixes are dropped
    char *big = malloc(DM_FIX_MAX * 40 + 100);
    size_t w = 0;
    for (int i = 0; i < DM_FIX_MAX + 5; i++)
        w += (size_t)sprintf(big + w, "[fix]\ntitle = t%d\ntext = x\n", i);
    memset(&g_fx, 0, sizeof(g_fx));
    CHECK_EQ(dm_fixes_parse(&g_fx, big, w), DM_FIX_MAX);
    CHECK_EQ(g_fx.n, DM_FIX_MAX);
    CHECK_EQ(dm_fixes_parse(&g_fx, big, w), 0);
    free(big);
}

static void test_fixes_find(void)
{
    const char *list = "[fix]\nsection = *\ntitle = any check\ntext = x\n"
                       "[fix]\nsection = storage\ntitle = storage generic\ntext = x\n"
                       "[fix]\nsection = *\ncontains = slow\ntitle = any slow\ntext = x\n"
                       "[fix]\nsection = storage\ncontains = Cluster size | small CLUSTER\ntitle = clusters\ntext = x\n"
                       "[fix]\nsection = storage\ncontains = cluster\ntitle = clusters 2\ntext = x\n"
                       "[fix]\nsection = storage\nstatus = PASS\ncontains = FAT32\ntitle = pass only\ntext = x\n"
                       "[fix]\nsection = power\nstatus = FAIL\ntitle = power fail\ntext = x\n";
    CHECK_EQ(parse(list), 7);
    CHECK_STR(find_title("storage", ST_WARN, "Cluster size 16 KB - 32 KB recommended"), "clusters");
    CHECK_STR(find_title("storage", ST_WARN, "SMALL cluster size 4 KB (slow)"), "clusters");
    CHECK_STR(find_title("storage", ST_WARN, "12 clusters marked bad"), "clusters 2");
    CHECK_STR(find_title("storage", ST_WARN, "Something else"), "storage generic");
    CHECK_STR(find_title("speed", ST_WARN, "3 unusually slow areas"), "any slow");
    CHECK_STR(find_title("speed", ST_WARN, "Write speed"), "any check");
    CHECK_STR(find_title("storage", ST_PASS, "File system is FAT32"), "pass only");
    CHECK_STR(find_title("storage", ST_PASS, "Other"), "(none)");
    CHECK_STR(find_title("storage", ST_INFO, "FAT32"), "(none)");
    CHECK_STR(find_title("power", ST_FAIL, "x"), "power fail");
    CHECK_STR(find_title("power", ST_WARN, "x"), "any check");
    CHECK_STR(find_title(NULL, ST_WARN, NULL), "any check");
    CHECK(dm_fixes_find(&g_fx, "storage", ST_NONE, "x") == NULL);
    CHECK(dm_fixes_find(&g_fx, "storage", (dm_status)9, "x") == NULL);
    // "|" alone or empty alternatives match nothing
    CHECK_EQ(parse("[fix]\ncontains = | \ntitle = t\ntext = x"), 1);
    CHECK_STR(find_title("nand", ST_FAIL, "anything"), "(none)");
}

// The DS wrap (src/app/ui/ui.c wrap_lines): lines needed for text at cols columns.
static int ds_lines(const char *s, int cols)
{
    int n = 0;
    while (*s)
    {
        const char *nl = strchr(s, '\n');
        int len = nl ? (int)(nl - s) : (int)strlen(s);
        n++;
        if (len <= cols)
        {
            s += len;
            if (*s == '\n')
                s++;
            continue;
        }
        int cut = cols;
        while (cut > 0 && s[cut] != ' ')
            cut--;
        if (cut <= cols / 3)
            cut = cols;
        s += cut;
        while (*s == ' ')
            s++;
    }
    return n;
}

static void test_fixes_builtin(void)
{
    // as many fixes as [fix] blocks, none clipped, all fit the screen
    int blocks = 0;
    for (const char *p = dm_fixes_builtin; (p = strstr(p, "\n[fix]")) != NULL; p++)
        blocks++;
    CHECK(blocks >= 40);
    CHECK_EQ(dm_fixes_builtin_len, strlen(dm_fixes_builtin));
    memset(&g_fx, 0, sizeof(g_fx));
    CHECK_EQ(dm_fixes_parse(&g_fx, dm_fixes_builtin, dm_fixes_builtin_len), blocks);
    CHECK(g_fx.updated[0] != 0);
    int bad = 0;
    for (int i = 0; i < g_fx.n; i++)
    {
        const dm_fix *f = &g_fx.f[i];
        size_t tl = strlen(f->text);
        bool ok = strlen(f->title) <= 36 && tl < DM_FIX_TEXT - 1 && ds_lines(f->text, 40) <= 9 &&
                  (tl < 3 || strcmp(f->text + tl - 3, "...") != 0);
        if (!ok && bad++ < 5)
            fprintf(stderr, "  built-in fix \"%s\" does not fit\n", f->title);
    }
    CHECK_EQ(bad, 0);

    // every check has advice for any warning
    static const char *const ids[] = { "nand",  "firmware", "storage", "speed", "power",   "clock",
                                       "memory", "touch",   "input",   "display", "audio", "camera",
                                       "wifi",  "network",  "setup",   "slots" };
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++)
    {
        const dm_fix *f = dm_fixes_find(&g_fx, ids[i], ST_WARN, "zzz unknown problem zzz");
        CHECK(f != NULL);
        if (!f)
            fprintf(stderr, "  no advice for %s\n", ids[i]);
    }

    // real result lines get the right tip
    static const struct
    {
        const char *sec;
        dm_status st;
        const char *line, *title;
    } k[] = {
        { "storage", ST_WARN, "Cluster size 16 KB - 32 KB recommended", "Use 32 KB clusters" },
        { "storage", ST_FAIL, "Card is formatted as exFAT", "Reformat the card as FAT32" },
        { "storage", ST_FAIL, "Card is formatted as NTFS (unsupported)", "Reformat the card as FAT32" },
        { "storage", ST_WARN, "Card was not safely removed (dirty flag)", "Eject the card safely" },
        { "storage", ST_WARN, "FAT copies differ in 3 sectors", "Sync the file system copies" },
        { "storage", ST_WARN, "12 lost clusters in 2 chains", "Free the lost space" },
        { "storage", ST_FAIL, "2 cross-linked chains", "Repair the file system on a PC" },
        { "storage", ST_FAIL, "5 unreadable sectors, first at 1234", "Back up this card now" },
        { "storage", ST_FAIL, "Partition extends past the end of the card", "Partition bigger than the card" },
        { "storage", ST_WARN, "Partition not aligned (sector 63) - slower writes", "Align the partition" },
        { "storage", ST_WARN, "File system is FAT16 (FAT32 recommended)", "Use FAT32" },
        { "storage", ST_WARN, "Low space: 1.2 GB free of 32 GB (4%)", "Free up space" },
        { "speed", ST_WARN, "3 unusually slow areas (worn flash?)", "The card is wearing out" },
        { "speed", ST_FAIL, "DATA CORRUPTION at byte 4096", "Data changed on the card" },
        { "speed", ST_WARN, "Read speed is low", "Use a faster card" },
        { "power", ST_WARN, "Battery is wearing out (~60% of new)", "Replace the battery" },
        { "power", ST_WARN, "Battery level: LOW (power LED red)", "Charge the console" },
        { "clock", ST_WARN, "Low-voltage flag set (BLD): the clock's power was low", "Charge the console" },
        { "clock", ST_WARN, "Clock is at its reset value (2000-01-01)", "Set the date and time" },
        { "clock", ST_FAIL, "RTC is not counting (stopped clock)", "Clock hardware fault" },
        { "firmware", ST_WARN, "'Settings lost' flag is set (prompt at boot)", "Save your settings again" },
        { "firmware", ST_WARN, "One settings copy is damaged", "Rewrite the user settings" },
        { "firmware", ST_WARN, "Calibration looks unusual: x", "Recalibrate the touch screen" },
        { "firmware", ST_FAIL, "Both user settings copies are corrupt", "Rewrite the user settings" },
        { "firmware", ST_WARN, "Wi-Fi config checksum mismatch (1234 vs 5678)", "Damaged Wi-Fi calibration" },
        { "firmware", ST_WARN, "No Wi-Fi channels enabled in firmware", "Damaged Wi-Fi calibration" },
        { "firmware", ST_WARN, "Connection slot 2 checksum mismatch", "Set up the Wi-Fi again" },
        { "firmware", ST_FAIL, "Could not read the firmware flash", "Firmware damage" },
        { "touch", ST_WARN, "Stored calibration unusual: x", "Recalibrate the touch screen" },
        { "touch", ST_WARN, "Touch is a little off (up to 6 px)", "Recalibrate the touch screen" },
        { "touch", ST_WARN, "3 cells never registered (dead zone?)", "The touch panel is worn" },
        { "input", ST_WARN, "Opposite directions registered together (2 left+right, 0 up+down)",
          "Clean the D-pad" },
        { "input", ST_FAIL, "Closing the lid was not detected", "Lid sensor" },
        { "wifi", ST_WARN, "No open/WEP networks: DS mode can't join WPA", "Joining Wi-Fi in DS mode" },
        { "wifi", ST_WARN, "All networks are weak (antenna problem?)", "Weak Wi-Fi signal" },
        { "network", ST_WARN, "Internet: LOCAL ONLY (router has no internet?)", "The router has no internet" },
        { "network", ST_FAIL, "No IP address (DHCP failed)", "No address from the router" },
        { "network", ST_WARN, "A login page intercepts web traffic (captive portal)",
          "A login page blocks the internet" },
        { "setup", ST_FAIL, "nds-bootstrap not found - DS games won't run", "Install nds-bootstrap" },
        { "setup", ST_FAIL, "/_pico folder missing", "Reinstall Pico Launcher" },
        { "setup", ST_WARN, "No NAND backup found in the SD root", "Make a NAND backup" },
        { "nand", ST_WARN, "Only 1.5 MB free on the system partition", "Free some system memory" },
        { "nand", ST_FAIL, "Missing: /sys/HWINFO_N.dat", "Get help before changing anything" },
        { "nand", ST_FAIL, "Damaged: /sys/cert.sys", "Get help before changing anything" },
        { "nand", ST_FAIL, "DSi Camera title not found", "Get help before changing anything" },
        { "nand", ST_FAIL, "System Settings (E): content missing", "Get help before changing anything" },
        { "nand", ST_FAIL, "System Menu (E): TMD damaged", "Get help before changing anything" },
        { "nand", ST_FAIL, "The NAND (eMMC) could not be opened", "Get help before changing anything" },
        { "nand", ST_WARN, "Blank/erased: /shared1/TWLCFG1.dat", "Open System Settings once" },
        { "nand", ST_FAIL, "Blank/erased: /shared1/TWLCFG1.dat", "Open System Settings once" }, // DS Medic 1.3.2
        { "nand", ST_FAIL, "Damaged: /sys/TWLFontTable.dat", "The font file is damaged" },
        { "nand", ST_WARN, "System Settings (E): ticket missing", "Install the title again" },
        { "nand", ST_WARN, "System Settings is not installed", "System Settings is missing" },
        { "nand", ST_FAIL, "System Settings (E): SHA-1 mismatch", "NAND problems" },
        { "audio", ST_FAIL, "No sound picked up", "Microphone problems" },
        { "audio", ST_FAIL, "Left: no sound reported", "Speaker problems" },
        { "camera", ST_WARN, "The picture is completely black", "Camera problems" },
        { "display", ST_WARN, "Stains or uneven backlight reported", "Backlight problems" },
    };
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); i++)
    {
        const char *got = find_title(k[i].sec, k[i].st, k[i].line);
        CHECK_STR(got, k[i].title);
    }
    CHECK_STR(find_title("storage", ST_PASS, "File system is FAT32"), "(none)");
    CHECK_STR(find_title("nand", ST_INFO, "eMMC size"), "(none)");
}

static void test_fixes_in_sync(void)
{
    // the copy built into the app is tools/fixes.txt (run make fixes after editing it)
    FILE *f = fopen("tools/fixes.txt", "rb");
    if (!f)
    {
        fprintf(stderr, "  (tools/fixes.txt not found from here: sync check skipped)\n");
        return;
    }
    static char buf[64 * 1024];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    CHECK_EQ(n, dm_fixes_builtin_len);
    CHECK(n == dm_fixes_builtin_len && memcmp(buf, dm_fixes_builtin, n) == 0);
}

const tt_case fixes_tests[] = {
    TT_CASE(test_fixes_parse),   TT_CASE(test_fixes_not_a_list), TT_CASE(test_fixes_clip),
    TT_CASE(test_fixes_find),    TT_CASE(test_fixes_builtin),    TT_CASE(test_fixes_in_sync),
    { NULL, NULL },
};
