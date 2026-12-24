// DS Medic - unlocked features: what is sent, and what the server answers.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include "unlock.h"

static void test_feature_names(void)
{
    char t[80];
    dm_features_text(0, t, sizeof(t));
    CHECK_STR(t, "");
    dm_features_text(1u << DM_FEAT_HISTORY, t, sizeof(t));
    CHECK_STR(t, "history");
    dm_features_text(0xFFFF, t, sizeof(t)); // bits without a feature change nothing
    CHECK_STR(t, "updates history files theme gamecard signal readtest space");
    CHECK_EQ(dm_features_read(t), (1u << DM_FEAT_COUNT) - 1);
    CHECK_EQ(dm_features_read(""), 0);
    CHECK_EQ(dm_features_read("theme"), 1u << DM_FEAT_THEME);
    CHECK_EQ(dm_features_read("  files   nothing filesystem file updates "),
             1u << DM_FEAT_FILES | 1u << DM_FEAT_UPDATES);
    char small[10];
    memset(small, 'x', sizeof(small));
    dm_features_text(0xFF, small, sizeof(small)); // cut, never written past the end
    CHECK(strlen(small) < sizeof(small));
    for (int i = 0; i < DM_FEAT_COUNT; i++)
        CHECK(dm_feature_id(i)[0] && dm_feature_name(i)[0] && dm_feature_where(i)[0]);
}

static void test_hello(void)
{
    // the codes come from another program (Node.js: sha512 of the same text)
    char code[33];
    dm_serial_code("TWW123456789", code);
    CHECK_STR(code, "9f812b2dcaec519ca95d7b5103e380d8");
    dm_serial_code("TW123456789", code);
    CHECK_STR(code, "5d3ac739ac7f5407af3bf5dd27085400");

    uint8_t token[32];
    for (int i = 0; i < 32; i++)
        token[i] = (uint8_t)(i * 7);
    char t[400];
    size_t n = dm_hello(t, sizeof(t), "twl", DM_BRANCH_MAIN, token, "TWW123456789");
    CHECK_EQ(n, strlen(t));
    CHECK_STR(t, "version = " DM_VERSION_FULL "\nedition = twl\nbranch = main\n"
                 "token = 00070e151c232a31383f464d545b626970777e858c939aa1a8afb6bdc4cbd2d9\n"
                 "serial = 9f812b2dcaec519ca95d7b5103e380d8\n");
    CHECK(!strstr(t, "TWW123456789")); // the number itself never goes out this way

    // a DS and a DSi in DS mode: no serial number to read
    dm_hello(t, sizeof(t), "flashcart", DM_BRANCH_BETA, token, "");
    CHECK(strstr(t, "edition = flashcart\nbranch = beta\n") != NULL);
    CHECK(!strstr(t, "serial"));
    n = dm_hello(t, sizeof(t), "twl", DM_BRANCH_TESTER, token, NULL);
    CHECK(n > 0 && !strstr(t, "serial"));
    CHECK_EQ(dm_hello(t, 60, "twl", DM_BRANCH_MAIN, token, ""), 0); // does not fit: nothing is sent
}

static bool parse(dm_unlock *u, const char *text)
{
    return dm_unlock_parse(u, text, strlen(text));
}

static void test_unlock_answer(void)
{
    static dm_unlock u;
    // the example in server/PROTOCOL.md
    CHECK(parse(&u, "[unlocked]\ntester = yes\nfeature = updates\nfeature = history\n\n[message]\nid = 12\n"
                    "title = Thank you for testing\ntext = Please tell us what you think\ntext = of the new graph.\n"));
    CHECK(u.tester);
    CHECK_EQ(u.features, 1u << DM_FEAT_UPDATES | 1u << DM_FEAT_HISTORY);
    CHECK_EQ(u.msg_id, 12);
    CHECK_STR(u.msg_title, "Thank you for testing");
    CHECK_STR(u.msg, "Please tell us what you think of the new graph.");

    // not on the list, and no message: this takes everything away
    CHECK(parse(&u, "[unlocked]\r\ntester = no\r\n"));
    CHECK(!u.tester);
    CHECK_EQ(u.features, 0);
    CHECK_EQ(u.msg_id, 0);

    // blocked: nothing else counts then
    CHECK(!u.blocked);
    CHECK(parse(&u, "[unlocked]\ntester = no\nblocked = yes\n"));
    CHECK(u.blocked && !u.tester && !u.features);
    CHECK(parse(&u, "[unlocked]\ntester = no\nblocked = no\n[later]\nblocked = yes\n"));
    CHECK(!u.blocked);

    // not on the list, but something is unlocked for everyone; a feature of a
    // later version is left out
    CHECK(parse(&u, "[unlocked]\ntester=no\nfeature=files\nfeature=teleport\nlevel=9\n[later]\ntester=yes\n"));
    CHECK(!u.tester);
    CHECK_EQ(u.features, 1u << DM_FEAT_FILES);

    // lines of a text
    CHECK(parse(&u, "[unlocked]\n[message]\nid=3\ntitle=Hello\ntext=One\\n\ntext=\\n\ntext=Two\x01\xC3\xA4 end\n"));
    CHECK_STR(u.msg, "One\n\nTwo? end");

    // half a message is none
    CHECK(parse(&u, "[unlocked]\n[message]\nid = 4\ntitle = Only a title\n"));
    CHECK_EQ(u.msg_id, 0);
    CHECK(parse(&u, "[unlocked]\n[message]\ntitle = No id\ntext = x\n"));
    CHECK_EQ(u.msg_id, 0);

    // something else entirely: nothing changes for the console
    CHECK(!parse(&u, ""));
    CHECK(!parse(&u, "<html><body>feature = files</body></html>"));
    CHECK(!parse(&u, "[message]\nid = 1\ntitle = a\ntext = b\n"));
    CHECK_EQ(u.msg_id, 0);
    CHECK(!u.msg[0]);
    // too long a text is cut, and the last line needs no line break
    static char big[2000];
    size_t n = (size_t)snprintf(big, sizeof(big), "[unlocked]\nfeature = theme\n[message]\nid = 5\ntitle = %s\n",
                                "a title that is much longer than the screen is wide");
    for (int i = 0; i < 9; i++)
        n += (size_t)snprintf(big + n, sizeof(big) - n, "text = %0100d\n", i);
    n--;
    CHECK(dm_unlock_parse(&u, big, n));
    CHECK_EQ(u.features, 1u << DM_FEAT_THEME);
    CHECK_STR(u.msg_title, "a title that is much longer...");
    CHECK(strlen(u.msg) < sizeof(u.msg) && !strcmp(u.msg + strlen(u.msg) - 3, "..."));
}

const tt_case unlock_tests[] = {
    TT_CASE(test_feature_names),
    TT_CASE(test_hello),
    TT_CASE(test_unlock_answer),
    { NULL, NULL },
};
