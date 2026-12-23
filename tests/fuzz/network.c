// DS Medic - tests with broken data: what comes from the network, and what goes there.
// SPDX-License-Identifier: MIT
#include "diag.h"
#include "feedback.h"
#include "fuzz.h"
#include "http.h"
#include "net.h"
#include "seal.h"
#include "tools.h"

// ---- answers from a web server, in pieces of any length ---------------------------------------------------

typedef struct
{
    uint8_t *buf;
    size_t n, cap;
} body;

static bool keep(void *ctx, const void *data, uint32_t len)
{
    body *b = ctx;
    MUST(b->n + len <= b->cap);
    memcpy(b->buf + b->n, data, len);
    b->n += len;
    return true;
}

// Feeds an answer in pieces (step 0: all at once). Returns whether all of it came.
static bool feed(dm_http_in *h, body *b, const uint8_t *data, size_t n, uint8_t step)
{
    b->n = 0;
    dm_http_in_init(h);
    for (size_t at = 0; at < n;)
    {
        size_t len = step ? DM_MIN((size_t)step, n - at) : n;
        // a copy of its own: reading past this piece is noticed
        uint8_t *piece = malloc(len);
        MUST(piece != NULL);
        memcpy(piece, data + at, len);
        bool more = dm_http_in_feed(h, piece, (uint32_t)len, keep, b);
        free(piece);
        if (!more)
            break;
        at += len;
    }
    MUST(h->head_len < DM_HTTP_HEAD_MAX && h->head[h->head_len] == 0);
    MUST(!h->error || !h->done);
    return dm_http_in_finish(h);
}

void fuzz_http(const uint8_t *data, size_t n)
{
    static dm_http_in one, two;
    pieces d = { data, n };
    uint8_t step = take8(&d);
    body a = { malloc(n + 1), 0, n + 1 }, b = { malloc(n + 1), 0, n + 1 };
    MUST(a.buf && b.buf);
    bool all = feed(&one, &a, d.p, d.left, 0);
    bool no_body = one.status == 204 || one.status == 304;
    MUST(!all || no_body || one.content_length < 0 || one.chunked || (long)a.n == one.content_length);
    // the same answer in pieces is the same answer
    bool same = feed(&two, &b, d.p, d.left, (uint8_t)(step | 1));
    MUST(all == same);
    if (all)
        MUST(a.n == b.n && !memcmp(a.buf, b.buf, a.n) && one.status == two.status);
    free(a.buf);
    free(b.buf);

    static dm_dl dl;
    uint8_t sha[20];
    body c = { malloc(n + 1), 0, n + 1 };
    MUST(c.buf != NULL);
    dm_dl_init(&dl, 100, keep, &c);
    dm_dl_feed(&dl, d.p, (uint32_t)d.left);
    if (dm_dl_finish(&dl, sha))
        MUST(dl.http.status == 200 && c.n <= 100);
    MUST(c.n <= 100);
    free(c.buf);

    char *text = take_text(&d), value[64];
    dm_http_status(text);
    dm_http_header(text, "Date", value, sizeof(value));
    MUST(dm_http_parse_date(text) >= 0);
    dm_url u;
    if (dm_url_parse(text, &u) == DM_URL_OK)
    {
        MUST(memchr(u.host, 0, sizeof(u.host)) && u.host[0] && memchr(u.path, 0, sizeof(u.path)) && u.path[0] == '/');
        char head[600];
        size_t len = dm_http_head(&u, "text/plain", 5, "DS Medic", head, sizeof(head));
        MUST(len < sizeof(head));
        // an address can never smuggle a line of its own into the request
        int lines = 0;
        for (size_t i = 0; i < len; i++)
            lines += head[i] == '\n';
        static int usual;
        if (len && !usual)
            usual = lines;
        MUST(!len || lines == usual);
    }
    dm_url_join(text, "fixes.txt", &u);
    free(text);
}

// ---- encrypted answers: only the server's own are ever opened ------------------------------------------------

void fuzz_seal(const uint8_t *data, size_t n)
{
    static const uint8_t k_seed[32] = "a key for tests, never used";
    pieces d = { data, n };
    uint8_t how = take8(&d);
    uint8_t key[32], random[32] = { 0 }, answer_key[32], back_key[32], nonce[24] = { 0 };
    dm_seal_public_key(k_seed, key);
    take(&d, random, 8);
    size_t len = d.left, cap = len + 200;
    uint8_t *box = malloc(cap);
    MUST(box != NULL);
    char *op, *text;
    size_t tlen;
    if (how & 1)
    {
        // made up: never opens
        memcpy(box, d.p, len);
        dm_seal_is_answer(box, DM_MIN(len, 4u));
        MUST(dm_seal_open(key, box, len, &text, &tlen) == -1);
        memcpy(box, d.p, len);
        MUST(!dm_seal_open_request(k_seed, box, len, &op, &text, &tlen, answer_key));
    }
    else
    {
        // sealed as DS Medic does it: opens, and the answer too; with one bit changed it does not
        size_t m = dm_seal_request(key, random, "report", d.p, len, box, cap, answer_key);
        MUST(m > len);
        uint8_t *bad = malloc(m);
        MUST(bad != NULL);
        memcpy(bad, box, m);
        bad[(how >> 1) % m] ^= 1;
        MUST(!dm_seal_open_request(k_seed, bad, m, &op, &text, &tlen, back_key));
        free(bad);
        MUST(dm_seal_open_request(k_seed, box, m, &op, &text, &tlen, back_key));
        MUST(!strcmp(op, "report") && tlen == len && !memcmp(text, d.p, len) && !memcmp(answer_key, back_key, 32));
        m = dm_seal_answer(answer_key, nonce, 200, d.p, len, box, cap);
        MUST(m > 0 && dm_seal_is_answer(box, m));
        MUST(dm_seal_open(answer_key, box, m, &text, &tlen) == 200);
        MUST(tlen == len && !memcmp(text, d.p, len) && text[tlen] == 0);
    }
    free(box);
}

// ---- private things stay on the console -----------------------------------------------------------------------

#define DIGIT(c) ((c) >= '0' && (c) <= '9')
#define LETTER(c) (DIGIT(c) || ((c) >= 'A' && (c) <= 'Z') || ((c) >= 'a' && (c) <= 'z'))

// Is the word in the text, and not as a part of something longer (1.192.168.1.23 is no address)?
static bool word_in(const char *text, const char *word)
{
    const size_t n = strlen(word);
    for (const char *p = text; (p = strstr(p, word)) != NULL; p++)
    {
        const size_t at = (size_t)(p - text);
        const bool more_before = at && (LETTER(p[-1]) || (p[-1] == '.' && at > 1 && DIGIT(p[-2])));
        const bool more_after = LETTER(p[n]) || (p[n] == '.' && DIGIT(p[n + 1]));
        if (!more_before && !more_after)
            return true;
    }
    return false;
}

void fuzz_private(const uint8_t *data, size_t n)
{
    static const char *const k_private[] = { "TWM12345678", "00:1F:32:AA:BB:CC", "001F32AABBCC", "192.168.1.23",
                                             "MyHomeWifi", "150100303032303445" };
    pieces d = { data, n };
    uint8_t which = take8(&d), at = take8(&d);
    char *text = take_text(&d);
    size_t len = strlen(text);
    for (char *c = text; *c; c++)
        if ((unsigned char)*c < 0x20 || (unsigned char)*c >= 0x7F)
            *c = ' '; // JSON writes these as \u0001: more digits, which are not from the text
    // one of them somewhere in the text
    const char *secret = k_private[which % (sizeof(k_private) / sizeof(k_private[0]))];
    size_t pos = len ? at % (len + 1) : 0, cap = len + 80;
    char *in = malloc(cap), *out = malloc(cap * 4);
    MUST(in && out);
    snprintf(in, cap, "%.*s %s %s", (int)pos, text, secret, text + pos);
    dm_secrets k;
    dm_secrets_init(&k);
    dm_secrets_add(&k, "MyHomeWifi");
    dm_scrub(&k, in, out, cap * 4);
    MUST(!word_in(out, secret));

    // the same through a report
    dm_section s, *secs[] = { &s };
    sec_init(&s, "wifi", "Wi-Fi", 5);
    sec_warn(&s, 5, "%s", in);
    sec_finish(&s);
    dm_diag_input r = { .app_version = "1.0", .edition = "TWiLight", .trigger = "menu", .model = "Nintendo DSi",
                        .mode = "DSi", .device_id = "AAAA-BBBB-CCCC-DDDD", .secs = secs, .nsecs = 1, .secrets = &k };
    static char json[16384];
    size_t m = dm_diag_payload(&r, json, sizeof(json));
    MUST(m == strlen(json) && m > 0);
    MUST(!strstr(json, secret) || strstr(out, secret));
    dm_diag_summary(&r, json, sizeof(json));
    MUST(!strstr(json, secret) || strstr(out, secret));
    sec_free(&s);

    // feedback: only what the font can show, and it always fits
    char clean[DM_FB_TEXT_MAX + 1];
    size_t c = dm_fb_clean(text, clean, sizeof(clean));
    MUST(c == strlen(clean) && c <= DM_FB_TEXT_MAX);
    dm_feedback f = { .app_version = "1.0", .edition = "TWiLight", .kind = which & 3, .rating = at % 6, .text = clean,
                      .model = "Nintendo DSi", .mode = "DSi" };
    MUST(dm_fb_json(&f, json, sizeof(json)) > 0);
    for (const char *p = json; *p; p++)
        MUST((unsigned char)*p >= 0x20 && (unsigned char)*p < 0x7F);
    bool cut = false;
    size_t u = dm_fb_issue_url(&f, "https://example.com/project", 500, json, sizeof(json), &cut);
    MUST(u > 0 && u <= 500 && !strpbrk(json, " \"<>\n"));
    MUST(dm_fb_text(&f, NULL, NULL, json, sizeof(json)) > 0);
    free(in);
    free(out);
    free(text);
}
