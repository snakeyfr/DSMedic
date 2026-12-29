// DS Medic - result model: every diagnostic module fills one dm_section.
// SPDX-License-Identifier: MIT
#ifndef DM_REPORT_H
#define DM_REPORT_H

#include "dm_common.h"

typedef enum
{
    ST_NONE = 0, // plain text, no status icon
    ST_PASS,
    ST_INFO,
    ST_WARN,
    ST_FAIL,
    ST_SKIP,
} dm_status;

typedef enum
{
    LN_TEXT = 0, // free text (may carry a status)
    LN_HEAD,     // sub-heading
    LN_KV,       // "Key: value" pair, value column aligned
    LN_NOTE,     // indented hint / explanation
    LN_BAR,      // progress bar: value 0..100 stored in 'bar'
} dm_linekind;

typedef struct
{
    uint8_t status; // dm_status
    uint8_t kind;   // dm_linekind
    uint8_t bar;    // LN_BAR percentage
    uint8_t keylen; // LN_KV: length of key part inside text
    char *text;
    char *shown; // the text in the console's language; NULL: it is the same (lang.h)
    uint8_t shown_keylen;
    uint8_t tall; // how many rows of pixels it needs on the screen (src/app/ui/facts.c)
} dm_line;

typedef struct
{
    char id[16];
    char title[40];
    dm_status status; // the worst of its lines (after sec_finish)
    bool ran;
    bool skipped; // it ran, but checked nothing: stopped, or not possible here (after sec_finish)
    bool lost;    // there was no memory for some of its lines
    uint32_t run_ms;
    int n_pass, n_warn, n_fail;
    dm_line *lines;
    int nlines, cap;
    const char *about; // what it is about, for the top screen (NULL: the catalogue of the tests says it)
    char summary[64]; // the result in a few words, shown in menus
    char *summary_shown; // in the console's language; NULL: it is the same
} dm_section;

#define DM_KV_COL 15 // value column for LN_KV lines

void sec_init(dm_section *s, const char *id, const char *title);
void sec_clear(dm_section *s); // frees the lines, keeps id and title
void sec_free(dm_section *s);

void sec_add(dm_section *s, dm_status st, dm_linekind kind, const char *fmt, ...) DM_PRINTF(4, 5);
void sec_head(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_text(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_note(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_kv(dm_section *s, dm_status st, const char *key, const char *fmt, ...) DM_PRINTF(4, 5);
void sec_set_kv(dm_section *s, const char *key, const char *fmt, ...) DM_PRINTF(3, 4); // a new value, if the key is there
void sec_bar(dm_section *s, dm_status st, int percent, const char *fmt, ...) DM_PRINTF(4, 5);

// Lines with a result.
void sec_pass(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_info(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_warn(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_fail(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_no_memory(dm_section *s); // the check could not do everything: its result must not look fine
void sec_skip(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
// A test of several parts was stopped by the user. What it found wrong so far
// stays. Without that it has no result: the good parts say nothing about the
// others.
void sec_stopped(dm_section *s, const char *what);

// Works out the status and the summary. Call it once the check is done.
void sec_finish(dm_section *s);

const char *dm_status_tag(dm_status st); // "PASS", "WARN", ...

// Adds the lines of src to dst.
void sec_copy_lines(dm_section *dst, const dm_section *src);

// For the screen: a line's text and the summary in the console's language.
// Reports and everything that is sent use the English ones.
const char *dm_line_shown(const dm_line *l, int *keylen);
const char *sec_summary_shown(const dm_section *s);
// Another language was chosen: what is left in the old one goes.
void sec_forget_shown(dm_section *s);

// How several checks ended. There is no score over everything on purpose:
// nobody can say how many points a wrong clock is worth against a bad sector.
typedef struct
{
    int good; // nothing wrong was found
    int look; // the worst it found is a warning
    int bad;  // something failed
} dm_counts;
// Checks that did not run, or could not check anything, are not counted, and
// neither are the pages of System Info ("i_..."), which only list facts.
dm_counts dm_count_results(dm_section *const *secs, int n);

#endif // DM_REPORT_H
