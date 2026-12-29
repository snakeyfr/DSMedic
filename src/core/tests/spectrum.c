// DS Medic - takes a piece of sound apart into its pitches (spectrum.h).
// SPDX-License-Identifier: MIT
#include "spectrum.h"

#include "kiss_fftr.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

struct dm_spectrum
{
    kiss_fftr_cfg fft;
    int16_t window[DM_SPECTRUM_SAMPLES];
    kiss_fft_scalar in[DM_SPECTRUM_SAMPLES];
    kiss_fft_cpx out[DM_SPECTRUM_SAMPLES / 2 + 1];
};

dm_spectrum *dm_spectrum_new(void)
{
    dm_spectrum *s = malloc(sizeof(*s));
    if (!s)
        return NULL;
    s->fft = kiss_fftr_alloc(DM_SPECTRUM_SAMPLES, 0, NULL, NULL);
    if (!s->fft)
    {
        free(s);
        return NULL;
    }
    // A Hann window: the piece fades in and out, so that a tone cut off in the middle does not smear over the others.
    for (int i = 0; i < DM_SPECTRUM_SAMPLES; i++)
        s->window[i] = (int16_t)(16383.5 * (1.0 - cos(2.0 * M_PI * i / DM_SPECTRUM_SAMPLES)));
    return s;
}

void dm_spectrum_free(dm_spectrum *s)
{
    if (!s)
        return;
    kiss_fftr_free(s->fft);
    free(s);
}

// 100 * log10(power)
static int tenth_decibels(uint64_t power)
{
    if (!power)
        return 0;
    const int top = 63 - __builtin_clzll(power);
    const uint32_t rest = (uint32_t)(top >= 8 ? power >> (top - 8) : power << (8 - top)) & 0xFF;
    return (int)(((uint32_t)top * 256 + rest) * 7706u >> 16); // 100 * log10(2) / 256 = 7706 / 65536
}

void dm_spectrum_look(dm_spectrum *s, const int16_t *samples, int16_t level[DM_SPECTRUM_BINS])
{
    int32_t mean = 0;
    for (int i = 0; i < DM_SPECTRUM_SAMPLES; i++)
        mean += samples[i];
    mean /= DM_SPECTRUM_SAMPLES;
    for (int i = 0; i < DM_SPECTRUM_SAMPLES; i++)
        s->in[i] = DM_CLAMP(samples[i] - mean, -32768, 32767) * s->window[i];
    kiss_fftr(s->fft, s->in, s->out);
    // A tone of height 1 comes out as 32767 / 4: half of it because the other half is the same tone mirrored, and half
    // of that because of the window.
    const int zero = tenth_decibels((uint64_t)(32767 / 4) * (32767 / 4));
    for (int i = 0; i < DM_SPECTRUM_BINS; i++)
    {
        const int64_t re = s->out[i].r, im = s->out[i].i;
        level[i] = (int16_t)DM_MAX(tenth_decibels((uint64_t)(re * re + im * im)) - zero, 0);
    }
}

#define STANDS_OUT 200 // tenths of a decibel above the average: noise alone hardly gets that far

uint32_t dm_spectrum_loudest(const int16_t level[DM_SPECTRUM_BINS], uint32_t rate)
{
    const int first = (int)(50 * DM_SPECTRUM_SAMPLES / rate) + 1;
    int top = first, sum = 0;
    for (int i = first; i < DM_SPECTRUM_BINS - 1; i++)
    {
        sum += level[i];
        if (level[i] > level[top])
            top = i;
    }
    if (level[top] < sum / (DM_SPECTRUM_BINS - 1 - first) + STANDS_OUT)
        return 0;
    // The tone is nearer to the louder one of the two neighbours: the top of a parabola through all three.
    const int before = level[top - 1], here = level[top], after = level[top + 1];
    const int bend = before - 2 * here + after;
    const int off = bend ? (before - after) * 500 / bend : 0; // in thousandths of a bin
    return (uint32_t)((int64_t)(top * 1000 + off) * rate / (DM_SPECTRUM_SAMPLES * 100));
}

int dm_note(uint32_t hz10, char *name, size_t len)
{
    static const char *const k_names[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    name[0] = '\0';
    if (hz10 < 320 || hz10 > 158000)
        return 0;
    // cents above C0, which is 57 semitones below the A of 440 Hz
    const int cents = (int)lround(1200.0 * log2(hz10 / 4400.0)) + 5700;
    const int note = (cents + 50) / 100;
    snprintf(name, len, "%s%d", k_names[note % 12], note / 12);
    return cents - note * 100;
}
