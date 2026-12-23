// DS Medic - "View data": a report in readable lines, exactly as it is sent.
// SPDX-License-Identifier: MIT
#include "diag_parts.h"

#include <stdlib.h>

// JSON on several lines for the viewer: containers that hold no other
// containers stay on one line when short.
static void json_pretty(dm_section *s, const char *j)
{
    char line[400];
    size_t ln = 0;
    int depth = 0;
#define PUTC(ch)                                                                                                      \
    do                                                                                                                \
    {                                                                                                                 \
        if (ln == 0)                                                                                                  \
            for (int d_ = 0; d_ < (depth < 4 ? depth : 4) && ln < 8; d_++)                                           \
            {                                                                                                         \
                line[ln++] = ' ';                                                                                     \
                line[ln++] = ' ';                                                                                     \
            }                                                                                                         \
        if (ln < sizeof(line) - 1)                                                                                    \
            line[ln++] = (ch);                                                                                        \
    } while (0)
#define FLUSH()                                                                                                       \
    do                                                                                                                \
    {                                                                                                                 \
        if (ln)                                                                                                       \
        {                                                                                                             \
            line[ln] = 0;                                                                                             \
            sec_add(s, ST_NONE, LN_TEXT, "%-s", line);                                                                \
            ln = 0;                                                                                                   \
        }                                                                                                             \
    } while (0)
    for (const char *p = j; *p; p++)
    {
        char ch = *p;
        if (ch == '"')
        {
            // copy the whole string
            PUTC(ch);
            for (p++; *p && *p != '"'; p++)
            {
                PUTC(*p);
                if (*p == '\\' && p[1])
                    PUTC(*++p);
            }
            if (*p)
                PUTC('"');
            else
                break;
            continue;
        }
        if (ch == '{' || ch == '[')
        {
            // short and flat: keep on one line
            const char *q = p + 1;
            bool flat = true, in = false;
            int len = 0;
            for (; *q && len < 120; q++, len++)
            {
                if (in)
                {
                    if (*q == '\\' && q[1])
                        q++;
                    else if (*q == '"')
                        in = false;
                    continue;
                }
                if (*q == '"')
                    in = true;
                else if (*q == '{' || *q == '[')
                    flat = false;
                else if (*q == '}' || *q == ']')
                    break;
                if (!flat)
                    break;
            }
            if (flat && (*q == '}' || *q == ']') && len < 120)
            {
                bool str = false;
                for (; p <= q; p++)
                {
                    PUTC(*p);
                    if (str)
                    {
                        if (*p == '\\' && p[1])
                            PUTC(*++p);
                        else if (*p == '"')
                            str = false;
                    }
                    else if (*p == '"')
                        str = true;
                    else if (*p == ',' || *p == ':')
                        PUTC(' '); // spaces only between items, never inside a value
                }
                p--;
                continue;
            }
            PUTC(ch);
            FLUSH();
            depth++;
            continue;
        }
        if (ch == '}' || ch == ']')
        {
            FLUSH();
            depth--;
            PUTC(ch);
            continue;
        }
        if (ch == ',')
        {
            PUTC(ch);
            FLUSH();
            continue;
        }
        PUTC(ch);
        if (ch == ':')
            PUTC(' ');
    }
    FLUSH();
#undef PUTC
#undef FLUSH
}

void diag_view(const char *trigger)
{
    char *json = malloc(DIAG_MAX);
    if (!json)
    {
        msg_box("Diagnostics data", "Not enough memory to show the data.");
        return;
    }
    diag_fill(trigger);
    size_t n = dm_diag_payload(&diag_now.in, json, DIAG_MAX);
    dm_section s;
    sec_init(&s, "data", "Diagnostics data", 0);
    sec_unscored(&s);
    sec_note(&s, "This is exactly what is sent (%lu bytes). Wi-Fi names, addresses and personal info are "
                 "removed before it is built.",
             (unsigned long)n);
    json_pretty(&s, json);
    sec_finish(&s);
    dm_strlcpy(s.summary, "What a report holds", sizeof(s.summary));
    free(json);
    view_section(&s, NULL);
    sec_free(&s);
}
