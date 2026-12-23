// DS Medic - a download that is checked before it replaces anything.
// SPDX-License-Identifier: MIT
#include "tools.h"
#include "hash.h"

#include <string.h>

void dm_dl_init(dm_dl *d, uint32_t limit, dm_http_body_fn write, void *ctx)
{
    memset(d, 0, sizeof(*d));
    dm_http_in_init(&d->http);
    d->limit = limit;
    d->write = write;
    d->ctx = ctx;
    dm_sha1_init(&d->sha);
}

// What the head of the answer says is wrong.
static bool head_ok(dm_dl *d)
{
    int st = d->http.status;
    if (st == 404)
        d->error = "The server does not have it (error 404)";
    else if (st == 429)
        d->error = "Too many downloads from your connection for now. Try again in a few minutes";
    else if (dm_http_on_the_way(st))
        d->error = dm_http_on_the_way(st);
    else if (st == 502 || st == 503)
        d->error = "The server cannot give it out right now. Try again later";
    else if (st != 200)
        d->error = "The server answered with an error";
    else if (d->http.content_length > (long)d->limit)
        d->error = "The file is bigger than the list says";
    return !d->error;
}

static bool dl_body(void *ctx, const void *data, uint32_t len)
{
    dm_dl *d = ctx;
    if (!head_ok(d))
        return false;
    if (len > d->limit - d->http.body)
    {
        d->error = "The file is bigger than the list says";
        return false;
    }
    dm_sha1_update(&d->sha, data, len);
    return !d->write || d->write(d->ctx, data, len);
}

bool dm_dl_feed(dm_dl *d, const void *data, uint32_t len)
{
    if (d->error)
        return false;
    bool more = dm_http_in_feed(&d->http, data, len, dl_body, d);
    if (!d->error)
        d->error = d->http.error; // NULL when it is complete
    return more;
}

bool dm_dl_finish(dm_dl *d, uint8_t sha1[20])
{
    dm_sha1_final(&d->sha, sha1);
    if (!d->error && d->http.head_done && !d->http.error)
        head_ok(d);
    if (!d->error && !dm_http_in_finish(&d->http))
        d->error = d->http.error;
    return !d->error;
}
