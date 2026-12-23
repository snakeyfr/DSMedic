// DS Medic - Wi-Fi scan analysis and connectivity verdict.
// SPDX-License-Identifier: MIT
#include "net.h"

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

int dm_signal_percent(const dm_ap *ap, bool dsi_mode)
{
    if (dsi_mode || ap->rssi < 0)
    {
        // dBm: -90 -> 0%, -40 -> 100%
        int p = (ap->rssi + 90) * 2;
        return DM_CLAMP(p, 0, 100);
    }
    // DS-mode dswifi RSSI is a raw 0..~110 value
    int p = ap->rssi * 100 / 100;
    return DM_CLAMP(p, 0, 100);
}

int dm_best_channel(const dm_scan *sc)
{
    static const int cands[3] = { 1, 6, 11 };
    int best = 1, bestload = 1 << 30;
    for (int c = 0; c < 3; c++)
    {
        int load = 0;
        for (int i = 0; i < sc->n; i++)
        {
            int d = sc->ap[i].channel - cands[c];
            if (d < 0)
                d = -d;
            if (d <= 4)
                load += (5 - d) * (1 + dm_signal_percent(&sc->ap[i], sc->dsi_mode) / 25);
        }
        if (load < bestload)
        {
            bestload = load;
            best = cands[c];
        }
    }
    return best;
}

void dm_wifi_scan_report(const dm_scan *sc, dm_section *s, bool privacy)
{
    sec_kv(s, ST_NONE, "Scan mode", "%s", sc->dsi_mode ? "DSi (WPA2 capable)" : "DS (open/WEP only)");
    if (sc->n == 0)
    {
        sec_warn(s, 20, "No access points found");
        sec_note(s, "Check that a 2.4 GHz network is nearby. If networks exist, the Wi-Fi antenna may be faulty.");
        return;
    }
    int compat = 0, strongest = -1, bestpct = -1;
    int perch[15] = { 0 };
    for (int i = 0; i < sc->n; i++)
    {
        const dm_ap *a = &sc->ap[i];
        if (a->compatible)
            compat++;
        int pct = dm_signal_percent(a, sc->dsi_mode);
        if (pct > bestpct)
        {
            bestpct = pct;
            strongest = i;
        }
        if (a->channel >= 1 && a->channel <= 14)
            perch[a->channel]++;
    }
    sec_pass(s, "Wi-Fi radio works: %d {1?network|networks} found", sc->n);
    sec_kv(s, ST_NONE, "Joinable here", "%d (%s)", compat, sc->dsi_mode ? "open/WEP/WPA/WPA2" : "open/WEP");
    if (strongest >= 0)
    {
        const dm_ap *a = &sc->ap[strongest];
        sec_kv(s, ST_NONE, "Strongest", "%s ch %u, %d%%", privacy ? "(hidden)" : (a->ssid[0] ? a->ssid : "(hidden SSID)"),
               a->channel, bestpct);
        if (bestpct < 25)
            sec_warn(s, 8, "All networks are weak (antenna problem?)");
    }
    if (compat == 0)
    {
        if (!sc->dsi_mode)
        {
            sec_warn(s, 5, "No open/WEP networks: DS mode can't join WPA");
            sec_note(s, "DS-mode Wi-Fi only supports open and WEP.");
        }
        else
            sec_warn(s, 5, "No joinable networks found");
    }
    char line[64];
    size_t pos = 0;
    for (int c = 1; c <= 13; c++)
        pos += (size_t)snprintf(line + pos, sizeof(line) - pos, "%c", perch[c] ? (char)('0' + DM_MIN(perch[c], 9)) : '.');
    sec_kv(s, ST_NONE, "APs/channel", "%s (ch 1-13)", line);
    sec_kv(s, ST_NONE, "Least busy", "channel %d (of 1/6/11)", dm_best_channel(sc));
    sec_kv(s, ST_NONE, "Scan time", "%lu ms", (unsigned long)sc->scan_ms);
    sec_head(s, "Networks");
    for (int i = 0; i < sc->n && i < 16; i++)
    {
        const dm_ap *a = &sc->ap[i];
        char mac[24];
        dm_fmt_mac(mac, sizeof(mac), a->bssid, privacy);
        sec_bar(s, a->compatible ? ST_NONE : ST_NONE, dm_signal_percent(a, sc->dsi_mode), "%-16.16s c%-2u %-4s%s",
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

const char *dm_net_level_name(dm_net_level l)
{
    switch (l)
    {
        case DM_NET_FULL:
            return "FULL";
        case DM_NET_PARTIAL:
            return "PARTIAL";
        case DM_NET_LOCAL:
            return "LOCAL ONLY";
        default:
            return "NONE";
    }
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
        sec_fail(s, 40, "Wi-Fi hardware did not initialise");
        return;
    }
    if (!r->attempted)
    {
        sec_skip(s, "Connection test not run");
        return;
    }
    if (!r->associated)
    {
        sec_fail(s, 30, "Could not connect to an access point");
        if (r->error[0])
            sec_note(s, "%s", r->error);
        sec_note(s, "Set up a connection in System Settings (DSi) or a WFC-compatible game; DS mode needs open/WEP.");
        sec_kv(s, ST_NONE, "Internet", "NONE");
        return;
    }
    sec_pass(s, "Connected to %s in %lu ms", privacy ? "access point" : r->ap_ssid, (unsigned long)r->assoc_ms);
    if (r->ap_signal_pct >= 0)
        sec_bar(s, ST_NONE, r->ap_signal_pct, "Signal %d%%", r->ap_signal_pct);
    if (!r->dhcp_ok)
    {
        sec_fail(s, 25, "No IP address (DHCP failed)");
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
            sec_warn(s, 10, "Internet: PARTIAL (some services failed)");
            break;
        case DM_NET_LOCAL:
            sec_warn(s, 20, "Internet: LOCAL ONLY (router has no internet?)");
            break;
        default:
            sec_fail(s, 30, "Internet: NONE");
    }
    // latency rating
    uint32_t best = 0;
    bool have = false;
    for (int i = 0; i < r->ntcp; i++)
        if (r->tcp[i].ok && (!have || r->tcp[i].ms < best))
        {
            best = r->tcp[i].ms;
            have = true;
        }
    if (have)
        sec_kv(s, best < 80 ? ST_PASS : (best < 250 ? ST_INFO : ST_WARN), "Latency", "%lu ms (%s)", (unsigned long)best,
               best < 80 ? "good" : best < 250 ? "ok" : "high");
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
    if (!m || d < 1 || d > 31 || hh > 23 || mm > 59 || ss > 60 || y < 1970 || strcmp(tz, "GMT") != 0)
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
