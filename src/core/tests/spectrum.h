// DS Medic - takes a piece of sound apart into its pitches, for the Sound Lab.
// The hard part is KISS FFT's (src/third_party/kissfft).
// SPDX-License-Identifier: MIT
#ifndef DM_SPECTRUM_H
#define DM_SPECTRUM_H

#include "dm_common.h"

#define DM_SPECTRUM_SAMPLES 1024
#define DM_SPECTRUM_BINS 512 // bin i is the pitch i * rate / DM_SPECTRUM_SAMPLES

typedef struct dm_spectrum dm_spectrum;
dm_spectrum *dm_spectrum_new(void); // NULL: not enough memory
void dm_spectrum_free(dm_spectrum *s);

// How loud each pitch is, in tenths of a decibel. 0 is a tone as quiet as the smallest step of a sample.
void dm_spectrum_look(dm_spectrum *s, const int16_t *samples, int16_t level[DM_SPECTRUM_BINS]);
// The pitch that stands out, in tenths of a hertz; 0 when none does. Rumble below 50 Hz does not count.
uint32_t dm_spectrum_loudest(const int16_t level[DM_SPECTRUM_BINS], uint32_t rate);

// The nearest note, such as "A4" for 440 Hz, and how far off it is in cents, hundredths of a semitone. "" outside of
// C1 to B9.
int dm_note(uint32_t hz10, char *name, size_t len);

#endif // DM_SPECTRUM_H
