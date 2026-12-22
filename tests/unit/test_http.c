// Server addresses, request heads, and answers read as they arrive.
// SPDX-License-Identifier: MIT
#include "http.h"
#include "tt.h"

static void test_http_url(void)
{
    dm_url u;
    CHECK_EQ(dm_url_parse("http://example.com/dsmedic/upload", &u), DM_URL_OK);
    CHECK_STR(u.host, "example.com");
    CHECK_EQ(u.port, 80);
    CHECK_STR(u.path, "/dsmedic/upload");
    CHECK_EQ(dm_url_parse("  HTTP://10.0.0.5:8080", &u), DM_URL_OK);
    CHECK_STR(u.host, "10.0.0.5");
    CHECK_EQ(u.port, 8080);
    CHECK_STR(u.path, "/");
    CHECK_EQ(dm_url_parse("https://example.com/", &u), DM_URL_HTTPS);
    CHECK_EQ(dm_url_parse("", &u), DM_URL_EMPTY);
    CHECK_EQ(dm_url_parse(NULL, &u), DM_URL_EMPTY);
    CHECK_EQ(dm_url_parse("ftp://x/", &u), DM_URL_BAD);
    CHECK_EQ(dm_url_parse("http://:80/", &u), DM_URL_BAD);
    CHECK_EQ(dm_url_parse("http://host:0/", &u), DM_URL_BAD);
    CHECK_EQ(dm_url_parse("http://host:99999/", &u), DM_URL_BAD);
    CHECK_EQ(dm_url_parse("http://host/a b", &u), DM_URL_BAD);
    CHECK_EQ(dm_url_parse("http://ho_st/", &u), DM_URL_BAD);

    CHECK_EQ(dm_url_join("http://example.com/dsmedic/", "upload", &u), DM_URL_OK);
    CHECK_STR(u.path, "/dsmedic/upload");
    CHECK_EQ(dm_url_join("http://example.com/dsmedic", "fixes.txt", &u), DM_URL_OK);
    CHECK_STR(u.path, "/dsmedic/fixes.txt");
    CHECK_EQ(dm_url_join("http://example.com", "upload", &u), DM_URL_OK);
    CHECK_STR(u.path, "/upload");
    CHECK_EQ(dm_url_join("http://example.com/x/?k=1", "upload", &u), DM_URL_OK);
    CHECK_STR(u.path, "/x/upload");
}

static void test_http_head(void)
{
    dm_url u;
    char head[400];
    CHECK_EQ(dm_url_parse("http://example.com:8080/up", &u), DM_URL_OK);
    size_t n = dm_http_head(&u, "application/json", 1234, "DSMedic/1.2.0", head, sizeof(head));
    CHECK_STR(head, "POST /up HTTP/1.1\r\nHost: example.com:8080\r\nUser-Agent: DSMedic/1.2.0\r\nAccept: */*\r\n"
                    "Content-Type: application/json\r\nContent-Length: 1234\r\nConnection: close\r\n\r\n");
    CHECK_EQ(n, strlen(head));
    CHECK_EQ(dm_http_head(&u, "application/json", 1, "x", head, 60), 0);
    CHECK_EQ(dm_url_parse("http://example.com/", &u), DM_URL_OK);
    CHECK(dm_http_head(&u, NULL, 0, "DSMedic/1.2.0", head, sizeof(head)) > 0);
    CHECK_STR(head, "GET / HTTP/1.1\r\nHost: example.com\r\nUser-Agent: DSMedic/1.2.0\r\nAccept: */*\r\n"
                    "Connection: close\r\n\r\n");
    CHECK_EQ(dm_http_head(&u, NULL, 0, "x", head, 20), 0);
}

typedef struct
{
    char s[256];
    uint32_t n;
} text;

static bool add(void *ctx, const void *d, uint32_t n)
{
    text *t = ctx;
    if (t->n + n >= sizeof(t->s))
        return false;
    memcpy(t->s + t->n, d, n);
    t->n += n;
    t->s[t->n] = 0;
    return true;
}

// Feeds an answer in pieces of `step` bytes; true when it is whole.
static bool take(dm_http_in *h, text *t, const char *resp, size_t step)
{
    size_t len = strlen(resp);
    memset(t, 0, sizeof(*t));
    dm_http_in_init(h);
    for (size_t i = 0; i < len; i += step)
        if (!dm_http_in_feed(h, resp + i, (uint32_t)(len - i < step ? len - i : step), add, t))
            break;
    return dm_http_in_finish(h);
}

static void test_http_answers(void)
{
    static dm_http_in h;
    text t;
    static const char sized[] = "HTTP/1.1 200 OK\r\nServer: a\r\ncontent-LENGTH:5\r\n\r\nhelloEXTRA";
    static const char closed[] = "HTTP/1.0 200 OK\r\nX-Content-Length: 5\r\n\r\nhello, until it closes";
    static const char chunks[] = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Length: 3\r\n\r\n"
                                 "5\r\nhello\r\n1;name=\"x;y\"\r\n,\r\n00C\r\n every split.\r\n0\r\nExpires: 0\r\nA: b\r\n\r\nEXTRA";
    for (size_t step = 1; step <= sizeof(chunks); step++)
    {
        CHECK(take(&h, &t, sized, step));
        CHECK(h.done && h.status == 200 && h.content_length == 5 && h.body == 5);
        CHECK_STR(t.s, "hello"); // nothing after the length counts
        CHECK(take(&h, &t, closed, step));
        CHECK_EQ(h.content_length, -1);
        CHECK_STR(t.s, "hello, until it closes");
    }
    // (12 bytes in the third chunk)
    static const char chunks2[] = "HTTP/1.1 200 OK\r\nTransfer-Encoding: Chunked\r\nContent-Length: 3\r\n\r\n"
                                  "5\r\nhello\r\n1;name=\"x;y\"\r\n,\r\n00C\r\n every split\r\n0\r\nExpires: 0\r\nA: b\r\n\r\nEXTRA";
    for (size_t step = 1; step <= sizeof(chunks2); step++)
    {
        CHECK(take(&h, &t, chunks2, step));
        CHECK(h.done && h.chunked && h.body == 18);
        CHECK_STR(t.s, "hello, every split");
        // the first one has 13 bytes where it says 12
        CHECK(!take(&h, &t, chunks, step));
        CHECK_STR(h.error, "The server's answer is damaged");
    }
    // an error's text comes through as well
    CHECK(take(&h, &t, "HTTP/1.1 503 No\r\nContent-Length: 4\r\n\r\nbusy", 9));
    CHECK_EQ(h.status, 503);
    CHECK_STR(t.s, "busy");
    // no body
    CHECK(take(&h, &t, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n", 9));
    CHECK(h.done && h.body == 0);
    CHECK(take(&h, &t, "HTTP/1.1 204 No Content\r\n\r\n", 9));
    CHECK(h.done);
    // an interim answer before the real one
    CHECK(take(&h, &t, "HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok", 7));
    CHECK_EQ(h.status, 200);
    CHECK_STR(t.s, "ok");
}

static void test_http_bad_answers(void)
{
    static dm_http_in h;
    text t;
    CHECK(!take(&h, &t, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhell", 3));
    CHECK_STR(h.error, "The connection was cut off");
    CHECK(!take(&h, &t, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n", 3));
    CHECK_STR(h.error, "The connection was cut off");
    CHECK(!take(&h, &t, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\n", 3));
    CHECK_STR(h.error, "The connection was cut off");
    CHECK(!take(&h, &t, "HTTP/1.1 200 OK\r\nContent-Le", 3));
    CHECK_STR(h.error, "The connection was cut off");
    CHECK(!take(&h, &t, "", 3));
    CHECK_STR(h.error, "The server sent nothing");
    CHECK(!take(&h, &t, "<html>hello</html>\r\n\r\n", 3));
    CHECK_STR(h.error, "The server's answer was not HTTP");
    static const char *const k_chunks[] = { "x\r\nhello", "\r\nhello", "FFFFFFFF\r\nhello", "-5\r\nhello", "5hello" };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_chunks); i++)
    {
        char r[128];
        snprintf(r, sizeof(r), "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n%s", k_chunks[i]);
        CHECK(!take(&h, &t, r, 4));
        CHECK_STR(h.error, "The server's answer is damaged");
        CHECK_EQ(t.n, 0);
    }
    // a length that is no number, or absurd: read until the connection ends
    CHECK(take(&h, &t, "HTTP/1.1 200 OK\r\nContent-Length: x\r\n\r\nabc", 3));
    CHECK_EQ(h.content_length, -1);
    CHECK(take(&h, &t, "HTTP/1.1 200 OK\r\nContent-Length: 99999999999\r\n\r\nabc", 3));
    CHECK_EQ(h.content_length, -1);
    // a header without end
    memset(&t, 0, sizeof(t));
    dm_http_in_init(&h);
    CHECK(dm_http_in_feed(&h, "HTTP/1.1 200 OK\r\nX: ", 20, add, &t));
    bool more = true;
    for (int i = 0; i < 5000 && more; i++)
        more = dm_http_in_feed(&h, "yyyyyyyyyy", 10, add, &t);
    CHECK(!more);
    CHECK_STR(h.error, "The server's answer has a header that is too long");
    // the receiver has had enough
    memset(&t, 0, sizeof(t));
    t.n = sizeof(t.s) - 2;
    dm_http_in_init(&h);
    CHECK(!dm_http_in_feed(&h, "HTTP/1.1 200 OK\r\n\r\nabc", 22, add, &t));
    CHECK_STR(h.error, "Stopped");
    CHECK(!dm_http_in_finish(&h));
}

static void test_http_on_the_way(void)
{
    CHECK_STR(dm_http_on_the_way(403), DM_HTTP_BLOCKED); // a filter, or the protection in front of the server
    CHECK_STR(dm_http_on_the_way(451), DM_HTTP_BLOCKED);
    CHECK_STR(dm_http_on_the_way(302), DM_HTTP_OTHER_PAGE); // hotspots with a login page
    CHECK_STR(dm_http_on_the_way(307), DM_HTTP_OTHER_PAGE);
    CHECK_STR(dm_http_on_the_way(511), DM_HTTP_OTHER_PAGE);
    static const int own[] = { 200, 400, 404, 413, 421, 426, 429, 500, 503, 0 };
    for (size_t i = 0; i < DM_ARRAY_LEN(own); i++)
        CHECK(dm_http_on_the_way(own[i]) == NULL);
    // the app's shortest buffer for it has 96 bytes
    CHECK(strlen(DM_HTTP_BLOCKED) < 96 && strlen(DM_HTTP_OTHER_PAGE) < 96);
}

const tt_case http_tests[] = {
    TT_CASE(test_http_url),
    TT_CASE(test_http_head),
    TT_CASE(test_http_answers),
    TT_CASE(test_http_bad_answers),
    TT_CASE(test_http_on_the_way),
    { NULL, NULL },
};
