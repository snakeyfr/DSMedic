// DS Medic - unit tests: the check for bad blocks, on a made-up NAND whose chip
// does not give everything back.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "nandblocks.h"
#include "tt.h"

// ---- the chip: which sectors it fails at, and how

static struct
{
    uint32_t bad[60], count[60]; // never readable
    int nbad;
    uint32_t shaky;  // fails once
    uint32_t ahead;  // reads that end right before this sector work, but the chip reports an error
    uint32_t answer; // what it says when it fails
    uint32_t most;   // more sectors at once do not work
    uint32_t slow;   // this one takes 50 ms longer
    uint32_t always; // in every answer
    uint32_t reads;
    bool end;        // "out of range" after the last sector, as real chips do
} chip;

static void bad_at(uint32_t sector, uint32_t count)
{
    chip.bad[chip.nbad] = sector;
    chip.count[chip.nbad++] = count;
}

static bool no_data(void)
{
    tt_time_passes(1000000); // that long the driver waits
    return false;
}

static bool chip_read(uint32_t sector, uint32_t count, void *buf, uint32_t *status)
{
    chip.reads++;
    tt_time_passes(count * 40); // 12.5 MB/s
    CHECK_EQ((uintptr_t)buf % 32, 0);
    CHECK(count > 0 && count <= DM_BLOCK_SECTORS);
    memset(buf, 0x5A, count * 512);
    if (count > chip.most)
        return no_data();
    for (int i = 0; i < chip.nbad; i++)
        if (sector < chip.bad[i] + chip.count[i] && sector + count > chip.bad[i])
        {
            *status = chip.answer;
            return no_data();
        }
    if (chip.shaky && sector <= chip.shaky && sector + count > chip.shaky)
    {
        chip.shaky = 0;
        return no_data();
    }
    if (chip.slow && sector <= chip.slow && sector + count > chip.slow)
        tt_time_passes(50000);
    if (chip.ahead && count > 1 && sector + count == chip.ahead)
        *status = DM_CHIP_ECC_FAILED | 0xB00;
    if (chip.end && sector + count == DM_DSI_NAND_240)
        *status = 0x80000B00;
    *status |= chip.always;
    return true;
}

// ---- the NAND: its files are looked up in a test image

static tt_img g_img;
static dm_blockdev g_bd;
static dm_nand *g_nand;
static dm_blocks *g_b;

static bool begin(void)
{
    memset(&chip, 0, sizeof(chip));
    chip.answer = DM_CHIP_ECC_FAILED | 0xB00; // in its "data" state, as after a read that stopped
    chip.most = DM_BLOCK_SECTORS;
    if (g_nand)
        return true;
    g_nand = malloc(sizeof(*g_nand));
    g_b = malloc(sizeof(*g_b));
    if (!tt_img_open(&g_img, tt_path("dsinand.img"), false))
        return false;
    tt_img_bd(&g_img, &g_bd);
    const dm_nand_opts quick = { 0 };
    return dm_nand_analyze(g_nand, &g_bd, NULL, &quick) && g_nand->main_rc == DM_FAT_OK && g_nand->photo_rc == DM_FAT_OK;
}

static uint32_t cluster_of(dm_fat *v, const char *path)
{
    dm_fat_dirent e;
    CHECK(dm_fat_lookup(v, path, &e));
    return e.cluster;
}

// The first of n free clusters in a row that lie in one block, far behind the files.
static uint32_t free_clusters(dm_fat *v, uint32_t after, uint32_t n)
{
    for (uint32_t c = after, len = 0; dm_fat_clus_ok(v, c); c++)
    {
        len = dm_fat_next(v, c, 0) == 0 ? len + 1 : 0;
        const uint32_t first = c + 1 - n;
        if (len >= n && dm_fat_clus_lba(v, first) / DM_BLOCK_SECTORS == (dm_fat_clus_lba(v, c + 1) - 1) / DM_BLOCK_SECTORS)
            return first;
    }
    CHECK(0);
    return 2;
}

// Reads the NAND and finds a line of the result: its status, or -1.
static dm_section g_s;

static void check(void)
{
    CHECK(dm_blocks_read(g_b, g_nand, chip_read, NULL, NULL));
    sec_free(&g_s);
    sec_init(&g_s, "nand", "NAND Health");
    dm_blocks_report(g_b, &g_s);
    sec_finish(&g_s);
}

static void line(dm_status st, const char *fmt, uint32_t block)
{
    char t[160];
    snprintf(t, sizeof(t), fmt, (unsigned long)block);
    const int got = tt_find(&g_s, t);
    if (got != (int)st)
    {
        fprintf(stderr, "  not as wanted (%s): %s\n", dm_status_tag(st), t);
        tt_dump(&g_s);
    }
    CHECK_EQ(got, st);
}

// The health in the result, in %, -1 when it has none.
static int health_shown(void)
{
    for (int i = 0; i < g_s.nlines; i++)
        if (g_s.lines[i].kind == LN_BAR)
            return g_s.lines[i].bar;
    return -1;
}

static void test_blocks_healthy(void)
{
    CHECK(begin());
    chip.end = true;
    check();
    CHECK_EQ(g_b->total, 1920);
    CHECK_EQ(g_b->done, 1920);
    CHECK_EQ(g_b->bad + g_b->second_try, 0);
    CHECK_EQ(chip.reads, 1920);
    for (uint32_t i = 0; i < g_b->total; i++)
        CHECK_EQ(g_b->state[i], DM_BLOCK_GOOD);
    line(ST_PASS, "Bad blocks: 0 of 1920", 0);
    line(ST_NONE, "Read: 240.0 MB, 1920 blocks of 128 KB", 0);
    CHECK_EQ(health_shown(), 100);
    CHECK_EQ(g_s.status, ST_PASS);
    CHECK(tt_find(&g_s, "Chip's answer") < 0);
}

static void test_blocks_other_size(void)
{
    CHECK(begin());
    g_bd.num_sectors = DM_DSI_NAND_245;
    check();
    CHECK_EQ(g_b->total, 1964);
    CHECK_EQ(g_b->total, DM_BLOCKS_MAX);
    line(ST_PASS, "Bad blocks: 0 of 1964", 0);
    // a bigger chip in place of the DSi's own: only the part that the DSi uses
    g_bd.num_sectors = 0x80000;
    check();
    CHECK(g_b->total >= (DM_DSI_P1_LBA + DM_DSI_P1_SIZE) / DM_BLOCK_SECTORS && g_b->total <= 1920);
    g_bd.num_sectors = DM_DSI_NAND_240;
}

static void test_blocks_bad_in_file(void)
{
    CHECK(begin());
    dm_fat *v = &g_nand->main;
    const uint32_t c = cluster_of(v, "/sys/HWINFO_S.dat"), lba = dm_fat_clus_lba(v, c), block = (lba + 5) / DM_BLOCK_SECTORS;
    bad_at(lba + 5, 1);
    check();
    CHECK_EQ(g_b->bad, 1);
    CHECK_EQ(g_b->state[block], DM_BLOCK_BAD);
    CHECK_EQ(g_b->list[0].block, block);
    CHECK_EQ(g_b->list[0].status, chip.answer);
    CHECK_EQ(g_b->list[0].files, 1);
    CHECK_STR(g_b->list[0].file, "/sys/HWINFO_S.dat");
    line(ST_PASS, "Bad blocks: 1 of 1920", 0); // one is normal, but the file on it is a finding of its own
    line(ST_WARN, "A file is on a bad block", 0);
    line(ST_NONE, "Block %lu: /sys/HWINFO_S.dat", block);
    CHECK_EQ(g_s.n_warn, 1); // however many lines tell of it
    CHECK_EQ(g_s.n_fail, 0);
    CHECK_EQ(health_shown(), 99);
    line(ST_NONE, "Chip's answer: its error correction failed", 0);

    // the same sector, but the file and its neighbours in the block are free: nothing is lost
    CHECK(begin());
    chip.answer = 0;
    bad_at(dm_fat_clus_lba(v, free_clusters(v, 6000, 1)), 1);
    check();
    CHECK_EQ(g_b->list[0].loss, DM_LOST_NOTHING);
    line(ST_PASS, "Bad blocks: 1 of 1920", 0);
    line(ST_NONE, "Block %lu: nothing is stored on it", g_b->list[0].block);
    line(ST_NONE, "Chip's answer: none", 0);
    line(ST_NONE, "That is normal", 0);
    CHECK_EQ(g_s.status, ST_PASS);
}

// A whole block fails: every file and folder with a part on it is hit, and a long file counts once.
static void test_blocks_whole_block(void)
{
    CHECK(begin());
    dm_fat *v = &g_nand->main;
    const uint32_t block = v->data_lba / DM_BLOCK_SECTORS + 1; // the first one with nothing but files
    bad_at(block * DM_BLOCK_SECTORS, DM_BLOCK_SECTORS);
    check();
    CHECK_EQ(g_b->bad, 1);
    CHECK_EQ(g_b->list[0].loss, DM_LOST_FILE);
    CHECK(g_b->list[0].files > 2 && g_b->list[0].files < 20);
    CHECK(g_b->list[0].file[0] == '/');
    CHECK(chip.reads < 1920 + 15); // two tries for the first part, one for each of the others
    // a photo: the other partition
    CHECK(begin());
    v = &g_nand->photo;
    bad_at(dm_fat_clus_lba(v, cluster_of(v, "/photo/DCIM/100NIN02/HNI_0001.JPG")), 1);
    check();
    CHECK(g_b->list[0].photos);
    line(ST_NONE, "Block %lu: /photo/DCIM/100NIN02/HNI_0001.JPG", g_b->list[0].block);
}

// The parts of a block end where clusters end: a bad sector right before a file does not blame the file.
static void test_blocks_neighbours(void)
{
    CHECK(begin());
    dm_fat *v = &g_nand->main;
    // the last file cluster before free ones
    uint32_t c = 2;
    while (dm_fat_next(v, c, 0) == 0 || dm_fat_next(v, c + 1, 0) != 0)
        c++;
    const uint32_t lba = dm_fat_clus_lba(v, c + 1);
    bad_at(lba, 1); // the first sector of the free one
    check();
    CHECK_EQ(g_b->list[0].loss, DM_LOST_NOTHING);
    CHECK_EQ(g_b->list[0].sector, lba);
    CHECK(begin());
    bad_at(lba - 1, 1); // the last one of the file
    check();
    CHECK_EQ(g_b->list[0].loss, DM_LOST_FILE);
}

// Two bad blocks are normal and hardly count: 98%. One more is a small warning.
static void test_blocks_a_few_and_more(void)
{
    CHECK(begin());
    const uint32_t lba = dm_fat_clus_lba(&g_nand->main, free_clusters(&g_nand->main, 8000, 1));
    bad_at(lba, 1);
    bad_at(lba + DM_BLOCK_SECTORS, 1);
    check();
    CHECK_EQ(g_b->bad, 2);
    line(ST_PASS, "Bad blocks: 2 of 1920", 0);
    line(ST_NONE, "That is normal", 0);
    CHECK_EQ(g_s.status, ST_PASS);
    CHECK_EQ(health_shown(), 98);

    bad_at(lba + 2 * DM_BLOCK_SECTORS, 1);
    check();
    line(ST_WARN, "Bad blocks: 3 of 1920", 0);
    line(ST_NONE, "One or two are normal", 0);
    line(ST_NONE, "Nothing is stored there, so nothing is lost", 0);
    CHECK_EQ(g_s.n_fail, 0);
    CHECK_EQ(health_shown(), 97);
}

static void test_blocks_important_places(void)
{
    static const struct
    {
        uint32_t sector;
        dm_block_loss loss;
        const char *text; // the line of the block
    } k[] = {
        { 0, DM_LOST_START, "Block 0: the program that starts the DSi" },
        { DM_DSI_BOOT_END - 1, DM_LOST_START, "Block 2: the program that starts the DSi" },
        { DM_DSI_BOOT_END, DM_LOST_NOTHING, "Block 2: nothing is stored on it" },
        { DM_DSI_P0_LBA - 1, DM_LOST_NOTHING, "Block 8: nothing is stored on it" },
        { DM_DSI_P0_LBA, DM_LOST_TABLE, "Block 8: the file table of the system" },
        { DM_DSI_P1_LBA, DM_LOST_TABLE, "Block 1656: the file table of the photos" },
        { DM_DSI_P1_LBA + 1, DM_LOST_NOTHING, "Block 1656: nothing is stored on it" }, // reserved
        { DM_DSI_NAND_240 - 1, DM_LOST_NOTHING, "Block 1919: nothing is stored on it" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        CHECK(begin());
        bad_at(k[i].sector, 1);
        check();
        CHECK_EQ(g_b->bad, 1);
        CHECK_EQ(g_b->list[0].loss, k[i].loss);
        line(ST_PASS, "Bad blocks: 1 of 1920", 0);
        line(ST_NONE, k[i].text, 0);
        CHECK_EQ(g_s.status, k[i].loss ? ST_FAIL : ST_PASS);
    }
    // the tables: the first sector of the first one, the last one of the second, and the last one of the top folder
    CHECK(begin());
    const dm_fat *p = &g_nand->photo;
    const uint32_t tables[] = { p->fat_lba, p->fat_lba + 2 * p->fat_size - 1, p->data_lba - 1 };
    for (size_t i = 0; i < DM_ARRAY_LEN(tables); i++)
    {
        CHECK(begin());
        bad_at(tables[i], 1);
        check();
        CHECK_EQ(g_b->list[0].loss, DM_LOST_TABLE);
        CHECK(g_b->list[0].photos);
    }
    // the last sectors of a partition, too few for another cluster
    CHECK(begin());
    const dm_fat *v = &g_nand->main;
    const uint32_t end = dm_fat_clus_lba(v, v->num_clusters + 2);
    if (end < v->part_lba + v->part_sectors)
    {
        bad_at(end, 1);
        check();
        CHECK_EQ(g_b->list[0].loss, DM_LOST_NOTHING);
    }
}

static void test_blocks_partition_not_opened(void)
{
    CHECK(begin());
    const int was = g_nand->main_rc;
    g_nand->main_rc = DM_FAT_E_IO;
    bad_at(DM_DSI_P0_LBA + 0x2000, 1);
    check();
    CHECK_EQ(g_b->list[0].loss, DM_LOST_UNKNOWN);
    line(ST_NONE, "Block %lu: not known what is on it", g_b->list[0].block);
    line(ST_WARN, "Not known what is on a bad block", 0);
    g_nand->main_rc = was;
}

// The file table itself cannot be read. The second one says the same. Without it, nobody can tell which files are hit,
// and it is not tried over and over.
static void test_blocks_no_file_table(void)
{
    CHECK(begin());
    dm_fat *v = &g_nand->main;
    const uint32_t lba = dm_fat_clus_lba(v, cluster_of(v, "/sys/HWINFO_S.dat"));
    for (uint32_t tables = 1; tables <= 2; tables++)
    {
        CHECK(begin());
        dm_fat_drop_cache(v);
        g_img.bad_lo = v->fat_lba;
        g_img.bad_hi = v->fat_lba + (tables - 1) * v->fat_size + 4;
        const uint32_t reads = g_img.reads;
        bad_at(v->fat_lba, 4);
        bad_at(lba, 1);
        check();
        CHECK_EQ(g_b->bad, 2);
        CHECK_EQ(dm_blocks_loss(g_b), DM_LOST_TABLE);
        CHECK_EQ(g_b->list[1].loss, tables == 1 ? DM_LOST_FILE : DM_LOST_UNKNOWN);
        if (tables == 1)
            line(ST_NONE, "Block %lu: /sys/HWINFO_S.dat", g_b->list[1].block);
        else
            CHECK(g_img.reads - reads < 10);
        v->active_copy = 0;
    }
    g_img.bad_lo = g_img.bad_hi = 0;
    dm_fat_drop_cache(v);
}

static void test_blocks_second_try(void)
{
    CHECK(begin());
    chip.shaky = 700 * DM_BLOCK_SECTORS + 77;
    check();
    CHECK_EQ(g_b->bad, 0);
    CHECK_EQ(g_b->second_try, 1);
    CHECK_EQ(g_b->state[700], DM_BLOCK_SECOND_TRY);
    line(ST_PASS, "Bad blocks: 0 of 1920", 0);
    line(ST_INFO, "1 block could only be read the second time", 0);
    CHECK_EQ(g_s.n_warn + g_s.n_fail, 0);

    // All of the data came, but the chip reports an error: it read ahead into the next block, which is the bad one.
    CHECK(begin());
    chip.ahead = 1300 * DM_BLOCK_SECTORS;
    bad_at(chip.ahead, 1);
    check();
    CHECK_EQ(g_b->bad, 1);
    CHECK_EQ(g_b->list[0].block, 1300);
    CHECK_EQ(g_b->state[1299], DM_BLOCK_SECOND_TRY);
}

// Nobody has run this on every DSi. If whole blocks fail there and their parts do not, it is not the blocks.
static void test_blocks_in_parts(void)
{
    for (int i = 0; i < 2; i++)
    {
        CHECK(begin());
        if (i)
            chip.always = DM_CHIP_ERRORS;
        else
            chip.most = 200;
        dm_fat *v = &g_nand->main;
        const uint32_t lba = dm_fat_clus_lba(v, cluster_of(v, "/sys/HWINFO_S.dat"));
        bad_at(lba, 1);
        chip.shaky = 700 * DM_BLOCK_SECTORS + 77;
        check();
        CHECK(g_b->in_parts);
        CHECK_EQ(g_b->bad, 1);
        CHECK_EQ(g_b->second_try, 1);
        CHECK_EQ(g_b->state[700], DM_BLOCK_SECOND_TRY);
        CHECK_EQ(g_b->state[0], DM_BLOCK_GOOD);
        CHECK_STR(g_b->list[0].file, "/sys/HWINFO_S.dat");
        line(ST_WARN, "A file is on a bad block", 0);
        line(ST_NONE, "1920 blocks of 128 KB, in parts", 0);
    }
    // three in a row can be chance
    CHECK(begin());
    chip.ahead = 1300 * DM_BLOCK_SECTORS;
    check();
    CHECK(!g_b->in_parts);
    CHECK_EQ(g_b->second_try, 1);
}

static void test_blocks_stopped(void)
{
    CHECK(begin());
    tt_stop st = { 0, 101, false };
    CHECK(dm_blocks_read(g_b, g_nand, chip_read, tt_stop_cb, &st));
    CHECK(g_b->stopped);
    CHECK_EQ(g_b->done, 100);
    sec_free(&g_s);
    sec_init(&g_s, "nand", "NAND Health");
    dm_blocks_report(g_b, &g_s);
    line(ST_INFO, "Bad blocks: 0 in the first 100 of 1920", 0);
    CHECK_EQ(health_shown(), -1); // nobody knows about the others
    // at once: there is no result
    st = (tt_stop){ 0, 1, false };
    CHECK(!dm_blocks_read(g_b, g_nand, chip_read, tt_stop_cb, &st));
    sec_free(&g_s);
    dm_blocks_report(g_b, &g_s);
    line(ST_SKIP, "Not checked for bad blocks", 0);
    sec_free(&g_s);
    dm_blocks_report(NULL, &g_s);
    line(ST_SKIP, "Not enough memory to look for bad blocks", 0);
    // while a bad block is read again: what was found counts
    CHECK(begin());
    bad_at(10 * DM_BLOCK_SECTORS, DM_BLOCK_SECTORS);
    st = (tt_stop){ 0, 13, false }; // the start, ten blocks, two parts
    CHECK(dm_blocks_read(g_b, g_nand, chip_read, tt_stop_cb, &st));
    CHECK_EQ(g_b->done, 11);
    CHECK_EQ(g_b->bad, 1);
    CHECK_EQ(st.calls, 13);
}

static void test_blocks_gives_up(void)
{
    CHECK(begin());
    bad_at(1000 * DM_BLOCK_SECTORS, 300 * DM_BLOCK_SECTORS);
    check();
    CHECK(g_b->gave_up);
    CHECK_EQ(g_b->bad, DM_BLOCKS_GIVE_UP);
    CHECK_EQ(g_b->done, 1000 + DM_BLOCKS_GIVE_UP);
    line(ST_FAIL, "Bad blocks: 50 in the first 1050 of 1920", 0);
    line(ST_NONE, "DS Medic stopped there", 0);
    CHECK_EQ(health_shown(), -1);
    line(ST_NONE, "and 42 more", 0);
    CHECK_EQ(g_b->state[1000 + DM_BLOCKS_GIVE_UP], DM_BLOCK_UNREAD);
    // the NAND does not answer at all: that is clear much sooner
    CHECK(begin());
    chip.most = 0;
    check();
    CHECK(g_b->gave_up);
    CHECK_EQ(g_b->bad, 4);
    line(ST_FAIL, "Bad blocks: 4 in the first 4 of 1920", 0);
}

// The speed is that of the good blocks, and a failing chip does not keep anybody waiting for longer than it must.
static void test_blocks_time(void)
{
    CHECK(begin());
    chip.slow = 900 * DM_BLOCK_SECTORS + 3;
    bad_at(1000 * DM_BLOCK_SECTORS, 300 * DM_BLOCK_SECTORS); // nothing is stored there
    uint64_t start = dm_time_us();
    check();
    uint32_t s = (uint32_t)((dm_time_us() - start) / 1000000);
    CHECK_EQ(g_b->bad, DM_BLOCKS_GIVE_UP);
    CHECK(s >= 3 * DM_BLOCKS_GIVE_UP && s < 3 * DM_BLOCKS_GIVE_UP + 20); // the block once, and its first part twice
    CHECK_EQ(g_b->timed, 1000);
    CHECK_EQ(g_b->slowest, 900);
    line(ST_NONE, "Slowest block: 60 ms (no. 900), on average 10 ms", 0);
    const uint32_t speed = (uint32_t)((uint64_t)g_b->timed * 128 * 1000000 / g_b->us);
    CHECK(speed > 12000 && speed < 12600);

    // a block full of files: all of its parts are tried
    CHECK(begin());
    bad_at((g_nand->main.data_lba / DM_BLOCK_SECTORS + 1) * DM_BLOCK_SECTORS, DM_BLOCK_SECTORS);
    start = dm_time_us();
    check();
    s = (uint32_t)((dm_time_us() - start) / 1000000);
    CHECK(s >= 19 && s < 19 + 13); // 19.6 s for the good ones
}

static void test_blocks_end(void) // the last one: gives back what they all used
{
    sec_free(&g_s);
    free(g_nand);
    free(g_b);
    g_nand = NULL;
    g_b = NULL;
    tt_img_close(&g_img);
}

const tt_case blocks_tests[] = {
    TT_CASE(test_blocks_healthy),
    TT_CASE(test_blocks_other_size),
    TT_CASE(test_blocks_bad_in_file),
    TT_CASE(test_blocks_whole_block),
    TT_CASE(test_blocks_neighbours),
    TT_CASE(test_blocks_a_few_and_more),
    TT_CASE(test_blocks_important_places),
    TT_CASE(test_blocks_partition_not_opened),
    TT_CASE(test_blocks_no_file_table),
    TT_CASE(test_blocks_second_try),
    TT_CASE(test_blocks_in_parts),
    TT_CASE(test_blocks_stopped),
    TT_CASE(test_blocks_gives_up),
    TT_CASE(test_blocks_time),
    TT_CASE(test_blocks_end),
    { NULL, NULL },
};
