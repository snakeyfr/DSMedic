// DS Medic - the lists that the server sends are lines of plain text:
//
//   ; a comment (# too)
//   [block]
//   key = value
//
// fixes.c (help for problems), tools.c (tools to install), update.c (new
// versions) and unlock.c (unlocked features) all read them with this.
// SPDX-License-Identifier: MIT
#ifndef DM_TEXTLIST_H
#define DM_TEXTLIST_H

#include <stdbool.h>
#include <stddef.h>

typedef struct
{
    const char *p, *end; // what is still to be read
    char line[512];      // the line that key and value point into; a longer one is cut
    char *key;           // in small letters
    char *value;         // NULL: a new block begins, and key is its name
} dm_textlist;

// len bytes of text; a 0 before that ends it too.
void dm_textlist_open(dm_textlist *l, const char *text, size_t len);
// Goes on to the next line that says something. False at the end.
bool dm_textlist_next(dm_textlist *l);

// Values for the screen. Only what every font of the DS has is taken:
// punctuation that a PC writes in UTF-8 becomes plain, any other letter "?".

// A text of one line. What does not fit is cut at a word, with "..." after it.
void dm_textlist_line(char *dst, size_t cap, const char *value);
// Adds a line to a longer text: after a space, unless a line break came
// before it. "\n" in the value is a line break. When something was cut, *full
// is set, and nothing is added any more.
void dm_textlist_add(char *dst, size_t cap, const char *value, bool *full);

#endif // DM_TEXTLIST_H
