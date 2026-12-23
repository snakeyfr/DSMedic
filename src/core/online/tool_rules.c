// DS Medic - what a tool from the server may be called and where on the card
// it may go.
// SPDX-License-Identifier: MIT
#include "tools.h"
#include "lang.h"

#include <string.h>

static bool ci_prefix(const char *s, const char *p)
{
    while (*p)
    {
        if (dm_lower(*s) != dm_lower(*p))
            return false;
        s++;
        p++;
    }
    return true;
}

static bool plain_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
           c == '-' || c == '+' || c == '/';
}

// Every '/'-separated part is a plain name that does not start with a dot.
static bool parts_ok(const char *p)
{
    if (!*p)
        return false;
    const char *part = p;
    for (const char *c = p;; c++)
    {
        if (*c && !plain_char(*c))
            return false;
        if (*c == '/' || *c == '\0')
        {
            size_t n = (size_t)(c - part);
            if (n == 0 || part[0] == '.')
                return false;
            if (!*c)
                break;
            part = c + 1;
        }
    }
    return true;
}

bool dm_tool_file_ok(const char *file)
{
    size_t n = strlen(file);
    return n > 0 && n < sizeof(((dm_tool *)0)->file) && file[0] != '/' && parts_ok(file);
}

bool dm_tool_path_ok(const char *p)
{
    // DS Medic's own data, and the folders hiyaCFW keeps its SD NAND in.
    static const char *const k_off_limits[] = { "dsmedic", "sys",     "title",  "ticket", "shared1",
                                                "shared2", "import",  "tmp",    "progress" };
    size_t n = strlen(p);
    if (n < 2 || n >= sizeof(((dm_tool *)0)->install) || p[0] != '/' || !parts_ok(p + 1))
        return false;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_off_limits); i++)
    {
        size_t l = strlen(k_off_limits[i]);
        if (ci_prefix(p + 1, k_off_limits[i]) && (p[1 + l] == '/' || p[1 + l] == '\0'))
            return false;
    }
    return true;
}

bool dm_tool_url_ok(const char *url)
{
    if (strncmp(url, "https://", 8) || !url[8] || url[8] == '/' || strlen(url) >= sizeof(((dm_tool *)0)->url))
        return false;
    for (const char *c = url; *c; c++)
        if ((unsigned char)*c <= 0x20 || (unsigned char)*c >= 0x7F || strchr("\"<>\\^`{|}", *c))
            return false;
    return true;
}

void dm_tool_size(char *out, size_t len, uint32_t bytes)
{
    if (bytes >= 1024u * 1024u)
    {
        // to the nearest tenth
        uint32_t tenths = (uint32_t)(((uint64_t)bytes * 10u + 512u * 1024u) / (1024u * 1024u));
        phrase(out, len, "%lu.%lu MB", (unsigned long)(tenths / 10u), (unsigned long)(tenths % 10u));
    }
    else
        phrase(out, len, "%lu KB", (unsigned long)((bytes + 1023u) / 1024u));
}
