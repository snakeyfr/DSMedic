// DS Medic - speakers to microphone: plays a tone on each speaker and listens.
// What the levels mean is in src/core/tests/extratests.c.
// SPDX-License-Identifier: MIT
#include "sound_parts.h"
#include "lang.h"

static const char k_title[] = "Speaker & Mic Auto Test";

#define FRAMES 72
#define STARTING 15 // the tone is still starting, or the one before still ending

// Plays a tone (freq 0: none) and takes the average level. False: B.
static bool listen(int freq, int pan, const char *name, const char *what, int *level)
{
    int64_t sum = 0;
    int n = 0;
    sound_screen(k_title, name, what, "Keep the room quiet.");
    if (freq)
        plat_tone(freq, 110, pan);
    for (int f = 0; f < FRAMES; f++)
    {
        int peak, rms;
        speakers_draw(freq ? pan : -1, f);
        ui_bar(SCR_BOT, 20, 142, SCR_W - 40, 8, f * 100 / (FRAMES - 1), C_ACC, C_PANEL2);
        plat_frame();
        if (plat_mic_level(&peak, &rms) && f >= STARTING)
        {
            sum += rms;
            n++;
        }
        if (sound_stopped())
        {
            plat_tone(0, 0, 0);
            return false;
        }
    }
    plat_tone(0, 0, 0);
    *level = n ? (int)(sum / n) : 0;
    return true;
}

bool test_loop(bool deep)
{
    (void)deep;
    if (!ask_yes_no(k_title,
                    "Plays short tones on the left, the right and both speakers, and listens with the "
                    "microphone.\n\nTurn the volume all the way up, unplug headphones and keep the room quiet.",
                    "Start", "Cancel"))
        return false;
    dm_audioloop r = { .ran = true, .mic_ok = plat_mic_start() };
    if (r.mic_ok)
    {
        const bool done =
            listen(0, 0, "Listening to the room", "Measuring the quiet level...", &r.quiet) &&
            listen(1000, PAN_LEFT, "Left speaker", "A tone on the LEFT speaker...", &r.left) &&
            listen(1000, PAN_RIGHT, "Right speaker", "A tone on the RIGHT speaker...", &r.right) &&
            listen(1000, PAN_BOTH, "Both speakers", "A tone on BOTH speakers...", &r.both);
        plat_mic_stop();
        if (!done)
            return false;
    }
    A.aloop = r;
    dm_section *s = sec_begin(SEC_LOOP);
    dm_audioloop_report(&A.aloop, s);
    sec_end(s);
    return true;
}
