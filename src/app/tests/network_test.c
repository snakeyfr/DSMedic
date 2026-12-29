// DS Medic - the network test: connects with the console's saved Wi-Fi
// settings and checks one step after the other, from the router to a download.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdarg.h>
#include <string.h>

// ---- everything that this test connects to, besides your router ----------

// to see whether the internet can be reached: it only connects, and sends nothing
static const struct
{
    const char *name;
    uint8_t ip[4];
    uint16_t port;
} k_probes[] = {
    { "Google DNS", { 8, 8, 8, 8 }, 53 },
    { "Cloudflare", { 1, 1, 1, 1 }, 80 },
    { "Quad9 DNS", { 9, 9, 9, 9 }, 53 },
};

// to look up a name and load a page
#define WEB_PAGE "example.com"

// whether a login page is in between, as in hotels: this one always says "success"
#define LOGIN_CHECK "detectportal.firefox.com"

// for the speed: the second one if the first does not answer
static const struct
{
    const char *host, *path;
} k_speed[] = {
    { "ipv4.download.thinkbroadband.com", "/5MB.zip" },
    { "speedtest.tele2.net", "/10MB.zip" },
};

// ----------------------------------------------------------------------------

static const char k_title[] = "Network Test";

enum
{
    STEP_WAIT = 0,
    STEP_RUN,
    STEP_OK,
    STEP_BAD,
    STEP_NA,
};

typedef struct
{
    const char *name;
    int state;
    char detail[40];
} net_step;

enum
{
    NS_HW = 0,
    NS_CONNECT,
    NS_DHCP,
    NS_ROUTER,
    NS_DNS,
    NS_TCP,
    NS_HTTP,
    NS_PORTAL,
    NS_SPEED,
    NS_COUNT
};

static net_step g_ns[NS_COUNT] = {
    { "Wi-Fi hardware", 0, "" },     { "Join access point", 0, "" }, { "Get IP address (DHCP)", 0, "" },
    { "Router reachable", 0, "" },   { "DNS lookup", 0, "" },        { "Internet servers (TCP)", 0, "" },
    { "Web page (HTTP)", 0, "" },    { "Login page check", 0, "" },  { "Download speed", 0, "" },
};

static void step_draw(const net_step *st, int y)
{
    static const struct
    {
        int8_t icon;
        uint8_t color;
    } k_look[] = {
        [STEP_WAIT] = { ICO_NONE, P_DIMMER }, [STEP_RUN] = { ICO_PLAY, P_ACC_L }, [STEP_OK] = { ICO_OK, P_PASS },
        [STEP_BAD] = { ICO_FAILED, P_FAIL },  [STEP_NA] = { ICO_SKIPPED, P_DIMMER },
    };
    const uint16_t c = ui_pal[k_look[st->state].color];
    if (st->state == STEP_RUN)
        ui_round(SCR_BOT, 8, y - 1, SCR_W - 16, 17, 5, C_SEL);
    if (k_look[st->state].icon == ICO_NONE)
        ui_disc(SCR_BOT, 20, y + 7, 2, c);
    else
        ui_icon(SCR_BOT, k_look[st->state].icon, UI_SMALL, 14, y + 1, c);
    ui_text(SCR_BOT, st->state == STEP_RUN ? &font_bold : &font_text, 32, y, st->state == STEP_WAIT ? C_DIM : C_TEXT,
            st->name);
    ui_text_right(SCR_BOT, &font_small, SCR_W - 14, y + 1, c, st->detail);
}

static void net_draw(const char *status)
{
    static const page_button k_cancel[] = { { K_B, "Cancel", false } };
    top_describe(k_title, ICO_NETWORK, k_title, status, -1);
    bot_page();
    ui_card(SCR_BOT, 5, 4, SCR_W - 10, NS_COUNT * 17 + 6);
    for (int i = 0; i < NS_COUNT; i++)
        step_draw(&g_ns[i], 8 + i * 17);
    buttons_draw(k_cancel, 1);
}

// "Cancel" counts while a step waits, and between two of them.
static bool net_cancelled(void)
{
    return (plat_in()->held & K_B) || (plat_in()->touching && plat_in()->py >= FOOT_Y);
}

static void step(int i, int state, const char *fmt, ...) DM_PRINTF(3, 4);
static void step(int i, int state, const char *fmt, ...)
{
    g_ns[i].state = state;
    if (fmt)
    {
        va_list ap;
        va_start(ap, fmt);
        vphrase(g_ns[i].detail, sizeof(g_ns[i].detail), fmt, ap);
        va_end(ap);
    }
    else
        g_ns[i].detail[0] = 0;
}

// Redraws and gives the user a chance to cancel. Returns false if cancelled.
static bool net_show(const char *status)
{
    net_draw(status);
    plat_frame();
    return !net_cancelled();
}

static char g_http[2048];

// DS mode cannot ask which saved slot was joined: take the first configured
// slot that the last scan saw, else the first configured slot.
static void joined_ssid(dm_net_result *r)
{
    if (r->ap_ssid[0])
        return;
    const dm_ap_slot *first = NULL;
    for (int i = 0; i < 6; i++)
    {
        const dm_ap_slot *a = &A.fwi.ap[i];
        if (!a->configured || !a->ssid[0])
            continue;
        if (!first)
            first = a;
        for (int j = 0; j < A.scan.n; j++)
            if (strcmp(A.scan.ap[j].ssid, a->ssid) == 0)
            {
                dm_strlcpy(r->ap_ssid, a->ssid, sizeof(r->ap_ssid));
                return;
            }
    }
    if (first)
        dm_strlcpy(r->ap_ssid, first->ssid, sizeof(r->ap_ssid));
}

static bool g_net_lines; // the section holds the last test's result (not "cancelled")
static int g_portal;     // -1 unknown, 0 none, 1 captive portal
static bool g_net_dsi, g_net_no_ap;

static void net_lines(dm_section *s)
{
    const dm_net_result *r = &A.net;
    sec_kv(s, ST_NONE, "Wi-Fi mode", "%s", g_net_dsi ? "DSi (WPA2 capable)" : "DS (open/WEP only)");
    dm_net_report(r, s, A.privacy);
    if (g_portal == 1)
    {
        sec_warn(s, "A login page intercepts web traffic (captive portal)");
        sec_note(s, "Hotel or cafe Wi-Fi often asks for a login in a browser first. DS Medic has no browser.");
    }
    else if (g_portal == 0)
        sec_kv(s, ST_PASS, "Login page", "none (direct internet)");
    if (r->http_ok && !r->throughput_kbs)
        sec_kv(s, ST_INFO, "Download", "speed test servers did not answer");
    if (r->http_date_unix)
    {
        sec_note(s, "The Clock test now also compares the console's clock with internet time.");
    }
    if (g_net_no_ap)
    {
        sec_note(s, A.hw.dsi_mode ? "Add a connection in System Settings > Internet, then run the test again."
                                  : "DS mode uses the connections that DS games set up (Nintendo WFC), and only "
                                    "works with open and WEP networks.");
    }
}

void net_results_again(void)
{
    if (g_net_lines)
        sec_again(SEC_NETWORK, net_lines);
}

// ---- the steps, one after the other --------------------------------------------

typedef enum
{
    GO_ON,
    GIVE_UP, // the steps after this one need it
    STOPPED, // by the user
} step_end;

// Shows that step i is running now. False: B is held, the user wants to stop.
static bool begin(int i, const char *status)
{
    step(i, STEP_RUN, NULL);
    return net_show(status);
}

static step_end start_wifi(dm_net_result *r)
{
    begin(NS_HW, "Starting Wi-Fi...");
    plat_snapshot("network_start");
    r->wifi_hw_ok = plat_wifi_init();
    if (!r->wifi_hw_ok)
    {
        step(NS_HW, STEP_BAD, "failed");
        return GIVE_UP;
    }
    step(NS_HW, STEP_OK, "%s", plat_wifi_dsi_mode() ? "DSi mode" : "DS mode");
    r->attempted = true;
    return GO_ON;
}

// Waits until the console has joined an access point and got an address:
// 1 yes, 0 the user pressed B, -1 it failed.
static int wait_for_address(dm_net_result *r, const char *status)
{
    int rc;
    uint32_t frame = 0;
    while ((rc = plat_net_connect_poll(r)) == 0)
    {
        plat_frame();
        if (++frame % 15 == 0)
        {
            if (r->associated && g_ns[NS_CONNECT].state == STEP_RUN)
            {
                step(NS_CONNECT, STEP_OK, "joined");
                step(NS_DHCP, STEP_RUN, NULL);
            }
            net_draw(status);
        }
        if (net_cancelled())
            return 0;
    }
    return rc;
}

static step_end connect_wifi(dm_net_result *r)
{
    static const char k_status[] = "Connecting with your saved Wi-Fi settings. This can take up to 30 seconds.";
    int saved = plat_wifi_wfc_count();
    if (saved <= 0)
    {
        step(NS_CONNECT, STEP_BAD, "no saved AP");
        dm_strlcpy(r->error, "No saved Wi-Fi connection was found", sizeof(r->error));
        return GIVE_UP;
    }
    step(NS_CONNECT, STEP_RUN, "%d saved", saved);
    if (!net_show(k_status))
        return STOPPED;
    if (plat_net_connect_start() < 0)
    {
        step(NS_CONNECT, STEP_BAD, "failed");
        dm_strlcpy(r->error, "Could not start the connection", sizeof(r->error));
        return GIVE_UP;
    }
    int rc = wait_for_address(r, k_status);
    if (r->associated)
        joined_ssid(r);
    if (rc == 0)
        return STOPPED;
    if (rc < 0 && !r->associated)
    {
        step(NS_CONNECT, STEP_BAD, "failed");
        return GIVE_UP;
    }
    if (rc < 0)
        step(NS_CONNECT, STEP_OK, "joined");
    else
        step(NS_CONNECT, STEP_OK, "%lu ms", (unsigned long)r->assoc_ms);
    if (rc < 0 || !r->dhcp_ok)
    {
        step(NS_DHCP, STEP_BAD, "no address");
        return GIVE_UP;
    }
    if (A.privacy)
        step(NS_DHCP, STEP_OK, "OK");
    else
        step(NS_DHCP, STEP_OK, "%u.%u.%u.%u", r->ip[0], r->ip[1], r->ip[2], r->ip[3]);
    return GO_ON;
}

// Any TCP answer, even "refused", proves that the router can be reached.
static step_end try_router(dm_net_result *r)
{
    static const uint16_t k_ports[] = { 80, 53, 443 };
    if (!begin(NS_ROUTER, "Checking the router..."))
        return STOPPED;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_ports) && !r->gw_ok; i++)
        r->gw_ok = plat_net_tcp(r->gw, k_ports[i], 1500, &r->gw_ms) >= 0;
    if (r->gw_ok)
        step(NS_ROUTER, STEP_OK, "%lu ms", (unsigned long)r->gw_ms);
    else
        step(NS_ROUTER, STEP_NA, "no reply");
    return GO_ON;
}

static step_end look_up_name(dm_net_result *r)
{
    if (!begin(NS_DNS, "Looking up a web address (DNS)..."))
        return STOPPED;
    uint8_t ip[4];
    dm_strlcpy(r->dns_host, WEB_PAGE, sizeof(r->dns_host));
    r->dns_ok = plat_net_dns(r->dns_host, ip, &r->dns_ms);
    if (r->dns_ok)
        step(NS_DNS, STEP_OK, "%lu ms", (unsigned long)r->dns_ms);
    else
        step(NS_DNS, STEP_BAD, "failed");
    return GO_ON;
}

static step_end try_servers(dm_net_result *r)
{
    static const char k_status[] = "Contacting internet servers...";
    if (!begin(NS_TCP, k_status))
        return STOPPED;
    int ok = 0;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_probes); i++)
    {
        dm_net_probe *p = &r->tcp[r->ntcp++];
        p->name = k_probes[i].name;
        p->ok = plat_net_tcp(k_probes[i].ip, k_probes[i].port, 3000, &p->ms) == 1;
        ok += p->ok;
        step(NS_TCP, STEP_RUN, "%d/%u", ok, i + 1);
        net_draw(k_status);
        plat_frame();
    }
    step(NS_TCP, ok ? STEP_OK : STEP_BAD, "%d of %d", ok, r->ntcp);
    return GO_ON;
}

static step_end load_page(dm_net_result *r)
{
    if (!begin(NS_HTTP, "Loading a web page..."))
        return STOPPED;
    uint32_t first = 0, total = 0;
    dm_strlcpy(r->http_host, WEB_PAGE, sizeof(r->http_host));
    int32_t got = plat_net_http(r->http_host, "/", g_http, sizeof(g_http), 8000, &first, &total);
    uint64_t got_at = dm_time_us();
    if (got > 0)
    {
        r->http_status = dm_http_status(g_http);
        r->http_ok = r->http_status >= 200 && r->http_status < 400;
        r->http_ms = first;
        r->http_bytes = (uint32_t)got;
        // the server's date is the internet time that the Clock check compares with
        char date[48];
        if (dm_http_header(g_http, "Date", date, sizeof(date)) > 0)
            r->http_date_unix = dm_http_parse_date(date);
        if (r->http_date_unix)
        {
            A.net_unix = r->http_date_unix;
            A.net_unix_at_us = got_at;
        }
    }
    if (r->http_ok)
        step(NS_HTTP, STEP_OK, "HTTP %d, %lu ms", r->http_status, (unsigned long)r->http_ms);
    else
        step(NS_HTTP, STEP_BAD, got > 0 ? "HTTP %d" : "failed", r->http_status);
    return GO_ON;
}

static step_end look_for_login_page(dm_net_result *r)
{
    (void)r;
    if (!begin(NS_PORTAL, "Checking for a login page (captive portal)..."))
        return STOPPED;
    uint32_t first = 0, total = 0;
    if (plat_net_http(LOGIN_CHECK, "/success.txt", g_http, sizeof(g_http), 6000, &first, &total) <= 0)
    {
        step(NS_PORTAL, STEP_NA, "no answer");
        return GO_ON;
    }
    const char *body = strstr(g_http, "\r\n\r\n");
    g_portal = !(dm_http_status(g_http) == 200 && body && strstr(body, "success"));
    step(NS_PORTAL, g_portal ? STEP_BAD : STEP_OK, g_portal ? "intercepted" : "none");
    return GO_ON;
}

static step_end measure_speed(dm_net_result *r)
{
    if (!r->http_ok)
    {
        step(NS_SPEED, STEP_NA, "skipped");
        return GO_ON;
    }
    if (!begin(NS_SPEED, "Measuring the download speed (about 8 seconds)..."))
        return STOPPED;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_speed) && !r->throughput_kbs; i++)
    {
        uint32_t first = 0, total = 0;
        int32_t got = plat_net_http(k_speed[i].host, k_speed[i].path, g_http, sizeof(g_http), 8000, &first, &total);
        if (got > 32 * 1024 && dm_http_status(g_http) == 200 && total > first)
            r->throughput_kbs = (uint32_t)((uint64_t)got * 1000 / 1024 / DM_MAX(total, 1u));
    }
    if (r->throughput_kbs)
        step(NS_SPEED, STEP_OK, "%lu KB/s", (unsigned long)r->throughput_kbs);
    else
        step(NS_SPEED, STEP_NA, "not measured");
    return GO_ON;
}

// False: the user cancelled it.
static bool net_run(void)
{
    static step_end (*const k_run[])(dm_net_result *) = {
        start_wifi,  connect_wifi, try_router,          look_up_name,
        try_servers, load_page,    look_for_login_page, measure_speed,
    };
    dm_net_result *r = &A.net;
    memset(r, 0, sizeof(*r));
    g_net_lines = false;
    g_portal = -1;
    for (int i = 0; i < NS_COUNT; i++)
        step(i, STEP_WAIT, NULL);
    dm_section *s = sec_begin(SEC_NETWORK);

    step_end end = GO_ON;
    for (unsigned i = 0; i < DM_ARRAY_LEN(k_run) && end == GO_ON; i++)
        end = k_run[i](r);

    net_draw(end == STOPPED ? "Cancelled." : "Finished.");
    plat_snapshot("network_steps");
    plat_net_disconnect();
    for (int i = 0; i < 60; i++)
        plat_frame();
    wait_release();
    if (end == STOPPED)
        sec_skip(s, "Network test cancelled");
    else
    {
        A.net_done = true;
        g_net_dsi = plat_wifi_dsi_mode();
        g_net_no_ap = !r->associated && plat_wifi_wfc_count() <= 0;
        net_lines(s);
        g_net_lines = true;
    }
    sec_end(s);
    return end != STOPPED;
}

bool test_network(bool deep)
{
    (void)deep;
    if (!ask_yes_no(k_title,
                    "Connects with the Wi-Fi settings saved on this console, then checks the router, DNS, internet "
                    "servers, a web page and the download speed.\n\nNo personal data is sent.",
                    "Start", "Cancel"))
        return false;
    return net_run();
}
