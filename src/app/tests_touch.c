// DS Medic - touch screen (digitizer) test suite: accuracy, steadiness,
// straight lines, full-screen coverage, pressure and a live raw view.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXPTS 600
static dm_tpoint g_pts[MAXPTS];

static dm_tpoint tp_now(void)
{
    const plat_input *in = plat_in();
    dm_tpoint p;
    p.x = in->px;
    p.y = in->py;
    p.rawx = in->rawx;
    p.rawy = in->rawy;
    p.z1 = in->z1;
    p.z2 = in->z2;
    return p;
}

static const dm_user_settings *user_cal(void)
{
    return A.fw_read_ok ? &A.fwi.us : NULL;
}

// Top screen with the test name and instructions.
static void touch_top(const char *title, const char *text)
{
    top_header();
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 60, C_ACC_L, title);
    char lines[8][64];
    int n = ui_wrap(text, 40, lines, 8);
    for (int i = 0; i < n; i++)
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 80 + i * 11, C_TEXT, lines[i]);
}

static void top_status(const char *text, uint16_t c)
{
    ui_rect(SCR_TOP, 0, 170, SCR_W, 22, C_BG);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 175, c, text);
}

static void crosshair(int x, int y, uint16_t c)
{
    ui_circle(SCR_BOT, x, y, 9, c, false);
    ui_circle(SCR_BOT, x, y, 2, c, true);
    ui_hline(SCR_BOT, x - 14, y, 10, c);
    ui_hline(SCR_BOT, x + 5, y, 10, c);
    ui_vline(SCR_BOT, x, y - 14, 10, c);
    ui_vline(SCR_BOT, x, y + 5, 10, c);
}

static void faint_grid(void)
{
    ui_clear(SCR_BOT, C_BG);
    for (int x = 32; x < SCR_W; x += 32)
        ui_vline(SCR_BOT, x, 0, SCR_H, C_PANEL);
    for (int y = 32; y < SCR_H; y += 32)
        ui_hline(SCR_BOT, 0, y, SCR_W, C_PANEL);
}

static void wait_touch_release(void)
{
    for (int i = 0; i < 600 && (plat_in()->held & K_TOUCH); i++)
        plat_frame();
}

static int isq(int v)
{
    return v * v;
}

// ---------------------------------------------------------------------------
// accuracy

static bool touch_accuracy(void)
{
    dm_touch_targets tg;
    dm_touch_targets_init(&tg);
    touch_top("Accuracy",
              "Touch the centre of each target with the stylus and hold still until it turns green.\n\nB: stop");
    wait_release();
    for (int i = 0; i < tg.n; i++)
    {
        int misses = 0;
    retry:
        faint_grid();
        for (int k = 0; k < i; k++)
        {
            ui_circle(SCR_BOT, tg.tx[k], tg.ty[k], 3, C_PASS, true);
            ui_pixel(SCR_BOT, (int)(tg.mx[k] / 16), (int)(tg.my[k] / 16), C_WHITE);
        }
        crosshair(tg.tx[i], tg.ty[i], C_ACC);
        char b[48];
        phrase(b, sizeof(b), "Target %d of %d", i + 1, tg.n);
        top_status(b, C_DIM);
        plat_snapshot("touch_accuracy");
        int n = 0, settle = 0;
        for (;;)
        {
            plat_frame();
            const plat_input *in = plat_in();
            if (in->down & K_B)
                return false;
            if (in->touching)
            {
                if (settle < 6)
                    settle++; // let the stylus settle after landing
                else if (n < 30)
                {
                    g_pts[n++] = tp_now();
                    ui_pixel(SCR_BOT, in->px, in->py, C_ACC_L);
                }
                if (n >= 30)
                    break;
            }
            else
            {
                n = 0;
                settle = 0;
            }
        }
        // where did it land?
        int sx = 0, sy = 0;
        for (int k = 0; k < n; k++)
        {
            sx += g_pts[k].x;
            sy += g_pts[k].y;
        }
        int ax = sx / n, ay = sy / n;
        if (isq(ax - tg.tx[i]) + isq(ay - tg.ty[i]) > 40 * 40 && misses < 2)
        {
            misses++;
            crosshair(tg.tx[i], tg.ty[i], C_WARN);
            top_status("That was far from the target. Try again.", C_WARN);
            wait_touch_release();
            for (int f = 0; f < 40; f++)
                plat_frame();
            goto retry;
        }
        dm_touch_targets_set(&tg, i, g_pts, n);
        crosshair(tg.tx[i], tg.ty[i], C_PASS);
        wait_touch_release();
    }
    dm_touch_accuracy(&tg, user_cal(), &A.touch.acc);
    A.touch.have_acc = true;

    // result picture: targets and where the touches landed
    faint_grid();
    for (int k = 0; k < tg.n; k++)
    {
        int mx = (int)(tg.mx[k] / 16), my = (int)(tg.my[k] / 16);
        ui_circle(SCR_BOT, tg.tx[k], tg.ty[k], 9, C_LINE, false);
        ui_line(SCR_BOT, tg.tx[k], tg.ty[k], mx, my, C_WARN);
        ui_circle(SCR_BOT, mx, my, 2, C_ACC, true);
    }
    char b[64];
    phrase(b, sizeof(b), "Average error %d.%d px, worst %d.%d px", A.touch.acc.mean_err10 / 10,
           A.touch.acc.mean_err10 % 10, A.touch.acc.max_err10 / 10, A.touch.acc.max_err10 % 10);
    touch_top("Accuracy", "Dots: where the touches landed. Lines show the error from each target.");
    top_status(b, A.touch.acc.max_err10 <= 100 ? C_PASS : (A.touch.acc.max_err10 <= 180 ? C_WARN : C_FAIL));
    plat_snapshot("touch_accuracy_result");
    for (int f = 0; f < 600; f++)
    {
        plat_frame();
        if (plat_in()->down & (K_A | K_B | K_TOUCH))
            break;
    }
    wait_release();
    return true;
}

// ---------------------------------------------------------------------------
// steadiness

static bool touch_jitter(void)
{
    touch_top("Steady hold",
              "Press the stylus on the dot and keep it perfectly still for 3 seconds. A healthy digitizer "
              "reports a steady position.\n\nB: stop");
    faint_grid();
    crosshair(128, 96, C_ACC);
    top_status("Waiting for the stylus...", C_DIM);
    plat_snapshot("touch_jitter");
    wait_release();
    // wait for the stylus
    for (;;)
    {
        plat_frame();
        if (plat_in()->down & K_B)
            return false;
        if (plat_in()->touching)
            break;
    }
    for (int f = 0; f < 10; f++)
        plat_frame(); // settle
    int n = 0, drop = 0;
    for (int f = 0; f < 180; f++)
    {
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down & K_B)
            return false;
        if (in->touching)
        {
            if (n < MAXPTS)
                g_pts[n++] = tp_now();
            ui_pixel(SCR_BOT, in->px, in->py, C_ACC_L);
        }
        else
            drop++;
        if (f % 30 == 0)
        {
            char b[40];
            phrase(b, sizeof(b), "Hold still... %d", 3 - f / 60);
            top_status(b, C_TEXT);
        }
    }
    if (n < 30)
    {
        msg_box("Steady hold", "The stylus was lifted too early. Run the test again and keep it pressed.");
        return false;
    }
    dm_touch_jitter_eval(g_pts, n, drop, &A.touch.jit);
    A.touch.have_jitter = true;
    // scatter plot magnified x8 around the mean
    int sx = 0, sy = 0;
    for (int i = 0; i < n; i++)
    {
        sx += g_pts[i].x;
        sy += g_pts[i].y;
    }
    int mx = sx / n, my = sy / n;
    faint_grid();
    ui_round_rect(SCR_BOT, 64, 32, 128, 128, C_PANEL);
    ui_hline(SCR_BOT, 64, 96, 128, C_LINE);
    ui_vline(SCR_BOT, 128, 32, 128, C_LINE);
    for (int i = 0; i < n; i++)
    {
        int x = 128 + (g_pts[i].x - mx) * 8, y = 96 + (g_pts[i].y - my) * 8;
        if (x > 64 && x < 192 && y > 32 && y < 160)
            ui_circle(SCR_BOT, x, y, 1, C_ACC, true);
    }
    ui_text_center(SCR_BOT, &font_small, 128, 164, C_DIM, "Spread of the readings, magnified 8x");
    char b[64];
    phrase(b, sizeof(b), "Wobble %d.%02d x %d.%02d px, %d dropouts", A.touch.jit.sd_x100 / 100,
           A.touch.jit.sd_x100 % 100, A.touch.jit.sd_y100 / 100, A.touch.jit.sd_y100 % 100, A.touch.jit.dropouts);
    touch_top("Steady hold", "Each dot is one reading. A tight cluster is good; scattered dots mean a noisy digitizer.");
    top_status(b, A.touch.jit.dropouts > 3 ? C_WARN : C_TEXT);
    plat_snapshot("touch_jitter_result");
    for (int f = 0; f < 600; f++)
    {
        plat_frame();
        if (plat_in()->down & (K_A | K_B | K_TOUCH))
            break;
    }
    wait_release();
    return true;
}

// ---------------------------------------------------------------------------
// straight lines

static bool touch_line(bool horizontal)
{
    for (int attempt = 0; attempt < 3; attempt++)
    {
        touch_top(horizontal ? "Straight line (horizontal)" : "Straight line (vertical)",
                  "Drag the stylus along the line, from one end to the other, in one smooth stroke. "
                  "Kinks or gaps in your trail point to a worn digitizer strip.\n\nB: stop");
        faint_grid();
        if (horizontal)
        {
            ui_hline(SCR_BOT, 16, 95, 224, C_ACC_D);
            ui_hline(SCR_BOT, 16, 96, 224, C_ACC);
            ui_hline(SCR_BOT, 16, 97, 224, C_ACC_D);
        }
        else
        {
            ui_vline(SCR_BOT, 127, 12, 168, C_ACC_D);
            ui_vline(SCR_BOT, 128, 12, 168, C_ACC);
            ui_vline(SCR_BOT, 129, 12, 168, C_ACC_D);
        }
        top_status("Waiting for the stylus...", C_DIM);
        plat_snapshot(horizontal ? "touch_hline" : "touch_vline");
        wait_release();
        // The stroke ends once the stylus has been up for half a second, so
        // a dead strip shows up as a jump (gap) in one stroke instead of
        // cutting the line in two.
        int n = 0, up = 0;
        bool started = false;
        int px = 0, py = 0;
        for (;;)
        {
            plat_frame();
            const plat_input *in = plat_in();
            if (in->down & K_B)
                return false;
            if (in->touching)
            {
                if (n < MAXPTS)
                    g_pts[n++] = tp_now();
                if (started)
                    ui_line(SCR_BOT, px, py, in->px, in->py, up ? C_FAIL : C_WHITE);
                px = in->px;
                py = in->py;
                started = true;
                up = 0;
            }
            else if (started && ++up >= 30)
                break;
        }
        dm_touch_line l; // kept once the stroke is long enough: a short try leaves an earlier result alone
        dm_touch_line_eval(g_pts, n, horizontal, &l);
        int need = horizontal ? 150 : 110;
        if (l.length < need && attempt < 2)
        {
            top_status("Too short: draw along the whole line.", C_WARN);
            for (int f = 0; f < 60; f++)
                plat_frame();
            continue;
        }
        if (horizontal)
        {
            A.touch.hline = l;
            A.touch.have_hline = true;
        }
        else
        {
            A.touch.vline = l;
            A.touch.have_vline = true;
        }
        char b[64];
        phrase(b, sizeof(b), "Deviation %d.%02d px RMS, biggest gap %d px", l.rms_dev100 / 100, l.rms_dev100 % 100,
               l.max_gap);
        top_status(b, l.max_gap > 20 ? C_WARN : C_PASS);
        for (int f = 0; f < 90; f++)
        {
            plat_frame();
            if (plat_in()->down & (K_A | K_B))
                break;
        }
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// coverage

#define CELL 16

static void paint_cell(int cx, int cy)
{
    ui_rect(SCR_BOT, cx * CELL + 1, cy * CELL + 1, CELL - 1, CELL - 1, C_ACC_D);
}

static bool touch_paint(void)
{
    dm_touch_grid grid, *g = &grid; // kept once finished: stopping with B leaves an earlier result alone
    memset(g, 0, sizeof(*g));
    touch_top("Paint the screen",
              "Scribble over the whole bottom screen until every square is filled. Squares that stay empty "
              "are dead spots.\n\nA: finish   B: stop");
    ui_clear(SCR_BOT, C_BG);
    for (int x = 0; x <= SCR_W; x += CELL)
        ui_vline(SCR_BOT, DM_MIN(x, SCR_W - 1), 0, SCR_H, C_PANEL2);
    for (int y = 0; y <= SCR_H; y += CELL)
        ui_hline(SCR_BOT, 0, DM_MIN(y, SCR_H - 1), SCR_W, C_PANEL2);
    plat_snapshot("touch_paint_start");
    wait_release();
    int edges = 0;
    bool have_prev = false;
    int lx = 0, ly = 0;
    int total = DM_GRID_W * DM_GRID_H, last_count = -1;
    uint32_t complete_at = 0;
    for (;;)
    {
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down & K_B)
            return false;
        if (in->down & (K_A | K_START))
            break;
        if (in->touching)
        {
            int x = DM_CLAMP(in->px, 0, SCR_W - 1), y = DM_CLAMP(in->py, 0, SCR_H - 1);
            // fill the gap between frames, but never across a jump (a jump
            // over a dead strip must not paint it)
            int steps = 1;
            if (have_prev && isq(x - lx) + isq(y - ly) < 28 * 28)
                steps = DM_MAX(DM_MAX(abs(x - lx), abs(y - ly)) / 4, 1);
            for (int k = 1; k <= steps; k++)
            {
                int ix = steps > 1 ? lx + (x - lx) * k / steps : x;
                int iy = steps > 1 ? ly + (y - ly) * k / steps : y;
                int cx = ix / CELL, cy = iy / CELL;
                if (!g->hit[cy][cx])
                    paint_cell(cx, cy);
                dm_touch_grid_add(g, ix, iy);
            }
            if (x <= 3)
                edges |= 1;
            if (x >= SCR_W - 4)
                edges |= 2;
            if (y <= 3)
                edges |= 4;
            if (y >= SCR_H - 4)
                edges |= 8;
            lx = x;
            ly = y;
            have_prev = true;
        }
        else
            have_prev = false;
        int c = dm_touch_grid_count(g);
        if (c != last_count)
        {
            char b[48];
            phrase(b, sizeof(b), "%d of %d squares (%d%%)", c, total, c * 100 / total);
            top_status(b, c == total ? C_PASS : C_TEXT);
            last_count = c;
            if (c == total && !complete_at)
                complete_at = plat_frames();
        }
        if (complete_at && plat_frames() - complete_at > 45)
            break;
    }
    A.touch.grid = grid;
    A.touch.have_grid = true;
    A.touch.edge_hits = ((edges >> 0) & 1) + ((edges >> 1) & 1) + ((edges >> 2) & 1) + ((edges >> 3) & 1);
    plat_snapshot("touch_paint");
    wait_release();
    return true;
}

// ---------------------------------------------------------------------------
// pressure (DS mode)

static bool touch_pressure(void)
{
    if (A.hw.dsi_mode)
    {
        msg_box("Pressure", "Pressure readings are only available in DS mode. In DSi mode the touch controller does "
                            "not report them.");
        return false;
    }
    touch_top("Pressure",
              "Press on the box very lightly, then slowly press harder, for about 4 seconds. The bars should "
              "follow your pressure.\n\nB: stop");
    ui_clear(SCR_BOT, C_BG);
    bot_title("Pressure", "DS mode");
    ui_round_rect(SCR_BOT, 64, 40, 128, 80, C_PANEL2);
    ui_text_center(SCR_BOT, &font_small, 128, 76, C_DIM, "press here");
    plat_snapshot("touch_pressure");
    wait_release();
    int n = 0;
    int frames = 0;
    for (;;)
    {
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down & K_B)
            return false;
        if (in->touching)
        {
            if (n < MAXPTS)
                g_pts[n++] = tp_now();
            frames++;
            ui_rect(SCR_BOT, 8, 128, 240, 40, C_BG);
            ui_textf(SCR_BOT, &font_small, 10, 130, C_DIM, "Z1 %4u", in->z1);
            ui_bar(SCR_BOT, 60, 131, 180, 8, in->z1 * 100 / 4095, C_ACC, C_PANEL2);
            ui_textf(SCR_BOT, &font_small, 10, 146, C_DIM, "Z2 %4u", in->z2);
            ui_bar(SCR_BOT, 60, 147, 180, 8, in->z2 * 100 / 4095, C_ACC_L, C_PANEL2);
        }
        if (frames >= 240)
            break;
    }
    dm_touch_pressure_eval(g_pts, n, &A.touch.pres);
    A.touch.have_pressure = true;
    wait_release();
    return true;
}

// ---------------------------------------------------------------------------
// live view (unscored)

static void touch_live(void)
{
    touch_top("Live digitizer view",
              "Raw readings straight from the touch controller. Drag around to look for jumps, dead spots or a "
              "drifting position.\n\nB: back");
    plat_snapshot("touch_live");
    wait_release();
    int trail_x[48], trail_y[48];
    int tn = 0;
    uint32_t samples = 0, f0 = plat_frames();
    for (;;)
    {
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down & K_B)
            break;
        faint_grid();
        if (in->touching)
        {
            samples++;
            trail_x[tn % 48] = in->px;
            trail_y[tn % 48] = in->py;
            tn++;
        }
        int cnt = DM_MIN(tn, 48);
        for (int i = 1; i < cnt; i++)
        {
            int a = (tn - cnt + i - 1) % 48, b = (tn - cnt + i) % 48;
            ui_line(SCR_BOT, trail_x[a], trail_y[a], trail_x[b], trail_y[b], ui_mix(C_ACC_D, C_ACC_L, i * 256 / cnt));
        }
        if (in->touching)
        {
            ui_hline(SCR_BOT, 0, in->py, SCR_W, C_LINE);
            ui_vline(SCR_BOT, in->px, 0, SCR_H, C_LINE);
            crosshair(in->px, in->py, C_ACC);
        }
        ui_rect(SCR_TOP, 0, 136, SCR_W, 56, C_BG);
        if (in->touching)
        {
            ui_textf(SCR_TOP, &font_small, 16, 138, C_TEXT, "Pixel  x %3d   y %3d", in->px, in->py);
            ui_textf(SCR_TOP, &font_small, 16, 150, C_TEXT, "Raw    x %4u  y %4u", in->rawx, in->rawy);
            if (!A.hw.dsi_mode)
                ui_textf(SCR_TOP, &font_small, 16, 162, C_TEXT, "Press  z1 %4u z2 %4u", in->z1, in->z2);
        }
        else
            ui_text(SCR_TOP, &font_small, 16, 138, C_DIM, "Not touching");
        uint32_t frames = plat_frames() - f0;
        ui_textf(SCR_TOP, &font_small, 16, 176, C_DIMMER, "Touched in %lu of %lu frames", (unsigned long)samples,
                 (unsigned long)frames);
    }
    wait_release();
}

// ---------------------------------------------------------------------------
// menu

static void touch_build_report(uint32_t ms)
{
    dm_section *s = sec_begin(SEC_TOUCH);
    dm_touch_report(&A.touch, user_cal(), s);
    sec_end(s);
    s->run_ms = ms;
}

static void touch_run_all(void)
{
    uint64_t t0 = dm_time_us();
    bool ok = touch_accuracy() && touch_jitter() && touch_line(true) && touch_line(false) && touch_paint();
    if (ok && !A.hw.dsi_mode)
        touch_pressure();
    touch_build_report((uint32_t)((dm_time_us() - t0) / 1000));
}

static void rerun_touch(int idx)
{
    (void)idx;
    touch_run_all();
}

void test_touch_menu(void)
{
    static int sel = 0;
    for (;;)
    {
        menu_item items[] = {
            { "Run all touch tests",
              "Accuracy, steady hold, straight lines, full-screen coverage" " and (DS mode) pressure. About two minutes.",
              SEC_TOUCH, false, NULL },
            { "Accuracy (9 targets)",
              "Tap nine targets. Measures how far each reading lands from where you touched, and checks the stored "
              "calibration.",
              -1, false, NULL },
            { "Steady hold (jitter)", "Hold the stylus still for 3 seconds. A noisy digitizer wobbles or drops out.",
              -1, false, NULL },
            { "Straight lines", "Draw along a horizontal and a vertical line. Finds kinks, gaps and dead strips.", -1,
              false, NULL },
            { "Paint the screen", "Cover the whole screen. Squares that never register are dead spots.", -1, false,
              NULL },
            { "Pressure", "Press lightly then harder: checks that the pressure readings respond (DS mode only).", -1,
              A.hw.dsi_mode, "Pressure readings are only available when DS Medic runs in DS mode." },
            { "Live digitizer view", "Shows raw and pixel coordinates and pressure live, with a trail.", -1, false,
              NULL },
            { "View touch results", "The combined touch screen report.", SEC_TOUCH, false, NULL },
        };
        int n = (int)DM_ARRAY_LEN(items);
        int c = menu_pick("Touch Screen", items, n, &sel, NULL);
        if (c < 0)
            return;
        uint64_t t0 = dm_time_us();
        bool show = true, half = false; // half: something was measured before the user stopped
        switch (c)
        {
        case 0:
            touch_run_all();
            break;
        case 1:
            show = touch_accuracy();
            break;
        case 2:
            show = touch_jitter();
            break;
        case 3:
            half = touch_line(true);
            show = half && touch_line(false);
            break;
        case 4:
            show = touch_paint();
            break;
        case 5:
            show = touch_pressure();
            break;
        case 6:
            touch_live();
            show = false;
            break;
        default:
            break;
        }
        if (c >= 1 && c <= 5 && (show || half))
            touch_build_report((uint32_t)((dm_time_us() - t0) / 1000));
        if (show || c == 7)
        {
            if (!A.sec[SEC_TOUCH].ran)
                touch_build_report(0);
            view_section(&A.sec[SEC_TOUCH], rerun_touch);
        }
    }
}
