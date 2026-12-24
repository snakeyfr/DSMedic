// DS Medic - does a tool fit this console and this card, and which problems
// does it fix?
// SPDX-License-Identifier: MIT
#include "tools.h"
#include "lang.h"

#include <string.h>

// Case-insensitive search for n (length nl) in h.
static bool ci_has(const char *h, const char *n, size_t nl)
{
    if (!nl)
        return false;
    for (; *h; h++)
    {
        size_t i = 0;
        while (i < nl && h[i] && dm_lower(h[i]) == dm_lower(n[i]))
            i++;
        if (i == nl)
            return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// where a tool can go

dm_tool_verdict dm_tool_check(const dm_tool *t, const dm_tool_env *env, char *why, size_t len)
{
    why[0] = 0;
    const char *model = env->model && env->model[0] ? env->model : env->dsi_family ? "DSi" : "DS";
    switch (t->console)
    {
        case DM_TC_DSI:
            if (env->is_3ds)
            {
                phrase(why, len, "%s is for the DSi and DSi XL only and must never be used on a 3DS.", t->name);
                return DM_TOOL_NOT_ON_3DS;
            }
            if (!env->dsi_family)
            {
                phrase(why, len, "%s is for the DSi and DSi XL only. This console is a %s.", t->name, model);
                return DM_TOOL_WRONG_CONSOLE;
            }
            break;
        case DM_TC_DSI_FAMILY:
            if (!env->dsi_family)
            {
                phrase(why, len, "%s is for the DSi and 3DS family only. This console is a %s.", t->name, model);
                return DM_TOOL_WRONG_CONSOLE;
            }
            break;
        case DM_TC_DS:
            if (env->dsi_family)
            {
                phrase(why, len, "%s is for the DS and DS Lite only. This console is a %s.", t->name, model);
                return DM_TOOL_WRONG_CONSOLE;
            }
            break;
        default:
            break;
    }
    bool link = t->url[0] != 0; // nothing for DS Medic to put on this card
    if (!env->has_storage && !link)
    {
        phrase(why, len, "DS Medic has no card it can write to right now.");
        return DM_TOOL_NO_STORAGE;
    }
    const char *here = env->storage_name && env->storage_name[0] ? env->storage_name : "another card";
    if (t->where == DM_TW_SD && !env->on_dsi_sd)
    {
        if (link)
            phrase(why, len, "%s goes on the SD card of a DSi or 3DS, and DS Medic is running from %s.", t->name, here);
        else if (env->dsi_family)
            phrase(why, len,
                   "%s goes on the console's own SD card, which DS Medic can't reach while running from %s.\n\nUse a "
                   "supported card: the console's SD card, with DS Medic's TWiLight Menu++ build. Or save it on this "
                   "card and copy it over with a PC.",
                   t->name, here);
        else
            phrase(why, len,
                   "%s goes on a DSi's SD card. A %s has no SD card slot: save it on this card and copy it to the "
                   "DSi's SD card with a PC.",
                   t->name, model);
        return DM_TOOL_NEEDS_DSI_SD;
    }
    char cards[48] = "";
    if (t->card[0])
    {
        // "DSpico|Ace3DS" -> "DSpico or Ace3DS"
        for (const char *c = t->card; *c;)
        {
            const char *e = strchr(c, '|'), *next = e ? e + 1 : c + strlen(c);
            if (!e)
                e = next;
            while (*c == ' ')
                c++;
            while (e > c && e[-1] == ' ')
                e--;
            if (e > c)
                phrase_add(cards, sizeof(cards), cards[0] ? " or %-.*s" : "%-.*s", (int)(e - c), c);
            c = next;
        }
    }
    if (t->where == DM_TW_CARD && env->on_dsi_sd)
    {
        if (link)
            phrase(why, len, "%s goes on a flashcart's microSD card%s%s%s, not on the console's SD card.", t->name,
                   cards[0] ? " (" : "", cards, cards[0] ? ")" : "");
        else
            phrase(why, len,
                   "%s goes on a flashcart's microSD card, not the console's SD card.\n\nUse a supported card: a %s, "
                   "with DS Medic's %s build. Or save it on this card and copy it over with a PC.",
                   t->name, cards[0] ? cards : N_("flashcart"), strstr(cards, "DSpico") ? "DSpico" : "Flashcart");
        return DM_TOOL_NEEDS_CARD;
    }
    if (t->card[0] && !env->on_dsi_sd)
    {
        bool match = false;
        const char *p = t->card;
        while (*p && !match)
        {
            const char *bar = strchr(p, '|');
            const char *a = p, *b = bar ? bar : p + strlen(p);
            while (a < b && *a == ' ')
                a++;
            while (b > a && b[-1] == ' ')
                b--;
            match = b > a && env->storage_name && ci_has(env->storage_name, a, (size_t)(b - a));
            if (!bar)
                break;
            p = bar + 1;
        }
        if (!match)
        {
            if (link)
                phrase(why, len, "%s is for a %s only, and DS Medic is running from %s.", t->name, cards, here);
            else
                phrase(why, len,
                       "%s is for a %s only, and DS Medic is running from %s.\n\nUse a supported card: a %s. Or save "
                       "it on this card and copy it over with a PC.",
                       t->name, cards, here, cards);
            return DM_TOOL_NEEDS_CARD;
        }
    }
    return DM_TOOL_OK;
}

bool dm_tool_fixes_line(const dm_tool *t, const char *line)
{
    if (t->install[0] && strstr(line, t->install))
        return true;
    const char *p = t->fixes;
    while (*p)
    {
        const char *bar = strchr(p, '|');
        const char *e = bar ? bar : p + strlen(p);
        const char *a = p, *b = e;
        while (a < b && (*a == ' ' || *a == '\t'))
            a++;
        while (b > a && (b[-1] == ' ' || b[-1] == '\t'))
            b--;
        if (b > a && ci_has(line, a, (size_t)(b - a)))
            return true;
        if (!bar)
            break;
        p = bar + 1;
    }
    return false;
}
