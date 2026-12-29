// DS Medic - tiny unit test framework for the host test runner.
// SPDX-License-Identifier: MIT
#ifndef TT_H
#define TT_H

#include <stdio.h>
#include <string.h>

extern int tt_failures;
extern int tt_checks;
extern const char *tt_current;

#define CHECK(cond)                                                                                                   \
    do                                                                                                                \
    {                                                                                                                 \
        tt_checks++;                                                                                                  \
        if (!(cond))                                                                                                  \
        {                                                                                                             \
            tt_failures++;                                                                                            \
            fprintf(stderr, "  FAIL %s:%d [%s]: %s\n", __FILE__, __LINE__, tt_current, #cond);                        \
        }                                                                                                             \
    } while (0)

#define CHECK_EQ(a, b)                                                                                                \
    do                                                                                                                \
    {                                                                                                                 \
        long long _a = (long long)(a), _b = (long long)(b);                                                           \
        tt_checks++;                                                                                                  \
        if (_a != _b)                                                                                                 \
        {                                                                                                             \
            tt_failures++;                                                                                            \
            fprintf(stderr, "  FAIL %s:%d [%s]: %s == %s (%lld != %lld)\n", __FILE__, __LINE__, tt_current, #a, #b, \
                    _a, _b);                                                                                          \
        }                                                                                                             \
    } while (0)

#define CHECK_STR(a, b)                                                                                               \
    do                                                                                                                \
    {                                                                                                                 \
        const char *_a = (a), *_b = (b);                                                                              \
        tt_checks++;                                                                                                  \
        if (strcmp(_a, _b) != 0)                                                                                      \
        {                                                                                                             \
            tt_failures++;                                                                                            \
            fprintf(stderr, "  FAIL %s:%d [%s]: %s == \"%s\" (got \"%s\")\n", __FILE__, __LINE__, tt_current, #a,  \
                    _b, _a);                                                                                          \
        }                                                                                                             \
    } while (0)

typedef void (*tt_fn)(void);
typedef struct
{
    const char *name;
    tt_fn fn;
} tt_case;

#define TT_CASE(fn) { #fn, fn }

// Shared helpers (tests/unit/helpers.c)
#include "dm_common.h"
#include "report.h"

typedef struct
{
    FILE *f;
    uint8_t *mem;       // when loaded into RAM
    uint64_t size;
    uint32_t bad_lo, bad_hi; // sectors [bad_lo, bad_hi) fail to read
    uint32_t reads;
    int npatch;
    uint32_t patch_lba[16];
    uint8_t patch[16][512];
} tt_img;

void tt_img_patch(tt_img *img, uint32_t lba, const uint8_t data[512]);

bool tt_img_open(tt_img *img, const char *path, bool to_ram);
void tt_img_close(tt_img *img);
void tt_img_bd(tt_img *img, dm_blockdev *bd);
const char *tt_path(const char *name); // build/testimg/<name>
// Finds a line in a section whose text contains needle; returns its status or -1.
int tt_find(const dm_section *s, const char *needle);
void tt_dump(const dm_section *s);

// A progress callback that stops at its Nth call, as B does. "Done" comes after the work: nothing is left to stop.
typedef struct
{
    int calls, stop_at;
    bool stopped;
} tt_stop;
void tt_time_passes(uint64_t us); // dm_time_us() goes on by so much
bool tt_stop_cb(void *ctx, int pct, const char *what);

#endif
