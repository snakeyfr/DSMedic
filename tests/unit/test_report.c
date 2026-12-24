// DS Medic - unit tests: the lines and the summary of a result, and the report file.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "reportfile.h"
#include "tt.h"

// The one-line result of a check: a check that did not take place never says "Done".
static void test_section_summary(void)
{
    dm_section s;
    sec_init(&s, "nand", "NAND Health");
    sec_skip(&s, "Cancelled");
    sec_finish(&s);
    CHECK_STR(s.summary, "Cancelled");
    CHECK_EQ(s.status, ST_INFO);
    CHECK(s.skipped);
    sec_free(&s);

    sec_init(&s, "speed", "Speed");
    sec_skip(&s, "Not possible on this card");
    sec_note(&s, "why it is not possible");
    sec_finish(&s);
    CHECK_STR(s.summary, "Not possible on this card");
    CHECK(s.skipped);
    sec_free(&s);

    sec_init(&s, "sys", "System"); // only information
    sec_kv(&s, ST_NONE, "Region", "USA");
    sec_finish(&s);
    CHECK_STR(s.summary, "Done");
    CHECK(!s.skipped);
    sec_free(&s);

    sec_init(&s, "input", "Buttons"); // one part skipped, the rest has a result
    sec_skip(&s, "Lid sensor not tested");
    sec_info(&s, "12 of 12 buttons");
    sec_finish(&s);
    CHECK_STR(s.summary, "Done");
    sec_free(&s);

    sec_init(&s, "sd", "SD");
    sec_skip(&s, "File system check cancelled");
    sec_pass(&s, "Partition table OK");
    sec_finish(&s);
    CHECK_STR(s.summary, "Nothing wrong was found");
    sec_free(&s);

    // what was found wrong, in numbers; the worst line gives the status
    static const struct
    {
        int fails, warns;
        dm_status st;
        const char *summary;
    } k[] = {
        { 1, 0, ST_FAIL, "1 problem" },
        { 3, 0, ST_FAIL, "3 problems" },
        { 0, 1, ST_WARN, "1 warning" },
        { 0, 2, ST_WARN, "2 warnings" },
        { 1, 2, ST_FAIL, "1 problem, 2 warnings" },
        { 2, 1, ST_FAIL, "2 problems, 1 warning" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        sec_init(&s, "k", "K");
        sec_pass(&s, "One thing is fine");
        for (int n = 0; n < k[i].fails; n++)
            sec_fail(&s, "Broken");
        for (int n = 0; n < k[i].warns; n++)
            sec_warn(&s, "Look at this");
        sec_finish(&s);
        CHECK_EQ(s.status, k[i].st);
        CHECK_STR(s.summary, k[i].summary);
        sec_free(&s);
    }

    // a longer reason than the field holds is cut, not written past its end
    sec_init(&s, "x", "X");
    sec_skip(&s, "%s", "0123456789012345678901234567890123456789012345678901234567890123456789");
    sec_finish(&s);
    CHECK_EQ(strlen(s.summary), sizeof(s.summary) - 1);
    sec_free(&s);
}

// A test of several parts that the user stopped: a fault stays, a good part is no result.
static void test_section_stopped(void)
{
    dm_section s;
    sec_init(&s, "audio", "Audio");
    sec_head(&s, "Speakers");
    sec_pass(&s, "Left speaker works");
    sec_stopped(&s, "Audio test stopped early");
    sec_finish(&s);
    CHECK_EQ(s.status, ST_INFO);
    CHECK_EQ(s.n_pass, 0);
    CHECK(s.skipped);
    CHECK_STR(s.summary, "Audio test stopped early");
    CHECK(tt_find(&s, "Left speaker works") < 0);

    sec_clear(&s); // run again: a result like any other
    sec_pass(&s, "Left speaker works");
    sec_finish(&s);
    CHECK_EQ(s.status, ST_PASS);
    CHECK(!s.skipped);

    sec_clear(&s);
    sec_fail(&s, "Left speaker: no sound reported");
    sec_stopped(&s, "Audio test stopped early");
    sec_finish(&s);
    CHECK_EQ(s.status, ST_FAIL);
    CHECK(!s.skipped);
    CHECK_EQ(tt_find(&s, "Left speaker: no sound reported"), ST_FAIL);
    CHECK_EQ(tt_find(&s, "Audio test stopped early"), ST_SKIP);
    sec_free(&s);
}

static void test_section_set_kv(void)
{
    dm_section s;
    sec_init(&s, "a", "A");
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
    dm_section a, b, c, d;
    sec_init(&a, "nand", "NAND Health");
    sec_pass(&a, "Partition table matches the DSi layout");
    sec_kv(&a, ST_NONE, "Free", "120.5 MB");
    sec_bar(&a, ST_NONE, 40, "Used");
    sec_note(&a, "a note");
    sec_finish(&a);
    sec_init(&b, "rtc", "Clock");
    sec_warn(&b, "The clock was reset (it shows 2000-01-01), and this line is deliberately long enough to wrap "
                 "around the 78 column limit of the report file");
    sec_finish(&b);
    sec_init(&c, "net", "Network"); // not run
    sec_init(&d, "i_cpu", "CPU & Memory"); // System Info
    sec_kv(&d, ST_NONE, "Main RAM", "16 MB");
    sec_finish(&d);
    dm_section *secs[4] = { &a, &b, &c, &d };
    dm_counts n = dm_count_results(secs, 4);
    CHECK(n.good == 1 && n.look == 1 && n.bad == 0); // neither the one that did not run nor System Info is counted
    char *buf = NULL;
    size_t len = 0;
    FILE *f = open_memstream(&buf, &len);
    dm_report_meta m = { .edition = "TWiLight Menu++ build", .console = "Nintendo DSi", .mode = "DSi mode",
                         .datetime = "2026-12-20 14:30", .privacy = true };
    CHECK(dm_report_write(f, &m, secs, 4));
    fclose(f);
    CHECK(strstr(buf, "DS Medic Diagnostic Report v" DM_VERSION_FULL) != NULL);
    CHECK(strstr(buf, "RESULT: 0 with a problem, 1 to check, 1 fine") != NULL);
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
    sec_free(&d);
}

const tt_case report_tests[] = {
    TT_CASE(test_section_summary), TT_CASE(test_section_stopped), TT_CASE(test_section_set_kv),
    TT_CASE(test_report_file), { NULL, NULL },
};
