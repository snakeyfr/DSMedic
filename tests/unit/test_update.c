// DS Medic - Updates: the branches, the lists of what is new, and version numbers.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include "update.h"

static void test_versions(void)
{
    CHECK(dm_version_ok("1.2.0"));
    CHECK(dm_version_ok("1"));
    CHECK(dm_version_ok("1.2.3.4"));
    CHECK(dm_version_ok("2026.12"));
    CHECK(!dm_version_ok(""));
    CHECK(!dm_version_ok(NULL));
    CHECK(!dm_version_ok("1..2"));
    CHECK(!dm_version_ok("1.2."));
    CHECK(!dm_version_ok(".1"));
    CHECK(!dm_version_ok("1.2.3.4.5"));
    CHECK(!dm_version_ok("12345.0"));
    CHECK(!dm_version_ok("1.2.0-beta"));
    CHECK(!dm_version_ok("v1.2"));

    CHECK(dm_version_cmp("1.10.0", "1.9.2") > 0);
    CHECK(dm_version_cmp("1.9.2", "1.10.0") < 0);
    CHECK_EQ(dm_version_cmp("1.2", "1.2.0"), 0);
    CHECK_EQ(dm_version_cmp("1.2.0", "1.2.0"), 0);
    CHECK(dm_version_cmp("1.2.0.1", "1.2.0") > 0); // a newer build of the same version
    CHECK(dm_version_cmp("2.0", "1.99.99") > 0);
    CHECK(dm_version_cmp("1.2.0", "junk") > 0); // a real version is newer than none
    CHECK(dm_version_cmp("junk", "1.2.0") < 0);
    CHECK_EQ(dm_version_cmp("junk", "also junk"), 0);

    // this copy: 1.4.0.2 is an update for the 1.4.0 that was built before it
    CHECK(dm_version_ok(DM_VERSION_FULL));
    CHECK(dm_version_cmp(DM_VERSION_FULL, DM_VERSION_STR) > 0);
}

static void test_branches(void)
{
    CHECK_EQ(dm_branch_read("main"), DM_BRANCH_MAIN);
    CHECK_EQ(dm_branch_read("beta"), DM_BRANCH_BETA);
    CHECK_EQ(dm_branch_read("tester"), DM_BRANCH_TESTER);
    CHECK_EQ(dm_branch_read("Beta"), DM_BRANCH_MAIN); // anything else
    CHECK_EQ(dm_branch_read(""), DM_BRANCH_MAIN);
    for (int b = 0; b < DM_BRANCH_COUNT; b++)
    {
        CHECK_EQ(dm_branch_read(dm_branch_id(b)), b);
        CHECK(dm_branch_name(b)[0] != 0);
    }
}

static const char k_list[] = "# made by make_update.py\r\n"
                             "[update]\r\n"
                             "version = 1.3.0\r\n"
                             "date = 2027-01-15\r\n"
                             "notes = Faster checks on big cards\r\n"
                             "notes = More flashcarts\x01 known\r\n"
                             "[file]\r\n"
                             "edition = twl\r\n"
                             "file = DSMedic_TWL.nds\r\n"
                             "size = 638976\r\n"
                             "sha1 = 00112233445566778899AABBCCDDEEFF00112233\r\n"
                             "[file]\r\n"
                             "edition = dspico\r\n"
                             "file = DSMedic_DSpico.nds\r\n"
                             "size = 639000\r\n"
                             "sha1 = 0123456789abcdef0123456789abcdef01234567\r\n"
                             "[file]\r\n"
                             "edition = flashcart\r\n"
                             "file = DSMedic_Flashcart.nds\r\n"
                             "size = 640000\r\n"
                             "sha1 = ffeeddccbbaa99887766554433221100ffeeddcc\r\n"
                             "future = ignored\r\n";

static void test_update_parse(void)
{
    static dm_update u;
    CHECK(dm_update_parse(&u, k_list, sizeof(k_list) - 1));
    CHECK_STR(u.version, "1.3.0");
    CHECK_STR(u.date, "2027-01-15");
    CHECK_EQ(u.branch, DM_BRANCH_MAIN);
    CHECK_EQ(u.nnotes, 2);
    CHECK_STR(u.notes[0], "Faster checks on big cards");
    CHECK_STR(u.notes[1], "More flashcarts known"); // control characters are left out
    CHECK_EQ(u.nfiles, 3);
    const dm_update_file *f = dm_update_file_for(&u, "twl");
    CHECK(f != NULL);
    if (f)
    {
        CHECK_STR(f->file, "DSMedic_TWL.nds");
        CHECK_EQ(f->size, 638976u);
        CHECK_EQ(f->sha1[0], 0x00);
        CHECK_EQ(f->sha1[10], 0xAA);
        CHECK_EQ(f->sha1[19], 0x33);
    }
    f = dm_update_file_for(&u, "flashcart");
    CHECK(f != NULL && f->size == 640000u && f->sha1[0] == 0xFF);
    f = dm_update_file_for(&u, "dspico");
    CHECK(f != NULL && f->size == 639000u && f->sha1[1] == 0x23 && !strcmp(f->file, "DSMedic_DSpico.nds"));
    CHECK(dm_update_file_for(&u, "other") == NULL);
    CHECK_STR(u.error, "");

    // a version for testers, whose files nobody can guess
    static const char tests_only[] = "[update]\nversion = 1.4.0\ndate    = 2027-02-01\nbranch  = tester\n"
                                     "[file]\nedition = twl\nfile    = 1.4.0/0123456789abcdef/DSMedic_TWL.nds\n"
                                     "size    = 10\nsha1    = 00112233445566778899aabbccddeeff00112233\n";
    CHECK(dm_update_parse(&u, tests_only, sizeof(tests_only) - 1));
    CHECK_EQ(u.branch, DM_BRANCH_TESTER);
    f = dm_update_file_for(&u, "twl");
    CHECK(f != NULL && !strcmp(f->file, "1.4.0/0123456789abcdef/DSMedic_TWL.nds"));

    // a broken [file] block is left out, and said why; the good one stays
    static const char one_bad[] = "[update]\nversion=1.3.0\n"
                                  "[file]\nedition=twl\nfile=../x.nds\nsize=10\nsha1=00112233445566778899aabbccddeeff00112233\n"
                                  "[file]\nedition=flashcart\nfile=f.nds\nsize=10\nsha1=00112233445566778899aabbccddeeff00112233\n";
    CHECK(dm_update_parse(&u, one_bad, sizeof(one_bad) - 1));
    CHECK_EQ(u.nfiles, 1);
    CHECK(dm_update_file_for(&u, "twl") == NULL);
    CHECK_STR(u.error, "a [file] block has a file name that is not allowed");

    static const char no_version[] = "[update]\nnotes=x\n[file]\nedition=twl\nfile=a.nds\nsize=1\n"
                                     "sha1=00112233445566778899aabbccddeeff00112233\n";
    CHECK(!dm_update_parse(&u, no_version, sizeof(no_version) - 1));
    CHECK_STR(u.error, "it has no version");
    static const char bad_version[] = "[update]\nversion=1.3.0-rc1\n";
    CHECK(!dm_update_parse(&u, bad_version, sizeof(bad_version) - 1));
    CHECK_STR(u.error, "its version is not a version number");
    static const char no_files[] = "[update]\nversion=1.3.0\n";
    CHECK(!dm_update_parse(&u, no_files, sizeof(no_files) - 1));
    CHECK_STR(u.error, "it lists no files");
    static const char no_sha[] = "[update]\nversion=1.3.0\n[file]\nedition=twl\nfile=a.nds\nsize=5\nsha1=abc\n";
    CHECK(!dm_update_parse(&u, no_sha, sizeof(no_sha) - 1));
    CHECK_STR(u.error, "a [file] block has a SHA-1 that is not 40 hex digits");
    static const char too_big[] = "[update]\nversion=1.3.0\n[file]\nedition=twl\nfile=a.nds\nsize=99999999\n"
                                  "sha1=00112233445566778899aabbccddeeff00112233\n";
    CHECK(!dm_update_parse(&u, too_big, sizeof(too_big) - 1));
    CHECK_STR(u.error, "a [file] block has a size that is not allowed");
    static const char no_edition[] = "[update]\nversion=1.3.0\n[file]\nfile=a.nds\nsize=5\n"
                                     "sha1=00112233445566778899aabbccddeeff00112233\n";
    CHECK(!dm_update_parse(&u, no_edition, sizeof(no_edition) - 1));
    CHECK_STR(u.error, "a [file] block has no edition");
    // something else entirely (an HTML error page)
    static const char html[] = "<html><body>Not here</body></html>";
    CHECK(!dm_update_parse(&u, html, sizeof(html) - 1));
    CHECK_STR(u.error, "it has no version");
    // more than 8 notes: the first 8 are kept
    static char many[600];
    int n = snprintf(many, sizeof(many), "[update]\nversion=2.0\n");
    for (int i = 0; i < 10; i++)
        n += snprintf(many + n, sizeof(many) - (size_t)n, "notes=note %d\n", i);
    n += snprintf(many + n, sizeof(many) - (size_t)n,
                  "[file]\nedition=twl\nfile=a.nds\nsize=5\nsha1=00112233445566778899aabbccddeeff00112233\n");
    CHECK(dm_update_parse(&u, many, (size_t)n));
    CHECK_EQ(u.nnotes, DM_UPDATE_NOTES);
    CHECK_STR(u.notes[7], "note 7");
}

const tt_case update_tests[] = {
    TT_CASE(test_versions),
    TT_CASE(test_branches),
    TT_CASE(test_update_parse),
    { NULL, NULL },
};
