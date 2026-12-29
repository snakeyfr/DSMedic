// DS Medic - what the Wi-Fi scan and the network test found.
// SPDX-License-Identifier: MIT
#include "net.h"
#include "lang.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>

#include "clock.h"

const char *dm_sec_name(dm_sec s)
{
    switch (s)
    {
        case DM_SEC_OPEN:
            return "Open";
        case DM_SEC_WEP:
            return "WEP";
        case DM_SEC_WPA:
            return "WPA";
        case DM_SEC_WPA2:
            return "WPA2";
        default:
            return "Other";
    }
}

void dm_signal(char *out, size_t len, int rssi, bool dsi_mode)
{
    if (dsi_mode)
        phrase(out, len, "%d dBm", rssi);
    else
        phrase(out, len, "%d of 255", rssi);
}

int dm_signal_bar(int rssi, bool dsi_mode)
{
    if (dsi_mode)
        return DM_CLAMP((rssi + 90) * 2, 0, 100); // -90 dBm: empty, -40 dBm: full
    return DM_CLAMP(rssi * 100 / 255, 0, 100);
}

void dm_meter_add(dm_meter *m, int rssi)
{
    if (m->n == 0 || rssi > m->best)
        m->best = rssi;
    if (m->n == 0 || rssi < m->worst)
        m->worst = rssi;
    if (m->n == DM_METER_READINGS) // full: the oldest one goes
        memmove(&m->v[0], &m->v[1], sizeof(m->v[0]) * (size_t)--m->n);
    m->v[m->n++] = rssi;
}

static bool reaches(const dm_ap *ap, int channel)
{
    return ap->channel >= channel - DM_CHANNEL_REACH && ap->channel <= channel + DM_CHANNEL_REACH;
}

int dm_channel_networks(const dm_scan *sc, int channel)
{
    int n = 0;
    for (int i = 0; i < sc->n; i++)
        n += reaches(&sc->ap[i], channel);
    return n;
}

static int strongest_on(const dm_scan *sc, int channel)
{
    int best = INT32_MIN;
    for (int i = 0; i < sc->n; i++)
        if (reaches(&sc->ap[i], channel))
            best = DM_MAX(best, sc->ap[i].rssi);
    return best;
}

int dm_channel_least_used(const dm_scan *sc)
{
    static const int k_clear[] = { 1, 6, 11 };
    int best = k_clear[0];
    for (unsigned i = 1; i < DM_ARRAY_LEN(k_clear); i++)
    {
        const int c = k_clear[i], n = dm_channel_networks(sc, c), least = dm_channel_networks(sc, best);
        if (n < least || (n == least && strongest_on(sc, c) < strongest_on(sc, best)))
            best = c;
    }
    return best;
}

void dm_wifi_scan_report(const dm_scan *sc, dm_section *s, bool privacy)
{
    if (sc->n == 0)
    {
        sec_warn(s, "No access points found");
        sec_note(s, "These consoles only see 2.4 GHz networks. Try again close to a router that has one.");
        return;
    }
    int compat = 0, strongest = 0;
    for (int i = 0; i < sc->n; i++)
    {
        compat += sc->ap[i].compatible ? 1 : 0;
        if (sc->ap[i].rssi > sc->ap[strongest].rssi)
            strongest = i;
    }
    sec_pass(s, "Wi-Fi receives: %d {1?network|networks} found", sc->n);
    sec_kv(s, ST_NONE, "Joinable here", "%d of %d", compat, sc->n);
    char sig[24];
    const dm_ap *best = &sc->ap[strongest];
    dm_signal(sig, sizeof(sig), best->rssi, sc->dsi_mode);
    sec_kv(s, ST_NONE, "Strongest", "%s ch %u, %s", privacy ? "(hidden)" : (best->ssid[0] ? best->ssid : "(hidden SSID)"),
           best->channel, sig);
    if (compat == 0)
    {
        sec_info(s, "This console cannot join any of these networks");
        if (!sc->dsi_mode)
            sec_note(s, "In DS mode, Wi-Fi only works with open and WEP networks.");
    }
    sec_kv(s, ST_NONE, "Scan time", "%lu ms", (unsigned long)sc->scan_ms);
    sec_head(s, "Channels");
    sec_kv(s, ST_NONE, "Networks on 1, 6, 11", "%d, %d, %d", dm_channel_networks(sc, 1), dm_channel_networks(sc, 6),
           dm_channel_networks(sc, 11));
    sec_kv(s, ST_NONE, "Least used", "channel %d", dm_channel_least_used(sc));
    sec_note(s, "A network also takes four channels on each side of its own, so only 1, 6 and 11 are out of each "
                "other's way. A router works best where few others are.");
    sec_head(s, "Networks");
    for (int i = 0; i < sc->n && i < 16; i++)
    {
        const dm_ap *a = &sc->ap[i];
        sec_bar(s, ST_NONE, dm_signal_bar(a->rssi, sc->dsi_mode), "%-16.16s c%-2u %-4s%s",
                privacy ? "(hidden)" : (a->ssid[0] ? a->ssid : "(hidden)"), a->channel, dm_sec_name(a->security),
                a->compatible ? "" : " x");
    }
    if (sc->n > 16)
        sec_note(s, "... and %d more", sc->n - 16);
}

dm_net_level dm_net_verdict(const dm_net_result *r)
{
    if (!r->associated || !r->dhcp_ok)
        return DM_NET_NONE;
    int okc = 0;
    for (int i = 0; i < r->ntcp; i++)
        okc += r->tcp[i].ok ? 1 : 0;
    if (!r->dns_ok && okc == 0 && !r->http_ok)
        return DM_NET_LOCAL;
    if (r->dns_ok && r->http_ok && okc == r->ntcp)
        return DM_NET_FULL;
    return DM_NET_PARTIAL;
}

static void ipstr(char *o, size_t n, const uint8_t ip[4])
{
    snprintf(o, n, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

void dm_net_report(const dm_net_result *r, dm_section *s, bool privacy)
{
    char a[20];
    if (!r->wifi_hw_ok)
    {
        sec_fail(s, "The Wi-Fi hardware did not start");
        return;
    }
    if (!r->attempted)
    {
        sec_skip(s, "Connection test not run");
        return;
    }
    if (!r->associated)
    {
        sec_fail(s, "Could not connect to an access point");
        if (r->error[0])
            sec_note(s, "%s", r->error);
        sec_note(s, "Set up a connection in System Settings (DSi) or a WFC-compatible game; DS mode needs open/WEP.");
        sec_kv(s, ST_NONE, "Internet", "NONE");
        return;
    }
    sec_pass(s, "Connected to %s in %lu ms", privacy ? "access point" : r->ap_ssid, (unsigned long)r->assoc_ms);
    if (r->ap_signal_ok)
    {
        dm_signal(a, sizeof(a), r->ap_signal, r->ap_dsi_mode);
        sec_kv(s, ST_NONE, "Signal", "%s", a);
    }
    if (!r->dhcp_ok)
    {
        sec_fail(s, "No IP address (DHCP failed)");
        if (r->error[0])
            sec_note(s, "%s", r->error);
        sec_note(s, "Check the router's DHCP server and MAC filter.");
        sec_kv(s, ST_NONE, "Internet", "NONE");
        return;
    }
    ipstr(a, sizeof(a), r->ip);
    sec_kv(s, ST_PASS, "IP address", "%s", privacy ? "(hidden)" : a);
    ipstr(a, sizeof(a), r->gw);
    sec_kv(s, ST_NONE, "Gateway", "%s", privacy ? "(hidden)" : a);
    ipstr(a, sizeof(a), r->dns1);
    sec_kv(s, ST_NONE, "DNS server", "%s", privacy ? "(hidden)" : a);
    if (r->dns_ok)
        sec_kv(s, ST_PASS, "DNS lookup", "%s in %lu ms", r->dns_host, (unsigned long)r->dns_ms);
    else
        sec_kv(s, ST_FAIL, "DNS lookup", "%s failed", r->dns_host[0] ? r->dns_host : "name");
    for (int i = 0; i < r->ntcp; i++)
    {
        if (r->tcp[i].ok)
            sec_kv(s, ST_PASS, r->tcp[i].name, "%lu ms", (unsigned long)r->tcp[i].ms);
        else
            sec_kv(s, ST_FAIL, r->tcp[i].name, "unreachable");
    }
    if (r->http_ok)
        sec_kv(s, ST_PASS, "HTTP test", "%s: %d in %lu ms", r->http_host, r->http_status, (unsigned long)r->http_ms);
    else if (r->http_host[0])
        sec_kv(s, ST_FAIL, "HTTP test", "%s failed", r->http_host);
    if (r->throughput_kbs)
        sec_kv(s, ST_NONE, "Download", "%lu KB/s", (unsigned long)r->throughput_kbs);

    dm_net_level lv = dm_net_verdict(r);
    switch (lv)
    {
        case DM_NET_FULL:
            sec_pass(s, "Internet: FULL");
            break;
        case DM_NET_PARTIAL:
            sec_warn(s, "Internet: PARTIAL (some services failed)");
            break;
        case DM_NET_LOCAL:
            sec_warn(s, "Internet: LOCAL ONLY (router has no internet?)");
            break;
        default:
            sec_fail(s, "Internet: NONE");
    }
    uint32_t best = 0;
    for (int i = 0; i < r->ntcp; i++)
        if (r->tcp[i].ok && (!best || r->tcp[i].ms < best))
            best = DM_MAX(r->tcp[i].ms, 1u);
    if (best)
        sec_kv(s, ST_NONE, "Latency", "%lu ms", (unsigned long)best);
}

static const char *months[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };

int64_t dm_http_parse_date(const char *v)
{
    // "Sun, 06 Nov 1994 08:49:37 GMT"
    char wd[4], mon[4], tz[4];
    int d, y, hh, mm, ss;
    if (sscanf(v, "%3s, %d %3s %d %d:%d:%d %3s", wd, &d, mon, &y, &hh, &mm, &ss, tz) != 8)
        return 0;
    int m = 0;
    for (int i = 0; i < 12; i++)
        if (strcmp(mon, months[i]) == 0)
            m = i + 1;
    // a server can send anything: only a day that exists and a time of day count (RFC 9110, 5.6.7)
    if (y < 1970 || y > 9999 || d < 1 || d > dm_days_in_month(y, m) || strcmp(tz, "GMT") != 0)
        return 0;
    if (hh < 0 || hh > 23 || mm < 0 || mm > 59 || ss < 0 || ss > 60)
        return 0;
    return dm_unix_from_civil(y, m, d, hh, mm, ss);
}

int dm_http_status(const char *resp)
{
    if (strncmp(resp, "HTTP/1.", 7) != 0)
        return 0;
    const char *sp = strchr(resp, ' ');
    return sp ? atoi(sp + 1) : 0;
}

int dm_http_header(const char *resp, const char *name, char *out, size_t outlen)
{
    size_t nl = strlen(name);
    const char *p = strstr(resp, "\r\n");
    while (p)
    {
        p += 2;
        if (p[0] == '\r' && p[1] == '\n')
            break; // end of headers
        bool match = true;
        for (size_t i = 0; i < nl; i++)
            if (tolower((unsigned char)p[i]) != tolower((unsigned char)name[i]))
            {
                match = false;
                break;
            }
        if (match && p[nl] == ':')
        {
            const char *v = p + nl + 1;
            while (*v == ' ')
                v++;
            const char *e = strstr(v, "\r\n");
            size_t len = e ? (size_t)(e - v) : strlen(v);
            if (outlen)
            {
                size_t n = DM_MIN(len, outlen - 1);
                memcpy(out, v, n);
                out[n] = '\0';
            }
            return (int)len;
        }
        p = strstr(p, "\r\n");
    }
    if (outlen)
        out[0] = '\0';
    return -1;
}
