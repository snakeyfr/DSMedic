// DS Medic - unit tests: the lines, summary and score of a result, and the report file.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "reportfile.h"
#include "tt.h"

// The one-line result of a check: a check that did not take place never says "Done".
static void test_section_summary(void)
{
    dm_section s;
    sec_init(&s, "nand", "NAND Health", 30);
    sec_skip(&s, "Cancelled");
    sec_unscored(&s);
    sec_finish(&s);
    CHECK_STR(s.summary, "Cancelled");
    CHECK_EQ(s.score, -1);
    CHECK(s.skipped);
    sec_free(&s);

    sec_init(&s, "speed", "Speed", 5);
    sec_skip(&s, "Not possible on this card");
    sec_note(&s, "why it is not possible");
    sec_unscored(&s);
    sec_finish(&s);
    CHECK_STR(s.summary, "Not possible on this card");
    CHECK(s.skipped);
    sec_free(&s);

    sec_init(&s, "sys", "System", 0); // only information
    sec_kv(&s, ST_NONE, "Region", "USA");
    sec_unscored(&s);
    sec_finish(&s);
    CHECK_STR(s.summary, "Done");
    CHECK(!s.skipped);
    sec_free(&s);

    sec_init(&s, "input", "Buttons", 10); // one part skipped, the rest has a result
    sec_skip(&s, "Lid switch not tested");
    sec_info(&s, "12 of 12 buttons");
    sec_unscored(&s);
    sec_finish(&s);
    CHECK_STR(s.summary, "Done");
    sec_free(&s);

    sec_init(&s, "sd", "SD", 20);
    sec_skip(&s, "File system check cancelled");
    sec_pass(&s, "Partition table OK");
    sec_finish(&s);
    CHECK_STR(s.summary, "100/100 EXCELLENT");
    sec_free(&s);

    // a longer reason than the field holds is cut, not written past its end
    sec_init(&s, "x", "X", 0);
    sec_skip(&s, "%s", "0123456789012345678901234567890123456789012345678901234567890123456789");
    sec_unscored(&s);
    sec_finish(&s);
    CHECK_EQ(strlen(s.summary), sizeof(s.summary) - 1);
    sec_free(&s);
}

// A test of several parts that the user stopped: a fault stays, a good part is no result.
static void test_section_stopped(void)
{
    dm_section s;
    sec_init(&s, "audio", "Audio", 4);
    sec_head(&s, "Speakers");
    sec_pass(&s, "Left speaker works");
    sec_stopped(&s, "Audio test stopped early");
    sec_finish(&s);
    CHECK_EQ(s.status, ST_INFO);
    CHECK_EQ(s.score, -1);
    CHECK_EQ(s.n_pass, 0);
    CHECK(s.skipped);
    CHECK_STR(s.summary, "Audio test stopped early");
    CHECK(tt_find(&s, "Left speaker works") < 0);

    sec_clear(&s); // run again: a result like any other
    sec_pass(&s, "Left speaker works");
    sec_finish(&s);
    CHECK_EQ(s.score, 100);
    CHECK(!s.skipped);

    sec_clear(&s);
    sec_fail(&s, 25, "Left speaker: no sound reported");
    sec_stopped(&s, "Audio test stopped early");
    sec_finish(&s);
    CHECK_EQ(s.status, ST_FAIL);
    CHECK_EQ(s.score, 69);
    CHECK(!s.skipped);
    CHECK_EQ(tt_find(&s, "Left speaker: no sound reported"), ST_FAIL);
    CHECK_EQ(tt_find(&s, "Audio test stopped early"), ST_SKIP);
    sec_free(&s);
}

static void test_section_set_kv(void)
{
    dm_section s;
    sec_init(&s, "a", "A", 0);
    sec_kv(&s, ST_NONE, "Serial", "TW1234567890");
    sec_kv(&s, ST_PASS, "Serial no.", "other");
    sec_text(&s, "Serial: not a value");
    sec_set_kv(&s, "Serial", "%s", "(hidden)");
    CHECK_STR(s.lines[0].text, "Serial: (hidden)");
    CHECK_EQ(s.lines[0].keylen, 6);
    CHECK_EQ(s.lines[0].kind, LN_KV);
    CHECK_STR(s.lines[1].text, "Serial no.: other");
    CHECK_EQ(s.lines[1].status, ST_PASS);
    CHECK_STR(s.lines[2].text, "Serial: not a value");
    sec_set_kv(&s, "Serial", "%s%d", "a much longer value than the first one was, ", 42);
    CHECK_STR(s.lines[0].text, "Serial: a much longer value than the first one was, 42");
    sec_set_kv(&s, "Region", "USA"); // not there: nothing is added
    CHECK_EQ(s.nlines, 3);
    CHECK(tt_find(&s, "Region") < 0);
    sec_free(&s);
}

static void test_report_file(void)
{
    dm_section a, b, c;
    sec_init(&a, "nand", "NAND Health", 30);
    sec_pass(&a, "Partition table matches the DSi layout");
    sec_kv(&a, ST_NONE, "Free", "120.5 MB");
    sec_bar(&a, ST_NONE, 40, "Used");
    sec_note(&a, "a note");
    sec_finish(&a);
    sec_init(&b, "rtc", "Clock", 10);
    sec_warn(&b, 10, "Clock is at its reset value (2000-01-01) and this line is deliberately long enough to wrap "
                     "around the 78 column limit of the report file");
    sec_finish(&b);
    sec_init(&c, "net", "Network", 10); // not run
    dm_section *secs[3] = { &a, &b, &c };
    int fails;
    CHECK_EQ(dm_overall_score(secs, 3, &fails), 98);
    char *buf = NULL;
    size_t len = 0;
    FILE *f = open_memstream(&buf, &len);
    dm_report_meta m = { .edition = "TWiLight Menu++ build", .console = "Nintendo DSi", .mode = "DSi mode",
                         .datetime = "2026-12-20 14:30", .privacy = true };
    CHECK(dm_report_write(f, &m, secs, 3));
    fclose(f);
    CHECK(strstr(buf, "DS Medic Diagnostic Report v" DM_VERSION_STR) != NULL);
    CHECK(strstr(buf, "OVERALL HEALTH: 98/100 - EXCELLENT") != NULL);
    CHECK(strstr(buf, "[PASS] Partition table matches") != NULL);
    CHECK(strstr(buf, "Free .............. 120.5 MB") != NULL);
    CHECK(strstr(buf, "[########............]  40% Used") != NULL);
    CHECK(strstr(buf, "Network ....................... not run") != NULL);
    CHECK(strstr(buf, "END OF DS MEDIC DIAGNOSTIC REPORT") != NULL);
    // no line longer than 78 characters
    int maxlen = 0, cur = 0;
    for (char *p = buf; *p; p++)
    {
        if (*p == '\n')
        {
            maxlen = DM_MAX(maxlen, cur);
            cur = 0;
        }
        else
            cur++;
    }
    CHECK(maxlen <= 78);
    free(buf);
    sec_free(&a);
    sec_free(&b);
    sec_free(&c);
}

const tt_case report_tests[] = {
    TT_CASE(test_section_summary), TT_CASE(test_section_stopped), TT_CASE(test_section_set_kv),
    TT_CASE(test_report_file), { NULL, NULL },
};
