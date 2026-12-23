// DS Medic on the console - Wi-Fi: the scan, and the connection with the
// settings saved on the console.
// SPDX-License-Identifier: MIT
#include "ds.h"

#include <string.h>

#include <dswifi9.h>
#include <netinet/in.h>

static bool g_wifi_ok, g_wifi_dsi;
static uint64_t g_conn_t0;

#define JOIN_US 30000000ull    // for joining an access point and getting an address
#define ADDRESS_US 15000000ull // for the address alone, however long joining took

bool plat_wifi_init(void)
{
    if (g_wifi_ok)
        return true;
    unsigned flags = INIT_ONLY | (isDSiMode() ? WIFI_ATTEMPT_DSI_MODE : WIFI_DS_MODE_ONLY);
    g_wifi_ok = Wifi_InitDefault(flags);
    // DSWiFi falls back to DS mode if the DSi driver cannot start
    g_wifi_dsi = g_wifi_ok && isDSiMode();
    return g_wifi_ok;
}

bool plat_wifi_dsi_mode(void)
{
    return g_wifi_dsi;
}

int plat_wifi_wfc_count(void)
{
    if (!g_wifi_ok)
        return 0;
    return Wifi_GetData(WIFIGETDATA_NUMWFCAPS, 0, NULL);
}

void plat_wifi_scan_start(void)
{
    if (!g_wifi_ok)
        return;
    Wifi_EnableWifi();
    Wifi_ScanModeFilter(WSCAN_LIST_AP_ALL);
}

// Turns the radio off and waits until it is: the ARM7 empties the list of
// access points then (arm7/source/wifi.c), so the next connection searches.
void plat_wifi_off(void)
{
    if (!g_wifi_ok)
        return;
    Wifi_DisableWifi();
    for (int f = 0; f < 60 && Wifi_GetNumAP() > 0; f++)
        swiWaitForVBlank();
}

void plat_wifi_scan_get(dm_scan *sc)
{
    memset(sc, 0, sizeof(*sc));
    sc->dsi_mode = g_wifi_dsi;
    if (!g_wifi_ok)
        return;
    int n = Wifi_GetNumAP();
    for (int i = 0; i < n && sc->n < DM_MAX_APS; i++)
    {
        Wifi_AccessPoint ap;
        if (Wifi_GetAPData(i, &ap) != WIFI_RETURN_OK)
            continue;
        dm_ap *o = &sc->ap[sc->n++];
        dm_strlcpy(o->ssid, ap.ssid, sizeof(o->ssid));
        memcpy(o->bssid, ap.bssid, 6);
        o->channel = ap.channel;
        o->rssi = ap.rssi;
        switch (ap.security_type)
        {
            case AP_SECURITY_OPEN:
                o->security = DM_SEC_OPEN;
                break;
            case AP_SECURITY_WEP:
                o->security = DM_SEC_WEP;
                break;
            case AP_SECURITY_WPA:
                o->security = DM_SEC_WPA;
                break;
            case AP_SECURITY_WPA2:
                o->security = DM_SEC_WPA2;
                break;
            default:
                o->security = DM_SEC_OTHER;
        }
        o->compatible = (ap.flags & WFLAG_APDATA_COMPATIBLE) != 0;
    }
}

int plat_net_connect_start(void)
{
    if (!g_wifi_ok)
        return -1;
    if (Wifi_GetData(WIFIGETDATA_NUMWFCAPS, 0, NULL) <= 0)
        return -1;
    Wifi_SetIP(0, 0, 0, 0, 0);
    Wifi_AutoConnect();
    g_conn_t0 = dm_time_us();
    return 0;
}

static void ip_to_bytes(uint32_t a, uint8_t o[4])
{
    // in_addr.s_addr is in network order: first octet in the low byte
    o[0] = (uint8_t)a;
    o[1] = (uint8_t)(a >> 8);
    o[2] = (uint8_t)(a >> 16);
    o[3] = (uint8_t)(a >> 24);
}

// Signal of the joined access point. The RSSI reads 0 until frames from the
// AP have been received; the signal then stays unknown (-1), not 0%.
static void conn_signal(dm_net_result *r)
{
    int rssi = Wifi_GetData(WIFIGETDATA_RSSI, 0, NULL);
    if (rssi == 0)
        return;
    dm_ap tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.rssi = (int16_t)rssi;
    r->ap_signal_pct = dm_signal_percent(&tmp, g_wifi_dsi);
}

int plat_net_connect_poll(dm_net_result *r)
{
    int st = Wifi_AssocStatus();
    if (st == ASSOCSTATUS_CANNOTCONNECT)
    {
        dm_strlcpy(r->error, "could not connect to any saved access point", sizeof(r->error));
        return -1;
    }
    if ((st == ASSOCSTATUS_ACQUIRINGDHCP || st == ASSOCSTATUS_ASSOCIATED) && !r->associated)
    {
        // joined (DHCP may still be running): this is the association time
        r->associated = true;
        r->assoc_ms = (uint32_t)((dm_time_us() - g_conn_t0) / 1000);
    }
    if (r->associated)
        conn_signal(r);
    struct in_addr gw, mask, dns1, dns2, ip = { 0 };
    if (st == ASSOCSTATUS_ASSOCIATED)
        ip = Wifi_GetIPInfo(&gw, &mask, &dns1, &dns2);
    if (ip.s_addr == 0 || ip.s_addr == INADDR_NONE)
    {
        // Whatever DSWiFi says: without an address nothing can be reached.
        uint64_t us = dm_time_us() - g_conn_t0;
        if (us > JOIN_US && (!r->associated || us > r->assoc_ms * 1000ull + ADDRESS_US))
        {
            dm_strlcpy(r->error, r->associated ? "DHCP timed out" : "connection timed out", sizeof(r->error));
            return -1;
        }
        return 0;
    }
    ip_to_bytes(ip.s_addr, r->ip);
    ip_to_bytes(gw.s_addr, r->gw);
    ip_to_bytes(mask.s_addr, r->mask);
    ip_to_bytes(dns1.s_addr, r->dns1);
    ip_to_bytes(dns2.s_addr, r->dns2);
    r->dhcp_ok = true;
    return 1;
}

void plat_net_disconnect(void)
{
    if (!g_wifi_ok)
        return;
    Wifi_DisconnectAP();
    plat_wifi_off();
}
