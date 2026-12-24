// DS Medic - tests with broken data.
//
// Everything that DS Medic reads can be damaged, cut off or made by somebody
// else: memory cards, the DSi's NAND, the firmware chip, game cards, settings
// files and answers from the network. These programs feed it such data,
// thousands of times a second. libFuzzer (part of clang) makes it up: it keeps
// changing what reaches code that nothing has reached before.
//
//   disks.c     broken file systems, on cards and in the NAND, and what each
//               repair makes of them
//   lists.c     texts: settings, logs, and the lists from the server
//   network.c   answers from the network, whole and in pieces, and what may
//               never be in a report
//   files.c     the firmware chip, game cards and programs, packed data
//   main.c      picks one of them
//   run.py      runs them all, with something sound to start from
//
// A test fails when the program crashes, reads or writes where it must not,
// takes too long, or when a MUST() is not true.
// SPDX-License-Identifier: MIT
#ifndef FUZZ_H
#define FUZZ_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dm_common.h"
#include "report.h"

#define MUST(cond)                                                                                                    \
    do                                                                                                                \
    {                                                                                                                 \
        if (!(cond))                                                                                                  \
        {                                                                                                             \
            fprintf(stderr, "NOT TRUE: %s (%s:%d)\n", #cond, __FILE__, __LINE__);                                     \
            abort();                                                                                                  \
        }                                                                                                             \
    } while (0)

// The made-up data, taken piece by piece. After its end come zeros.
typedef struct
{
    const uint8_t *p;
    size_t left;
} pieces;

static inline uint8_t take8(pieces *d)
{
    if (!d->left)
        return 0;
    d->left--;
    return *d->p++;
}

static inline uint16_t take16(pieces *d)
{
    uint8_t lo = take8(d);
    return (uint16_t)(lo | take8(d) << 8);
}

static inline uint32_t take32(pieces *d)
{
    uint16_t lo = take16(d);
    return lo | (uint32_t)take16(d) << 16;
}

// Up to n bytes; returns how many there were.
static inline size_t take(pieces *d, void *out, size_t n)
{
    if (n > d->left)
        n = d->left;
    memcpy(out, d->p, n);
    d->p += n;
    d->left -= n;
    return n;
}

// All that is left, as a text of its own: anything past its end is noticed.
static inline char *take_text(pieces *d)
{
    char *t = malloc(d->left + 1);
    MUST(t != NULL);
    size_t n = take(d, t, d->left);
    t[n] = 0;
    return t;
}

// What every result has to be: one of the known results, and lines that are texts.
void look_at_section(dm_section *s);

void fuzz_card(const uint8_t *data, size_t n);
void fuzz_nand(const uint8_t *data, size_t n);
void fuzz_settings(const uint8_t *data, size_t n);
void fuzz_logs(const uint8_t *data, size_t n);
void fuzz_help(const uint8_t *data, size_t n);
void fuzz_tools(const uint8_t *data, size_t n);
void fuzz_answers(const uint8_t *data, size_t n);
void fuzz_http(const uint8_t *data, size_t n);
void fuzz_seal(const uint8_t *data, size_t n);
void fuzz_private(const uint8_t *data, size_t n);
void fuzz_firmware(const uint8_t *data, size_t n);
void fuzz_programs(const uint8_t *data, size_t n);
void fuzz_packed(const uint8_t *data, size_t n);

#endif // FUZZ_H
