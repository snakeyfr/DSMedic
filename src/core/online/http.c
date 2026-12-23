// DS Medic - plain HTTP (see http.h).
// SPDX-License-Identifier: MIT
#include "http.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "net.h"

// ---------------------------------------------------------------------------
// server address

static bool host_char(char c)
{
    return isalnum((unsigned char)c) || c == '.' || c == '-';
}

int dm_url_parse(const char *url, dm_url *u)
{
    memset(u, 0, sizeof(*u));
    if (!url)
        return DM_URL_EMPTY;
    while (*url == ' ' || *url == '\t')
        url++;
    if (!*url)
        return DM_URL_EMPTY;
    if (!strncasecmp(url, "https://", 8))
        return DM_URL_HTTPS;
    if (strncasecmp(url, "http://", 7) != 0)
        return DM_URL_BAD;
    const char *p = url + 7;
    size_t hn = 0;
    while (p[hn] && host_char(p[hn]))
        hn++;
    if (hn == 0 || hn >= sizeof(u->host))
        return DM_URL_BAD;
    memcpy(u->host, p, hn);
    u->host[hn] = '\0';
    p += hn;
    u->port = 80;
    if (*p == ':')
    {
        p++;
        long port = 0;
        int digits = 0;
        while (isdigit((unsigned char)*p) && digits < 6)
        {
            port = port * 10 + (*p++ - '0');
            digits++;
        }
        if (digits == 0 || port < 1 || port > 65535)
            return DM_URL_BAD;
        u->port = (uint16_t)port;
    }
    if (*p && *p != '/')
        return DM_URL_BAD;
    const char *path = *p ? p : "/";
    size_t pn = strlen(path);
    while (pn && (path[pn - 1] == ' ' || path[pn - 1] == '\t' || path[pn - 1] == '\r' || path[pn - 1] == '\n'))
        pn--;
    if (pn == 0)
        path = "/", pn = 1;
    if (pn >= sizeof(u->path))
        return DM_URL_BAD;
    for (size_t i = 0; i < pn; i++)
        if ((unsigned char)path[i] <= 0x20 || (unsigned char)path[i] >= 0x7F)
            return DM_URL_BAD;
    memcpy(u->path, path, pn);
    u->path[pn] = '\0';
    return DM_URL_OK;
}

int dm_url_join(const char *base, const char *name, dm_url *u)
{
    int rc = dm_url_parse(base, u);
    if (rc != DM_URL_OK)
        return rc;
    char *q = strchr(u->path, '?');
    if (q)
        *q = '\0'; // a query on the base address is dropped
    size_t n = strlen(u->path);
    bool slash = n > 0 && u->path[n - 1] == '/';
    if (n + (slash ? 0 : 1) + strlen(name) >= sizeof(u->path))
        return DM_URL_BAD;
    if (!slash)
        strcat(u->path, "/");
    strcat(u->path, name);
    return DM_URL_OK;
}

// ---------------------------------------------------------------------------
// requests

size_t dm_http_head(const dm_url *u, const char *type, size_t body_len, const char *user_agent, char *out,
                    size_t len)
{
    char port[8] = "", what[120] = "";
    if (u->port != 80)
        snprintf(port, sizeof(port), ":%u", (unsigned)u->port);
    if (type)
        snprintf(what, sizeof(what), "Content-Type: %s\r\nContent-Length: %lu\r\n", type, (unsigned long)body_len);
    int n = snprintf(out, len,
                     "%s %s HTTP/1.1\r\nHost: %s%s\r\nUser-Agent: %s\r\nAccept: */*\r\n%sConnection: close\r\n\r\n",
                     type ? "POST" : "GET", u->path, u->host, port, user_agent, what);
    if (n < 0 || (size_t)n >= len)
        return 0;
    return (size_t)n;
}

// ---------------------------------------------------------------------------
// answers

static long content_length(const char *resp)
{
    static const char key[] = "\r\ncontent-length:";
    const char *end = resp ? strstr(resp, "\r\n\r\n") : NULL;
    if (!end)
        return -1;
    for (const char *p = resp; p < end; p++)
    {
        size_t i = 0;
        while (key[i] && p[i] && (p[i] | (p[i] >= 'A' && p[i] <= 'Z' ? 0x20 : 0)) == key[i])
            i++;
        if (key[i])
            continue;
        p += i;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p < '0' || *p > '9')
            return -1;
        long v = 0;
        for (; *p >= '0' && *p <= '9'; p++)
        {
            if (v > 100000000L)
                return -1;
            v = v * 10 + (*p - '0');
        }
        return v;
    }
    return -1;
}

enum
{
    CH_SIZE = 0, // the hex digits before a chunk
    CH_EXT,      // the rest of that line
    CH_DATA,
    CH_DATA_END, // the line break after a chunk
    CH_TRAILER,  // lines after the last chunk; an empty one ends the answer
};

static const char k_damaged[] = "The server's answer is damaged";
static const char k_cut_off[] = "The connection was cut off";

void dm_http_in_init(dm_http_in *h)
{
    memset(h, 0, sizeof(*h));
    h->content_length = -1;
}

static void head_ready(dm_http_in *h)
{
    h->status = dm_http_status(h->head);
    if (h->status >= 100 && h->status < 200)
    {
        // "100 Continue" and the like: the real answer follows
        h->head_len = 0;
        h->head[0] = 0;
        return;
    }
    h->head_done = true;
    if (h->status <= 0)
    {
        h->error = "The server's answer was not HTTP";
        return;
    }
    char te[40];
    h->chunked = dm_http_header(h->head, "Transfer-Encoding", te, sizeof(te)) > 0 && !strncasecmp(te, "chunked", 7);
    h->content_length = h->chunked ? -1 : content_length(h->head);
    h->done = h->content_length == 0 || h->status == 204 || h->status == 304;
}

// Hands n body bytes on.
static bool body_bytes(dm_http_in *h, const uint8_t *p, uint32_t n, dm_http_body_fn fn, void *ctx)
{
    if (n && !fn(ctx, p, n))
    {
        h->error = "Stopped";
        return false;
    }
    h->body += n;
    return true;
}

static int hexval(uint8_t c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c |= 0x20;
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

static bool chunk_bytes(dm_http_in *h, const uint8_t *p, uint32_t len, dm_http_body_fn fn, void *ctx)
{
    while (len && !h->done)
    {
        if (h->cstate == CH_DATA)
        {
            uint32_t n = DM_MIN(len, h->cleft);
            if (!body_bytes(h, p, n, fn, ctx))
                return false;
            p += n;
            len -= n;
            h->cleft -= n;
            if (!h->cleft)
                h->cstate = CH_DATA_END;
            continue;
        }
        uint8_t c = *p++;
        len--;
        switch (h->cstate)
        {
        case CH_SIZE:
        {
            int v = hexval(c);
            if (v >= 0 && h->cdigits < 7) // up to 256 MB
            {
                h->cleft = h->cleft << 4 | (uint32_t)v;
                h->cdigits++;
                break;
            }
            if (v >= 0 || !h->cdigits || (c != '\r' && c != '\n' && c != ';' && c != ' ' && c != '\t'))
            {
                h->error = k_damaged;
                return false;
            }
            h->cstate = CH_EXT;
        }
            // fall through
        case CH_EXT:
            if (c == '\n')
            {
                h->cdigits = 0;
                h->cstate = h->cleft ? CH_DATA : CH_TRAILER;
            }
            break;
        case CH_DATA_END:
            if (c == '\n')
                h->cstate = CH_SIZE;
            else if (c != '\r')
            {
                h->error = k_damaged;
                return false;
            }
            break;
        default: // CH_TRAILER; cleft counts what the line holds
            if (c == '\n')
            {
                h->done = !h->cleft;
                h->cleft = 0;
            }
            else if (c != '\r')
                h->cleft = 1;
            break;
        }
    }
    return true;
}

bool dm_http_in_feed(dm_http_in *h, const void *data, uint32_t len, dm_http_body_fn fn, void *ctx)
{
    const uint8_t *p = data;
    if (h->error || h->done)
        return false;
    while (len && !h->head_done)
    {
        if (h->head_len + 1 >= sizeof(h->head))
        {
            h->error = "The server's answer has a header that is too long";
            return false;
        }
        h->head[h->head_len++] = (char)*p++;
        len--;
        h->head[h->head_len] = 0;
        if (h->head_len >= 4 && !memcmp(h->head + h->head_len - 4, "\r\n\r\n", 4))
            head_ready(h);
    }
    if (h->error || h->done)
        return false;
    if (!len)
        return true;
    if (h->chunked)
        return chunk_bytes(h, p, len, fn, ctx) && !h->done;
    if (h->content_length >= 0)
        len = DM_MIN(len, (uint32_t)h->content_length - h->body); // nothing after it counts
    if (!body_bytes(h, p, len, fn, ctx))
        return false;
    h->done = h->content_length >= 0 && h->body == (uint32_t)h->content_length;
    return !h->done;
}

bool dm_http_in_finish(dm_http_in *h)
{
    if (h->error)
        return false;
    if (!h->head_done)
        h->error = h->head_len ? k_cut_off : "The server sent nothing";
    else if (!h->done && (h->chunked || h->content_length >= 0))
        h->error = k_cut_off;
    else
        h->done = true; // it ends where the connection did
    return !h->error;
}

const char *dm_http_on_the_way(int status)
{
    if (status == 403 || status == 451)
        return DM_HTTP_BLOCKED;
    if ((status >= 300 && status <= 399) || status == 511)
        return DM_HTTP_OTHER_PAGE;
    return NULL;
}
