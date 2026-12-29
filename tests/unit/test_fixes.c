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
    CHECK_STR(f->text, "Tab here, ?,  ctrl");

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

// How DS Medic 1.5 and older ones, which get these tips from the server too, put a text into lines of cols letters.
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
                                       "wifi",  "network",  "setup",   "slots", "chips", "stress" }; // "extra" has one per test
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++)
    {
        const dm_fix *f = dm_fixes_find(&g_fx, ids[i], ST_WARN, "zzz unknown problem zzz");
        CHECK(f != NULL);
        if (!f)
            fprintf(stderr, "  no advice for %s\n", ids[i]);
    }

    // real result lines get the right tip, those of this version ...
    static const struct
    {
        const char *sec;
        dm_status st;
        const char *line, *title;
    } k[] = {
        { "storage", ST_FAIL, "The card is formatted as exFAT", "Format the card as FAT32" },
        { "storage", ST_FAIL, "The card is formatted as NTFS", "Format the card as FAT32" },
        { "storage", ST_FAIL, "GPT partition table: DS homebrew cannot read it", "Use an MBR partition table" },
        { "storage", ST_WARN, "The card was not safely removed (dirty flag)", "Check the card on a PC" },
        { "storage", ST_WARN, "The FAT copies differ in 3 sectors", "Check the card on a PC" },
        { "storage", ST_WARN, "The FSInfo sector is damaged (it only holds the free space)",
          "This loses no files" },
        { "storage", ST_WARN, "12 lost clusters in 2 chains", "Free the lost space on a PC" },
        { "storage", ST_FAIL, "2 cross-linked chains", "Repair the card on a PC" },
        { "storage", ST_FAIL, "1 file is shorter than its size", "Repair the card on a PC" },
        { "storage", ST_FAIL, "5 read errors while scanning", "Copy your files now" },
        { "storage", ST_WARN, "A computer noted read or write errors on this card", "Copy your files now" },
        { "storage", ST_FAIL, "The card does not respond (read error at sector 0)", "Copy your files now" },
        { "storage", ST_FAIL, "The file system goes past the end of the card", "The file system is too big" },
        { "storage", ST_WARN, "The file system is larger than its partition", "The file system is too big" },
        { "storage", ST_WARN, "FAT32 with only 40000 clusters", "Format the card again" },
        { "storage", ST_WARN, "The card is full (1.2 MB)", "Make room on the card" },
        { "storage", ST_WARN, "3 clusters marked bad", "Keep a copy of the card" },
        { "storage", ST_FAIL, "Fake card: it holds about 2.0 GB, not 32.0 GB", "Use another card" },
        { "speed", ST_FAIL, "The file read back is not the same (from byte 4096)", "Data changed on the card" },
        { "power", ST_WARN, "Battery: 1 of 4 bars", "Charge the console" },
        { "power", ST_WARN, "Battery: nearly empty", "Charge the console" },
        { "power", ST_WARN, "It lasts shorter than Nintendo says for a new one", "The battery may be worn" },
        { "power", ST_WARN, "The power chip says that both backlights are off", "Turn the backlight on" },
        { "clock", ST_WARN, "The clock's power was too low for a while (BLD flag)", "Charge the console" },
        { "clock", ST_WARN, "The clock was reset (it shows 2000-01-01)", "Set the date and time" },
        { "clock", ST_WARN, "The clock is set to 2019, before this DS Medic was made", "Set the date and time" },
        { "clock", ST_FAIL, "The clock stands still", "The clock has a fault" },
        { "clock", ST_WARN, "The clock runs at the wrong speed (3 s in 2000 ms)", "The clock has a fault" },
        { "firmware", ST_WARN, "'Settings lost' flag is set (prompt at boot)", "Save your settings again" },
        { "firmware", ST_WARN, "One settings copy is damaged", "Write the settings anew" },
        { "firmware", ST_FAIL, "Both user settings copies are corrupt", "Write the settings anew" },
        { "firmware", ST_WARN, "Stored touch calibration: it leaves part of the screen out of reach",
          "Recalibrate the touch screen" },
        { "firmware", ST_WARN, "Wi-Fi config checksum mismatch (1234 vs 5678)", "Damaged Wi-Fi calibration" },
        { "firmware", ST_WARN, "No Wi-Fi channels enabled in firmware", "Damaged Wi-Fi calibration" },
        { "firmware", ST_WARN, "Connection slot 2 checksum mismatch", "Set up the Wi-Fi again" },
        { "firmware", ST_FAIL, "Could not read the firmware flash", "Do not write to it yet" },
        { "touch", ST_WARN, "A touch landed 14 px away from its target", "Recalibrate the touch screen" },
        { "touch", ST_WARN, "The touch was lost 2 times while held", "Clean the edges of the screen" },
        { "touch", ST_WARN, "3 squares do not answer, but those around do", "Clean the edges of the screen" },
        { "input", ST_WARN, "Opposite sides were on together (2 left+right, 0 up+down)",
          "Clean around the buttons" },
        { "input", ST_FAIL, "Closing the lid was not detected", "Look for magnets" },
        { "wifi", ST_WARN, "No access points found", "No network found" },
        { "wifi", ST_FAIL, "The Wi-Fi hardware did not start", "Turn the console off and on again" },
        { "network", ST_FAIL, "The Wi-Fi hardware did not start", "Turn the console off and on again" },
        { "network", ST_WARN, "Internet: LOCAL ONLY (router has no internet?)", "The internet did not answer" },
        { "network", ST_FAIL, "No IP address (DHCP failed)", "No address from the router" },
        { "network", ST_FAIL, "Could not connect to an access point", "Could not join the network" },
        { "network", ST_WARN, "A login page intercepts web traffic (captive portal)", "A login page is in the way" },
        { "setup", ST_WARN, "nds-bootstrap not found - DS games won't run", "Install nds-bootstrap" },
        { "setup", ST_FAIL, "/_pico folder missing", "Install Pico Launcher again" },
        { "setup", ST_WARN, "biosnds7.rom has wrong size (512)", "Dump the BIOS files again" },
        { "setup", ST_FAIL, "No card driver in DS Medic", "Give DS Medic the card's driver" },
        { "setup", ST_WARN, "Reports and repairs: not possible on this card", "Give DS Medic the card's driver" },
        { "setup", ST_WARN, "No NAND backup found on the card", "Make a NAND backup" },
        { "setup", ST_WARN, "NAND backup not complete: nand.bin", "Make a new NAND backup" },
        { "nand", ST_WARN, "2 clusters marked bad", "Make a NAND backup" },
        { "nand", ST_FAIL, "Missing: /sys/HWINFO_N.dat", "Get help before changing anything" },
        { "nand", ST_FAIL, "Damaged: /sys/cert.sys", "Get help before changing anything" },
        { "nand", ST_FAIL, "DSi Camera title not found", "Get help before changing anything" },
        { "nand", ST_FAIL, "System Settings (E): content missing", "Get help before changing anything" },
        { "nand", ST_FAIL, "System Menu (E): TMD damaged", "Get help before changing anything" },
        { "nand", ST_FAIL, "The NAND (eMMC) could not be opened", "Get help before changing anything" },
        // Unlaunch and homebrew titles; the first two are lines of versions up to 1.3.2
        { "nand", ST_FAIL, "System Menu (A): TMD damaged", "This is Unlaunch, not damage" },
        { "nand", ST_WARN, "DSiWare MEDC: TMD damaged", "Did you install this title yourself?" },
        { "nand", ST_FAIL, "System Menu (E): TMD changed for Unlaunch, which is gone", "Get help before changing anything" },
        { "nand", ST_FAIL, "This System Menu does not start next to a backup launcher", "Update the System Menu" },
        { "nand", ST_WARN, "2 homebrew titles, but no Unlaunch", "These titles need Unlaunch" },
        { "nand", ST_WARN, "Unlaunch's file is not write-protected", "Protect Unlaunch's file" },
        { "nand", ST_WARN, "Blank/erased: /shared1/TWLCFG1.dat", "Open System Settings once" },
        { "nand", ST_FAIL, "Damaged: /sys/TWLFontTable.dat", "The font file is damaged" },
        { "nand", ST_WARN, "System Settings (E): ticket missing", "Install the title again" },
        { "nand", ST_WARN, "System Settings is not installed", "System Settings is missing" },
        { "nand", ST_FAIL, "System Settings (E): SHA-1 mismatch", "Keep a NAND backup" },
        { "slots", ST_WARN, "Game card test: 3 of 64 reads were wrong", "Look at the card's contacts" },
        { "audio", ST_WARN, "The microphone hardly responded to sound (2 dB)", "Test it in System Settings" },
        { "audio", ST_FAIL, "Left: no sound reported", "Check volume and headphones" },
        { "camera", ST_WARN, "The picture is completely black", "Take a photo with the DSi Camera" },
        { "display", ST_FAIL, "Lines, colour or flicker fault reported", "Part of the screen is damaged" },
        { "display", ST_WARN, "Stains or uneven backlight reported", "Brightness and blotches" },
        { "display", ST_WARN, "Stuck or dark dots reported", "Dots on the screen" },
        { "drift", ST_WARN, "The clock loses about 20 s a day", "Set the clock, then time it again" },
        { "drift", ST_FAIL, "The clock stopped: its seconds did not change", "Set the clock, then time it again" },
        { "loop", ST_WARN, "No tone reached the microphone", "Listen in the Audio test" },
        { "loop", ST_WARN, "Only the left speaker reached the microphone", "Listen in the Audio test" },
        { "hinge", ST_FAIL, "A screen flickered while the lid moved", "It may be the hinge cable" },
        { "chips", ST_WARN, "Divisions: 694 of 695 right", "Run it once more" },
        { "stress", ST_FAIL, "Memory: 12 times, 1 error", "Run that test by itself" },

        // ... and those of versions up to 1.3.2, which download the same list
        { "storage", ST_WARN, "Cluster size 16 KB - 32 KB recommended", "32 KB clusters are recommended" },
        { "storage", ST_FAIL, "Card is formatted as exFAT", "Format the card as FAT32" },
        { "storage", ST_FAIL, "5 unreadable sectors, first at 1234", "Copy your files now" },
        { "storage", ST_FAIL, "Partition extends past the end of the card", "The file system is too big" },
        { "storage", ST_WARN, "Partition not aligned (sector 63) - slower writes", "No need to change it" },
        { "storage", ST_WARN, "File system is FAT16 (FAT32 recommended)", "FAT16 is right for small cards" },
        { "storage", ST_WARN, "Low space: 1.2 GB free of 32 GB (4%)", "Make room on the card" },
        { "speed", ST_WARN, "3 unusually slow areas (worn flash?)", "Keep a copy of the card" },
        { "speed", ST_FAIL, "DATA CORRUPTION at byte 4096", "Data changed on the card" },
        { "speed", ST_WARN, "Read speed is low", "Test the card on a PC" },
        { "power", ST_WARN, "Battery is wearing out (~60% of new)", "Measure how long it lasts" },
        { "power", ST_WARN, "Battery level: LOW (power LED red)", "Charge the console" },
        { "power", ST_WARN, "Battery health: Worn (55)", "Measure how long it lasts" },
        { "power", ST_WARN, "Drops a bar under load, back at rest", "Measure how long it lasts" },
        { "clock", ST_WARN, "Low-voltage flag set (BLD): the clock's power was low", "Charge the console" },
        { "clock", ST_WARN, "Clock is at its reset value (2000-01-01)", "Set the date and time" },
        { "clock", ST_FAIL, "RTC is not counting (stopped clock)", "The clock has a fault" },
        { "firmware", ST_WARN, "Calibration looks unusual: x", "Recalibrate the touch screen" },
        { "touch", ST_WARN, "Stored calibration unusual: x", "Recalibrate the touch screen" },
        { "touch", ST_WARN, "Touch is a little off (up to 6 px)", "Recalibrate the touch screen" },
        { "touch", ST_WARN, "3 cells never registered (dead zone?)", "Clean the edges of the screen" },
        { "touch", ST_FAIL, "Raw readings run backwards (wiring fault?)", "Recalibrate the touch screen" },
        { "input", ST_WARN, "Opposite directions registered together (2 left+right, 0 up+down)",
          "Clean around the buttons" },
        { "wifi", ST_WARN, "No open/WEP networks: DS mode can't join WPA", "Joining Wi-Fi in DS mode" },
        { "wifi", ST_WARN, "All networks are weak (antenna problem?)", "Move closer to the router" },
        { "setup", ST_WARN, "No NAND backup found in the SD root", "Make a NAND backup" },
        { "nand", ST_FAIL, "Blank/erased: /shared1/TWLCFG1.dat", "Open System Settings once" },
        { "audio", ST_FAIL, "No sound picked up", "Test it in System Settings" },
        { "extra", ST_FAIL, "Memory errors under load", "Run the Memory Test" },
    };
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); i++)
    {
        const char *got = find_title(k[i].sec, k[i].st, k[i].line);
        CHECK_STR(got, k[i].title);
    }
    CHECK_STR(find_title("storage", ST_PASS, "The file system is FAT32"), "(none)");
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
