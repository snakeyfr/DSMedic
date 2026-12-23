// DS Medic - the audio test: both speakers, the headphone socket and the
// microphone.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <string.h>

static void audio_screen(const char *title, const char *l1, const char *l2)
{
    top_header();
    top_identity(58);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 100, C_ACC_L, title);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 120, C_TEXT, l1);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 134, C_DIM, l2);
    ui_clear(SCR_BOT, C_BG);
    bot_title("Audio Test", "");
    bot_footer("B: stop");
    plat_snapshot(title);
}

static void speaker_icon(int x, int y, bool on)
{
    uint16_t c = on ? C_ACC : C_DIMMER;
    ui_rect(SCR_BOT, x, y + 8, 10, 14, c);
    for (int i = 0; i < 10; i++)
        ui_vline(SCR_BOT, x + 10 + i, y + 8 - i, 14 + 2 * i, c);
    if (on)
        for (int r = 0; r < 3; r++)
            for (int a = -6; a <= 6; a++)
                ui_pixel(SCR_BOT, x + 26 + r * 6 + (a * a) / (12 + r * 4), y + 15 + a * (r + 2) / 2, C_ACC_L);
}

// Plays a tone; returns false when B was pressed.
static bool play_tone(int f0, int f1, int vol, int pan, int frames, const char *title, const char *where)
{
    audio_screen(title, where, "Turn the volume slider up.");
    int cx = pan < 32 ? 40 : (pan > 96 ? 180 : 110);
    for (int f = 0; f < frames; f++)
    {
        int freq = f0 + (f1 - f0) * f / DM_MAX(frames - 1, 1);
        plat_tone(freq, vol, pan);
        if ((f & 7) == 0)
        {
            ui_rect(SCR_BOT, 0, 40, SCR_W, 100, C_BG);
            speaker_icon(cx, 60, (f / 8) % 2 == 0);
            char b[24];
            phrase(b, sizeof(b), "%d Hz", freq);
            ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 110, C_TEXT, b);
        }
        plat_frame();
        if (plat_in()->down & K_B)
        {
            plat_tone(0, 0, 0);
            return false;
        }
    }
    plat_tone(0, 0, 0);
    return true;
}

static void meter(int y, int level, int max, uint16_t c)
{
    int pct = max ? DM_CLAMP(level * 100 / max, 0, 100) : 0;
    ui_bar(SCR_BOT, 20, y, 216, 14, pct, c, C_PANEL2);
}

// Measures the mic for 'frames' frames. Returns false when B was pressed.
static bool mic_phase(int frames, const char *title, const char *l1, const char *l2, int *rms_avg, int *rms_max,
                      int *peak_max)
{
    audio_screen(title, l1, l2);
    int64_t sum = 0;
    int n = 0, rmax = 0, pmax = 0;
    for (int f = 0; f < frames; f++)
    {
        plat_frame();
        int pk, rms;
        if (plat_mic_level(&pk, &rms))
        {
            sum += rms;
            n++;
            if (rms > rmax)
                rmax = rms;
            if (pk > pmax)
                pmax = pk;
            ui_rect(SCR_BOT, 0, 30, SCR_W, 120, C_BG);
            ui_text(SCR_BOT, &font_small, 20, 40, C_DIM, "Level (RMS)");
            meter(52, rms, 8000, C_ACC);
            ui_text(SCR_BOT, &font_small, 20, 74, C_DIM, "Peak");
            meter(86, pk, 32767, pk > 30000 ? C_WARN : C_ACC_L);
            char b[48];
            phrase(b, sizeof(b), "%d s left", (frames - f + 59) / 60);
            ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 120, C_TEXT, b);
        }
        if (plat_in()->down & K_B)
            return false;
    }
    *rms_avg = n ? (int)(sum / n) : 0;
    *rms_max = rmax;
    *peak_max = pmax;
    return true;
}

static void audio_run(void)
{
    if (!ask_yes_no("Audio test",
                    "Speakers: you will hear tones from the left, the right and both speakers, then answer what you "
                    "heard.\n\nMicrophone: stay quiet for a moment, then blow on the mic or say \"Aaah\".\n\nUnplug "
                    "headphones first.",
                    "Start", "Cancel"))
        return;
    dm_section *s = sec_begin(SEC_AUDIO);
    sec_head(s, "Speakers");
    bool stopped = false;
    static const struct
    {
        const char *name, *where, *question;
        int pan;
    } sp[2] = {
        { "Left speaker", "Playing on the LEFT speaker", "Did you hear the tone from the left speaker?", 0 },
        { "Right speaker", "Playing on the RIGHT speaker", "Did you hear the tone from the right speaker?", 127 },
    };
    for (int i = 0; i < 2 && !stopped; i++)
    {
        if (!play_tone(880, 880, 100, sp[i].pan, 90, sp[i].name, sp[i].where))
        {
            stopped = true;
            break;
        }
        if (ask_yes_no(sp[i].name, sp[i].question, "Yes", "No"))
            sec_pass(s, "%s works", sp[i].name);
        else
        {
            sec_fail(s, 25, "%s: no sound reported", sp[i].name);
            sec_note(s, "Check the volume slider and the headphone jack: a stuck jack switch mutes the speakers.");
        }
    }
    if (!stopped)
    {
        if (!play_tone(150, 6000, 90, 64, 180, "Frequency sweep", "Both speakers, low to high"))
            stopped = true;
        else if (ask_yes_no("Frequency sweep", "Did the sweep sound clean, without crackling, buzzing or cutting out?",
                            "Yes", "No"))
            sec_pass(s, "Clean sound across the range");
        else
        {
            sec_warn(s, 15, "Crackle, buzz or drop-outs reported");
            sec_note(s, "A torn speaker or a loose speaker wire. Crackle when moving the volume slider is a dirty "
                        "slider.");
        }
    }
    if (!stopped)
    {
        dm_mic_result m;
        memset(&m, 0, sizeof(m));
        m.started = plat_mic_start();
        if (m.started)
        {
            int avg, mx, pk;
            if (mic_phase(120, "Microphone: stay quiet", "Measuring the background noise...", "Please stay silent.", &avg,
                          &mx, &pk))
            {
                m.quiet_rms = avg;
                m.quiet_peak = pk;
                if (mic_phase(180, "Microphone: make noise", "Blow on the microphone or say \"Aaah\"",
                              "The mic is in the middle of the hinge.", &avg, &mx, &pk))
                {
                    m.loud_rms = mx;
                    m.loud_peak = pk;
                    m.readings = 1;
                }
                else
                    stopped = true;
            }
            else
                stopped = true;
            plat_mic_stop();
        }
        if (!stopped)
            dm_mic_report(&m, s);
    }
    if (stopped)
        sec_stopped(s, "Audio test stopped early");
    sec_end(s);
}

static void rerun_audio(int idx)
{
    (void)idx;
    audio_run();
}

void test_audio(void)
{
    audio_run();
    if (A.sec[SEC_AUDIO].ran)
        view_section(&A.sec[SEC_AUDIO], rerun_audio);
}
