// DS Medic in the simulator - the DS Medic server: a pretend one, or a real
// one on this PC.
// SPDX-License-Identifier: MIT
#define _GNU_SOURCE // memmem
#include "sim.h"
#include "seal.h"
#include "unlock.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

// ---------------------------------------------------------------------------
// The DS Medic server. A pretend one answers, and every request is saved in
// the output folder so that the scenario runner can check it: net_N.txt has
// the head and what the request says (a sealed one opened: "<op>\n<body>"),
// net_N.bin a sealed one exactly as others on the network would see it. With
// --net-real the requests go to a real server on this PC instead.

static int g_nreq;   // requests so far
static int g_nhello; // and questions about unlocked features, which come along with them
static bool g_hello; // it is one now

// The pretend server's secret; its public keys are in tests/sim/pretend_server.py.
static const uint8_t *server_seed(void)
{
    static uint8_t seed[32];
    memset(seed, 7, sizeof(seed));
    return seed;
}

const char *plat_sim_server(plat_server_part part)
{
    return part == PLAT_SERVER_URL ? O.builtin_server : part == PLAT_SERVER_KEY ? O.builtin_key : O.builtin_sign_key;
}

static void save_request(const char *ext, const char *head, const void *body, size_t n)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/%s_%d.%s", O.out, g_hello ? "hello" : "net", g_hello ? g_nhello : g_nreq, ext);
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    if (head)
        fputs(head, f);
    if (body && n)
        fwrite(body, 1, n, f);
    fclose(f);
}

// One of the server's files ("fixes.txt", "tools.txt", "tools/x.nds", ...),
// laid out like tools/diag_server.py's data folder. NULL: not there.
static uint8_t *server_file(const char *rel, size_t *n)
{
    char path[1100];
    *n = 0;
    if (!strcmp(rel, "fixes.txt"))
        snprintf(path, sizeof(path), "%s", O.fixes);
    else if (O.tools[0] && !strstr(rel, ".."))
        snprintf(path, sizeof(path), "%s/%s", O.tools, rel);
    else
        return NULL;
    FILE *f = path[0] ? fopen(path, "rb") : NULL;
    struct stat st;
    uint8_t *b = NULL;
    if (f && fstat(fileno(f), &st) == 0 && S_ISREG(st.st_mode) && (b = malloc((size_t)st.st_size + 1)) != NULL)
        *n = fread(b, 1, (size_t)st.st_size, f);
    if (f)
        fclose(f);
    return b;
}

// What this console may use, as server/src/store/testers.js says it. me: what it said about itself.
static uint8_t *hello_answer(const char *me, size_t *n)
{
    static char t[1400];
    char list[sizeof(O.unlock)];
    bool none = !strcmp(O.unlock, "none");
    if (!strcmp(O.unlock, "blocked"))
    {
        *n = (size_t)sprintf(t, "[unlocked]\ntester = no\nblocked = yes\n");
        return (uint8_t *)strdup(t);
    }
    size_t w = (size_t)sprintf(t, "[unlocked]\ntester = %s\n", none ? "no" : "yes");
    strcpy(list, none ? "" : O.unlock);
    for (char *f = strtok(list, " "); f; f = strtok(NULL, " "))
        w += (size_t)sprintf(t + w, "feature = %s\n", f);
    char token[65] = "", serial[33], device[20];
    uint8_t raw[32] = { 0 }, secret[64], key[32];
    const char *at = strstr(me, "token = ");
    if (at)
        sscanf(at, "token = %64s", token);
    dm_key_from_hex(token, raw);
    dm_device_id(raw, device);
    w += (size_t)sprintf(t + w, "device = %s\n", device);
    at = strstr(me, "serial = ");
    if (at && sscanf(at, "serial = %32s", serial) == 1)
        w += (size_t)sprintf(t + w, "serial = %s\n", serial);
    dm_unlock_keys(server_seed(), secret, key);
    w += dm_unlock_sign(secret, t, w, t + w, sizeof(t) - w);
    if (O.unlock_unsigned) // it stands behind the signature
        w += (size_t)sprintf(t + w, "\n[unlocked]\ntester = yes\nfeature = %.20s\n", O.unlock_unsigned);
    char id[12], title[40], text[340];
    if (sscanf(O.says, "%11[^|]|%39[^|]|%339[^\n]", id, title, text) == 3)
    {
        char *asks = strchr(id, '?'); // "12?": it waits for an answer
        if (asks)
            *asks = 0;
        w += (size_t)sprintf(t + w, "\n[message]\nid = %s\ntitle = %s\ntext = %s\n%s", id, title, text,
                             asks ? "answer = tester\n" : "");
    }
    *n = w;
    return (uint8_t *)strdup(t);
}

// The answer to op: its status, and what it says (malloc'ed). text: what came with op.
static int server_answer(const char *op, const char *text, uint8_t **out, size_t *n)
{
    if (!strcmp(op, "hello") && O.unlock[0])
    {
        *out = hello_answer(text ? text : "", n);
        return 200;
    }
    if (!strcmp(op, "hello"))
    {
        *out = (uint8_t *)strdup("{\"ok\":false,\"error\":\"There is nothing here.\"}");
        *n = strlen((char *)*out);
        return 404;
    }
    if (!strcmp(op, "get tester.txt") && (!text || !strstr(text, "token = ") || !strstr(O.unlock, "updates")))
    {
        *out = (uint8_t *)strdup("{\"ok\":false,\"error\":\"This console is not on the testers' list.\"}");
        *n = strlen((char *)*out);
        return 403;
    }
    if (!strncmp(op, "get ", 4))
    {
        *out = server_file(op + 4, n);
        if (*out)
            return 200;
    }
    char *t = malloc(200);
    int st = !strncmp(op, "get ", 4) ? 404 : O.server_status ? O.server_status : 200;
    if (st == 404 && !O.server_says)
        snprintf(t, 200, "no %.80s here\n", op + 4); // as tools/diag_server.py says it
    else if (st < 200 || st > 299)
        snprintf(t, 200, "{\"ok\":false,\"error\":\"%s\"}", O.server_says ? O.server_says : "It is only a test.");
    else if (!strcmp(op, "forget"))
        snprintf(t, 200, "{\"ok\":true,\"deleted\":%d}", O.server_deleted);
    else
        snprintf(t, 200, "{\"ok\":true,\"id\":\"SIM-%04d\"}", g_nreq);
    *out = (uint8_t *)t;
    *n = strlen(t);
    return st;
}

// "GET /dsm/tools/x.nds HTTP/1.1" -> "get tools/x.nds"; a POST -> "upload".
static void plain_op(const char *head, char *op, size_t len)
{
    char path[200] = "";
    sscanf(head, "%*s %199s", path);
    if (strncmp(head, "GET ", 4))
    {
        const char *s = strrchr(path, '/');
        snprintf(op, len, "%s", s ? s + 1 : path);
        return;
    }
    static const char *const k_known[] = { "/tools/",     "/update/",   "/fixes.txt", "/tools.txt",
                                           "/update.txt", "/beta.txt", "/tester.txt" };
    const char *at = NULL;
    for (size_t i = 0; i < DM_ARRAY_LEN(k_known) && !at; i++)
        at = strstr(path, k_known[i]);
    snprintf(op, len, "get %s", at ? at + 1 : "nothing");
}

// The same answer in chunks, as servers send what they make on the fly.
static uint8_t *in_chunks(const uint8_t *b, size_t n, size_t *len)
{
    uint8_t *out = malloc(n + n / 100 * 8 + 64);
    size_t w = 0, size = 1;
    for (size_t p = 0; p < n; p += size, size = size < 700 ? size * 3 : 1000)
    {
        if (size > n - p)
            size = n - p;
        w += (size_t)sprintf((char *)out + w, "%zx\r\n", size);
        memcpy(out + w, b + p, size);
        w += size;
        w += (size_t)sprintf((char *)out + w, "\r\n");
    }
    w += (size_t)sprintf((char *)out + w, "0\r\n\r\n");
    *len = w;
    return out;
}

// Nothing arrives for a while, and the app's screen goes on. false: it stopped waiting.
static bool quiet(plat_sink_fn sink, void *ctx, uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 100)
    {
        sim_us += 100000;
        if (!sink(ctx, NULL, 0))
            return false;
    }
    return true;
}

// The next word of --net-trouble:
//   name     the server's name cannot be looked up
//   dead     nobody takes the connection
//   refused  the same, but at once
//   silent   the request arrives, and no answer comes back
//   closed   the same, but the connection ends at once
//   cut      the answer stops halfway
//   bad      one byte of the answer arrives changed
//   busy     an error page with status 503 comes back
//   ok       nothing goes wrong
static void next_trouble(char *word, size_t len)
{
    const char *p = O.trouble ? O.trouble : "";
    size_t n = strcspn(p, ",");
    snprintf(word, len, "%.*s", (int)n, p);
    O.trouble = p[n] ? p + n + 1 : NULL;
    static const char *const k_words[] = { "", "name", "dead", "refused", "silent", "closed", "cut", "bad", "busy", "ok" };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_words); i++)
        if (!strcmp(word, k_words[i]))
            return;
    die("--net-trouble does not know '%s'", word);
}

// --net-real: to a server on this PC, over a real connection.
static int32_t net_real(const char *host, uint16_t port, const char *head, const void *body, uint32_t body_len,
                        plat_sink_fn sink, void *ctx, uint32_t idle_ms)
{
    if (strcmp(host, "127.0.0.1"))
        die("--net-real only talks to 127.0.0.1, not to %s", host);
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    struct timeval tv = { .tv_sec = 0, .tv_usec = 100000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    int32_t got = -1;
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0)
    {
        close(fd);
        return PLAT_NET_NO_CONNECTION;
    }
    if (send(fd, head, strlen(head), MSG_NOSIGNAL) == (ssize_t)strlen(head) &&
        (!body_len || send(fd, body, body_len, MSG_NOSIGNAL) == (ssize_t)body_len))
    {
        got = 0;
        for (uint32_t quiet = 0; quiet < idle_ms;)
        {
            char b[2048];
            struct timespec t0, t1;
            clock_gettime(CLOCK_MONOTONIC, &t0);
            ssize_t n = recv(fd, b, sizeof(b), 0);
            clock_gettime(CLOCK_MONOTONIC, &t1);
            sim_us += (uint64_t)((t1.tv_sec - t0.tv_sec) * 1000000 + (t1.tv_nsec - t0.tv_nsec) / 1000) + 1;
            if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR))
                break;
            quiet = n > 0 ? 0 : quiet + 100;
            if (n > 0)
                got += (int32_t)n;
            if (!sink(ctx, n > 0 ? b : NULL, n > 0 ? (uint32_t)n : 0))
                break;
        }
    }
    close(fd);
    return got > 0 ? got : PLAT_NET_NO_ANSWER;
}

// Whether a request is the question about unlocked features.
static bool asks_hello(const void *body, uint32_t len)
{
    uint8_t *box = malloc(len + 1u), key[32];
    char *op = NULL, *text;
    size_t tl;
    memcpy(box, body, len);
    bool yes = dm_seal_open_request(server_seed(), box, len, &op, &text, &tl, key) && !strcmp(op, "hello");
    free(box);
    return yes;
}

int32_t plat_net_stream(const char *host, uint16_t port, const char *head, const void *body, uint32_t body_len,
                        plat_sink_fn sink, void *ctx, uint32_t idle_ms)
{
    if (sim_net != NET_ON)
        die("a request without a connection");
    bool local = strncmp(host, "192.168.", 8) == 0 || strncmp(host, "10.", 3) == 0;
    char trouble[16];
    g_hello = !O.net_real && body_len && strstr(head, "/box HTTP/1.1\r\n") && asks_hello(body, body_len);
    if (g_hello) // --net-trouble is about what the user asked for
        snprintf(trouble, sizeof(trouble), "%s", O.hello_trouble ? O.hello_trouble : "");
    else
        next_trouble(trouble, sizeof(trouble));
    if ((O.net_local && !local) || !strcmp(trouble, "name"))
    {
        sim_us += 7000000; // the lookup's tries; the screen stands still
        net_log("no name");
        return PLAT_NET_NO_NAME;
    }
    if (!strcmp(trouble, "refused") || !strcmp(trouble, "dead"))
    {
        if (trouble[0] == 'd')
            quiet(sink, ctx, 10000);
        net_log("no connection");
        return PLAT_NET_NO_CONNECTION;
    }
    if (g_hello)
        g_nhello++;
    else
        g_nreq++;
    if (O.net_real)
    {
        save_request("bin", head, body, body_len);
        return net_real(host, port, head, body, body_len, sink, ctx, idle_ms);
    }

    // open the request
    char op[120] = "", *text = NULL, *sealed_op = NULL, *kept = NULL;
    uint8_t *box = NULL, answer_key[32];
    size_t tl = 0;
    const char *e = strstr(head, " HTTP/1.1\r\n");
    bool sealed = e && e - head >= 4 && !strncmp(e - 4, "/box", 4);
    if (sealed)
    {
        save_request("bin", NULL, body, body_len);
        box = malloc(body_len + 1u);
        memcpy(box, body, body_len);
        if (!dm_seal_open_request(server_seed(), box, body_len, &sealed_op, &text, &tl, answer_key))
            sealed_op = NULL;
        else
        {
            // what others on the network must not be able to read
            if (tl > 8 && memmem(body, body_len, text, 8))
                die("request %d is not encrypted", g_nreq);
            char *plain = malloc(strlen(sealed_op) + tl + 2);
            size_t ol = (size_t)sprintf(plain, "%s\n", sealed_op);
            memcpy(plain + ol, text, tl);
            save_request("txt", head, plain, ol + tl);
            free(plain);
            kept = strndup(text, tl);
            snprintf(op, sizeof(op), "%s", sealed_op);
        }
    }
    else
    {
        save_request("txt", head, body, body_len);
        plain_op(head, op, sizeof(op));
    }
    free(box);
    net_log("%s%s%s", op, trouble[0] ? ": " : "", trouble);
    if (O.server_fail || !strcmp(trouble, "silent") || !strcmp(trouble, "closed"))
    {
        if (trouble[0] == 's')
            quiet(sink, ctx, idle_ms);
        free(kept);
        return PLAT_NET_NO_ANSWER;
    }

    // answer it
    uint8_t *data = NULL;
    size_t n = 0;
    int outer = strcmp(trouble, "busy") ? O.server_outer : 503;
    int st = outer ? outer : sealed && !sealed_op ? 421 : server_answer(op, sealed ? kept : NULL, &data, &n);
    free(kept);
    if (outer)
    {
        // a page of something on the way, as big as such pages are
        static const char page[] = "<!DOCTYPE html><html><head><title>Hello</title>";
        n = 8000;
        data = malloc(n);
        memset(data, '.', n);
        memcpy(data, page, sizeof(page) - 1);
    }
    const char *name = !strncmp(op, "get tools/", 10) ? op + 10 : !strncmp(op, "get update/", 11) ? op + 11 : "";
    bool cut = O.server_cut || (name[0] && !strcmp(name, O.tools_cut)) ||
               (O.fixes_cut && !strcmp(op, "get fixes.txt")) || !strcmp(trouble, "cut");
    if (n && ((name[0] && !strcmp(name, O.tools_bad)) || !strcmp(trouble, "bad")))
        data[n / 3] ^= 0x5A;
    if (sealed && data && !outer)
    {
        uint8_t nonce[24], *all = malloc(n + 64);
        memset(nonce, g_nreq, sizeof(nonce));
        if (O.server_forged)
            answer_key[0] ^= 1; // somebody else answers, without the server's secret
        n = dm_seal_answer(answer_key, nonce, st, data, n, all, n + 64);
        free(data);
        data = all;
        st = 200;
    }
    if (O.server_chunked && data)
    {
        uint8_t *all = in_chunks(data, n, &n);
        free(data);
        data = all;
    }
    char hdr[256];
    int hl = snprintf(hdr, sizeof(hdr), "HTTP/1.1 %d %s\r\nContent-Type: application/octet-stream\r\n", st,
                      st == 200 ? "OK" : "Other");
    if (O.server_chunked && data)
        hl += snprintf(hdr + hl, sizeof(hdr) - (size_t)hl, "Transfer-Encoding: chunked\r\n");
    else
        hl += snprintf(hdr + hl, sizeof(hdr) - (size_t)hl, "Content-Length: %zu\r\n", n);
    hl += snprintf(hdr + hl, sizeof(hdr) - (size_t)hl, "Connection: close\r\n\r\n");
    if (cut)
        n /= 2;
    size_t total = (size_t)hl + n;
    uint8_t *all = malloc(total);
    memcpy(all, hdr, (size_t)hl);
    if (n)
        memcpy(all + hl, data, n);
    free(data);
    // a few bytes first (the head arrives split), then 1460-byte packets at
    // the simulated speed; a quiet moment halfway lets the screen update
    long kbps = O.net_kbps > 0 ? O.net_kbps : 200;
    size_t pos = 0;
    int32_t got = 0;
    bool poked = false;
    while (pos < total)
    {
        size_t k = pos == 0 ? 7 : 1460;
        if (k > total - pos)
            k = total - pos;
        sim_us += (uint64_t)k * 1000000u / ((uint64_t)kbps * 1024u);
        got += (int32_t)k;
        if (!sink(ctx, all + pos, (uint32_t)k))
            break;
        pos += k;
        if (!poked && pos > total / 2)
        {
            poked = true;
            if (!sink(ctx, NULL, 0))
                break;
        }
    }
    free(all);
    return got;
}
