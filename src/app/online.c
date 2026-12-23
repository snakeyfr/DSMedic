// DS Medic - going online: the Wi-Fi connection, and requests to the server
// that are tried again before DS Medic gives up.
//
// Nothing is online unless the user asked for something that needs it. The
// connection is made for that, and ended after it. There is one exception:
// while DS Medic asks whether to install an update that it just found, the
// connection waits for the answer, for a minute at most.
// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>

#include "app.h"

#define IDLE_MS 20000        // how long the server may stay silent
#define KEEP_US 60000000ull  // how long a connection waits for the user
#define JOIN_US 60000000ull  // how long connecting may take in all
#define SLOW_US 5000000ull   // a failure after this long is no hiccup
#define PAUSE_US 1000000ull  // before the second try

static bool g_on;       // connected
static uint32_t g_nth;  // connections made since the start
static uint64_t g_kept; // since when the connection waits for the user; 0: it does not

int app_wifi_connect(char *err, size_t len)
{
    g_kept = 0;
    if (g_on)
        return 0; // app_wifi_keep() kept it
    work_tick(-1, "Starting Wi-Fi...");
    if (!plat_wifi_init())
    {
        dm_strlcpy(err, "Wi-Fi did not start", len);
        return -1;
    }
    if (plat_wifi_wfc_count() <= 0)
    {
        dm_strlcpy(err, "No saved Wi-Fi connection was found", len);
        return -1;
    }
    if (plat_net_connect_start() < 0)
    {
        dm_strlcpy(err, "The Wi-Fi connection could not start", len);
        return -1;
    }
    plat_sleep_allowed(false); // a closed lid must not break the connection
    dm_net_result r;
    memset(&r, 0, sizeof(r));
    r.ap_signal_pct = -1;
    uint64_t t0 = dm_time_us();
    for (;;)
    {
        int rc = plat_net_connect_poll(&r);
        app_entropy(&r, sizeof(r)); // when it answered, and what
        if (rc > 0)
        {
            g_on = true;
            g_nth++;
            return 0;
        }
        if (rc < 0)
        {
            snprintf(err, len, "%s", r.error[0] ? r.error
                                     : r.associated ? "The access point gave no address"
                                                    : "Could not connect to the access point");
            return -1;
        }
        if (!work_tick(-1, r.associated ? "Getting an address from the access point..."
                                        : "Connecting to your access point..."))
            return -2;
        plat_frame();
        if (plat_in()->down & K_B)
        {
            work_cancel();
            return -2;
        }
        if (dm_time_us() - t0 > JOIN_US)
        {
            dm_strlcpy(err, r.associated ? "The access point gave no address" : "The access point did not answer in time",
                       len);
            return -1;
        }
    }
}

void app_wifi_off(void)
{
    plat_net_disconnect();
    plat_sleep_allowed(true);
    g_on = false;
    g_kept = 0;
}

uint32_t app_wifi_nth(void)
{
    return g_nth;
}

void app_wifi_keep(void)
{
    g_kept = dm_time_us();
}

void app_wifi_idle(void)
{
    if (g_kept && ((plat_in()->held & K_LID) || dm_time_us() - g_kept > KEEP_US))
        app_wifi_off();
}

// ---------------------------------------------------------------------------
// requests

// Waits a moment. false: the user pressed B.
static bool pause_us(uint64_t us)
{
    uint64_t t0 = dm_time_us();
    plat_snapshot("work again");
    while (dm_time_us() - t0 < us)
    {
        if (!work_tick(-1, NULL))
            return false;
        plat_frame();
        if (plat_in()->down & K_B)
            work_cancel();
    }
    return work_tick(-1, NULL);
}

bool app_try_again(void)
{
    char what[80];
    dm_strlcpy(what, work_what(), sizeof(what));
    bool go = work_tick(-1, "Trying again...") && pause_us(PAUSE_US);
    work_tick(-1, what);
    return go;
}

int32_t app_exchange(const dm_url *u, const char *head, const void *body, uint32_t n, app_again again,
                     plat_sink_fn sink, void *ctx, char *why, size_t wl)
{
    char what[80];
    dm_strlcpy(what, work_what(), sizeof(what));
    bool paused = false, renewed = false;
    for (;;)
    {
        uint64_t t0 = dm_time_us();
        int32_t got = plat_net_stream(u->host, u->port, head, body, n, sink, ctx, IDLE_MS);
        if (got >= 0)
            return got;
        snprintf(why, wl, "%s",
                 got == PLAT_NET_NO_NAME         ? "The DS Medic server's address could not be looked up (DNS)"
                 : got == PLAT_NET_NO_CONNECTION ? "The DS Medic server could not be reached"
                                                 : "The DS Medic server did not answer");
        // What was sent may have arrived, even when no answer came back.
        if (renewed || again == AGAIN_NEVER || (got == PLAT_NET_NO_ANSWER && again != AGAIN_ALWAYS) ||
            !work_tick(-1, "Trying again..."))
            return got;
        if (!paused && dm_time_us() - t0 < SLOW_US)
        {
            paused = true;
            if (!pause_us(PAUSE_US))
                return got;
        }
        else
        {
            // the connection itself may be the problem: a new one, and a last try
            renewed = true;
            app_wifi_off();
            if (app_wifi_connect(why, wl) != 0)
                return got;
        }
        work_tick(-1, what);
    }
}
