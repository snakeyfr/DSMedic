// DS Medic - unit tests: the Wi-Fi scan and the network test.
// SPDX-License-Identifier: MIT
#include <unistd.h>

#include "net.h"
#include "tt.h"

static void test_meter(void)
{
    dm_meter m;
    memset(&m, 0, sizeof(m));
    dm_meter_add(&m, -60);
    CHECK_EQ(m.best, -60);
    CHECK_EQ(m.worst, -60);
    dm_meter_add(&m, -48);
    dm_meter_add(&m, -83);
    for (int i = 0; i < DM_METER_READINGS; i++)
        dm_meter_add(&m, -70 - i % 3);
    CHECK_EQ(m.n, DM_METER_READINGS); // the first three are gone from the graph...
    CHECK_EQ(m.v[0], -70);
    CHECK_EQ(m.v[1], -71);
    CHECK_EQ(m.v[DM_METER_READINGS - 1], -70 - (DM_METER_READINGS - 1) % 3);
    CHECK_EQ(m.best, -48); // ...and still count here
    CHECK_EQ(m.worst, -83);
}

static void test_net(void)
{
    CHECK_EQ(dm_http_parse_date("Sun, 20 Dec 2026 14:30:05 GMT"), 1797777005LL);
    CHECK_EQ(dm_http_parse_date("garbage"), 0);
    // times that no clock shows, and a day that does not exist
    CHECK_EQ(dm_http_parse_date("Sun, 20 Dec 2026 14:-69341384:05 GMT"), 0);
    CHECK_EQ(dm_http_parse_date("Sun, 20 Dec 2026 -4:30:05 GMT"), 0);
    CHECK_EQ(dm_http_parse_date("Sun, 20 Dec 2026 24:00:00 GMT"), 0);
    CHECK_EQ(dm_http_parse_date("Mon, 30 Feb 2026 14:30:05 GMT"), 0);
    CHECK_EQ(dm_http_parse_date("Sun, 20 Dec 99999 14:30:05 GMT"), 0);
    CHECK_EQ(dm_http_parse_date("Thu, 29 Feb 2024 23:59:60 GMT"), 1709251200LL);
    const char *resp = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\ndate: Sun, 20 Dec 2026 14:30:05 GMT\r\n\r\nbody";
    CHECK_EQ(dm_http_status(resp), 200);
    char v[64];
    CHECK(dm_http_header(resp, "Date", v, sizeof(v)) > 0);
    CHECK_STR(v, "Sun, 20 Dec 2026 14:30:05 GMT");
    CHECK_EQ(dm_http_header(resp, "X-Missing", v, sizeof(v)), -1);

    dm_net_result r;
    memset(&r, 0, sizeof(r));
    r.wifi_hw_ok = r.attempted = true;
    CHECK_EQ(dm_net_verdict(&r), DM_NET_NONE);
    r.associated = r.dhcp_ok = true;
    r.ntcp = 2;
    r.tcp[0].name = "Google DNS";
    r.tcp[1].name = "Cloudflare";
    CHECK_EQ(dm_net_verdict(&r), DM_NET_LOCAL);
    r.dns_ok = true;
    r.tcp[0].ok = true;
    r.tcp[0].ms = 35;
    CHECK_EQ(dm_net_verdict(&r), DM_NET_PARTIAL);
    r.tcp[1].ok = true;
    r.tcp[1].ms = 50;
    r.http_ok = true;
    r.http_status = 200;
    strcpy(r.http_host, "example.com");
    CHECK_EQ(dm_net_verdict(&r), DM_NET_FULL);
    dm_section s;
    sec_init(&s, "net", "Network");
    dm_net_report(&r, &s, true);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Internet: FULL"), ST_PASS);
    CHECK_EQ(tt_find(&s, "Latency: 35 ms"), ST_NONE); // the fastest one
    CHECK(tt_find(&s, "(hidden)") >= 0);
    CHECK_EQ(s.n_warn + s.n_fail, 0);
    sec_free(&s);
    // privacy mode hides every address of the user's network, also the router's
    static const uint8_t ip[4] = { 192, 168, 7, 23 }, gw[4] = { 192, 168, 7, 1 }, ns[4] = { 192, 168, 7, 2 };
    memcpy(r.ip, ip, 4);
    memcpy(r.gw, gw, 4);
    memcpy(r.dns1, ns, 4);
    for (int k = 0; k < 2; k++)
    {
        sec_init(&s, "net", "Network");
        dm_net_report(&r, &s, k == 0);
        sec_finish(&s);
        CHECK_EQ(tt_find(&s, "192.168.7.23") >= 0, k == 1);
        CHECK_EQ(tt_find(&s, "192.168.7.1") >= 0, k == 1);
        CHECK_EQ(tt_find(&s, "192.168.7.2") >= 0, k == 1);
        CHECK(tt_find(&s, "Gateway") >= 0);
        CHECK(tt_find(&s, "DNS server") >= 0);
        sec_free(&s);
    }

    // joined the access point, but DHCP never answered; signal not measured
    dm_net_result d;
    memset(&d, 0, sizeof(d));
    d.wifi_hw_ok = d.attempted = d.associated = true;
    d.assoc_ms = 1234;
    strcpy(d.ap_ssid, "HomeNet");
    strcpy(d.error, "DHCP timed out");
    sec_init(&s, "net", "Network");
    dm_net_report(&d, &s, true);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Connected to access point in 1234 ms"), ST_PASS);
    CHECK_EQ(tt_find(&s, "No IP address (DHCP failed)"), ST_FAIL);
    CHECK(tt_find(&s, "DHCP timed out") >= 0);
    CHECK(tt_find(&s, "Signal") < 0);
    CHECK(tt_find(&s, "HomeNet") < 0); // privacy
    sec_free(&s);
    sec_init(&s, "net", "Network");
    dm_net_report(&d, &s, false);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Connected to HomeNet in 1234 ms"), ST_PASS);
    sec_free(&s);
    // the signal as the console gives it: dBm in DSi mode, 0 to 255 in DS mode
    for (int k = 0; k < 2; k++)
    {
        d.ap_signal_ok = true;
        d.ap_dsi_mode = k;
        d.ap_signal = k ? -48 : 136;
        sec_init(&s, "net", "Network");
        dm_net_report(&d, &s, true);
        CHECK(tt_find(&s, k ? "Signal: -48 dBm" : "Signal: 136 of 255") >= 0);
        sec_free(&s);
    }

    dm_scan sc;
    memset(&sc, 0, sizeof(sc));
    sc.dsi_mode = false;
    sc.n = 3;
    strcpy(sc.ap[0].ssid, "WPAnet");
    sc.ap[0].channel = 1;
    sc.ap[0].rssi = 80;
    sc.ap[0].security = DM_SEC_WPA2;
    strcpy(sc.ap[1].ssid, "Neighbour");
    sc.ap[1].channel = 2;
    sc.ap[1].rssi = 40;
    sc.ap[1].security = DM_SEC_WPA2;
    strcpy(sc.ap[2].ssid, "Open");
    sc.ap[2].channel = 6;
    sc.ap[2].rssi = 30;
    sc.ap[2].security = DM_SEC_OPEN;
    sc.ap[2].compatible = true;
    sec_init(&s, "wifi", "Wi-Fi");
    dm_wifi_scan_report(&sc, &s, false);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "Wi-Fi receives: 3 networks found"), ST_PASS);
    CHECK(tt_find(&s, "WPAnet ch 1, 80 of 255") >= 0); // the strongest one
    CHECK(tt_find(&s, "Joinable here: 1 of 3") >= 0);
    CHECK_EQ(s.n_warn, 0);
    sec_free(&s);
    sc.ap[2].compatible = false;
    sec_init(&s, "wifi", "Wi-Fi");
    dm_wifi_scan_report(&sc, &s, true);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "This console cannot join any of these networks"), ST_INFO);
    CHECK(tt_find(&s, "WPAnet") < 0); // privacy
    sec_free(&s);
    sc.n = 0;
    sec_init(&s, "wifi", "Wi-Fi");
    dm_wifi_scan_report(&sc, &s, false);
    sec_finish(&s);
    CHECK_EQ(tt_find(&s, "No access points found"), ST_WARN);
    sec_free(&s);
    CHECK_EQ(dm_signal_bar(-95, true), 0);
    CHECK_EQ(dm_signal_bar(-65, true), 50);
    CHECK_EQ(dm_signal_bar(-30, true), 100);
    CHECK_EQ(dm_signal_bar(51, false), 20);
    CHECK_EQ(dm_signal_bar(300, false), 100);
}

static void test_channels(void)
{
    dm_scan sc = { .n = 0 };
    CHECK_EQ(dm_channel_networks(&sc, 6), 0);
    CHECK_EQ(dm_channel_least_used(&sc), 1); // nobody is anywhere
    static const struct
    {
        int channel, rssi;
    } k_aps[] = { { 1, -50 }, { 3, -60 }, { 11, -80 }, { 13, -70 } };
    sc.n = DM_ARRAY_LEN(k_aps);
    for (int i = 0; i < sc.n; i++)
    {
        sc.ap[i].channel = (uint8_t)k_aps[i].channel;
        sc.ap[i].rssi = k_aps[i].rssi;
    }
    CHECK_EQ(dm_channel_networks(&sc, 1), 2);
    CHECK_EQ(dm_channel_networks(&sc, 6), 1); // the one on 3 reaches up to 7
    CHECK_EQ(dm_channel_networks(&sc, 11), 2);
    CHECK_EQ(dm_channel_least_used(&sc), 6);
    sc.ap[1].channel = 11; // now 1 and 6 have one and none
    CHECK_EQ(dm_channel_least_used(&sc), 6);
    sc.ap[1].channel = 6; // 1: two, 6: one, 11: two
    CHECK_EQ(dm_channel_networks(&sc, 6), 1);
    sc.n = 3; // one on each, and the weakest is on 11
    CHECK_EQ(dm_channel_least_used(&sc), 11);
}

const tt_case net_tests[] = {
    TT_CASE(test_net), TT_CASE(test_meter), TT_CASE(test_channels), { NULL, NULL },
};
