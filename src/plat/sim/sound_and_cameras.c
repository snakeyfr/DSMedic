// DS Medic in the simulator - tones, the microphone and the cameras.
// SPDX-License-Identifier: MIT
#include "sim.h"
#include "ui.h"

#include <math.h>

static int g_tone_freq, g_tone_pan;
static bool g_mic_on;

void plat_tone(int freq, int vol, int pan)
{
    (void)vol;
    g_tone_freq = freq;
    g_tone_pan = pan;
}

bool plat_mic_start(void)
{
    if (O.mic_dead)
        return true; // starts, but only silence arrives
    g_mic_on = true;
    return true;
}

bool plat_mic_level(int *peak, int *rms)
{
    static uint32_t last;
    if (sim_frames == last)
        return false;
    last = sim_frames;
    int lvl = O.mic_dead ? 3 : sim_mic_level;
    if (g_tone_freq > 0 && !O.mic_dead)
    {
        // a playing tone reaches the mic from each speaker it plays on (pan 0 left, 127 right)
        if (g_tone_pan <= 96 && !O.spk_dead_l)
            lvl += 900;
        if (g_tone_pan >= 32 && !O.spk_dead_r)
            lvl += 900;
    }
    *rms = lvl + (int)(sim_frames % 7);
    *peak = DM_MIN(lvl * 4 + 40, 32767);
    return true;
}

// How well a small speaker plays a pitch: hardly anything below 300 Hz, best around 2 kHz
static double speaker(int freq)
{
    const double low = freq / 500.0, high = 6000.0 / freq;
    return DM_MIN(1.0, low * low) * DM_MIN(1.0, high);
}

int plat_mic_samples(int16_t *out, int max)
{
    enum { SAMPLES = 1024 };
    static uint64_t last_us;
    static uint32_t noise = 1;
    static double phase;
    if (!g_mic_on || sim_us - last_us < SAMPLES * 1000000ull / MIC_RATE)
        return 0;
    last_us = sim_us;
    double loud = 0;
    if (g_tone_freq > 0)
        loud = 6000 * speaker(g_tone_freq) *
               ((g_tone_pan <= 96 && !O.spk_dead_l ? 0.5 : 0) + (g_tone_pan >= 32 && !O.spk_dead_r ? 0.5 : 0));
    for (int i = 0; i < DM_MIN(max, SAMPLES); i++)
    {
        noise = dm_next_random(noise);
        phase += 2 * M_PI * g_tone_freq / MIC_RATE;
        out[i] = (int16_t)(loud * sin(phase) + (int)(noise % 64) - 32);
    }
    return DM_MIN(max, SAMPLES);
}

void plat_mic_stop(void)
{
    g_mic_on = false;
}

// ---------------------------------------------------------------------------
// cameras

static bool g_cam_on;
static int g_cam_which;
static uint32_t g_cam_last;

bool plat_cam_init(void)
{
    g_cam_on = prof_dsi_mode();
    return g_cam_on;
}

bool plat_cam_select(int which)
{
    g_cam_which = which;
    return g_cam_on;
}

bool plat_cam_poll(uint16_t *dst)
{
    if (!g_cam_on || O.cam_dead)
        return false;
    if (sim_frames - g_cam_last < 4)
        return false;
    g_cam_last = sim_frames;
    // synthetic scene: gradient sky, moving bar, a "face" for the inner camera
    for (int y = 0; y < SCR_H; y++)
        for (int x = 0; x < SCR_W; x++)
        {
            int r = 8 + x / 12, g = 6 + y / 10, b = 20 - y / 16;
            if (((x + (int)sim_frames * 2) % 64) < 6)
                r = g = b = 28;
            if (g_cam_which == 0)
            {
                int dx = x - 128, dy = y - 96;
                if (dx * dx + dy * dy < 60 * 60)
                    r = 26, g = 20, b = 16;
            }
            dst[y * SCR_W + x] = (uint16_t)(DM_CLAMP(r, 0, 31) | (DM_CLAMP(g, 0, 31) << 5) | (DM_CLAMP(b, 0, 31) << 10));
        }
    return true;
}

void plat_cam_stop(void)
{
    g_cam_on = false;
}
