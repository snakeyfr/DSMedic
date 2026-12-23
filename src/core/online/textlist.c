// DS Medic - reads the server's lists line by line. textlist.h has the format.
// SPDX-License-Identifier: MIT
#include "textlist.h"

#include <stdint.h>
#include <string.h>

#include "dm_common.h"

void dm_textlist_open(dm_textlist *l, const char *text, size_t len)
{
    memset(l, 0, sizeof(*l));
    if (len >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) // how some editors start a UTF-8 file
    {
        text += 3;
        len -= 3;
    }
    l->p = text;
    l->end = text + len;
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t')
        s++;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r'))
        s[--n] = 0;
    return s;
}

// Copies the next line. False at the end of the text.
static bool take_line(dm_textlist *l)
{
    if (l->p >= l->end || !*l->p)
        return false;
    const char *start = l->p;
    while (l->p < l->end && *l->p && *l->p != '\n')
        l->p++;
    size_t n = DM_MIN((size_t)(l->p - start), sizeof(l->line) - 1);
    memcpy(l->line, start, n);
    l->line[n] = 0;
    if (l->p < l->end && *l->p == '\n')
        l->p++;
    return true;
}

bool dm_textlist_next(dm_textlist *l)
{
    while (take_line(l))
    {
        char *s = trim(l->line);
        if (!*s || *s == ';' || *s == '#')
            continue;
        char *mark = *s == '[' ? strchr(s, ']') : strchr(s, '=');
        if (*s != '[' && !mark)
            continue; // neither a block nor a key
        if (mark)
            *mark = 0;
        l->value = *s == '[' ? NULL : trim(mark + 1);
        l->key = trim(*s == '[' ? s + 1 : s);
        for (char *c = l->key; *c; c++)
            *c = dm_lower(*c);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// values for the screen

// Plain letters for the character that starts at s, which is n bytes long.
static const char *plain(const char *s, size_t *n, char one[2])
{
    const unsigned char c = (unsigned char)*s;
    *n = 1;
    if (c < 0x80)
    {
        one[0] = c == '\t' ? ' ' : c < 0x20 || c == 0x7F ? 0 : (char)c; // other control characters are left out
        one[1] = 0;
        return one;
    }
    size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    if (len == 1 || strlen(s) < len)
        return "?";
    *n = len;
    uint32_t cp = c & (0x7Fu >> len);
    for (size_t i = 1; i < len; i++)
        cp = cp << 6 | ((unsigned char)s[i] & 0x3F);
    switch (cp)
    {
    case 0x2018:
    case 0x2019:
        return "'";
    case 0x201C:
    case 0x201D:
        return "\"";
    case 0x2013:
    case 0x2014:
        return "-";
    case 0x2026:
        return "...";
    case 0xA0: // a space that keeps words together
        return " ";
    default:
        return "?";
    }
}

// Ends a text that did not fit with "...", at a word when one is near.
static void cut(char *dst, size_t cap)
{
    if (cap < 8)
        return;
    size_t end = DM_MIN(strlen(dst), cap - 4), word = end;
    while (word > end / 2 && dst[word] != ' ' && dst[word] != '\n')
        word--;
    if (word > end / 2)
        end = word;
    while (end && (dst[end - 1] == ' ' || dst[end - 1] == '\n'))
        end--;
    memcpy(dst + end, "...", 4);
}

// Adds a value to what is in dst. False when it did not fit.
static bool add(char *dst, size_t cap, const char *s, bool breaks)
{
    size_t w = strlen(dst), n;
    char one[2];
    for (; *s; s += n)
    {
        const char *put;
        if (s[0] == '\\' && s[1] == 'n')
        {
            n = 2;
            put = breaks ? "\n" : " ";
            while (breaks && w && dst[w - 1] == ' ')
                dst[--w] = 0; // no space before a line break
        }
        else
            put = plain(s, &n, one);
        size_t len = strlen(put);
        if (w + len >= cap)
            return false;
        memcpy(dst + w, put, len + 1);
        w += len;
    }
    return true;
}

void dm_textlist_line(char *dst, size_t cap, const char *value)
{
    dst[0] = 0;
    if (!add(dst, cap, value, false))
        cut(dst, cap);
}

void dm_textlist_add(char *dst, size_t cap, const char *value, bool *full)
{
    if (*full || !*value)
        return;
    size_t w = strlen(dst);
    bool space = w && dst[w - 1] != '\n';
    if ((space && !add(dst, cap, " ", false)) || !add(dst, cap, value, true))
    {
        cut(dst, cap);
        *full = true;
    }
}
