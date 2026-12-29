// DS Medic - Send Feedback: text clean-up, JSON, card copy and GitHub issue link.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include <stdlib.h>

#include "feedback.h"
#include "report.h"

static const dm_fb_result k_results[] = {
    { "nand", ST_PASS },
    { "battery", ST_WARN },
    { "touch", ST_FAIL },
    { "sysinfo", ST_INFO },
};

static dm_feedback sample(const char *text)
{
    dm_feedback f;
    memset(&f, 0, sizeof(f));
    f.app_version = "1.2.0";
    f.edition = "TWiLight";
    f.kind = DM_FB_PROBLEM;
    f.rating = 4;
    f.text = text;
    f.model = "Nintendo DSi";
    f.system_version = "1.4.5U";
    f.mode = "DSi";
    f.results = k_results;
    f.nresults = (int)DM_ARRAY_LEN(k_results);
    return f;
}

// The value of one query-string field, decoded ('+' is a space, %XX a byte).
static bool query_field(const char *url, const char *name, char *out, size_t len)
{
    char key[32];
    snprintf(key, sizeof(key), "%s=", name);
    const char *q = strchr(url, '?');
    for (const char *p = q; p; p = strchr(p + 1, '&'))
    {
        if (strncmp(p + 1, key, strlen(key)))
            continue;
        const char *v = p + 1 + strlen(key);
        size_t o = 0;
        for (; *v && *v != '&' && o + 1 < len; v++)
        {
            if (*v == '+')
                out[o++] = ' ';
            else if (*v == '%' && v[1] && v[2])
            {
                char hx[3] = { v[1], v[2], 0 };
                out[o++] = (char)strtol(hx, NULL, 16);
                v += 2;
            }
            else
                out[o++] = *v;
        }
        out[o] = 0;
        return true;
    }
    return false;
}

static bool url_chars_ok(const char *url)
{
    for (const char *p = url; *p; p++)
        if (*p <= ' ' || *p >= 0x7F || *p == '"' || *p == '<' || *p == '>' || *p == '#')
            return false;
    return true;
}

static void test_fb_kinds(void)
{
    CHECK_STR(dm_fb_kind_key(DM_FB_PROBLEM), "problem");
    CHECK_STR(dm_fb_kind_key(DM_FB_IDEA), "idea");
    CHECK_STR(dm_fb_kind_key(DM_FB_CONFUSING), "confusing");
    CHECK_STR(dm_fb_kind_key(DM_FB_PRAISE), "praise");
    CHECK_STR(dm_fb_kind_key(DM_FB_KINDS), "other");
    CHECK_STR(dm_fb_kind_key(-1), "other");
    CHECK_STR(dm_fb_kind_name(DM_FB_IDEA), "Idea");
    CHECK_STR(dm_fb_kind_name(99), "Feedback");
}

static void test_fb_clean(void)
{
    char o[400];
    CHECK_EQ(dm_fb_clean("  Hello\tworld\r\n   again  ", o, sizeof(o)), 17);
    CHECK_STR(o, "Hello world again");
    dm_fb_clean("a\x01" "b \x7f" "c", o, sizeof(o));
    CHECK_STR(o, "ab c");
    dm_fb_clean("caf\xc3\xa9 ok", o, sizeof(o)); // not ASCII: left out
    CHECK_STR(o, "caf ok");
    CHECK_EQ(dm_fb_clean(NULL, o, sizeof(o)), 0);
    CHECK_STR(o, "");
    CHECK_EQ(dm_fb_clean("   ", o, sizeof(o)), 0);
    CHECK_STR(o, "");

    char big[600];
    memset(big, 'x', sizeof(big) - 1);
    big[sizeof(big) - 1] = 0;
    CHECK_EQ(dm_fb_clean(big, o, sizeof(o)), DM_FB_TEXT_MAX);
    CHECK_EQ(strlen(o), DM_FB_TEXT_MAX);

    char small[6];
    CHECK_EQ(dm_fb_clean("hello world", small, sizeof(small)), 5);
    CHECK_STR(small, "hello"); // no space left at the end
    CHECK_EQ(dm_fb_clean("hi there", small, 5), 4);
    CHECK_STR(small, "hi t");
    CHECK_EQ(dm_fb_clean("x", small, 0), 0);
}

static void test_fb_json(void)
{
    char j[2048];
    dm_feedback f = sample("He said \"hi\" \\ ok");
    f.device = "1A2B-3C4D-5E6F-7081"; // the server does not get it
    size_t n = dm_fb_json(&f, j, sizeof(j));
    CHECK(n > 0);
    CHECK_EQ(n, strlen(j));
    CHECK(j[0] == '{' && j[n - 1] == '}');
    CHECK(strstr(j, "\"schema\":\"dsmedic-feedback/1\"") != NULL);
    CHECK(strstr(j, "\"app\":{\"name\":\"DS Medic\",\"version\":\"1.2.0\",\"edition\":\"TWiLight\"}") != NULL);
    CHECK(strstr(j, "\"feedback\":{\"kind\":\"problem\",\"rating\":4,\"text\":\"He said \\\"hi\\\" \\\\ ok\"}") != NULL);
    CHECK(strstr(j, "\"device\":{\"model\":\"Nintendo DSi\",\"system_version\":\"1.4.5U\",\"mode\":\"DSi\","
                    "\"flashcart\":null}") != NULL);
    CHECK(strstr(j, "\"results\":[{\"id\":\"nand\",\"status\":\"PASS\"},{\"id\":\"battery\",\"status\":\"WARN\"},"
                    "{\"id\":\"touch\",\"status\":\"FAIL\"},{\"id\":\"sysinfo\",\"status\":\"INFO\"}]") != NULL);
    // nothing that names the console or its owner
    CHECK(strstr(j, "1A2B") == NULL);
    CHECK(strstr(j, "serial") == NULL);
    CHECK(strstr(j, "\"id\":\"") == strstr(j, "\"id\":\"nand\"")); // only test ids
    CHECK(strstr(j, "mac") == NULL);
    CHECK(strstr(j, "ssid") == NULL);

    f.rating = 0;
    f.results = NULL;
    f.flashcart = "R4i Gold 3DS Plus";
    f.kind = DM_FB_PRAISE;
    n = dm_fb_json(&f, j, sizeof(j));
    CHECK(n > 0);
    CHECK(strstr(j, "\"kind\":\"praise\",\"rating\":null") != NULL);
    CHECK(strstr(j, "\"results\":null}") != NULL);
    CHECK(strstr(j, "\"flashcart\":\"R4i Gold 3DS Plus\"") != NULL);

    CHECK_EQ(dm_fb_json(&f, j, 40), 0); // does not fit
    CHECK_EQ(dm_fb_json(&f, j, 0), 0);
}

static void test_fb_text(void)
{
    char t[2048];
    dm_feedback f = sample("The touch test stops after 10 seconds.");
    size_t n = dm_fb_text(&f, "2026-12-21 10:04", "https://example.org/me/app", t, sizeof(t));
    CHECK(n > 0);
    CHECK_EQ(n, strlen(t));
    CHECK(strncmp(t, "DS Medic feedback\nWritten: 2026-12-21 10:04\nKind: Problem\nRating: 4 of 5\n\nThe touch test "
                     "stops after 10 seconds.\n\n",
                  strlen("DS Medic feedback\nWritten: 2026-12-21 10:04\nKind: Problem\nRating: 4 of 5\n\nThe touch "
                         "test stops after 10 seconds.\n\n")) == 0);
    CHECK(strstr(t, "DS Medic 1.2.0, TWiLight build\n") != NULL);
    CHECK(strstr(t, "Console: Nintendo DSi, System Menu 1.4.5U, DSi mode\n") != NULL);
    CHECK(strstr(t, "Flashcart") == NULL);
    CHECK(strstr(t, "\nTest results:\n  nand         PASS\n  battery      WARN\n") != NULL);
    CHECK(strstr(t, "  sysinfo      INFO\n") != NULL);
    CHECK(strstr(t, "open https://example.org/me/app/issues/new on a computer") != NULL);

    f.text = "";
    f.rating = 0;
    f.results = NULL;
    f.system_version = NULL;
    f.mode = "DS";
    f.model = "Nintendo DS Lite";
    f.flashcart = "DSpico";
    n = dm_fb_text(&f, NULL, NULL, t, sizeof(t));
    CHECK(n > 0);
    CHECK(strstr(t, "Written") == NULL);
    CHECK(strstr(t, "Rating: not given\n\n(no message)\n") != NULL);
    CHECK(strstr(t, "Console: Nintendo DS Lite, DS mode\nFlashcart: DSpico\n") != NULL);
    CHECK(strstr(t, "Test results: not included\n") != NULL);
    CHECK(strstr(t, "issues/new") == NULL);
    CHECK_EQ(dm_fb_text(&f, NULL, NULL, t, 30), 0);
}

static void test_fb_issue_url(void)
{
    char u[700], v[700];
    bool cut = true;
    dm_feedback f = sample("Battery test said WARN & the 50% mark took ages #2");
    size_t n = dm_fb_issue_url(&f, "https://github.com/me/app/", 520, u, sizeof(u), &cut);
    CHECK(n > 0 && n <= 520);
    CHECK_EQ(n, strlen(u));
    CHECK(!cut);
    CHECK(url_chars_ok(u));
    CHECK(strncmp(u, "https://github.com/me/app/issues/new?title=Feedback%3A+Problem+%28DS+Medic+1.2.0%29&body=",
                  strlen("https://github.com/me/app/issues/new?title=Feedback%3A+Problem+%28DS+Medic+1.2.0%29&body=")) ==
          0);
    CHECK(query_field(u, "title", v, sizeof(v)));
    CHECK_STR(v, "Feedback: Problem (DS Medic 1.2.0)");
    CHECK(query_field(u, "body", v, sizeof(v)));
    CHECK_STR(v, "Battery test said WARN & the 50% mark took ages #2\n\n---\nRating: 4/5\nDS Medic 1.2.0 (TWiLight)\n"
                 "Nintendo DSi, System Menu 1.4.5U, DSi mode\nTests: 4 run, 1 passed, 1 warned, 1 failed\n"
                 "Problems: battery (WARN), touch (FAIL)");
    CHECK(strstr(u, "%0A") != NULL);

    // the DS Medic ID stands at the end, and in the copy on the card
    f.device = "1A2B-3C4D-5E6F-7081";
    CHECK(dm_fb_issue_url(&f, "https://github.com/me/app/", 700, v, sizeof(v), &cut) > 0 && !cut);
    CHECK(query_field(v, "body", u, sizeof(u)));
    CHECK(strstr(u, "\nDS Medic ID: 1A2B-3C4D-5E6F-7081") != NULL);
    char copy[2048];
    CHECK(dm_fb_text(&f, NULL, NULL, copy, sizeof(copy)) > 0);
    CHECK(strstr(copy, "DS Medic ID: 1A2B-3C4D-5E6F-7081\n") != NULL);
    f.device = NULL;
    CHECK(dm_fb_issue_url(&f, "https://github.com/me/app/", 520, u, sizeof(u), &cut) > 0);

    // too long for the code: first the problem list goes...
    size_t full = n;
    size_t probs = strlen("%0AProblems%3A+battery+%28WARN%29%2C+touch+%28FAIL%29");
    n = dm_fb_issue_url(&f, "https://github.com/me/app", full - 1, u, sizeof(u), &cut);
    CHECK_EQ(n, full - probs);
    CHECK(!cut);
    CHECK(strstr(u, "Problems") == NULL);

    // ...then the end of the message, after a whole word
    char words[DM_FB_TEXT_MAX + 1];
    words[0] = 0;
    while (strlen(words) + 6 <= DM_FB_TEXT_MAX)
        strcat(words, "word, ");
    words[strlen(words) - 1] = 0;
    f.text = words;
    n = dm_fb_issue_url(&f, "https://github.com/me/app", 400, u, sizeof(u), &cut);
    CHECK(n > 0 && n <= 400);
    CHECK(cut);
    CHECK(url_chars_ok(u));
    CHECK(query_field(u, "body", v, sizeof(v)));
    CHECK(strncmp(v, "word, word, ", 12) == 0);
    char *dots = strstr(v, "...\n\n---\nRating: 4/5\n");
    CHECK(dots != NULL);
    if (dots)
        CHECK(dots[-1] == ',' && dots[-2] == 'd'); // "word,..." : the cut ends a word
    CHECK(strstr(v, "Problems") == NULL);
    // the longest that fits: one more word would not
    CHECK(n + strlen("+word%2C") > 400);

    // an empty message, no rating, no tests
    f.text = "";
    f.rating = 0;
    f.results = NULL;
    f.kind = DM_FB_IDEA;
    n = dm_fb_issue_url(&f, "https://github.com/me/app", 520, u, sizeof(u), &cut);
    CHECK(n > 0);
    CHECK(query_field(u, "title", v, sizeof(v)));
    CHECK_STR(v, "Feedback: Idea (DS Medic 1.2.0)");
    CHECK(query_field(u, "body", v, sizeof(v)));
    CHECK_STR(v, "(no message)\n\n---\nDS Medic 1.2.0 (TWiLight)\nNintendo DSi, System Menu 1.4.5U, DSi mode");

    CHECK_EQ(dm_fb_issue_url(&f, "https://github.com/me/app", 60, u, sizeof(u), &cut), 0); // nothing fits
    CHECK_EQ(dm_fb_issue_url(&f, NULL, 520, u, sizeof(u), &cut), 0);
    CHECK_EQ(dm_fb_issue_url(&f, "", 520, u, sizeof(u), &cut), 0);
    CHECK_EQ(dm_fb_issue_url(&f, "https://github.com/me/app", 520, u, 50, &cut), 0); // buffer too small
}

const tt_case feedback_tests[] = {
    TT_CASE(test_fb_kinds),     TT_CASE(test_fb_clean),     TT_CASE(test_fb_json),
    TT_CASE(test_fb_text),      TT_CASE(test_fb_issue_url), { NULL, NULL },
};
