// DS Medic - the DS Medic server: which one this copy talks to, and every
// request to it.
//
// A released DS Medic has the public server's address and public key built
// in, and only ever talks to it sealed (core/online/seal.h): others on the way
// can neither read nor change what is sent, nor answer in the server's place. An
// answer that is not sealed is never used.
//
// A server= line in DSMedic/settings.ini replaces it, for example with
// tools/diag_server.py on a PC at home. A server_key= line next to it says
// that this server takes sealed requests too; without one, requests to it go
// out as they are.
//
// Neither the address nor the key is a secret: the key only locks, and only
// the server can open what it locked.
// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "seal.h"
#include "lang.h"

#ifndef DM_SERVER_URL
#define DM_SERVER_URL "" // make SERVER=http://.../ SERVER_KEY=<64 hex digits> SERVER_SIGN_KEY=<64 more>
#endif
#ifndef DM_SERVER_KEY
#define DM_SERVER_KEY ""
#endif
#ifndef DM_SERVER_SIGN_KEY
#define DM_SERVER_SIGN_KEY ""
#endif

// ---------------------------------------------------------------------------
// randomness

static dm_random g_pool;

void app_entropy(const void *p, size_t n)
{
    struct
    {
        uint64_t t;
        uint8_t b[56];
    } in;
    memset(&in, 0, sizeof(in));
    in.t = dm_time_us();
    if (n <= sizeof(in.b))
    {
        if (n)
            memcpy(in.b, p, n);
        dm_random_add(&g_pool, &in, sizeof(in));
        return;
    }
    dm_random_add(&g_pool, &in, sizeof(in));
    dm_random_add(&g_pool, p, n);
}

void app_random(void *out, size_t n)
{
    // what differs between consoles, cards and moments; the key presses and
    // network delays before now are in the pool already
    int64_t now = plat_unix_time();
    uint32_t fr = plat_frames();
    app_entropy(&now, sizeof(now));
    app_entropy(&fr, sizeof(fr));
    app_entropy(&A.hw.a7, sizeof(A.hw.a7));
    app_entropy(&A.set, sizeof(A.set)); // holds the card's own secret
    if (A.fw_read_ok)
        app_entropy(&A.fwi, sizeof(A.fwi));
    dm_random_get(&g_pool, out, n);
}

// ---------------------------------------------------------------------------
// which server

static const char *builtin_url(void)
{
    const char *sim = plat_sim_server(PLAT_SERVER_URL);
    return sim ? sim : DM_SERVER_URL;
}

static const char *builtin_key(void)
{
    const char *sim = plat_sim_server(PLAT_SERVER_KEY);
    return sim ? sim : DM_SERVER_KEY;
}

bool app_server_sign_key(uint8_t key[32])
{
    const char *sim = plat_sim_server(PLAT_SERVER_SIGN_KEY);
    return !A.set.server[0] && dm_key_from_hex(sim ? sim : DM_SERVER_SIGN_KEY, key);
}

static const char *server_base(void)
{
    return A.set.server[0] ? A.set.server : builtin_url();
}

// The server's public key as text, "" = requests go out unsealed. The
// built-in key is only for the built-in server.
static const char *server_key(void)
{
    return A.set.server[0] ? A.set.server_key : builtin_key();
}

bool app_server(app_server_info *s, char *why, size_t len)
{
    dm_url u;
    uint8_t key[32];
    memset(s, 0, sizeof(*s));
    if (len)
        why[0] = 0;
    s->own = A.set.server[0] != 0;
    int rc = dm_url_join(server_base(), "update.txt", &u);
    const char *k = server_key(), *what = NULL;
    if (rc == DM_URL_EMPTY)
        what = "This copy of DS Medic has no server built in.";
    else if (rc == DM_URL_HTTPS)
        what = "The server address in DSMedic/settings.ini starts with https://, which the DS cannot use. Use an "
               "http:// address.";
    else if (rc != DM_URL_OK)
        what = "The server address in DSMedic/settings.ini is not valid.";
    else if (k[0] && !dm_key_from_hex(k, key))
        what = "The server_key in DSMedic/settings.ini is not valid: it has 64 characters, 0-9 and a-f.";
    if (what)
    {
        snprintf(why, len, "%s", what);
        return false;
    }
    dm_strlcpy(s->host, u.host, sizeof(s->host));
    s->sealed = k[0] != 0;
    return true;
}

bool app_server_where(char *out, size_t len)
{
    app_server_info s;
    char why[200];
    if (!app_server(&s, why, sizeof(why)))
    {
        snprintf(out, len, "%s", why);
        return false;
    }
    const char *how = s.sealed ? "encrypted " : "";
    if (s.own)
        phrase(out, len, "%sto your own server (%s)", how, s.host);
    else
        phrase(out, len, "%sto the DS Medic server", how);
    return true;
}

bool app_server_url(const char *name, dm_url *u)
{
    return dm_url_join(server_base(), name, u) == DM_URL_OK;
}

// ---------------------------------------------------------------------------
// requests

typedef struct
{
    uint8_t *buf;
    size_t n, cap;
    bool too_big;
    bool can_cancel, cancelled; // with B
    bool sealed;                // only a sealed answer can be the server's
    bool other;                 // this one is not: a page of something on the way
} answer;

static dm_http_in g_in; // more than 4 KB: too much for the stack

static bool keep(void *ctx, const void *data, uint32_t len)
{
    answer *a = ctx;
    a->too_big = len > a->cap - a->n;
    if (a->too_big)
        len = (uint32_t)(a->cap - a->n);
    memcpy(a->buf + a->n, data, len);
    a->n += len;
    a->other = a->sealed && (g_in.status != 200 || !dm_seal_is_answer(a->buf, a->n));
    return !a->too_big && !a->other; // the rest of a page says no more than its status
}

static bool sink(void *ctx, const void *data, uint32_t len)
{
    answer *a = ctx;
    app_entropy(NULL, 0); // when it came, to the microsecond
    if (!work_tick(-1, NULL) && a->can_cancel)
    {
        a->cancelled = true;
        return false;
    }
    return !len || dm_http_in_feed(&g_in, data, len, keep, a);
}

// What an answer means that the server did not seal.
static void unsealed(int status, char *why, size_t wl)
{
    const char *way = status >= 200 && status <= 299 ? DM_HTTP_OTHER_PAGE : dm_http_on_the_way(status);
    if (way)
        snprintf(why, wl, "%s", way);
    else if (status == 421)
        phrase(why, wl, "The server needs a newer DS Medic: get it on the GitHub page");
    else if (status == 429)
        phrase(why, wl, "The server got too many requests from your connection. Try again in a few minutes");
    else if (status == 413)
        phrase(why, wl, "The server says this is too big");
    else if (status >= 500)
        phrase(why, wl, "The server has a problem right now (error %d). Try again later", status);
    else
        phrase(why, wl, "The server answered with error %d", status);
}

// The server's own words for what went wrong, else what the status means.
static void refused(const char *op, int status, const char *text, char *why, size_t wl)
{
    if (dm_diag_answer_error(text, why, wl))
        return;
    if (status == 404 && !strncmp(op, "get ", 4))
        phrase(why, wl, "The server has no %s yet", op + 4);
    else
        unsealed(status, why, wl);
}

// One request and its answer. *again: it was a question, and asking it once
// more may help.
static char *call(const char *op, const void *body, size_t n, size_t max, app_again tries, size_t *len, int *status,
                  bool *again, char *why, size_t wl)
{
    *len = 0;
    *status = 0;
    *again = false;
    if (wl)
        why[0] = 0;
    app_server_info s;
    char bad[160];
    if (!app_server(&s, bad, sizeof(bad)))
    {
        snprintf(why, wl, "%s", "There is no server to use");
        return NULL;
    }

    // The request: sealed, or as it is to a server of the user's own.
    bool get = !strncmp(op, "get ", 4), question = get || !strcmp(op, "hello");
    const char *name = s.sealed ? "box" : get ? op + 4 : op;
    const char *type = s.sealed ? "application/octet-stream" : get ? NULL : "application/json";
    uint8_t key[32], open_key[32], seed[32], *box = NULL;
    char head[480];
    dm_url u;
    // a question can be cancelled; what is being sent may have arrived already
    answer a = { .cap = max + DM_SEAL_ANSWER_HEAD + 4, .can_cancel = question, .sealed = s.sealed };
    a.buf = malloc(a.cap + 1);
    size_t blen = n;
    if (s.sealed)
    {
        blen = DM_SEAL_REQUEST_HEAD + strlen(op) + 1 + n;
        box = malloc(blen);
        app_random(seed, sizeof(seed));
        if (box)
            blen = dm_key_from_hex(server_key(), key)
                       ? dm_seal_request(key, seed, op, body, n, box, blen, open_key)
                       : 0;
    }
    if (!a.buf || (s.sealed && !box))
        phrase(why, wl, "Not enough memory");
    else if ((s.sealed && !blen) || !app_server_url(name, &u) ||
             !dm_http_head(&u, type, blen, DM_USER_AGENT, head, sizeof(head)))
        phrase(why, wl, "The server's address or key cannot be used");
    if (why[0])
    {
        free(a.buf);
        free(box);
        return NULL;
    }

    dm_http_in_init(&g_in);
    int32_t got = app_exchange(&u, head, s.sealed ? box : body, (uint32_t)(type ? blen : 0), tries, sink, &a, why, wl);
    free(box);
    char *text = NULL;
    size_t tl = 0;
    a.buf[a.n] = 0;
    if (a.cancelled || (got < 0 && question && !work_tick(-1, NULL)))
        phrase(why, wl, "Cancelled");
    else if (got < 0)
        ; // why says it
    else if (a.other || (a.too_big && (g_in.status < 200 || g_in.status > 299)))
    {
        unsealed(g_in.status, why, wl);
        *again = question && g_in.status >= 500;
    }
    else if (a.too_big)
        phrase(why, wl, "The server's answer is too big for the DS");
    else if (!dm_http_in_finish(&g_in))
    {
        snprintf(why, wl, "%s", g_in.error);
        *again = question;
    }
    else if (!s.sealed)
    {
        *status = g_in.status;
        text = (char *)a.buf;
        tl = a.n;
    }
    else if (g_in.status != 200)
        unsealed(g_in.status, why, wl);
    else
    {
        int st = dm_seal_open(open_key, a.buf, a.n, &text, &tl);
        if (st < 0)
        {
            text = NULL;
            phrase(why, wl, "The answer did not come from the DS Medic server, so it was not used");
        }
        else
            *status = st;
    }
    if (!text)
    {
        free(a.buf);
        return NULL;
    }
    memmove(a.buf, text, tl);
    a.buf[tl] = 0;
    text = (char *)a.buf;
    if (*status < 200 || *status > 299)
        refused(op, *status, text, why, wl);
    *again = question && *status >= 500;
    *len = tl;
    return text;
}

char *app_server_ask(const char *op, const void *body, size_t n, size_t max, app_again tries, size_t *len,
                     int *status, char *why, size_t wl)
{
    bool again;
    char *text = call(op, body, n, max, tries, len, status, &again, why, wl);
    if (!again || tries == AGAIN_NEVER)
        return text;
    free(text);
    if (app_try_again())
        return call(op, body, n, max, tries, len, status, &again, why, wl);
    *len = 0;
    *status = 0;
    phrase(why, wl, "Cancelled");
    return NULL;
}

// Whether the DS Medic server has blocked this console. "Delete my data" always goes through, and the block does not
// count for a server of the user's own.
static bool shut_out(const char *op, char *why, size_t wl)
{
    app_server_info s;
    char bad[160];
    return A.set.blocked && strcmp(op, "forget") && app_server(&s, bad, sizeof(bad)) && !s.own &&
           unlock_blocked(op, why, wl);
}

char *app_server_call(const char *op, const void *body, size_t n, size_t max, size_t *len, int *status, char *why,
                      size_t wl)
{
    if (shut_out(op, why, wl))
    {
        *len = 0;
        *status = 403; // as the server would answer
        return calloc(1, 1);
    }
    // the download counter is not worth waiting for
    app_again tries = !strncmp(op, "get ", 4) ? AGAIN_ALWAYS : !strcmp(op, "updated") ? AGAIN_NEVER : AGAIN_UNSENT;
    char *text = app_server_ask(op, body, n, max, tries, len, status, why, wl);
    if (*status == 200 || *status == 403) // 403: not on the testers' list any more, or blocked
    {
        unlock_along(op); // the server is there: what may this console use now?
        update_along(op); // and is there a newer DS Medic?
    }
    return text;
}
