// DS Medic on the console - the internet: names (DNS), connections (TCP) and
// web requests (HTTP).
// SPDX-License-Identifier: MIT
#include "ds.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include <nds/cothread.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>

bool plat_net_dns(const char *host, uint8_t ip[4], uint32_t *ms)
{
    uint64_t t0 = dm_time_us();
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    int rc = getaddrinfo(host, NULL, &hints, &res);
    *ms = (uint32_t)((dm_time_us() - t0) / 1000);
    if (rc != 0 || !res || !res->ai_addr)
    {
        if (res)
            freeaddrinfo(res);
        return false;
    }
    const struct sockaddr_in *sa = (const struct sockaddr_in *)(const void *)res->ai_addr;
    memcpy(ip, &sa->sin_addr.s_addr, 4);
    freeaddrinfo(res);
    return true;
}

// While the network is waited for, the screen goes on: sink gets (NULL, 0)
// ten times a second (plat_net_stream in plat.h).
typedef struct
{
    plat_sink_fn sink;
    void *ctx;
    uint64_t last;
} net_wait;

// Lets the network work. false: sink wants to stop.
static bool net_waiting(net_wait *w)
{
    cothread_yield();
    if (!w || dm_time_us() - w->last < 100000)
        return true;
    bool go = w->sink(w->ctx, NULL, 0);
    w->last = dm_time_us();
    return go;
}

static int tcp_connect(const uint8_t ip[4], uint16_t port, uint32_t timeout_ms, uint32_t *ms, bool *refused,
                       net_wait *w)
{
    *refused = false;
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    int one = 1;
    ioctl(fd, FIONBIO, (char *)&one);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    memcpy(&sa.sin_addr.s_addr, ip, 4);
    uint64_t t0 = dm_time_us();
    int rc = connect(fd, (struct sockaddr *)&sa, sizeof(sa));
    if (rc != 0 && errno != EINPROGRESS && errno != EALREADY && errno != EWOULDBLOCK)
    {
        *refused = errno == ECONNREFUSED;
        *ms = (uint32_t)((dm_time_us() - t0) / 1000);
        closesocket(fd);
        return -1;
    }
    while (rc != 0)
    {
        fd_set wset;
        FD_ZERO(&wset);
        FD_SET(fd, &wset);
        struct timeval tv = { 0, 0 };
        int s = select(fd + 1, NULL, &wset, NULL, &tv);
        if (s > 0)
        {
            int err = 0;
            socklen_t len = sizeof(err);
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
            if (err != 0)
            {
                *refused = err == ECONNREFUSED;
                *ms = (uint32_t)((dm_time_us() - t0) / 1000);
                closesocket(fd);
                return -1;
            }
            break;
        }
        if (dm_time_us() - t0 > (uint64_t)timeout_ms * 1000 || !net_waiting(w))
        {
            closesocket(fd);
            return -1;
        }
    }
    *ms = (uint32_t)((dm_time_us() - t0) / 1000);
    return fd;
}

int plat_net_tcp(const uint8_t ip[4], uint16_t port, uint32_t timeout_ms, uint32_t *ms)
{
    bool refused;
    int fd = tcp_connect(ip, port, timeout_ms, ms, &refused, NULL);
    if (fd < 0)
        return refused ? 0 : -1;
    shutdown(fd, SHUT_RDWR);
    closesocket(fd);
    return 1;
}

static bool parse_ipv4(const char *s, uint8_t ip[4])
{
    for (int i = 0; i < 4; i++)
    {
        if (*s < '0' || *s > '9')
            return false;
        unsigned v = 0;
        int digits = 0;
        while (*s >= '0' && *s <= '9' && digits < 4)
        {
            v = v * 10 + (unsigned)(*s++ - '0');
            digits++;
        }
        if (v > 255 || (i < 3 && *s++ != '.'))
            return false;
        ip[i] = (uint8_t)v;
    }
    return *s == 0;
}

static bool send_all(int fd, const void *data, uint32_t len, uint64_t t0, uint32_t timeout_ms, net_wait *w)
{
    const char *p = data;
    uint32_t sent = 0;
    while (sent < len)
    {
        uint32_t part = len - sent > 1024 ? 1024 : len - sent;
        int n = send(fd, p + sent, part, 0);
        if (n > 0)
        {
            sent += (uint32_t)n;
            continue;
        }
        if (n < 0 && errno != EWOULDBLOCK && errno != EAGAIN && errno != EINPROGRESS && errno != ENOMEM &&
            errno != ENOBUFS)
            return false; // the connection is gone
        if (dm_time_us() - t0 > (uint64_t)timeout_ms * 1000 || !net_waiting(w))
            return false;
    }
    return true;
}

// Reads until the server closes the connection or the time runs out.
static int32_t recv_all(int fd, char *buf, uint32_t buflen, uint64_t t0, uint32_t timeout_ms, uint32_t *ms_first,
                        uint32_t *ms_total)
{
    uint32_t got = 0, stored = 0;
    bool first = false;
    static char chunk[1024];
    for (;;)
    {
        int n = recv(fd, chunk, sizeof(chunk), 0);
        if (n > 0)
        {
            if (!first)
            {
                first = true;
                if (ms_first)
                    *ms_first = (uint32_t)((dm_time_us() - t0) / 1000);
            }
            if (stored + 1 < buflen)
            {
                uint32_t c = (uint32_t)n;
                if (c > buflen - 1 - stored)
                    c = buflen - 1 - stored;
                memcpy(buf + stored, chunk, c);
                stored += c;
            }
            got += (uint32_t)n;
        }
        else if (n == 0)
            break; // closed
        else if (errno != EWOULDBLOCK && errno != EAGAIN)
            break;
        if (dm_time_us() - t0 > (uint64_t)timeout_ms * 1000)
            break;
        if (n <= 0)
            cothread_yield();
    }
    if (buflen)
        buf[stored] = 0;
    if (ms_total)
        *ms_total = (uint32_t)((dm_time_us() - t0) / 1000);
    return first ? (int32_t)got : -1;
}

int32_t plat_net_http(const char *host, const char *path, char *buf, uint32_t buflen, uint32_t timeout_ms,
                      uint32_t *ms_first, uint32_t *ms_total)
{
    uint8_t ip[4];
    uint32_t dns_ms, conn_ms;
    if (!plat_net_dns(host, ip, &dns_ms))
        return -1;
    uint64_t t0 = dm_time_us();
    bool refused;
    int fd = tcp_connect(ip, 80, timeout_ms, &conn_ms, &refused, NULL);
    if (fd < 0)
        return -1;
    char req[256];
    int len = snprintf(req, sizeof(req),
                       "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: DSMedic/" DM_VERSION_FULL
                       " (Nintendo DS)\r\nAccept: */*\r\nConnection: close\r\n\r\n",
                       path, host);
    if (len < 0 || len >= (int)sizeof(req) || !send_all(fd, req, (uint32_t)len, t0, timeout_ms, NULL))
    {
        closesocket(fd);
        return -1;
    }
    int32_t got = recv_all(fd, buf, buflen, t0, timeout_ms, ms_first, ms_total);
    shutdown(fd, SHUT_RDWR);
    closesocket(fd);
    return got;
}

int32_t plat_net_stream(const char *host, uint16_t port, const char *head, const void *body, uint32_t body_len,
                        plat_sink_fn sink, void *ctx, uint32_t idle_ms)
{
    uint8_t ip[4];
    uint32_t dns_ms, conn_ms;
    if (!parse_ipv4(host, ip) && !plat_net_dns(host, ip, &dns_ms))
        return PLAT_NET_NO_NAME;
    net_wait w = { sink, ctx, 0 };
    bool refused;
    int fd = tcp_connect(ip, port, DM_MIN(idle_ms, CONNECT_MS), &conn_ms, &refused, &w);
    if (fd < 0)
        return PLAT_NET_NO_CONNECTION;
    int32_t got = PLAT_NET_NO_ANSWER;
    if (send_all(fd, head, (uint32_t)strlen(head), dm_time_us(), idle_ms, &w) &&
        (!body || !body_len || send_all(fd, body, body_len, dm_time_us(), idle_ms, &w)))
    {
        static char chunk[2048];
        uint64_t last = dm_time_us();
        uint32_t total = 0;
        bool any = false;
        for (;;)
        {
            int n = recv(fd, chunk, sizeof(chunk), 0);
            uint64_t now = dm_time_us();
            if (n > 0)
            {
                any = true;
                total += (uint32_t)n;
                last = now;
                if (!sink(ctx, chunk, (uint32_t)n))
                    break;
                continue;
            }
            if (n == 0 || (errno != EWOULDBLOCK && errno != EAGAIN))
                break; // closed, or an error
            if (now - last > (uint64_t)idle_ms * 1000 || !net_waiting(&w))
                break;
        }
        if (any)
            got = (int32_t)total;
    }
    shutdown(fd, SHUT_RDWR);
    closesocket(fd);
    return got;
}
