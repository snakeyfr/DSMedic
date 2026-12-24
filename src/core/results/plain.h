// DS Medic - results in plain words: everyday names for the checks, one word
// for each result, and a few words for all of them.
// SPDX-License-Identifier: MIT
#ifndef DM_PLAIN_H
#define DM_PLAIN_H

#include <stddef.h>

#include "report.h"

// "storage" -> "Memory card", "nand" -> "Internal memory", ...; title for an
// id it does not know.
const char *dm_plain_name(const char *id, const char *title);

// PASS "Good", INFO "OK", WARN "Check this", FAIL "Problem", else "Not run".
const char *dm_plain_word(dm_status st);

// How several checks ended: "1 problem, 2 things to check". stopped: the user
// stopped them, so this is only what they had found by then.
void dm_plain_result(const dm_counts *c, bool stopped, char *out, size_t len);

// A result line made short and plain: the text before " - " or " (", at
// most max_chars characters (cut at a word, with "...").
void dm_plain_line(const char *line, size_t max_chars, char *out, size_t len);

// A web search for a problem, as a link a phone opens from a QR code:
// https://duckduckgo.com/?q=... Words that look like serial numbers or
// addresses (6+ digits, or hex with ':') are left out, and the query is cut
// at a word so the link fits in len. Returns the link's length (0: no room).
size_t dm_search_url(const char *query, char *out, size_t len);

#endif
