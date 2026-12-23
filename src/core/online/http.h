// DS Medic - plain HTTP: server addresses, the head of a request, and answers
// read as they arrive.
//
// The DS has no modern TLS, so there is no https here. What has to stay
// private or unchanged on the way is sealed (seal.h) or checked against a
// list that came sealed (tools.h, update.h).
// SPDX-License-Identifier: MIT
#ifndef DM_HTTP_H
#define DM_HTTP_H

#include "dm_common.h"

// ---- server address --------------------------------------------------------------------

typedef struct
{
    char host[64];
    uint16_t port;
    char path[96]; // always starts with '/'
} dm_url;

enum
{
    DM_URL_OK = 0,
    DM_URL_EMPTY = -1, // no address set
    DM_URL_BAD = -2,   // not an http:// address
    DM_URL_HTTPS = -3, // https:// (the DS cannot do modern TLS)
};
int dm_url_parse(const char *url, dm_url *u);
// Base address + a name on it ("upload", "fixes.txt"): the base's path gets
// the name added (a '/' is put between them when missing).
int dm_url_join(const char *base, const char *name, dm_url *u);

// ---- requests ------------------------------------------------------------------------------

// The head of a request: a GET, or with type (the Content-Type of what
// follows) a POST of body_len bytes. Returns its length, 0 when it does not
// fit.
size_t dm_http_head(const dm_url *u, const char *type, size_t body_len, const char *user_agent, char *out,
                    size_t len);

// ---- answers ---------------------------------------------------------------------------------

#define DM_HTTP_HEAD_MAX 4096

// Takes a piece of the body; false stops the transfer.
typedef bool (*dm_http_body_fn)(void *ctx, const void *data, uint32_t len);

typedef struct
{
    char head[DM_HTTP_HEAD_MAX]; // the status line and headers, NUL-terminated
    uint32_t head_len;
    bool head_done;
    int status;          // 200, 404, ...; 0 until the head is here
    long content_length; // -1 when not sent
    uint32_t body;       // body bytes so far
    bool done;           // the whole answer is here
    const char *error;   // why it cannot be used, NULL while fine
    // a body that comes in chunks, each with its length before it
    bool chunked;
    uint8_t cstate, cdigits;
    uint32_t cleft;
} dm_http_in;

void dm_http_in_init(dm_http_in *h);
// Reads an answer as it arrives and hands its body to fn. false: stop
// listening, because all of it is here (done) or it cannot be used (error).
bool dm_http_in_feed(dm_http_in *h, const void *data, uint32_t len, dm_http_body_fn fn, void *ctx);
// After the connection ended: true when a whole answer arrived.
bool dm_http_in_finish(dm_http_in *h);

// Something on the way answered instead of the DS Medic server: a filter or
// the protection in front of the server, or the login page of a hotspot.
#define DM_HTTP_BLOCKED "This Wi-Fi was blocked on the way to the server. Try another Wi-Fi, or try again later"
#define DM_HTTP_OTHER_PAGE "Another page answered instead of the server: this Wi-Fi may need a login first"
// Which of the two a status says, NULL when it can be the server's own.
const char *dm_http_on_the_way(int status);

#endif // DM_HTTP_H
