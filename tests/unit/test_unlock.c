// DS Medic - unlocked features: what is sent, and what the server answers.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include "monocypher-ed25519.h"
#include "unlock.h"

static void test_feature_names(void)
{
    for (int i = 0; i < DM_FEAT_COUNT; i++)
    {
        CHECK(dm_feature_id(i)[0] && dm_feature_name(i)[0] && dm_feature_where(i)[0]);
        char t[60];
        dm_unlock u;
        snprintf(t, sizeof(t), "[unlocked]\nfeature = %s\nfeature = %sx\n", dm_feature_id(i), dm_feature_id(i));
        CHECK(dm_unlock_parse(&u, t, strlen(t)));
        CHECK_EQ(u.features, 1u << i);
    }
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
    CHECK(!u.msg_answer);

    // a question about the request to be a tester
    CHECK(parse(&u, "[unlocked]\n[message]\nid = 3\ntitle = Hello\ntext = Which one?\nanswer = tester\n"));
    CHECK(u.msg_id == 3 && u.msg_answer);
    CHECK(parse(&u, "[unlocked]\n[message]\nid = 3\ntitle = Hello\ntext = Which one?\nanswer = later\n"));
    CHECK(u.msg_id == 3 && !u.msg_answer);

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

// ---- what is kept on the card ------------------------------------------------------------------

#define ME "1A2B-3C4D-5E6F-7081"
#define SERIAL "TW1234567890"
#define UNLOCKED "[unlocked]\ntester = yes\nfeature = history\ndevice = " ME "\n"

static uint8_t g_secret[64], g_key[32];

// The text with the server's signature below it, and more after that. Returns the length up to the end of the signature.
static size_t signed_text(char *out, size_t cap, const char *text, const char *more)
{
    uint8_t seed[32];
    memset(seed, 7, sizeof(seed));
    dm_unlock_keys(seed, g_secret, g_key);
    size_t n = (size_t)snprintf(out, cap, "%s", text);
    n += dm_unlock_sign(g_secret, text, n, out + n, cap - n) - 1; // without the line break
    snprintf(out + n, cap - n, "\n%s", more);
    return n;
}

static size_t check(const char *text, const char *device, const char *serial)
{
    return dm_unlock_signed(text, strlen(text), g_key, device, serial);
}

static void test_signature(void)
{
    // RFC 8032, 7.1, test 2
    static const char want[] = "sign = 92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da"
                               "085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00\n";
    uint8_t raw[32] = { 0x4c, 0xcd, 0x08, 0x9b, 0x28, 0xff, 0x96, 0xda, 0x9d, 0xb6, 0xc3, 0x46, 0xec, 0x11, 0x4e, 0x0f,
                        0x5b, 0x8a, 0x31, 0x9f, 0x35, 0xab, 0xa6, 0x24, 0xda, 0x8c, 0xf6, 0xed, 0x4f, 0xb8, 0xa6, 0xfb };
    uint8_t secret[64], key[32];
    char line[160];
    crypto_ed25519_key_pair(secret, key, raw);
    CHECK_EQ(dm_unlock_sign(secret, "\x72", 1, line, sizeof(line)), strlen(want));
    CHECK_STR(line, want);
    CHECK_EQ(dm_unlock_sign(secret, "\x72", 1, line, strlen(want)), 0); // no room for the end

    // the values in server/PROTOCOL.md, which Node.js worked out
    char t[600], hex[65];
    signed_text(t, sizeof(t), UNLOCKED, "");
    for (int i = 0; i < 32; i++)
        snprintf(hex + 2 * i, 3, "%02x", g_key[i]);
    CHECK_STR(hex, "6ca3746a7163a1e7a9b44c8c3478042e30f7bdcfa7c5500a8c74bfbc8cbce53c");
    CHECK_STR(strstr(t, "sign = "), "sign = 4ce5c895aa356a0ebb4abd0d5450e06b635dcd1e7382e5b081f646a5d59aa439"
                                    "c4f36f3d799a36c11f07765be308183a9ba1703cebb0690f09432f01472a7e02\n");
}

static void test_signed_answer(void)
{
    char t[600], code[33], text[300];
    dm_serial_code(SERIAL, code);
    snprintf(text, sizeof(text), UNLOCKED "serial = %s\n", code);
    size_t n = signed_text(t, sizeof(t), text, "");
    CHECK_EQ(check(t, ME, SERIAL), n);
    CHECK_EQ(check(t, ME, ""), n);                   // in DS mode, where no program can read the number
    CHECK_EQ(check(t, ME, "TW1234567891"), 0);       // another console's number
    CHECK_EQ(check(t, "1A2B-3C4D-5E6F-7082", SERIAL), 0); // another console or memory card
    n = signed_text(t, sizeof(t), text, "\n[message]\nid = 1\n");
    CHECK_EQ(check(t, ME, SERIAL), n); // only what is signed counts
    n = signed_text(t, sizeof(t), text, "feature = files\n");
    CHECK_EQ(check(t, ME, SERIAL), n);
    n = signed_text(t, sizeof(t), UNLOCKED, "");
    CHECK_EQ(check(t, ME, SERIAL), n); // a DS is known by its DS Medic ID alone
    signed_text(t, sizeof(t), "[unlocked]\ntester = yes\n", "");
    CHECK_EQ(check(t, ME, SERIAL), 0); // for nobody
    signed_text(t, sizeof(t), "tester = yes\ndevice = " ME "\n", "");
    CHECK_EQ(check(t, ME, SERIAL), 0); // another kind of text
}

static void test_changed_answer(void)
{
    char t[600], good[600];
    size_t n = signed_text(good, sizeof(good), UNLOCKED, "");
    for (size_t i = 0; i < n; i++) // any letter
    {
        memcpy(t, good, sizeof(t));
        t[i] ^= 1;
        CHECK_EQ(check(t, ME, ""), 0);
    }
    for (size_t i = 0; i < n; i++) // cut off
        CHECK_EQ(dm_unlock_signed(good, i, g_key, ME, ""), 0);
    // a feature more, by hand
    snprintf(t, sizeof(t), "[unlocked]\nfeature = files\n%s", good + strlen("[unlocked]\n"));
    CHECK_EQ(check(t, ME, ""), 0);
    CHECK_EQ(check(UNLOCKED, ME, ""), 0); // no signature
    CHECK_EQ(check("", ME, ""), 0);
    g_key[0] ^= 1; // another server
    CHECK_EQ(check(good, ME, ""), 0);
}

const tt_case unlock_tests[] = {
    TT_CASE(test_feature_names),
    TT_CASE(test_hello),
    TT_CASE(test_unlock_answer),
    TT_CASE(test_signature),
    TT_CASE(test_signed_answer),
    TT_CASE(test_changed_answer),
    { NULL, NULL },
};
