// DS Medic - its texts in the console's language.
// SPDX-License-Identifier: MIT
#include "lang.h"
#include "puff.h"

#include <stdio.h>
#include <stdlib.h>


static dm_lang g_now;
static char *g_texts; // the language's texts, in the order of dm_lang_keys. NULL: English
static uint32_t *g_at; // where each of them starts in g_texts

// The translations of what phrase() made.
static struct
{
    uint32_t hash, used;
    const char *out; // where the English text was written
    char *en, *shown;
} g_phrases[DM_PHRASES];
static uint32_t g_use;

// FNV-1a. tools/lang.py makes sure that no two texts have the same one.
uint32_t dm_lang_hash(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s)
    {
        char c = *s++;
        h = (h ^ (uint8_t)c) * 16777619u;
        if (c != '%')
            continue;
        for (; *s && strchr("-+ #.*0123456789", *s); s++)
            h = (h ^ (uint8_t)*s) * 16777619u;
        while (*s && strchr("hljzt", *s))
            s++;
    }
    return h;
}

const char *dm_lang_id(dm_lang l)
{
    static const char *const k_id[DM_LANG_COUNT] = { "en", "fr", "de", "it", "es" };
    return k_id[(unsigned)l < DM_LANG_COUNT ? l : DM_LANG_EN];
}

const char *dm_lang_name(dm_lang l)
{
    static const char *const k_name[DM_LANG_COUNT] = { "English", "Fran\347ais", "Deutsch", "Italiano", "Espa\361ol" };
    return k_name[(unsigned)l < DM_LANG_COUNT ? l : DM_LANG_EN];
}

dm_lang dm_lang_for_console(int number)
{
    // 0 Japanese, 1 English, 2 French, 3 German, 4 Italian, 5 Spanish, 6 Chinese, 7 Korean
    return number >= 2 && number <= 5 ? (dm_lang)(DM_LANG_FR + number - 2) : DM_LANG_EN;
}

dm_lang dm_lang_now(void)
{
    return g_now;
}

// The texts are packed as "deflate" data (RFC 1951).
static bool unpack(const dm_lang_pack *p, char *out)
{
    unsigned long size = p->size, packed = p->packed;
    return puff((unsigned char *)out, &size, p->data, &packed) == 0 && size == p->size && out[size - 1] == '\0';
}

void dm_lang_set(dm_lang l)
{
    if (l == g_now)
        return;
    free(g_texts);
    free(g_at);
    g_texts = NULL;
    g_at = NULL;
    g_now = DM_LANG_EN;
    for (int i = 0; i < DM_PHRASES; i++)
    {
        free(g_phrases[i].en);
        free(g_phrases[i].shown);
        memset(&g_phrases[i], 0, sizeof(g_phrases[i]));
    }
    if ((unsigned)l >= DM_LANG_COUNT || l == DM_LANG_EN || dm_lang_packs[l].size == 0)
        return;
    const dm_lang_pack *p = &dm_lang_packs[l];
    g_texts = malloc(p->size);
    g_at = malloc((size_t)dm_lang_nkeys * sizeof(*g_at));
    bool ok = g_texts && g_at && unpack(p, g_texts);
    uint32_t at = 0;
    for (int i = 0; ok && i < dm_lang_nkeys; i++)
    {
        g_at[i] = at;
        if (at >= p->size)
            ok = false;
        else
            at += (uint32_t)strlen(g_texts + at) + 1;
    }
    if (ok)
    {
        g_now = l;
        return;
    }
    free(g_texts);
    free(g_at);
    g_texts = NULL;
    g_at = NULL;
}

const char *tr(const char *en)
{
    if (!g_texts || !en || !*en)
        return en;
    uint32_t h = dm_lang_hash(en);
    int lo = 0, hi = dm_lang_nkeys - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        if (dm_lang_keys[mid] == h)
        {
            const char *t = g_texts + g_at[mid];
            return *t ? t : en;
        }
        if (dm_lang_keys[mid] < h)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    for (int i = 0; i < DM_PHRASES; i++)
        if (g_phrases[i].en && g_phrases[i].hash == h && !strcmp(g_phrases[i].en, en))
        {
            g_phrases[i].used = ++g_use;
            return g_phrases[i].shown;
        }
    return en;
}

static char *copy(const char *s)
{
    size_t n = strlen(s) + 1;
    char *t = malloc(n);
    return t ? memcpy(t, s, n) : NULL;
}

// A phrase takes the place of the one that was not used for longest. A text that
// changes all the time, such as a counter, only takes the places of its own
// older ones: it must not push out the others.
void phrase_known(const char *en, const char *shown)
{
    if (!g_texts || !strcmp(en, shown))
        return;
    uint32_t h = dm_lang_hash(en);
    int at = 0, own = -1, nown = 0;
    for (int i = 0; i < DM_PHRASES; i++)
    {
        if (g_phrases[i].en && g_phrases[i].hash == h && !strcmp(g_phrases[i].en, en))
        {
            at = i;
            nown = 0;
            break;
        }
        if (g_phrases[i].en && g_phrases[i].out == en)
        {
            nown++;
            if (own < 0 || g_phrases[i].used < g_phrases[own].used)
                own = i;
        }
        if (g_phrases[i].used < g_phrases[at].used)
            at = i;
    }
    if (nown >= 32)
        at = own;
    char *a = copy(en), *b = copy(shown);
    if (!a || !b)
    {
        free(a);
        free(b);
        return;
    }
    free(g_phrases[at].en);
    free(g_phrases[at].shown);
    g_phrases[at].hash = h;
    g_phrases[at].used = ++g_use;
    g_phrases[at].out = en;
    g_phrases[at].en = a;
    g_phrases[at].shown = b;
}

// ---------------------------------------------------------------------------
// formats

// One "%-5.1f" of a format.
typedef struct
{
    int which; // the n of "%n$", or 0
    char flags[6];
    int width, precision; // -1: none, STAR: an argument of its own
    char length[3];
    char conv;
} spec;
#define STAR (-2)

// Reads what follows a '%'. Returns the character after it.
static const char *read_spec(const char *s, spec *p)
{
    memset(p, 0, sizeof(*p));
    p->width = p->precision = -1;
    const char *d = s;
    int n = 0;
    while (*d >= '0' && *d <= '9')
        n = n * 10 + *d++ - '0';
    if (*d == '$')
    {
        p->which = n;
        s = d + 1;
    }
    for (size_t i = 0; *s && strchr("-+ #0", *s); s++)
        if (i + 1 < sizeof(p->flags))
            p->flags[i++] = *s;
    for (int part = 0; part < 2; part++)
    {
        int *v = part ? &p->precision : &p->width;
        if (part && *s != '.')
            break;
        if (part)
        {
            s++;
            *v = 0;
        }
        if (*s == '*')
        {
            *v = STAR;
            s++;
        }
        else if (*s >= '0' && *s <= '9')
            for (*v = 0; *s >= '0' && *s <= '9'; s++)
                *v = *v * 10 + *s - '0';
    }
    for (size_t i = 0; *s && strchr("hljzt", *s); s++)
        if (i + 1 < sizeof(p->length))
            p->length[i++] = *s;
    p->conv = *s;
    return *s ? s + 1 : s;
}

typedef struct
{
    spec p; // as in the English text, which says what the argument is
    union
    {
        long long i;
        unsigned long long u;
        double d;
        const void *s;
    } v;
} argument;
#define MAX_ARGS 12

static void take_args(const char *en, va_list ap, argument *arg, int *n)
{
    *n = 0;
    for (const char *s = strchr(en, '%'); s; s = strchr(s, '%'))
    {
        spec p;
        s = read_spec(s + 1, &p);
        if (p.conv == '%')
            continue;
        if (*n == MAX_ARGS)
            return; // tools/lang.py refuses texts with more
        argument *a = &arg[(*n)++];
        if (p.width == STAR)
            p.width = va_arg(ap, int);
        if (p.precision == STAR)
            p.precision = va_arg(ap, int);
        a->p = p;
        bool l = p.length[0] == 'l', ll = l && p.length[1] == 'l';
        switch (p.conv)
        {
            case 'd':
            case 'i':
                a->v.i = ll ? va_arg(ap, long long) : l ? va_arg(ap, long) : p.length[0] == 'z' ? (long long)va_arg(ap, size_t)
                       : va_arg(ap, int);
                break;
            case 'u':
            case 'x':
            case 'X':
            case 'o':
                a->v.u = ll ? va_arg(ap, unsigned long long) : l ? va_arg(ap, unsigned long)
                       : p.length[0] == 'z' ? va_arg(ap, size_t) : va_arg(ap, unsigned);
                if (p.length[0] == 'h')
                    a->v.u &= p.length[1] == 'h' ? 0xFF : 0xFFFF;
                break;
            case 'f':
            case 'e':
            case 'g':
                a->v.d = va_arg(ap, double);
                break;
            case 'c':
                a->v.i = va_arg(ap, int);
                break;
            default: // 's', 'p'
                a->v.s = va_arg(ap, const void *);
                break;
        }
    }
}

typedef struct
{
    char *out;
    size_t len, n;
} sink;

static void put(sink *k, const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++, k->n++)
        if (k->n + 1 < k->len)
            k->out[k->n] = s[i];
}

static void put_padded(sink *k, const char *s, size_t n, int width, bool left)
{
    size_t pad = width > 0 && (size_t)width > n ? (size_t)width - n : 0;
    for (size_t i = 0; !left && i < pad; i++)
        put(k, " ", 1);
    put(k, s, n);
    for (size_t i = 0; left && i < pad; i++)
        put(k, " ", 1);
}

// p: how the translation wants it. a: what it is. In English, texts among the arguments stay as they are.
static void put_arg(sink *k, dm_lang l, const spec *p, const argument *a)
{
    bool left = strchr(p->flags, '-') != NULL;
    int width = p->width == STAR ? a->p.width : p->width;
    int precision = p->precision == STAR ? a->p.precision : p->precision;
    if (a->p.conv == 's')
    {
        bool name = a->p.width < 0 && strchr(a->p.flags, '-'); // "%-s"
        const char *s = !a->v.s ? "(null)" : name || l == DM_LANG_EN ? a->v.s : tr(a->v.s);
        size_t n = 0;
        while (s[n] && (precision < 0 || n < (size_t)precision))
            n++;
        put_padded(k, s, n, width, left);
        return;
    }
    if (a->p.conv == 'c')
    {
        char c = (char)a->v.i;
        put_padded(k, &c, 1, width, left);
        return;
    }
    char f[40], w[14] = "", pr[14] = "", one[72];
    if (width >= 0)
        snprintf(w, sizeof(w), "%d", width);
    if (precision >= 0)
        snprintf(pr, sizeof(pr), ".%d", precision);
    char conv = a->p.conv;
    bool real = strchr("feg", conv) != NULL, address = conv == 'p';
    snprintf(f, sizeof(f), "%%%s%s%s%s%c", p->flags, w, pr, real || address ? "" : "ll", conv);
    int n;
    if (real)
        n = snprintf(one, sizeof(one), f, a->v.d);
    else if (address)
        n = snprintf(one, sizeof(one), f, a->v.s);
    else
        n = snprintf(one, sizeof(one), f, a->v.u); // the same bits for signed ones
    put(k, one, n < 0 ? 0 : n < (int)sizeof(one) ? (size_t)n : sizeof(one) - 1);
}

// "{1?day|days}" after its '{'. Returns the character after it, or NULL when
// this is only a brace.
static const char *put_choice(sink *k, const char *s, dm_lang l, const argument *arg, int nargs)
{
    int n = 0;
    const char *d = s;
    while (*d >= '0' && *d <= '9')
        n = n * 10 + *d++ - '0';
    const char *bar = d > s && *d == '?' ? strchr(d, '|') : NULL, *end = bar ? strchr(bar, '}') : NULL;
    if (!end || n < 1 || n > nargs)
        return NULL;
    long long v = arg[n - 1].v.i;
    if (v == 1 || (v == 0 && l == DM_LANG_FR))
        put(k, d + 1, (size_t)(bar - d - 1));
    else
        put(k, bar + 1, (size_t)(end - bar - 1));
    return end + 1;
}

int vsay_as(char *out, size_t len, dm_lang l, const char *en, const char *text, va_list ap)
{
    argument arg[MAX_ARGS];
    int nargs, next = 0;
    take_args(en, ap, arg, &nargs);
    sink k = { out, len, 0 };
    for (const char *s = text; *s;)
    {
        const char *t;
        if (*s == '{' && (t = put_choice(&k, s + 1, l, arg, nargs)) != NULL)
        {
            s = t;
            continue;
        }
        if (*s != '%')
        {
            put(&k, s++, 1);
            continue;
        }
        spec p;
        s = read_spec(s + 1, &p);
        if (p.conv == '%')
        {
            put(&k, "%", 1);
            continue;
        }
        int i = p.which ? p.which - 1 : next++;
        if (i < nargs)
            put_arg(&k, l, &p, &arg[i]);
    }
    if (len)
        out[k.n < len ? k.n : len - 1] = 0;
    return (int)k.n;
}

int vsay_english(char *out, size_t len, const char *en, va_list ap)
{
    return strchr(en, '{') ? vsay_as(out, len, DM_LANG_EN, en, en, ap) : vsnprintf(out, len, en, ap);
}

// Whether a format has words of its own, besides its arguments.
static bool has_words(const char *s)
{
    while (*s)
    {
        if (*s == '%')
        {
            spec p;
            s = read_spec(s + 1, &p);
            continue;
        }
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z'))
            return true;
        s++;
    }
    return false;
}

int vsay(char *out, size_t len, const char *en, va_list ap)
{
    const char *text = tr(en);
    // not translated: all of it in English then, not half of it
    if (!g_texts || (text == en && has_words(en)))
        return vsay_english(out, len, en, ap);
    return vsay_as(out, len, g_now, en, text, ap);
}

static char g_shown[1024]; // where the next translation is made

int vphrase(char *out, size_t len, const char *en, va_list ap)
{
    if (g_texts && len)
    {
        va_list again;
        va_copy(again, ap);
        vsay(g_shown, sizeof(g_shown), en, again);
        va_end(again);
    }
    int n = vsay_english(out, len, en, ap);
    if (len)
        phrase_known(out, g_shown);
    return n;
}

int phrase(char *out, size_t len, const char *en, ...)
{
    va_list ap;
    va_start(ap, en);
    int n = vphrase(out, len, en, ap);
    va_end(ap);
    return n;
}

void phrase_add(char *out, size_t len, const char *en, ...)
{
    size_t had = strlen(out);
    va_list ap;
    if (g_texts)
    {
        dm_strlcpy(g_shown, tr(out), sizeof(g_shown));
        size_t n = strlen(g_shown);
        va_start(ap, en);
        vsay(g_shown + n, sizeof(g_shown) - n, en, ap);
        va_end(ap);
    }
    if (had < len)
    {
        va_start(ap, en);
        vsay_english(out + had, len - had, en, ap);
        va_end(ap);
    }
    phrase_known(out, g_shown);
}
