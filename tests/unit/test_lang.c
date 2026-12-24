// DS Medic - unit tests: the texts in other languages (lang.c) and what
// unpacks them (inflate.c).
// SPDX-License-Identifier: MIT
#include <stdarg.h>
#include <stdlib.h>

#include "lang.h"
#include "puff.h"
#include "report.h"
#include "tt.h"

// ---------------------------------------------------------------------------
// inflate

// "0, 1, 4, 9, ...": i * i % 97 for i below 300, packed with codes of its own
static const uint8_t k_own_codes[] = {
    0xED, 0x90, 0xCB, 0x15, 0xC0, 0x20, 0x08, 0x04, 0x5B, 0xB1, 0x00, 0x0F, 0xF1, 0x8F, 0xFD, 0x37, 0x96, 0x99,
    0x68, 0x19, 0x39, 0xF8, 0x40, 0x96, 0x5D, 0x60, 0x9F, 0x9C, 0x4A, 0x4E, 0x3D, 0xA7, 0x4D, 0x32, 0x73, 0xAA,
    0x23, 0xA7, 0x46, 0xEC, 0xFC, 0x27, 0xE5, 0x00, 0x6D, 0x94, 0x49, 0xFB, 0xCA, 0x69, 0x55, 0x72, 0x2A, 0x54,
    0x27, 0x71, 0xDB, 0x0D, 0xBC, 0x1E, 0xD8, 0xFC, 0x07, 0xF9, 0x96, 0xAD, 0xA0, 0xBA, 0xFE, 0xC9, 0x07, 0x78,
    0x40, 0xA1, 0xBD, 0xA2, 0x12, 0xE4, 0x83, 0x72, 0x85, 0x12, 0x0E, 0x72, 0x08, 0x58, 0x21, 0x06, 0xF4, 0xA9,
    0x04, 0x3D, 0x0D, 0xBC, 0xC8, 0x43, 0x05, 0xA5, 0xA0, 0x65, 0xD1, 0xBE, 0x8C, 0xED, 0xBE, 0x5B, 0x13, 0xB3,
    0x67, 0x1E, 0x86, 0x4C, 0x15, 0x54, 0x52, 0xB1, 0xDC, 0x09, 0x4E, 0x72, 0xA2, 0x93, 0xDD, 0xC0, 0x4D, 0xDC,
    0xC8, 0xCD, 0xE2, 0xEC, 0xE9, 0xBE, 0xDF, 0xDE, 0xE5, 0xDE, 0x31, 0xCF, 0x5D, 0xDE, 0xE7, 0x9D, 0xDE, 0xEB,
    0xDD, 0xF3, 0xFA, 0x50, 0x8F, 0x2B, 0xBA, 0xA3, 0x4B, 0xED, 0x78, 0xA6, 0x77, 0x7A, 0xD8, 0xAE, 0xA7, 0x7A,
    0xBB, 0x3F, 0xA3, 0x01, 0x9F, 0xDF, 0xF4, 0xDF, 0xF4, 0xDF, 0xF4, 0xFE, 0x02,
};

// puff() as lang.c uses it: exactly n bytes must come out
static bool unpack(const uint8_t *in, size_t len, uint8_t *out, size_t n)
{
    unsigned long size = (unsigned long)n, packed = (unsigned long)len;
    return puff(out, &size, in, &packed) == 0 && size == n;
}

static void test_unpacking(void)
{
    uint8_t out[1400];
    // stored as it is, in two blocks
    static const uint8_t k_stored[] = { 0x00, 3, 0, 0xFC, 0xFF, 'a', 'b', 'c', 0x01, 2, 0, 0xFD, 0xFF, 'd', 0 };
    CHECK(unpack(k_stored, sizeof(k_stored), out, 5) && !memcmp(out, "abcd", 5));
    CHECK(!unpack(k_stored, sizeof(k_stored), out, 4)); // not all of it
    CHECK(!unpack(k_stored, sizeof(k_stored), out, 6)); // more than there is
    CHECK(!unpack(k_stored, sizeof(k_stored) - 1, out, 5));

    // the codes that everybody knows, with a piece that repeats itself
    static const uint8_t k_known[] = { 115, 9, 86, 240, 77, 77, 201, 76, 86, 112, 65, 103, 0, 0 };
    CHECK(unpack(k_known, sizeof(k_known), out, 26) && !memcmp(out, "DS Medic DS Medic DS Medic", 26));
    CHECK(!unpack(k_known, sizeof(k_known), out, 25) && !unpack(k_known, sizeof(k_known), out, 27));

    char want[1400] = "";
    size_t n = 0;
    for (int i = 0; i < 300; i++)
        n += (size_t)snprintf(want + n, sizeof(want) - n, "%s%d", i ? ", " : "", i * i % 97);
    CHECK(unpack(k_own_codes, sizeof(k_own_codes), out, n) && !memcmp(out, want, n));

    // damaged: never more than there is room for, whatever comes out
    uint8_t *bad = malloc(sizeof(k_own_codes)), *room = malloc(n);
    int same = 0;
    for (size_t cut = 0; cut < sizeof(k_own_codes); cut++)
        CHECK(!unpack(k_own_codes, cut, room, n));
    for (size_t i = 0; bad && room && i < sizeof(k_own_codes) - 1; i++) // the last byte has bits that nobody reads
    {
        memcpy(bad, k_own_codes, sizeof(k_own_codes));
        bad[i] ^= (uint8_t)(1 << i % 8);
        same += unpack(bad, sizeof(k_own_codes), room, n) && !memcmp(room, want, n);
    }
    CHECK_EQ(same, 0);
    free(bad);
    free(room);
    static const uint8_t k_type3[] = { 0x07, 0 }; // there is no such block
    CHECK(!unpack(k_type3, 2, out, 1));
    CHECK(!unpack(NULL, 0, out, 0));
}

// ---------------------------------------------------------------------------
// the translation of a format

static char g_out[200];
static int g_len;

static const char *say(dm_lang l, const char *text, const char *en, ...)
{
    va_list ap;
    va_start(ap, en);
    g_len = vsay_as(g_out, sizeof(g_out), l, en, text, ap);
    va_end(ap);
    return g_out;
}

static void test_say(void)
{
    // the arguments as C prints them
    CHECK_STR(say(DM_LANG_DE, "%d %i %u|%x %X %o|%c%%", "%d %i %u|%x %X %o|%c%%", -5, 6, 7u, 255u, 255u, 8u, 'c'),
              "-5 6 7|ff FF 10|c%");
    CHECK_STR(say(DM_LANG_DE, "%5d|%-5d|%05d|%+d|%*d", "%5d|%-5d|%05d|%+d|%*d", 42, 42, 42, 42, 4, 42),
              "   42|42   |00042|+42|  42");
    CHECK_STR(say(DM_LANG_DE, "%lu %ld %lld %zu %08lX", "%lu %ld %lld %zu %08lX", 4000000000ul, -3l, -5000000000ll,
                  (size_t)9, 0xABCul),
              "4000000000 -3 -5000000000 9 00000ABC");
    CHECK_STR(say(DM_LANG_DE, "%.1f|%6.2f|%.0f", "%.1f|%6.2f|%.0f", 2.25, 3.14159, 9.6), "2.2|  3.14|10");
    CHECK_STR(say(DM_LANG_DE, "[%s|%6s|%-6s|%.2s|%.*s]", "[%s|%6s|%-6s|%.2s|%.*s]", "ab", "ab", "ab", "abc", 1, "xy"),
              "[ab|    ab|ab    |ab|x]");
    CHECK_STR(say(DM_LANG_DE, "%s", "%s", (const char *)NULL), "(null)");
    // the types are those of the English text: a translation does not have to repeat them
    CHECK_STR(say(DM_LANG_DE, "%d von %u", "%lld of %lu", 5000000000ll, 7ul), "5000000000 von 7");
    // another order, arguments left out, and other widths
    CHECK_STR(say(DM_LANG_DE, "%2$s: %1$d St\xFC" "ck", "%d pieces of %s", 3, "Brot"), "Brot: 3 St\xFC" "ck");
    CHECK_STR(say(DM_LANG_DE, "%d Fehler", "%d problem%s", 2, "s"), "2 Fehler");
    CHECK_STR(say(DM_LANG_DE, "%1$04d %1$d", "%d", 7), "0007 7");
    CHECK_STR(say(DM_LANG_DE, "%d %d", "%d", 7), "7 "); // more than there are: nothing
    // a word chosen by a number
    // (the texts for an English plural are arguments, too)
    CHECK_STR(say(DM_LANG_DE, "%1$d {1?Tag|Tage}, noch %3$d {3?Test|Tests}", "%d day%s, %d left", 1, "", 3),
              "1 Tag, noch 3 Tests");
    CHECK_STR(say(DM_LANG_DE, "%d {1?Tag|Tage}", "%d day%s", 0, "s"), "0 Tage");
    CHECK_STR(say(DM_LANG_FR, "%d {1?jour|jours}", "%d day%s", 0, "s"), "0 jour");
    CHECK_STR(say(DM_LANG_FR, "%d {1?jour|jours}", "%d day%s", 1, ""), "1 jour");
    CHECK_STR(say(DM_LANG_FR, "%d {1?jour|jours}", "%d day%s", 2, "s"), "2 jours");
    CHECK_STR(say(DM_LANG_DE, "{1?|n}{abc} {9?a|b} {", "%d", 5), "n{abc} {9?a|b} {"); // only braces
    // English texts choose the same way, and so do translations of those
    CHECK_STR(say(DM_LANG_EN, "%d {1?day|days}", "%d {1?day|days}", 1), "1 day");
    CHECK_STR(say(DM_LANG_EN, "%d {1?day|days}", "%d {1?day|days}", 0), "0 days");
    CHECK_STR(say(DM_LANG_DE, "%d {1?Tag|Tage}", "%d {1?day|days}", 1), "1 Tag");
    CHECK_STR(say(DM_LANG_DE, "In %2$lu {2?Datei|Dateien}: %1$s", "%s in %lu {2?file|files}", "Fehler", 1ul),
              "In 1 Datei: Fehler");
    // cut off like snprintf
    char s[6];
    memset(g_out, 0, sizeof(g_out));
    CHECK_STR(say(DM_LANG_DE, "%s", "%s", "a longer text"), "a longer text");
    CHECK_EQ(g_len, 13);
    CHECK_EQ(phrase(s, sizeof(s), "%s", "a longer text"), 13);
    CHECK_STR(s, "a lon");

    // what is kept and sent is English in every language, with the right word for the number
    for (int l = 0; l < DM_LANG_COUNT; l++)
    {
        dm_lang_set((dm_lang)l);
        char t[40];
        phrase(t, sizeof(t), "%d {1?sector|sectors}", 1);
        CHECK_STR(t, "1 sector");
        phrase(t, sizeof(t), "%d {1?sector|sectors}", 32);
        CHECK_STR(t, "32 sectors");
        CHECK_STR(tr(t), "32 sectors"); // no translation: in English, too
        dm_section sec;
        sec_init(&sec, "test", "Test");
        sec_warn(&sec, "%lu {1?cluster|clusters} marked bad", 1ul);
        sec_warn(&sec, "%lu {1?cluster|clusters} marked bad", 7ul);
        CHECK_STR(sec.lines[0].text, "1 cluster marked bad");
        CHECK_STR(sec.lines[1].text, "7 clusters marked bad");
        sec_free(&sec);
    }
    dm_lang_set(DM_LANG_EN);
}

static void test_hash(void)
{
    CHECK_EQ(dm_lang_hash(""), 2166136261u);
    CHECK_EQ(dm_lang_hash("a"), 0xE40C292Cu);
    // which of them a number needs depends on the compiler
    CHECK_EQ(dm_lang_hash("%lu of %5lu"), dm_lang_hash("%u of %5u"));
    CHECK_EQ(dm_lang_hash("%zu %08lX"), dm_lang_hash("%u %08X"));
    CHECK(dm_lang_hash("%d of %d") != dm_lang_hash("%u of %u"));
    CHECK(dm_lang_hash("%5d") != dm_lang_hash("%d") && dm_lang_hash("%-s") != dm_lang_hash("%s"));
}

// ---------------------------------------------------------------------------
// languages

static void test_languages(void)
{
    CHECK_EQ(dm_lang_for_console(1), DM_LANG_EN);
    CHECK_EQ(dm_lang_for_console(2), DM_LANG_FR);
    CHECK_EQ(dm_lang_for_console(3), DM_LANG_DE);
    CHECK_EQ(dm_lang_for_console(4), DM_LANG_IT);
    CHECK_EQ(dm_lang_for_console(5), DM_LANG_ES);
    // Japanese, Chinese, Korean, no settings, nonsense
    for (int i = -1; i < 300; i++)
        if (i < 2 || i > 5)
            CHECK_EQ(dm_lang_for_console(i), DM_LANG_EN);
    CHECK_STR(dm_lang_id(DM_LANG_FR), "fr");
    CHECK_STR(dm_lang_id(DM_LANG_COUNT), "en");
    CHECK_STR(dm_lang_name(DM_LANG_ES), "Espa\xF1ol");

    // English: the texts themselves
    dm_lang_set(DM_LANG_EN);
    static const char k_text[] = "Settings";
    CHECK(tr(k_text) == k_text && tr(NULL) == NULL);
    char t[64], u[64];
    CHECK_EQ(phrase(t, sizeof(t), "%d of %-s", 3, "x"), 6);
    CHECK_STR(t, "3 of x");
    CHECK(tr(t) == t);

    for (int l = DM_LANG_FR; l < DM_LANG_COUNT; l++)
    {
        dm_lang_set((dm_lang)l);
        CHECK_EQ(dm_lang_now(), l);
        // a word of the tables, on its own and in a text
        CHECK(strcmp(tr("Settings"), "Settings"));
        CHECK_STR(tr("no such text"), "no such text");
        CHECK_EQ(phrase(t, sizeof(t), "%s", "Settings"), 8);
        CHECK_STR(t, "Settings"); // the buffer has the English text
        CHECK_STR(tr(t), tr("Settings"));
        snprintf(u, sizeof(u), "%s", tr("Settings"));
        CHECK_STR(tr(u), u); // drawn twice, translated once
        // names stay as they are, also when they are words
        phrase(t, sizeof(t), "<%-s> <%s>", "Settings", "Settings");
        snprintf(u, sizeof(u), "<Settings> <%s>", tr("Settings"));
        CHECK_STR(t, "<Settings> <Settings>");
        CHECK_STR(tr(t), u);
        phrase_add(t, sizeof(t), ", %s", "Settings");
        snprintf(u + strlen(u), sizeof(u) - strlen(u), ", %s", tr("Settings"));
        CHECK_STR(t, "<Settings> <Settings>, Settings");
        CHECK_STR(tr(t), u);
    }
    dm_lang_set((dm_lang)77);
    CHECK_EQ(dm_lang_now(), DM_LANG_EN);
    CHECK_STR(tr("Settings"), "Settings");
}

static void test_phrases(void)
{
    dm_lang_set(DM_LANG_DE);
    phrase_known("a text", "ein Text");
    phrase_known("another", "ein anderer");
    CHECK_STR(tr("a text"), "ein Text");
    phrase_known("a text", "etwas Text"); // the last one counts
    CHECK_STR(tr("a text"), "etwas Text");
    char t[64], u[64], e[64];
    // a text made of one that was made
    phrase(t, sizeof(t), "<%s>", "a text");
    phrase(u, sizeof(u), "(%s, %s)", t, "another");
    CHECK_STR(u, "(<a text>, another)");
    CHECK_STR(tr(u), "(<etwas Text>, ein anderer)");
    // a counter only pushes out its own older texts
    for (int i = 0; i < 3 * DM_PHRASES; i++)
        phrase(t, sizeof(t), "%d %s", i, "a text");
    CHECK_STR(tr("a text"), "etwas Text");
    CHECK_STR(tr("another"), "ein anderer");
    snprintf(e, sizeof(e), "%d etwas Text", 3 * DM_PHRASES - 1);
    CHECK_STR(tr(t), e);
    // many different texts: those that were used last stay
    char *many = malloc(DM_PHRASES * 16);
    for (int i = 0; many && i < DM_PHRASES; i++)
    {
        tr("a text");
        phrase(many + i * 16, 16, "%s %d", "a text", i);
    }
    CHECK_STR(tr("a text"), "etwas Text");
    CHECK_STR(tr("another"), "another"); // forgotten
    snprintf(e, sizeof(e), "etwas Text %d", DM_PHRASES - 1);
    CHECK_STR(tr(many + (DM_PHRASES - 1) * 16), e);
    free(many);
    // another language: nothing of the old one stays
    dm_lang_set(DM_LANG_FR);
    CHECK_STR(tr("a text"), "a text");
    dm_lang_set(DM_LANG_EN);
    phrase_known("a text", "ein Text");
    CHECK_STR(tr("a text"), "a text");
}

// ---------------------------------------------------------------------------
// result lines: the report has English, the screen the console's language

static void test_shown_lines(void)
{
    dm_lang_set(DM_LANG_DE);
    phrase_known("a text", "ein Text");
    phrase_known("a key", "ein Schl\xFCssel");
    dm_section s, copy;
    sec_init(&s, "x", "X");
    sec_warn(&s, "%s", "a text");
    sec_kv(&s, ST_NONE, "a key", "%s %d", "a text", 7);
    sec_kv(&s, ST_NONE, "name", "%-s", "a text");
    sec_finish(&s);
    int kl;
    CHECK_STR(s.lines[0].text, "a text");
    CHECK_STR(dm_line_shown(&s.lines[0], NULL), "ein Text");
    CHECK_STR(s.lines[1].text, "a key: a text 7");
    CHECK_EQ(s.lines[1].keylen, 5);
    CHECK_STR(dm_line_shown(&s.lines[1], &kl), "ein Schl\xFCssel: ein Text 7");
    CHECK_EQ(kl, 13);
    CHECK_STR(dm_line_shown(&s.lines[2], &kl), "name: a text");
    CHECK_EQ(kl, 4);
    // a value that changes keeps both
    sec_set_kv(&s, "a key", "%s %d", "a text", 8);
    CHECK_STR(s.lines[1].text, "a key: a text 8");
    CHECK_STR(dm_line_shown(&s.lines[1], &kl), "ein Schl\xFCssel: ein Text 8");
    // on another page
    sec_init(&copy, "y", "Y");
    sec_copy_lines(&copy, &s);
    CHECK_EQ(copy.nlines, 3);
    CHECK_EQ(copy.n_warn, 1);
    CHECK_STR(copy.lines[1].text, "a key: a text 8");
    CHECK_STR(dm_line_shown(&copy.lines[1], &kl), "ein Schl\xFCssel: ein Text 8");
    CHECK_EQ(kl, 13);
    // back to English
    dm_lang_set(DM_LANG_EN);
    sec_forget_shown(&s);
    CHECK_STR(dm_line_shown(&s.lines[1], &kl), "a key: a text 8");
    CHECK_EQ(kl, 5);
    CHECK_STR(sec_summary_shown(&s), s.summary);
    sec_free(&s);
    sec_free(&copy);
}

const tt_case lang_tests[] = {
    TT_CASE(test_unpacking),   TT_CASE(test_hash),    TT_CASE(test_say),
    TT_CASE(test_languages), TT_CASE(test_phrases), TT_CASE(test_shown_lines),
    { NULL, NULL },
};
