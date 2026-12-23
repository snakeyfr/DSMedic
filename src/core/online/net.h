// DS Medic - Wi-Fi scan analysis and internet connectivity verdict.
// SPDX-License-Identifier: MIT
#ifndef DM_NET_H
#define DM_NET_H

#include "dm_common.h"
#include "report.h"

#define DM_MAX_APS 32

typedef enum
{
    DM_SEC_OPEN = 0,
    DM_SEC_WEP,
    DM_SEC_WPA,
    DM_SEC_WPA2,
    DM_SEC_OTHER,
} dm_sec;

typedef struct
{
    char ssid[33];
    uint8_t bssid[6];
    uint8_t channel;
    int rssi;        // dBm in DSi mode, 0..255-ish raw in DS mode
    dm_sec security;
    bool compatible; // this mode can join it
} dm_ap;

typedef struct
{
    bool dsi_mode; // rssi in dBm, WPA2 support
    int n;
    dm_ap ap[DM_MAX_APS];
    uint32_t scan_ms;
} dm_scan;

int dm_signal_percent(const dm_ap *ap, bool dsi_mode);
const char *dm_sec_name(dm_sec s);
void dm_wifi_scan_report(const dm_scan *sc, dm_section *s, bool privacy);
int dm_best_channel(const dm_scan *sc); // least congested of 1/6/11

typedef struct
{
    const char *name;
    bool ok;
    uint32_t ms;
} dm_net_probe;

typedef struct
{
    bool wifi_hw_ok;
    bool attempted;
    bool associated;
    uint32_t assoc_ms;
    char ap_ssid[33];
    int ap_signal_pct;
    bool dhcp_ok;
    uint8_t ip[4], gw[4], mask[4], dns1[4], dns2[4];
    bool gw_ok;              // TCP to gateway port 80 or ARP reply
    uint32_t gw_ms;
    bool dns_ok;
    uint32_t dns_ms;
    char dns_host[40];
    dm_net_probe tcp[4];
    int ntcp;
    bool http_ok;
    int http_status;
    uint32_t http_ms;
    uint32_t http_bytes;
    char http_host[40];
    int64_t http_date_unix; // from the Date header, 0 = none
    uint32_t throughput_kbs;
    char error[64];
} dm_net_result;

typedef enum
{
    DM_NET_NONE = 0,
    DM_NET_LOCAL,   // joined Wi-Fi, no internet
    DM_NET_PARTIAL, // some internet services fail
    DM_NET_FULL,
} dm_net_level;

dm_net_level dm_net_verdict(const dm_net_result *r);
const char *dm_net_level_name(dm_net_level l);
void dm_net_report(const dm_net_result *r, dm_section *s, bool privacy);

// HTTP helpers
int64_t dm_http_parse_date(const char *value); // RFC 7231 IMF-fixdate -> unix, 0 on error
int dm_http_status(const char *response);      // "HTTP/1.1 200 OK" -> 200
// Finds a header (case-insensitive) in a raw response; returns value length.
int dm_http_header(const char *response, const char *name, char *out, size_t outlen);

#endif // DM_NET_H
