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
    static const struct
    {
        dm_counts c;
        bool stopped;
        const char *words;
    } k[] = {
        { { 9, 0, 0 }, false, "Nothing wrong was found" },
        { { 9, 1, 0 }, false, "1 thing to check" },
        { { 9, 2, 0 }, false, "2 things to check" },
        { { 9, 0, 1 }, false, "1 problem" },
        { { 9, 0, 2 }, false, "2 problems" },
        { { 9, 3, 1 }, false, "1 problem, 3 things to check" },
        // the user stopped the check: that is all it can say
        { { 2, 0, 0 }, true, "Stopped early. So far: Nothing wrong was found" },
        { { 2, 1, 0 }, true, "Stopped early. So far: 1 thing to check" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        dm_plain_result(&k[i].c, k[i].stopped, t, sizeof(t));
        CHECK_STR(t, k[i].words);
    }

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
