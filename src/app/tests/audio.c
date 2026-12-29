// DS Medic - the audio test: both speakers, the headphone socket and the
// microphone.
// SPDX-License-Identifier: MIT
#include "lang.h"
#include "sound_parts.h"
#include "test_parts.h"

#include <stdio.h>

static const char k_title[] = "Audio Test";

// ---------------------------------------------------------------------------
// the speakers

typedef struct
{
    const char *name, *what;
    int from, to; // Hz
    int volume, pan, frames;
} tone;

// Plays it. False: B.
static bool play(const tone *t)
{
    sound_screen(k_title, t->name, t->what, "Turn the volume slider up.");
    for (int f = 0; f < t->frames; f++)
    {
        const int freq = t->from + (t->to - t->from) * f / DM_MAX(t->frames - 1, 1);
        plat_tone(freq, t->volume, t->pan);
        speakers_draw(t->pan, f);
        if (f % 8 == 0)
        {
            char b[24];
            phrase(b, sizeof(b), "%d Hz", freq);
            ui_rect(SCR_BOT, 60, 132, SCR_W - 120, 22, C_PANEL);
            ui_text_center(SCR_BOT, &font_big, SCR_W / 2, 132, C_ACC_L, b);
        }
        plat_frame();
        if (sound_stopped())
        {
            plat_tone(0, 0, 0);
            return false;
        }
    }
    plat_tone(0, 0, 0);
    return true;
}

static bool check_speaker(dm_section *s, const tone *t, const char *question)
{
    if (!play(t))
        return false;
    if (ask_yes_no(t->name, question, "Yes", "No"))
        sec_pass(s, "%s works", t->name);
    else
    {
        sec_fail(s, "%s: no sound reported", t->name);
        sec_note(s, "Check the volume slider and the headphone jack: a stuck jack switch mutes the speakers.");
    }
    return true;
}

static bool check_sweep(dm_section *s)
{
    static const tone k_sweep = { "Frequency sweep", "Both speakers, low to high", 150, 6000, 90, PAN_BOTH, 180 };
    if (!play(&k_sweep))
        return false;
    if (ask_yes_no(k_sweep.name, "Did the sweep sound clean, without crackling, buzzing or cutting out?", "Yes", "No"))
        sec_pass(s, "Clean sound across the range");
    else
    {
        sec_warn(s, "Crackle, buzz or drop-outs reported");
        sec_note(s, "A torn speaker or a loose speaker wire. Crackle when moving the volume slider is a dirty slider.");
    }
    return true;
}

// ---------------------------------------------------------------------------
// the microphone

typedef struct
{
    int average, loudest, peak;
} heard;

// Listens for some frames. False: B.
static bool listen(int frames, const char *name, const char *what, const char *hint, heard *h)
{
    test_graph g = { .n = 0 };
    int64_t sum = 0;
    int n = 0;
    *h = (heard){ 0 };
    sound_screen(k_title, name, what, hint);
    ui_text(SCR_BOT, &font_small, 16, 10, C_DIM, "What the microphone hears");
    for (int f = 0; f < frames; f++)
    {
        int peak, rms;
        char b[48];
        plat_frame();
        if (sound_stopped())
            return false;
        if (!plat_mic_level(&peak, &rms))
            continue;
        sum += rms;
        n++;
        h->loudest = DM_MAX(h->loudest, rms);
        h->peak = DM_MAX(h->peak, peak);
        if (f % 2 == 0)
            graph_add(&g, rms * 100 / 8000);
        graph_draw(SCR_BOT, 16, 26, 2 * GRAPH_MAX, 84, &g, peak > 30000 ? C_WARN : C_ACC);
        ui_rect(SCR_BOT, 16, 114, SCR_W - 32, 36, C_PANEL);
        phrase(b, sizeof(b), "%d s left", (frames - f + 59) / 60);
        ui_text_center(SCR_BOT, &font_big, SCR_W / 2, 119, C_TEXT, b);
    }
    h->average = n ? (int)(sum / n) : 0;
    return true;
}

static bool check_mic(dm_section *s)
{
    dm_mic_result m = { .started = plat_mic_start() };
    heard quiet, loud;
    if (m.started)
    {
        const bool done = listen(120, "Microphone: stay quiet", "Measuring the background noise...",
                                 "Please stay silent.", &quiet) &&
                          listen(180, "Microphone: make noise", "Blow on the microphone or say \"Aaah\"",
                                 "The mic is in the middle of the hinge.", &loud);
        plat_mic_stop();
        if (!done)
            return false;
        m.quiet_rms = quiet.average;
        m.quiet_peak = quiet.peak;
        m.loud_rms = loud.loudest;
        m.loud_peak = loud.peak;
        m.readings = 1;
    }
    dm_mic_report(&m, s);
    return true;
}

bool test_audio(bool deep)
{
    static const tone k_left = { "Left speaker", "Playing on the LEFT speaker", 880, 880, 100, PAN_LEFT, 90 };
    static const tone k_right = { "Right speaker", "Playing on the RIGHT speaker", 880, 880, 100, PAN_RIGHT, 90 };
    (void)deep;
    if (!ask_yes_no("Audio test",
                    "Speakers: you will hear tones from the left, the right and both speakers, then answer what you "
                    "heard.\n\nMicrophone: stay quiet for a moment, then blow on the mic or say \"Aaah\".\n\nUnplug "
                    "headphones first.",
                    "Start", "Cancel"))
        return false;
    dm_section *s = sec_begin(SEC_AUDIO);
    sec_head(s, "Speakers");
    const bool done = check_speaker(s, &k_left, "Did you hear the tone from the left speaker?") &&
                      check_speaker(s, &k_right, "Did you hear the tone from the right speaker?") && check_sweep(s) &&
                      check_mic(s);
    if (!done)
        sec_stopped(s, "Audio test stopped early");
    sec_end(s);
    return true;
}
