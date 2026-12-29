// DS Medic - the Sound Lab: what the microphone hears as a live spectrum, any
// tone on either speaker, and how loud each speaker plays which pitch. It
// measures, but does not judge: Nintendo has not published how a good speaker
// has to sound.
// SPDX-License-Identifier: MIT
#include "lang.h"
#include "sound_parts.h"
#include "spectrum.h"
#include "test_parts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char k_title[] = "Sound Lab";

// What every tool here needs, taken together when it is opened.
typedef struct
{
    dm_spectrum *spectrum;
    int16_t samples[DM_SPECTRUM_SAMPLES];
    int16_t level[DM_SPECTRUM_BINS]; // tenths of a decibel
} ear;

static ear *ear_open(void)
{
    ear *e = calloc(1, sizeof(*e));
    if (e)
        e->spectrum = dm_spectrum_new();
    if (!e || !e->spectrum)
    {
        free(e);
        msg_box(k_title, "Not enough memory");
        return NULL;
    }
    if (!plat_mic_start())
    {
        dm_spectrum_free(e->spectrum);
        free(e);
        msg_box(k_title, "The microphone did not start.");
        return NULL;
    }
    return e;
}

static void ear_close(ear *e)
{
    plat_tone(0, 0, 0);
    plat_mic_stop();
    dm_spectrum_free(e->spectrum);
    free(e);
}

// Whether there is something new, and then what it is.
static bool ear_listen(ear *e)
{
    if (plat_mic_samples(e->samples, DM_SPECTRUM_SAMPLES) < DM_SPECTRUM_SAMPLES)
        return false;
    dm_spectrum_look(e->spectrum, e->samples, e->level);
    return true;
}

static void hertz(char *out, size_t len, uint32_t hz10)
{
    char note[8];
    dm_note(hz10, note, sizeof(note));
    snprintf(out, len, note[0] ? "%lu Hz (%s)" : "%lu Hz", (unsigned long)((hz10 + 5) / 10), note);
}

// ---------------------------------------------------------------------------
// the live spectrum

#define CHART_X 8
#define CHART_Y 26
#define CHART_W 240
#define CHART_H 118
#define BARS 120        // each 2 pixels wide, for 4 bins: up to 7500 Hz
#define FULL 800        // tenths of a decibel at the top

static void chart_frame(void)
{
    ui_rect(SCR_TOP, CHART_X, CHART_Y, CHART_W, CHART_H, C_PANEL);
    for (int khz = 1; khz < 8; khz++)
    {
        const int x = CHART_X + khz * CHART_W * 2 / 15;
        ui_vline(SCR_TOP, x, CHART_Y, CHART_H, ui_mix(C_PANEL, C_LINE, 130));
    }
}

static void bars_draw(const int16_t *level, uint8_t *held)
{
    chart_frame();
    for (int i = 0; i < BARS; i++)
    {
        int top = 0;
        for (int k = 0; k < 4; k++)
            top = DM_MAX(top, level[i * 4 + k + 1]);
        const int h = DM_MIN(top, FULL) * CHART_H / FULL;
        held[i] = (uint8_t)DM_MAX(h, held[i] - 2); // the highest one stays for a moment
        ui_rect(SCR_TOP, CHART_X + i * 2, CHART_Y + CHART_H - h, 2, h, C_ACC);
        ui_hline(SCR_TOP, CHART_X + i * 2, CHART_Y + CHART_H - 1 - held[i], 2, C_ACC_L);
    }
}

static void live_labels(void)
{
    top_page("Live spectrum");
    ui_card(SCR_TOP, 5, 23, SCR_W - 10, CHART_H + 24);
    for (int khz = 0; khz < 8; khz += 2)
    {
        char t[16];
        snprintf(t, sizeof(t), khz ? "%d kHz" : "0", khz);
        const int x = CHART_X + khz * CHART_W * 2 / 15;
        ui_text(SCR_TOP, &font_small, khz ? x - ui_width(&font_small, t) / 2 : x, CHART_Y + CHART_H + 4, C_DIM, t);
    }
}

static void live_spectrum(void)
{
    static const page_button k_stop[] = { { K_B, "Stop", false } };
    ear *e = ear_open();
    if (!e)
        return;
    uint8_t held[BARS] = { 0 };
    live_labels();
    chart_frame();
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    ui_text_box(SCR_BOT, 16, 14, SCR_W - 32, 140, C_TEXT,
                "This is what the microphone hears: low pitches at the left, high ones at the right, and the louder "
                "the higher.\n\nHum, whistle or play an instrument. A line that is always there comes from the room or "
                "from the console itself.");
    buttons_draw(k_stop, 1);
    wait_release();
    bool first = true;
    while (!buttons_input(k_stop, 1) && !plat_quit_requested())
    {
        if (ear_listen(e))
        {
            char t[48], hz[24];
            bars_draw(e->level, held);
            const uint32_t top = dm_spectrum_loudest(e->level, MIC_RATE);
            hertz(hz, sizeof(hz), top);
            if (top)
                phrase(t, sizeof(t), "Loudest: %s", hz);
            else
                phrase(t, sizeof(t), "No pitch stands out");
            ui_page_part(SCR_TOP, 170, 20);
            ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 172, C_TEXT, t);
            if (first)
                plat_snapshot("spectrum");
            first = false;
        }
        top_refresh();
        plat_frame();
    }
    ear_close(e);
    wait_release();
}

// ---------------------------------------------------------------------------
// any tone

#define SLIDER_X 20
#define SLIDER_Y 62
#define SLIDER_W 216
#define HZ_MIN 60
#define HZ_MAX 8000

// The slider goes up by the same interval everywhere: seven octaves over its length.
static int slider_hz(int x)
{
    int hz = HZ_MIN;
    for (int i = 0; i < DM_CLAMP(x, 0, SLIDER_W); i++)
        hz += hz * 23 / 1000 + (i & 1);
    return DM_MIN(hz, HZ_MAX);
}

static int slider_x(int hz)
{
    int x = 0;
    while (x < SLIDER_W && slider_hz(x) < hz)
        x++;
    return x;
}

static const struct
{
    int pan;
    const char *name;
} k_pans[] = { { PAN_LEFT, "Left" }, { PAN_BOTH, "Both" }, { PAN_RIGHT, "Right" } };

static void tone_draw(int hz, int pan, bool on)
{
    char t[24];
    top_page("Tone generator");
    ui_card(SCR_TOP, 20, 46, SCR_W - 40, 96);
    snprintf(t, sizeof(t), "%d", hz);
    const int w = ui_width(&font_huge, t);
    ui_text(SCR_TOP, &font_huge, (SCR_W - w - 26) / 2, 60, on ? C_ACC_L : C_DIM, t);
    ui_text(SCR_TOP, &font_big, (SCR_W + w - 26) / 2 + 6, 72, C_DIM, "Hz");
    const int off = dm_note((uint32_t)hz * 10, t, sizeof(t));
    char note[40];
    if (abs(off) <= 5)
        dm_strlcpy(note, t, sizeof(note));
    else
        phrase(note, sizeof(note), "%s %+d cents", t, off);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 104, C_TEXT, note);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 122, C_DIM, on ? "playing" : "off");

    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    ui_text(SCR_BOT, &font_text, 16, 12, C_DIM, "Slide, or use the D-pad:");
    ui_text(SCR_BOT, &font_small, 16, 27, C_DIMMER, "left and right 1 semitone, up and down 10 Hz");
    ui_round(SCR_BOT, SLIDER_X, SLIDER_Y, SLIDER_W, 10, 5, C_PANEL2);
    ui_disc(SCR_BOT, SLIDER_X + slider_x(hz), SLIDER_Y + 5, 9, C_ACC);
    for (int i = 0; i < 3; i++)
        button_draw(20 + i * 74, 104, 68, 28, i == 1 ? "X" : NULL, k_pans[i].name, i == pan);
    buttons_draw((page_button[]){ BACK_BUTTON, { K_A, on ? "Stop" : "Play", true } }, 2);
}

// Times the 12th root of 2, or divided by it. Below 200 Hz a step up has to be one Hz at least.
static int semitone(int hz, bool up)
{
    return (int)(up ? hz * 1059463LL / 1000000 + (hz < 200) : hz * 943874LL / 1000000);
}

static void tone_generator(void)
{
    static int hz = 440, pan = 1;
    bool on = false, fresh = true;
    wait_release();
    for (;;)
    {
        if (fresh)
        {
            plat_tone(on ? hz : 0, 100, k_pans[pan].pan);
            tone_draw(hz, pan, on);
            plat_snapshot("tone");
        }
        fresh = false;
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        const uint32_t key = buttons_input((page_button[]){ BACK_BUTTON, { K_A, on ? "Stop" : "Play", true } }, 2);
        if (key == K_B || plat_quit_requested())
            break;
        const int was = hz;
        if (in->repeat & K_RIGHT)
            hz = semitone(hz, true);
        if (in->repeat & K_LEFT)
            hz = semitone(hz, false);
        if (in->repeat & (K_UP | K_DOWN))
            hz += in->repeat & K_UP ? 10 : -10;
        if (in->touching && in->py > SLIDER_Y - 14 && in->py < SLIDER_Y + 24)
            hz = slider_hz(in->px - SLIDER_X);
        hz = DM_CLAMP(hz, HZ_MIN, HZ_MAX);
        fresh = hz != was;
        if (key == K_A)
        {
            on = !on;
            fresh = true;
        }
        for (int i = 0; i < 3; i++)
            if (hit(20 + i * 74, 104, 68, 28))
            {
                pan = i;
                fresh = true;
            }
        if (in->down & K_X)
        {
            pan = (pan + 1) % 3;
            fresh = true;
        }
    }
    plat_tone(0, 0, 0);
    wait_release();
}

// ---------------------------------------------------------------------------
// what each speaker plays how loud

// Steps of a third of an octave, the usual ones (ISO 266)
static const uint16_t k_steps[] = { 125,  160,  200,  250,  315,  400,  500,  630,  800, 1000,
                                    1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300 };
#define STEPS ((int)DM_ARRAY_LEN(k_steps))
typedef struct
{
    int16_t left[STEPS], right[STEPS]; // tenths of a decibel
    int n; // so many are measured
} curves;

static int step_x(int i)
{
    return 26 + i * 12;
}

static void curve_draw(const int16_t *v, int n, int thick, uint16_t c)
{
    enum { Y = 30, H = 112 };
    for (int i = 0; i < n; i++)
    {
        const int y = Y + H - DM_MIN(v[i], FULL) * H / FULL;
        ui_disc(SCR_TOP, step_x(i), y, thick, c);
        const int before = i ? Y + H - DM_MIN(v[i - 1], FULL) * H / FULL : y;
        for (int k = 0; i && k < thick; k++)
            ui_line(SCR_TOP, step_x(i - 1), before + k - thick / 2, step_x(i), y + k - thick / 2, c);
    }
}

static void curves_draw(const curves *c)
{
    top_page("Speaker range");
    ui_card(SCR_TOP, 5, 23, SCR_W - 10, 164);
    for (int i = 0; i < 5; i++)
        ui_hline(SCR_TOP, 14, 30 + i * 28, SCR_W - 28, C_LINE);
    static const struct
    {
        int step;
        const char *name;
    } k_marks[] = { { 0, "125 Hz" }, { 6, "500" }, { 12, "2000" }, { 17, "6300" } };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_marks); i++)
        ui_text_center(SCR_TOP, &font_small, step_x(k_marks[i].step), 146, C_DIM, k_marks[i].name);
    curve_draw(c->left, c->n, 4, C_ACC); // thick, so that it still shows where both are the same
    curve_draw(c->right, c->n, 1, C_WARN);
    ui_disc(SCR_TOP, 60, 172, 4, C_ACC);
    ui_text(SCR_TOP, &font_text, 70, 165, C_TEXT, "Left");
    ui_disc(SCR_TOP, 150, 172, 4, C_WARN);
    ui_text(SCR_TOP, &font_text, 160, 165, C_TEXT, "Right");
}

// Plays one step and takes the level of just that pitch. false: B
static bool measure(ear *e, int hz, int pan, int16_t *out)
{
    enum { SETTLE = 2, PIECES = 3 }; // the first pieces still have the tone before in them
    const int bin = (hz * DM_SPECTRUM_SAMPLES + MIC_RATE / 2) / MIC_RATE;
    int sum = 0;
    plat_tone(hz, 110, pan);
    for (int got = 0, waited = 0; got < SETTLE + PIECES; waited++)
    {
        plat_frame();
        if (sound_stopped() || waited > 120)
            return false;
        if (!ear_listen(e) || ++got <= SETTLE)
            continue;
        sum += DM_MAX(DM_MAX(e->level[bin - 1], e->level[bin]), e->level[bin + 1]);
    }
    *out = (int16_t)(sum / PIECES);
    return true;
}

static void range_text(const curves *c, char *t, size_t len)
{
    int top = 0, apart = 0;
    for (int i = 0; i < STEPS; i++)
    {
        if (c->left[i] + c->right[i] > c->left[top] + c->right[top])
            top = i;
        if (k_steps[i] >= 500 && k_steps[i] <= 4000)
            apart = DM_MAX(apart, abs(c->left[i] - c->right[i]));
    }
    if (DM_MAX(c->left[top], c->right[top]) < 250) // no more than what a quiet room has
    {
        dm_strlcpy(t, tr("The microphone heard none of the tones.\n\nTurn the volume all the way up, unplug headphones and "
                         "try again. If it stays like this, the Audio Test finds out whether the speakers or the "
                         "microphone is the reason."), len);
        return;
    }
    phrase(t, len,
           "Loudest at %d Hz. Between 500 and 4000 Hz, left and right are up to %d dB apart.\n\nSmall speakers play hardly "
           "anything below 300 Hz. If one line is far below the other everywhere, that speaker is weaker, or something "
           "is in front of it.",
           k_steps[top], (apart + 5) / 10);
}

static void speaker_range(void)
{
    if (!ask_yes_no("Speaker range",
                    "Plays 18 tones on each speaker, from low to high, and draws how loud the microphone hears each "
                    "one.\n\nTurn the volume all the way up, unplug headphones and keep the room quiet.",
                    "Start", "Cancel"))
        return;
    ear *e = ear_open();
    if (!e)
        return;
    curves c = { .n = 0 };
    sound_screen("Speaker range", "Speaker range", "Playing the tones...", "Keep the room quiet.");
    bool go = true;
    for (int i = 0; i < STEPS && go; i++)
    {
        go = measure(e, k_steps[i], PAN_LEFT, &c.left[i]) && measure(e, k_steps[i], PAN_RIGHT, &c.right[i]);
        c.n += go;
        curves_draw(&c);
        speakers_draw(PAN_BOTH, 0);
        ui_bar(SCR_BOT, 20, 142, SCR_W - 40, 8, (i + 1) * 100 / STEPS, C_ACC, C_PANEL2);
    }
    ear_close(e);
    if (!go)
    {
        wait_release();
        return;
    }
    char t[400];
    range_text(&c, t, sizeof(t));
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    ui_text_box(SCR_BOT, 16, 14, SCR_W - 32, 142, C_TEXT, t);
    buttons_draw((page_button[]){ BACK_BUTTON }, 1);
    plat_snapshot("speaker range");
    wait_release();
    while (!buttons_input((page_button[]){ BACK_BUTTON }, 1) && !plat_quit_requested())
        plat_frame();
    wait_release();
}

// ---------------------------------------------------------------------------

void sound_lab(void)
{
    static void (*const k_run[])(void) = { live_spectrum, tone_generator, speaker_range };
    static const menu_item k_items[] = {
        { .label = "Live spectrum", .desc = "What the microphone hears, taken apart into low and high pitches.",
          .icon = ICO_SOUNDLAB, .sec = -1 },
        { .label = "Tone generator", .desc = "Any tone from 60 to 8000 Hz on the left, the right or both speakers. For "
                                             "finding a rattle or a dead speaker.", .icon = ICO_AUDIO, .sec = -1 },
        { .label = "Speaker range", .desc = "Plays 18 tones on each speaker and draws how loud the microphone hears "
                                            "them.", .icon = ICO_SIGNAL, .sec = -1 },
    };
    static int sel;
    int i;
    while ((i = menu_pick(k_title, k_items, DM_ARRAY_LEN(k_items), &sel, NULL)) >= 0)
        k_run[i]();
}
