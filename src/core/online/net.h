// DS Medic - what the Wi-Fi scan and the network test found.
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
    int rssi;        // signal strength, see dm_signal()
    dm_sec security;
    bool compatible; // this mode can join it
} dm_ap;

typedef struct
{
    bool dsi_mode; // the DSi's own Wi-Fi hardware, which can do WPA2
    int n;
    dm_ap ap[DM_MAX_APS];
    uint32_t scan_ms;
} dm_scan;

// The signal strength as text. In DSi mode it is in dBm: usually from -40
// (strong) to -90 (weak). In DS mode the hardware only gives a number from 0 to
// 255 (dswifi, dswifi_common.h).
void dm_signal(char *out, size_t len, int rssi, bool dsi_mode);
// The same as a bar from 0 to 100, for the scan's list.
int dm_signal_bar(int rssi, bool dsi_mode);
const char *dm_sec_name(dm_sec s);

// The channels of the 2.4 GHz band are 5 MHz apart, and a network takes about 20 MHz. So it reaches into the four
// channels on each side of its own, and only 1, 6 and 11 are out of each other's way
// (https://en.wikipedia.org/wiki/List_of_WLAN_channels).
#define DM_CHANNELS 13
#define DM_CHANNEL_REACH 4
int dm_channel_networks(const dm_scan *sc, int channel); // how many reach into this one
// Of 1, 6 and 11 the one with the fewest networks. When two have as many, the one where the strongest is weaker.
int dm_channel_least_used(const dm_scan *sc);

void dm_wifi_scan_report(const dm_scan *sc, dm_section *s, bool privacy);

// The Signal Meter: the latest readings of one network
#define DM_METER_READINGS 112
typedef struct
{
    int v[DM_METER_READINGS]; // the oldest first
    int n;
    int best, worst; // of all readings since it was started
} dm_meter;
void dm_meter_add(dm_meter *m, int rssi);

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
    bool ap_signal_ok;
    int ap_signal; // as dm_ap.rssi
    bool ap_dsi_mode;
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
void dm_net_report(const dm_net_result *r, dm_section *s, bool privacy);

// HTTP helpers
int64_t dm_http_parse_date(const char *value); // RFC 7231 IMF-fixdate -> unix, 0 on error
int dm_http_status(const char *response);      // "HTTP/1.1 200 OK" -> 200
// Finds a header (case-insensitive) in a raw response; returns value length.
int dm_http_header(const char *response, const char *name, char *out, size_t outlen);

#endif // DM_NET_H
