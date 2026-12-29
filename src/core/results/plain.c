// DS Medic - results in plain words.
// SPDX-License-Identifier: MIT
#include "plain.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

#include "dm_common.h"

static const struct
{
    const char *id, *name;
} k_names[] = {
    { "nand", "Internal memory" },   { "firmware", "System settings" }, { "storage", "Memory card" },
    { "speed", "Card speed" },       { "power", "Battery" },            { "clock", "Clock" },
    { "memory", "RAM" },             { "touch", "Touch screen" },       { "input", "Buttons and hinge" },
    { "display", "Screens" },        { "audio", "Speakers and mic" },   { "camera", "Cameras" },
    { "wifi", "Wi-Fi" },             { "network", "Internet" },         { "setup", "Homebrew setup" },
    { "slots", "Game card slots" },  { "chips", "Main chip" },          { "hinge", "Hinge cable" },
    { "loop", "Sound to microphone" }, { "drift", "Clock accuracy" },   { "stress", "Stress Test" },
    { "extra", "More tests" }, // up to version 1.5
};

const char *dm_plain_name(const char *id, const char *title)
{
    for (size_t i = 0; id && i < DM_ARRAY_LEN(k_names); i++)
        if (!strcmp(id, k_names[i].id))
            return k_names[i].name;
    return title ? title : "";
}

const char *dm_plain_word(dm_status st)
{
    switch (st)
    {
        case ST_PASS:
            return "Good";
        case ST_INFO:
            return "OK";
        case ST_WARN:
            return "Check this";
        case ST_FAIL:
            return "Problem";
        default:
            return "Not run";
    }
}

void dm_plain_result(const dm_counts *c, bool stopped, char *out, size_t len)
{
    char words[64];
    if (c->bad && c->look)
        phrase(words, sizeof(words), "%d {1?problem|problems}, %d {2?thing|things} to check", c->bad, c->look);
    else if (c->bad)
        phrase(words, sizeof(words), "%d {1?problem|problems}", c->bad);
    else if (c->look)
        phrase(words, sizeof(words), "%d {1?thing|things} to check", c->look);
    else
        dm_strlcpy(words, "Nothing wrong was found", sizeof(words));
    if (stopped)
        phrase(out, len, "Stopped early. So far: %s", words);
    else
        dm_strlcpy(out, words, len);
}

void dm_plain_line(const char *line, size_t max_chars, char *out, size_t len)
{
    if (!len)
        return;
    size_t n = strlen(line);
    const char *dash = strstr(line, " - ");
    const char *paren = strstr(line, " (");
    if (dash && (size_t)(dash - line) < n)
        n = (size_t)(dash - line);
    if (paren && (size_t)(paren - line) < n && paren != line)
        n = (size_t)(paren - line);
    bool cut = false;
    if (max_chars >= 4 && n > max_chars)
    {
        size_t k = max_chars - 3;
        while (k > 0 && line[k] != ' ')
            k--;
        n = k ? k : max_chars - 3;
        cut = true;
    }
    if (n >= len)
        n = len - 1;
    memcpy(out, line, n);
    out[n] = 0;
    if (cut && n + 3 < len)
        strcat(out, "...");
}

// A word that could be an ID: 6+ digits, or a MAC/IPv6-style hex group.
static bool looks_like_id(const char *w, size_t n)
{
    int digits = 0, hex = 0, colons = 0;
    for (size_t i = 0; i < n; i++)
    {
        char c = w[i];
        if (c >= '0' && c <= '9')
            digits++;
        if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))
            hex++;
        if (c == ':')
            colons++;
    }
    return digits >= 6 || (colons >= 2 && hex >= 4);
}

size_t dm_search_url(const char *query, char *out, size_t len)
{
    static const char base[] = "https://duckduckgo.com/?q=";
    size_t w = sizeof(base) - 1;
    if (len <= w + 1)
        return 0;
    memcpy(out, base, w);
    bool any = false;
    const char *p = query;
    while (*p)
    {
        while (*p == ' ')
            p++;
        const char *e = p;
        while (*e && *e != ' ')
            e++;
        size_t n = (size_t)(e - p);
        if (n && !looks_like_id(p, n))
        {
            // the encoded word, with "+" before it
            char enc[96];
            size_t k = 0;
            if (any)
                enc[k++] = '+';
            for (size_t i = 0; i < n && k + 4 < sizeof(enc); i++)
            {
                unsigned char c = (unsigned char)p[i];
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                    c == '_' || c == '.' || c == '~')
                    enc[k++] = (char)c;
                else if (c >= 0x20 && c < 0x7F)
                {
                    static const char hx[] = "0123456789ABCDEF";
                    enc[k++] = '%';
                    enc[k++] = hx[c >> 4];
                    enc[k++] = hx[c & 15];
                }
            }
            if (w + k + 1 > len)
                break; // the rest does not fit: cut at this word
            memcpy(out + w, enc, k);
            w += k;
            any = true;
        }
        p = e;
    }
    out[w] = 0;
    return any ? w : 0;
}
