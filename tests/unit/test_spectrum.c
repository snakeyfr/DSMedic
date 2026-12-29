// DS Medic - unit tests: the spectrum of a sound, on made-up tones.
// SPDX-License-Identifier: MIT
#include <math.h>
#include <stdlib.h>

#include "spectrum.h"
#include "tt.h"

#define RATE 16000

static void tone(int16_t *out, double hz, double height)
{
    for (int i = 0; i < DM_SPECTRUM_SAMPLES; i++)
        out[i] = (int16_t)lround(height * sin(2 * M_PI * hz * i / RATE) + 300); // the microphone is never quite at 0
}

static void test_spectrum(void)
{
    static const struct
    {
        double hz;
        const char *note;
    } k_tones[] = { { 110, "A2" }, { 440, "A4" }, { 1000, "B5" }, { 2093, "C7" }, { 5000, "D#8" } };
    static int16_t samples[DM_SPECTRUM_SAMPLES], level[DM_SPECTRUM_BINS];
    dm_spectrum *s = dm_spectrum_new();
    CHECK(s != NULL);
    char name[8];
    for (size_t i = 0; i < DM_ARRAY_LEN(k_tones); i++)
    {
        tone(samples, k_tones[i].hz, 8000);
        dm_spectrum_look(s, samples, level);
        const uint32_t hz10 = dm_spectrum_loudest(level, RATE);
        CHECK(fabs(hz10 / 10.0 - k_tones[i].hz) < 3);
        dm_note((uint32_t)(k_tones[i].hz * 10), name, sizeof(name));
        CHECK_STR(name, k_tones[i].note);
    }
    // a tone of 8000 is 78 dB above one of 1, and one with a tenth of the height is 20 dB less
    tone(samples, 1000, 8000);
    dm_spectrum_look(s, samples, level);
    const int loud = level[64];
    CHECK(loud > 770 && loud < 790);
    CHECK(level[200] < loud - 500);
    tone(samples, 1000, 800);
    dm_spectrum_look(s, samples, level);
    CHECK(abs(loud - level[64] - 200) < 5);

    memset(samples, 0, sizeof(samples));
    dm_spectrum_look(s, samples, level);
    CHECK_EQ(level[64], 0);
    CHECK_EQ(dm_spectrum_loudest(level, RATE), 0);
    uint32_t x = 1;
    for (int i = 0; i < DM_SPECTRUM_SAMPLES; i++)
    {
        x = dm_next_random(x);
        samples[i] = (int16_t)(x >> 22); // noise has no pitch
    }
    dm_spectrum_look(s, samples, level);
    CHECK_EQ(dm_spectrum_loudest(level, RATE), 0);
    for (int i = 0; i < DM_SPECTRUM_SAMPLES; i++)
        samples[i] = i & 32 ? 32767 : -32768; // as loud as it gets
    dm_spectrum_look(s, samples, level);
    CHECK(dm_spectrum_loudest(level, RATE) > 0);
    dm_spectrum_free(s);
    dm_spectrum_free(NULL);
}

static void test_notes(void)
{
    char name[8];
    CHECK_EQ(dm_note(4400, name, sizeof(name)), 0);
    CHECK_STR(name, "A4");
    CHECK_EQ(dm_note(4526, name, sizeof(name)), 49); // half a semitone higher
    CHECK_STR(name, "A4");
    CHECK_EQ(dm_note(2616, name, sizeof(name)), 0);
    CHECK_STR(name, "C4");
    dm_note(100, name, sizeof(name));
    CHECK_STR(name, "");
    dm_note(200000, name, sizeof(name));
    CHECK_STR(name, "");
}

const tt_case spectrum_tests[] = {
    TT_CASE(test_spectrum), TT_CASE(test_notes), { NULL, NULL },
};
