// DS Medic - tests for the lines of the server's lists (textlist.h).
// SPDX-License-Identifier: MIT
#include "tt.h"

#include "textlist.h"

// All lines of a list in one text: "[block]" and "key=value", with | between them.
static const char *lines(const char *text, size_t len)
{
    static char out[2000];
    dm_textlist l;
    size_t n = 0;
    out[0] = 0;
    dm_textlist_open(&l, text, len);
    while (dm_textlist_next(&l))
        n += (size_t)snprintf(out + n, sizeof(out) - n, l.value ? "%s%s=%s" : "%s[%s]", n ? "|" : "", l.key, l.value);
    return out;
}

static void test_list_lines(void)
{
#define LINES(text) lines(text, strlen(text))
    CHECK_STR(LINES(""), "");
    CHECK_STR(LINES("\n\n \t \r\n; a comment\n# another\n"), "");
    CHECK_STR(LINES("[a]\nb = c\n[d]\ne=f"), "[a]|b=c|[d]|e=f");
    CHECK_STR(LINES("\xEF\xBB\xBF  [ Update ] \r\n\tVersion =  1.0 \r\n"), "[update]|version=1.0");
    CHECK_STR(LINES("[open\nkey = a = b\nno key here\n= no name\n"), "[open]|key=a = b|=no name");
    CHECK_STR(LINES("[a] b = c\n"), "[a]"); // what follows a block's name on its line says nothing
    CHECK_STR(LINES("x = \xC3\xA9\n"), "x=\xC3\xA9");
    CHECK_STR(lines("a = 1\0b = 2\n", 12), "a=1"); // a 0 ends the text
    CHECK_STR(lines("a = 1\nb = 2\n", 6), "a=1");  // so does its length
    // a line longer than the room for it is cut, and the next one is read as usual
    char big[1200];
    memset(big, 'x', sizeof(big));
    memcpy(big, "a = ", 4);
    memcpy(big + 1190, "\nb = 2\n", 8);
    const char *got = lines(big, 1197);
    CHECK(strlen(got) < 600);
    CHECK_STR(got + strlen(got) - 4, "|b=2");
}

static void test_list_values(void)
{
    char t[24];
    dm_textlist_line(t, sizeof(t), "Plain text");
    CHECK_STR(t, "Plain text");
    dm_textlist_line(t, sizeof(t), "One\\ntwo\tthree\x01\x7F.");
    CHECK_STR(t, "One two three."); // one line stays one line
    dm_textlist_line(t, sizeof(t), "\xE2\x80\x9CIt\xE2\x80\x99s\xE2\x80\x9D \xE2\x80\x93 \xC3\xA9\xF0\x9F\x98\x80\xE2\x80\xA6");
    CHECK_STR(t, "\"It's\" - ??...");
    dm_textlist_line(t, sizeof(t), "\xC3"); // half a letter
    CHECK_STR(t, "?");
    dm_textlist_line(t, sizeof(t), "\xE2\x80");
    CHECK_STR(t, "??");
    dm_textlist_line(t, sizeof(t), "a line that is longer than its room");
    CHECK_STR(t, "a line that is...");
    dm_textlist_line(t, sizeof(t), "alinewithoutanyspacesinitatall");
    CHECK_STR(t, "alinewithoutanyspace...");
    dm_textlist_line(t, sizeof(t), "exactly 23 characters.."); // fits: nothing is cut
    CHECK_STR(t, "exactly 23 characters..");
    char tiny[4];
    dm_textlist_line(tiny, sizeof(tiny), "word");
    CHECK_STR(tiny, "wor");

    bool full = false;
    t[0] = 0;
    dm_textlist_add(t, sizeof(t), "One", &full);
    dm_textlist_add(t, sizeof(t), "two \\n", &full);
    dm_textlist_add(t, sizeof(t), "", &full);
    dm_textlist_add(t, sizeof(t), "three", &full);
    CHECK_STR(t, "One two\nthree");
    CHECK(!full);
    dm_textlist_add(t, sizeof(t), "and some more", &full);
    CHECK_STR(t, "One two\nthree and...");
    CHECK(full);
    dm_textlist_add(t, sizeof(t), "x", &full); // nothing goes behind the "..."
    CHECK_STR(t, "One two\nthree and...");
}

const tt_case textlist_tests[] = {
    TT_CASE(test_list_lines),
    TT_CASE(test_list_values),
    { NULL, NULL },
};
