// DS Medic - its texts in the console's language.
//
// The code has every text in English, and so do all buffers, reports, logs and
// messages to the server. Only what is drawn is translated: the functions that
// draw text (src/app/ui/text.c) look it up with tr(). The other languages are
// tables from the English text to theirs: lang/*.po, made into
// build/gen/lang_data.c by tools/lang.py. What has no translation shows in
// English.
//
//   phrase(buf, len, "%d of %d", a, b)    snprintf for texts that people read:
//                                         buf gets the English text, and tr(buf)
//                                         knows its translation
//   phrase_add(buf, len, ", %s", s)       the same, behind the text in buf
//
// SPDX-License-Identifier: MIT
#ifndef DM_LANG_H
#define DM_LANG_H

#include <stdarg.h>

#include "dm_common.h"

typedef enum
{
    DM_LANG_EN, // the texts in the code
    DM_LANG_FR,
    DM_LANG_DE,
    DM_LANG_IT,
    DM_LANG_ES,
    DM_LANG_COUNT
} dm_lang;

// Unpacks a language's texts and uses them from now on. No memory: English.
void dm_lang_set(dm_lang l);
dm_lang dm_lang_now(void);

const char *dm_lang_id(dm_lang l);   // "en", "fr", ...
const char *dm_lang_name(dm_lang l); // "English", "Français", ... in the letters of the fonts
// The language for a language number of the firmware's settings.
dm_lang dm_lang_for_console(int number);

// The text in the language in use, or en itself. Good for the next few calls of
// phrase().
const char *tr(const char *en);

// A single word in small letters looks like a word for programs to
// tools/lang.py. This says that people read it.
#ifndef DM_LANG_EXTRACT
#define N_(word) word
#endif

// {1?day|days} is the first word when argument 1 is one, else the second (in
// French, the first also when it is zero).
//
// Texts among the arguments are translated too, if the text itself is, except
// those for "%-s": names of files, networks and people. A translation can take
// the arguments in another order (%2$s) and leave some out.
int phrase(char *out, size_t len, const char *en, ...) DM_PRINTF(3, 4);
int vphrase(char *out, size_t len, const char *en, va_list ap);
void phrase_add(char *out, size_t len, const char *en, ...) DM_PRINTF(3, 4);
// tr(en) is this from now on.
void phrase_known(const char *en, const char *shown);
#define DM_PHRASES 512 // so many are known at a time
// The translation itself, for a text that is drawn at once.
int vsay(char *out, size_t len, const char *en, va_list ap);
// The English text: vsnprintf, with {1?day|days}.
int vsay_english(char *out, size_t len, const char *en, va_list ap);
// The same with this translation of en, into language l.
int vsay_as(char *out, size_t len, dm_lang l, const char *en, const char *text, va_list ap);

// The same for "%u" and "%lu": which one a 32 bit number needs is up to the
// compiler.
uint32_t dm_lang_hash(const char *s);

// Made by tools/lang.py.
typedef struct
{
    const uint8_t *data; // the texts, one after the other with a zero after each, deflated
    uint32_t packed, size;
} dm_lang_pack;
extern const uint32_t dm_lang_keys[]; // hashes of the English texts, in order
extern const int dm_lang_nkeys;
extern const dm_lang_pack dm_lang_packs[DM_LANG_COUNT];

#endif
