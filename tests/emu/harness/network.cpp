// --net: what is behind melonDS's access point.
// SPDX-License-Identifier: MIT
#include "harness.h"

#include <algorithm>
#include <csignal>
#include <cstring>
#include <deque>

#include <arpa/inet.h>
#include <netdb.h>
#include <sys/socket.h>

#include "net/Net_Slirp.h"
#include <libslirp.h>

static std::unique_ptr<Net_Slirp> net;
struct NetPacket
{
    long due; // frame
    std::vector<u8> data;
};
static std::deque<NetPacket> net_queue; // for the DS
static int net_port;
static bool net6_on;

// Net_Slirp.cpp and libslirp are compiled to call these three instead of
// slirp_new, getaddrinfo and connect.
extern "C" Slirp *harness_slirp_new(const SlirpConfig *cfg, const SlirpCb *cb, void *opaque)
{
    SlirpConfig c = *cfg;
    if (net6_on)
    {
        c.in6_enabled = true;
        c.vprefix_len = 64;
        inet_pton(AF_INET6, "fd00::", &c.vprefix_addr6);
        inet_pton(AF_INET6, "fd00::2", &c.vhost6);
        inet_pton(AF_INET6, "fd00::3", &c.vnameserver6);
    }
    return slirp_new(&c, cb, opaque);
}

extern "C" int harness_getaddrinfo(const char *, const char *, const struct addrinfo *, struct addrinfo **res)
{
    static struct sockaddr_in here;
    static struct addrinfo info;
    here.sin_family = AF_INET;
    here.sin_addr.s_addr = htonl(0x0A400001); // the gateway, which is this PC
    info.ai_family = AF_INET;
    info.ai_addr = reinterpret_cast<struct sockaddr *>(&here);
    info.ai_addrlen = sizeof(here);
    *res = &info;
    return 0;
}

extern "C" int harness_connect(int fd, const struct sockaddr *, socklen_t)
{
    struct sockaddr_in here = {};
    here.sin_family = AF_INET;
    here.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    here.sin_port = htons((u16)net_port);
    return connect(fd, reinterpret_cast<struct sockaddr *>(&here), sizeof(here));
}

static void net_in(const u8 *data, int len)
{
    NetPacket p{ g.frame, { data, data + len } };
    if (p.data[0] == 0x33 && p.data[1] == 0x33) // for everyone, in IPv6: melonDS's access point only knows FF:FF:...
        std::fill_n(p.data.begin(), 6, 0xFF);
    // IPv4, UDP, from port 67: the router hands out an address
    if (net6_on && len > 0x24 && data[0x0C] == 8 && data[0x0D] == 0 && data[0x17] == 17 && data[0x23] == 67)
        p.due += 30;
    net_queue.push_back(std::move(p));
}

void net_start(int port, bool net6)
{
    signal(SIGPIPE, SIG_IGN); // a server that hangs up must not end this program
    net_port = port;
    net6_on = net6;
    net = std::make_unique<Net_Slirp>(net_in);
}

void net_stop()
{
    net.reset();
}

namespace melonDS::Platform
{

int Net_SendPacket(u8 *data, int len, void *)
{
    if (len > 0x0D && data[0x0C] == 0x86 && data[0x0D] == 0xDD)
        fprintf(stderr, "[net] IPv6 from the DS\n"); // run_online.py looks for it
    return net ? net->SendPacket(data, len) : len;
}

int Net_RecvPacket(u8 *data, void *)
{
    if (!net)
        return 0;
    net->RecvCheck();
    auto p = std::find_if(net_queue.begin(), net_queue.end(), [](const NetPacket &x) { return x.due <= g.frame; });
    if (p == net_queue.end())
        return 0;
    int len = (int)p->data.size();
    memcpy(data, p->data.data(), p->data.size());
    net_queue.erase(p);
    return len;
}

} // namespace melonDS::Platform
