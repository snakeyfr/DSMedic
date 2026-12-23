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
} dm_line;

typedef struct
{
    char id[16];
    char title[40];
    dm_status status; // worst status of counted lines (after sec_finish)
    int score;        // 0..100, or -1 when not scored
    int weight;       // weight in the overall health score
    bool ran;
    bool scored;
    bool skipped; // it ran, but checked nothing: stopped, or not possible here (after sec_finish)
    uint32_t run_ms;
    int n_pass, n_warn, n_fail;
    dm_line *lines;
    int nlines, cap;
    char summary[64]; // one-line verdict shown in menus
    char *summary_shown; // in the console's language; NULL: it is the same
} dm_section;

#define DM_KV_COL 15 // value column for LN_KV lines

void sec_init(dm_section *s, const char *id, const char *title, int weight);
void sec_clear(dm_section *s); // frees lines, keeps id/title/weight
void sec_free(dm_section *s);

void sec_add(dm_section *s, dm_status st, dm_linekind kind, const char *fmt, ...) DM_PRINTF(4, 5);
void sec_head(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_text(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_note(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_kv(dm_section *s, dm_status st, const char *key, const char *fmt, ...) DM_PRINTF(4, 5);
void sec_set_kv(dm_section *s, const char *key, const char *fmt, ...) DM_PRINTF(3, 4); // a new value, if the key is there
void sec_bar(dm_section *s, dm_status st, int percent, const char *fmt, ...) DM_PRINTF(4, 5);

// Status lines that also adjust the score.
void sec_pass(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_info(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_warn(dm_section *s, int penalty, const char *fmt, ...) DM_PRINTF(3, 4);
void sec_fail(dm_section *s, int penalty, const char *fmt, ...) DM_PRINTF(3, 4);
void sec_skip(dm_section *s, const char *fmt, ...) DM_PRINTF(2, 3);
void sec_penalty(dm_section *s, int penalty);
void sec_unscored(dm_section *s); // section is informational only
// A test of several parts was stopped by the user. What it found wrong so far
// stays, with its score. Without that it has no result: the good parts say
// nothing about the others.
void sec_stopped(dm_section *s, const char *what);

// Computes status/score/summary. Call once the module is done.
void sec_finish(dm_section *s);

const char *dm_status_tag(dm_status st);   // "PASS", "WARN", ...
const char *dm_verdict(int score);         // "EXCELLENT", ...
const char *dm_verdict_hint(int score);    // longer explanation

// Adds the lines of src to dst.
void sec_copy_lines(dm_section *dst, const dm_section *src);

// For the screen: a line's text and the summary in the console's language.
// Reports and everything that is sent use the English ones.
const char *dm_line_shown(const dm_line *l, int *keylen);
const char *sec_summary_shown(const dm_section *s);
// Another language was chosen: what is left in the old one goes.
void sec_forget_shown(dm_section *s);

// Overall health score: weighted mean of scored sections that ran.
// Returns -1 when nothing scored ran.
int dm_overall_score(dm_section *const *secs, int n, int *worst_fail_count);

#endif // DM_REPORT_H
