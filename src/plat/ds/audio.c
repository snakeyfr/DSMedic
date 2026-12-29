// DS Medic on the console - test tones and the microphone.
// SPDX-License-Identifier: MIT
#include "ds.h"

#include <string.h>

static int g_tone_id = -1;

void plat_tone(int freq, int vol, int pan)
{
    if (freq <= 0)
    {
        if (g_tone_id >= 0)
            soundKill(g_tone_id);
        g_tone_id = -1;
        return;
    }
    if (g_tone_id < 0)
        g_tone_id = soundPlayPSG(DutyCycle_50, (u16)freq, (u8)vol, (u8)pan);
    else
    {
        soundSetFreq(g_tone_id, (u16)freq);
        soundSetVolume(g_tone_id, (u8)vol);
        soundSetPan(g_tone_id, (u8)pan);
    }
}

#define MIC_SAMPLES 1024 // per half buffer
static int16_t g_mic_buf[MIC_SAMPLES * 2] __attribute__((aligned(32)));
static volatile int g_mic_peak;
static volatile uint64_t g_mic_sumsq;
static volatile uint32_t g_mic_n;
static const int16_t *volatile g_mic_new; // the half that was filled last, until it is fetched

static void mic_callback(void *completed, int length)
{
    DC_InvalidateRange(completed, (uint32_t)length);
    g_mic_new = completed;
    const int16_t *s = completed;
    int n = length / 2;
    int peak = g_mic_peak;
    uint64_t sum = 0;
    // remove DC offset of this block first
    int32_t mean = 0;
    for (int i = 0; i < n; i++)
        mean += s[i];
    mean /= (n ? n : 1);
    for (int i = 0; i < n; i++)
    {
        int v = s[i] - mean;
        if (v < 0)
            v = -v;
        if (v > peak)
            peak = v;
        sum += (uint64_t)((int64_t)v * v);
    }
    g_mic_peak = peak;
    g_mic_sumsq += sum;
    g_mic_n += (uint32_t)n;
}

bool plat_mic_start(void)
{
    g_mic_peak = 0;
    g_mic_sumsq = 0;
    g_mic_n = 0;
    g_mic_new = NULL;
    DC_FlushRange(g_mic_buf, sizeof(g_mic_buf));
    return soundMicRecord(g_mic_buf, sizeof(g_mic_buf), MicFormat_12Bit, MIC_RATE, mic_callback) != 0;
}

int plat_mic_samples(int16_t *out, int max)
{
    const int16_t *from = g_mic_new;
    const int n = DM_MIN(max, MIC_SAMPLES);
    if (!from)
        return 0;
    g_mic_new = NULL;
    memcpy(out, from, (size_t)n * 2); // the other half fills up meanwhile
    return n;
}

bool plat_mic_level(int *peak, int *rms)
{
    int ime = enterCriticalSection();
    uint32_t n = g_mic_n;
    uint64_t ss = g_mic_sumsq;
    int pk = g_mic_peak;
    g_mic_peak = 0;
    g_mic_sumsq = 0;
    g_mic_n = 0;
    leaveCriticalSection(ime);
    if (n == 0)
        return false;
    uint64_t mean = ss / n;
    uint32_t r = 0;
    while ((uint64_t)(r + 1) * (r + 1) <= mean && r < 32768)
        r++;
    *peak = pk > 32767 ? 32767 : pk;
    *rms = (int)r;
    return true;
}

void plat_mic_stop(void)
{
    soundMicOff();
}
