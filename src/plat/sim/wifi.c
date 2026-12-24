// DS Medic in the simulator - Wi-Fi: made-up networks for the scan, the
// connection, and the hosts that the network test asks. wifi_log.txt keeps
// when the console went online and off again.
// SPDX-License-Identifier: MIT
#include "sim.h"
#include "clock.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/random.h>

static bool g_wifi;
static uint32_t g_scan_start, g_conn_start;
net_state sim_net;

// wifi_log.txt: when the console went online and off again, and what it asked
// for meanwhile.
void net_log(const char *fmt, ...)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/wifi_log.txt", O.out);
    FILE *f = fopen(path, "a");
    if (!f)
        return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

void net_finish(void)
{
    if (sim_net != NET_OFF)
        net_log("left on");
    if (sim_awake)
        net_log("kept awake");
}

bool plat_wifi_init(void)
{
    g_wifi = !O.wifi_fail;
    return g_wifi;
}

bool plat_wifi_dsi_mode(void)
{
    return g_wifi && prof_dsi_mode();
}

int plat_wifi_wfc_count(void)
{
    return (g_wifi && !O.no_wfc) ? 1 : 0;
}

void plat_wifi_scan_start(void)
{
    g_scan_start = sim_frames;
}

void plat_wifi_off(void)
{
}

void plat_wifi_scan_get(dm_scan *sc)
{
    static const struct
    {
        const char *ssid;
        int ch, dbm;
        dm_sec sec;
    } aps[] = {
        { "HomeNet", 6, -48, DM_SEC_WPA2 },     { "HomeNet-Guest", 6, -52, DM_SEC_OPEN },
        { "Neighbour5G", 11, -71, DM_SEC_WPA2 }, { "OldRouter", 1, -66, DM_SEC_WEP },
        { "CoffeeShop", 1, -80, DM_SEC_OPEN },  { "PrinterSetup", 11, -84, DM_SEC_WPA },
        { "", 6, -77, DM_SEC_WPA2 },
    };
    memset(sc, 0, sizeof(*sc));
    sc->dsi_mode = plat_wifi_dsi_mode();
    if (!g_wifi)
        return;
    int visible = DM_MIN((int)((sim_frames - g_scan_start) / 30) + 2, (int)DM_ARRAY_LEN(aps));
    // away from the router for 10 seconds, 1 dB weaker every 15 frames, and back again
    int step = O.wifi_walk ? (int)((sim_frames - g_scan_start) / 15 % 80) : 0, weaker = step < 40 ? step : 80 - step;
    for (int i = 0; i < visible; i++)
    {
        const int dbm = aps[i].dbm - weaker;
        if (dbm < -95)
            continue; // out of range
        dm_ap *o = &sc->ap[sc->n++];
        dm_strlcpy(o->ssid, aps[i].ssid, sizeof(o->ssid));
        static const uint8_t base[6] = { 0x02, 0x1A, 0x11, 0x00, 0x00, 0x00 };
        memcpy(o->bssid, base, 6);
        o->bssid[5] = (uint8_t)(0x10 + i);
        o->channel = (uint8_t)aps[i].ch;
        // a number from 0 to 255 in DS mode
        o->rssi = sc->dsi_mode ? dbm : (dbm + 100) * 4;
        o->security = aps[i].sec;
        o->compatible = sc->dsi_mode ? aps[i].sec != DM_SEC_OTHER : (aps[i].sec == DM_SEC_OPEN || aps[i].sec == DM_SEC_WEP);
    }
}

int plat_net_connect_start(void)
{
    if (!g_wifi || O.no_wfc)
        return -1;
    if (sim_net != NET_OFF)
        die("connecting while there is a connection already");
    sim_net = NET_JOINING;
    g_conn_start = sim_frames;
    uint16_t jitter = 0;
    if (O.net_real && getrandom(&jitter, sizeof(jitter), 0) == sizeof(jitter))
        sim_us += jitter; // no two connections take equally long
    return 0;
}

int plat_net_connect_poll(dm_net_result *r)
{
    uint32_t f = sim_frames - g_conn_start;
    if (f < 60)
        return 0;
    if (!r->associated)
    {
        r->associated = true;
        r->assoc_ms = 1830;
        r->ap_signal_ok = true;
        r->ap_dsi_mode = prof_dsi_mode();
        r->ap_signal = r->ap_dsi_mode ? -48 : (-66 + 100) * 4;
    }
    if (O.dhcp_fail)
    {
        if (f < 400)
            return 0;
        dm_strlcpy(r->error, "DHCP timed out", sizeof(r->error));
        return -1;
    }
    if (f < 110)
        return 0;
    dm_strlcpy(r->ap_ssid, prof_dsi_mode() ? "HomeNet" : "OldRouter", sizeof(r->ap_ssid));
    static const uint8_t ip[4] = { 192, 168, 1, 50 }, gw[4] = { 192, 168, 1, 1 }, mask[4] = { 255, 255, 255, 0 };
    memcpy(r->ip, ip, 4);
    memcpy(r->gw, gw, 4);
    memcpy(r->mask, mask, 4);
    memcpy(r->dns1, gw, 4);
    r->dhcp_ok = true;
    if (sim_net != NET_ON)
        net_log("on");
    sim_net = NET_ON;
    return 1;
}

void plat_net_disconnect(void)
{
    if (sim_net == NET_ON)
        net_log("off");
    sim_net = NET_OFF;
}

bool plat_net_dns(const char *host, uint8_t ip[4], uint32_t *ms)
{
    *ms = 23;
    if (O.net_local)
        return false;
    uint32_t h = 2166136261u;
    for (const char *p = host; *p; p++)
        h = (h ^ (uint8_t)*p) * 16777619u;
    ip[0] = 93;
    ip[1] = (uint8_t)(h >> 8);
    ip[2] = (uint8_t)(h >> 16);
    ip[3] = (uint8_t)(h >> 24);
    return true;
}

int plat_net_tcp(const uint8_t ip[4], uint16_t port, uint32_t timeout_ms, uint32_t *ms)
{
    (void)port;
    bool local = ip[0] == 192 && ip[1] == 168;
    if (O.net_local && !local)
    {
        *ms = timeout_ms;
        return -1;
    }
    *ms = local ? 3 : 18 + ip[0] % 17;
    return 1;
}

int32_t plat_net_http(const char *host, const char *path, char *buf, uint32_t buflen, uint32_t timeout_ms,
                      uint32_t *ms_first, uint32_t *ms_total)
{
    (void)timeout_ms;
    if (O.net_local)
        return -1;
    char date[64];
    int64_t now = plat_unix_time();
    static const char *wd[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    static const char *mo[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    int64_t days = now / 86400, rem = now % 86400;
    int64_t z = days + 719468, era = z / 146097, doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int d = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9);
    if (m <= 2)
        y++;
    snprintf(date, sizeof(date), "%s, %02d %s %04d %02d:%02d:%02d GMT", wd[dm_weekday_from_civil((int)y, m, d)], d,
             mo[m - 1], (int)y, (int)(rem / 3600), (int)(rem / 60 % 60), (int)(rem % 60));
    char resp[600];
    int32_t total;
    if (strstr(host, "detectportal") && O.net_portal)
    {
        snprintf(resp, sizeof(resp), "HTTP/1.1 302 Found\r\nDate: %s\r\nLocation: http://login.hotspot/\r\n\r\n", date);
        total = (int32_t)strlen(resp);
    }
    else if (strstr(host, "detectportal"))
    {
        snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: %s\r\nContent-Length: 8\r\n\r\nsuccess\n", date);
        total = (int32_t)strlen(resp);
    }
    else if (strstr(path, "MB.zip"))
    {
        snprintf(resp, sizeof(resp), "HTTP/1.1 200 OK\r\nDate: %s\r\nContent-Type: application/zip\r\n\r\n", date);
        total = 600 * 1024;
    }
    else
    {
        snprintf(resp, sizeof(resp),
                 "HTTP/1.1 200 OK\r\nDate: %s\r\nContent-Type: text/html\r\nContent-Length: 1256\r\n\r\n<!doctype html>"
                 "<html><head><title>Example Domain</title></head></html>",
                 date);
        total = 1256 + 120;
    }
    dm_strlcpy(buf, resp, buflen);
    *ms_first = 41;
    *ms_total = strstr(path, "MB.zip") ? 4000 : 55;
    return total;
}
