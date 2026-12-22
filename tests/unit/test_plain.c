// DS Medic - results in plain words.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include "plain.h"

static void test_plain_words(void)
{
    CHECK_STR(dm_plain_name("storage", "Storage / SD Card"), "Memory card");
    CHECK_STR(dm_plain_name("nand", "NAND Health"), "Internal memory");
    CHECK_STR(dm_plain_name("power", NULL), "Battery");
    CHECK_STR(dm_plain_name("future", "Something New"), "Something New");
    CHECK_STR(dm_plain_name(NULL, NULL), "");
    CHECK_STR(dm_plain_word(ST_PASS), "Good");
    CHECK_STR(dm_plain_word(ST_INFO), "OK");
    CHECK_STR(dm_plain_word(ST_WARN), "Check this");
    CHECK_STR(dm_plain_word(ST_FAIL), "Problem");
    CHECK_STR(dm_plain_word(ST_SKIP), "Not run");

    char t[80];
    dm_plain_verdict("DSi", 0, 0, false, t, sizeof(t));
    CHECK_STR(t, "Your DSi is in great shape.");
    dm_plain_verdict("DS Lite", 0, 2, false, t, sizeof(t));
    CHECK_STR(t, "Your DS Lite works. 2 things could be better.");
    dm_plain_verdict("DSi", 1, 3, false, t, sizeof(t));
    CHECK_STR(t, "1 thing needs fixing. Repair Mode can help.");
    dm_plain_verdict("", 2, 0, false, t, sizeof(t));
    CHECK_STR(t, "2 things need fixing. Repair Mode can help.");
    // stopped by the user: nothing good about the console as a whole
    dm_plain_verdict("DSi", 0, 0, true, t, sizeof(t));
    CHECK_STR(t, "Stopped early. No problems found so far.");
    dm_plain_verdict("DSi", 0, 1, true, t, sizeof(t));
    CHECK_STR(t, "Stopped early. 1 thing could be better so far.");
    dm_plain_verdict("DSi", 1, 0, true, t, sizeof(t));
    CHECK_STR(t, "1 thing needs fixing. Repair Mode can help.");

    dm_plain_line("nds-bootstrap not found - DS games won't run", 40, t, sizeof(t));
    CHECK_STR(t, "nds-bootstrap not found");
    dm_plain_line("TWiLight main menu is damaged (bad header)", 40, t, sizeof(t));
    CHECK_STR(t, "TWiLight main menu is damaged");
    dm_plain_line("The battery holds much less charge than a new one would", 30, t, sizeof(t));
    CHECK_STR(t, "The battery holds much less..."); // 30 characters
    dm_plain_line("Short", 30, t, sizeof(t));
    CHECK_STR(t, "Short");
    dm_plain_line("Abcdefghijklmnopqrstuvwxyz", 10, t, sizeof(t));
    CHECK_STR(t, "Abcdefg...");
    dm_plain_line("(odd) line", 30, t, sizeof(t));
    CHECK_STR(t, "(odd) line");
    char small[6];
    dm_plain_line("A long line of text", 40, small, sizeof(small));
    CHECK_STR(small, "A lon");
}

static void test_search_url(void)
{
    char u[200];
    CHECK(dm_search_url("Nintendo DSi NAND: FAT copies differ", u, sizeof(u)) > 0);
    CHECK_STR(u, "https://duckduckgo.com/?q=Nintendo+DSi+NAND%3A+FAT+copies+differ");
    // IDs never go into the search
    dm_search_url("DSi serial TW1234567890 MAC 00:09:BF:12:34:56 Wi-Fi fails", u, sizeof(u));
    CHECK_STR(u, "https://duckduckgo.com/?q=DSi+serial+MAC+Wi-Fi+fails");
    dm_search_url("TWiLight main menu missing (/_nds/TWiLightMenu/main.srldr)", u, sizeof(u));
    CHECK_STR(u, "https://duckduckgo.com/?q=TWiLight+main+menu+missing+%28%2F_nds%2FTWiLightMenu%2Fmain.srldr%29");
    // cut at a word when it does not fit
    char s[40];
    size_t n = dm_search_url("Nintendo DSi battery drains fast", s, sizeof(s));
    CHECK_STR(s, "https://duckduckgo.com/?q=Nintendo+DSi");
    CHECK_EQ(n, strlen(s));
    CHECK_EQ(dm_search_url("", u, sizeof(u)), 0);
    CHECK_EQ(dm_search_url("123456789", u, sizeof(u)), 0);
    CHECK_EQ(dm_search_url("DSi", u, 20), 0);
}

const tt_case plain_tests[] = {
    TT_CASE(test_plain_words),
    TT_CASE(test_search_url),
    { NULL, NULL },
};
