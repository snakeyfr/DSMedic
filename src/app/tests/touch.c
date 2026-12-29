// DS Medic - the touch screen tests: accuracy, steadiness, the whole screen,
// and a live view of the readings. What they mean is in src/core/tests/touch.c.
// SPDX-License-Identifier: MIT
#include "lang.h"
#include "test_parts.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char k_title[] = "Touch Screen";

#define POINTS_MAX 600
static dm_tpoint g_pts[POINTS_MAX];

static dm_tpoint point_now(void)
{
    const plat_input *in = plat_in();
    return (dm_tpoint){ in->px, in->py };
}

static dm_tpoint average(const dm_tpoint *p, int n)
{
    int x = 0, y = 0;
    for (int i = 0; i < n; i++)
    {
        x += p[i].x;
        y += p[i].y;
    }
    return (dm_tpoint){ (int16_t)(x / n), (int16_t)(y / n) };
}

static int far(int dx, int dy) // the distance, squared
{
    return dx * dx + dy * dy;
}

// ---------------------------------------------------------------------------
// what is on the screens

// The top screen: which test this is and what to do.
static void touch_top(ui_icon_id icon, const char *name, const char *text)
{
    top_page(k_title);
    ui_card(SCR_TOP, 8, 26, SCR_W - 16, 116);
    ui_round(SCR_TOP, 18, 35, 32, 32, 9, C_ACC);
    ui_icon(SCR_TOP, icon, UI_BIG, 22, 39, C_ON_ACC);
    ui_text_fit(SCR_TOP, &font_big, 60, 39, SCR_W - 78, C_TEXT, name);
    ui_text_box(SCR_TOP, 18, 74, SCR_W - 36, 66, C_TEXT, text);
}

// The line below it changes while the test runs. A long one is set smaller, on two lines.
static void status(const char *text, uint16_t c)
{
    ui_page_part(SCR_TOP, 146, SCR_H - 146);
    ui_card(SCR_TOP, 8, 148, SCR_W - 16, 36);
    if (ui_width(&font_bold, text) <= SCR_W - 28)
        ui_text_inside(SCR_TOP, &font_bold, 12, 148, SCR_W - 24, 35, c, text);
    else
        ui_para_center(SCR_TOP, &font_small, SCR_W / 2, 154, SCR_W - 28, 2, c, text);
}

static void crosshair(int x, int y, uint16_t c)
{
    ui_circle(SCR_BOT, x, y, 9, c);
    ui_disc(SCR_BOT, x, y, 2, c);
    ui_hline(SCR_BOT, x - 14, y, 10, c);
    ui_hline(SCR_BOT, x + 5, y, 10, c);
    ui_vline(SCR_BOT, x, y - 14, 10, c);
    ui_vline(SCR_BOT, x, y + 5, 10, c);
}

static void grid(int step, uint16_t c)
{
    ui_clear(SCR_BOT, C_BG);
    for (int x = step; x < SCR_W; x += step)
        ui_vline(SCR_BOT, x, 0, SCR_H, c);
    for (int y = step; y < SCR_H; y += step)
        ui_hline(SCR_BOT, 0, y, SCR_W, c);
}

static void faint_grid(void)
{
    grid(32, ui_mix(C_BG, C_LINE, 130));
}

static void wait_stylus_up(void)
{
    for (int i = 0; i < 600 && plat_in()->touching; i++)
        plat_frame();
}

// ---------------------------------------------------------------------------
// accuracy: nine targets

#define HOLD 30   // readings of each target
#define SETTLE 6  // the first ones are left out: the stylus is still landing
#define MISSED 40 // pixels. Further away the user meant something else

static void target_draw(const dm_touch_targets *t, int i)
{
    char b[48];
    faint_grid();
    for (int k = 0; k < i; k++)
        ui_disc(SCR_BOT, t->tx[k], t->ty[k], 4, C_PASS);
    crosshair(t->tx[i], t->ty[i], C_ACC);
    phrase(b, sizeof(b), "Target %d of %d", i + 1, t->n);
    status(b, C_TEXT);
    plat_snapshot("touch_accuracy");
}

// Reads the stylus until it was held for long enough. False: B.
static bool read_hold(void)
{
    int n = 0, landing = 0;
    while (n < HOLD)
    {
        plat_frame();
        if ((plat_in()->down & K_B) || plat_quit_requested())
            return false;
        if (!plat_in()->touching)
            n = landing = 0;
        else if (landing < SETTLE)
            landing++;
        else
        {
            g_pts[n++] = point_now();
            ui_pixel(SCR_BOT, plat_in()->px, plat_in()->py, C_ACC_L);
        }
    }
    return true;
}

static bool target_measure(dm_touch_targets *t, int i)
{
    for (int tries = 1;; tries++)
    {
        target_draw(t, i);
        if (!read_hold())
            return false;
        const dm_tpoint at = average(g_pts, HOLD);
        if (far(at.x - t->tx[i], at.y - t->ty[i]) <= MISSED * MISSED || tries == 3)
            break;
        crosshair(t->tx[i], t->ty[i], C_WARN);
        status("That was far from the target. Try again.", C_WARN);
        wait_stylus_up();
        for (int f = 0; f < 40; f++)
            plat_frame();
    }
    dm_touch_targets_set(t, i, g_pts, HOLD);
    crosshair(t->tx[i], t->ty[i], C_PASS);
    wait_stylus_up();
    return true;
}

// The targets, and where the touches landed.
static void accuracy_result(const dm_touch_targets *t, const dm_touch_acc *a)
{
    char b[64];
    faint_grid();
    for (int i = 0; i < t->n; i++)
    {
        const int x = (int)(t->mx[i] / 16), y = (int)(t->my[i] / 16);
        ui_circle(SCR_BOT, t->tx[i], t->ty[i], 9, C_DIMMER);
        ui_line(SCR_BOT, t->tx[i], t->ty[i], x, y, C_WARN);
        ui_disc(SCR_BOT, x, y, 2, C_ACC);
    }
    touch_top(ICO_TARGET, "Accuracy", "Dots: where the touches landed. Lines show the error from each target.");
    phrase(b, sizeof(b), "Average error %d.%d px, largest %d.%d px", a->mean_err10 / 10, a->mean_err10 % 10,
           a->max_err10 / 10, a->max_err10 % 10);
    status(b, a->max_err10 <= DM_TOUCH_OFF_PX * 10 ? C_PASS : C_WARN);
    plat_snapshot("touch_accuracy_result");
    look_at_it();
}

static bool accuracy(void)
{
    dm_touch_targets t;
    dm_touch_targets_init(&t);
    touch_top(ICO_TARGET, "Accuracy",
              "Touch the centre of each target with the stylus and hold still until it turns green.\n\nB: stop");
    wait_release();
    for (int i = 0; i < t.n; i++)
        if (!target_measure(&t, i))
            return false;
    dm_touch_accuracy(&t, &A.touch.acc);
    A.touch.have_acc = true;
    accuracy_result(&t, &A.touch.acc);
    return true;
}

// ---------------------------------------------------------------------------
// a steady hold

#define HOLD_FRAMES 180

// Three seconds of readings. Returns how many there are, -1: B. *lost: frames without a touch.
static int read_steady(int *lost)
{
    int n = 0;
    *lost = 0;
    for (int f = 0; f < HOLD_FRAMES; f++)
    {
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down & K_B)
            return -1;
        if (in->touching && n < POINTS_MAX)
        {
            g_pts[n++] = point_now();
            ui_pixel(SCR_BOT, in->px, in->py, C_ACC_L);
        }
        else
            ++*lost;
        if (f % 60 == 0)
        {
            char b[40];
            phrase(b, sizeof(b), "Hold still... %d", 3 - f / 60);
            status(b, C_TEXT);
        }
    }
    return n;
}

// All readings around their middle, eight times as large.
static void steady_result(int n, const dm_touch_jitter *j)
{
    enum { X = 64, Y = 26, SIZE = 128, ZOOM = 8 };
    const dm_tpoint mid = average(g_pts, n);
    char b[64];
    bot_page();
    ui_card(SCR_BOT, X, Y, SIZE, SIZE);
    ui_hline(SCR_BOT, X + 4, Y + SIZE / 2, SIZE - 8, C_LINE);
    ui_vline(SCR_BOT, X + SIZE / 2, Y + 4, SIZE - 8, C_LINE);
    ui_clip(X + 2, Y + 2, SIZE - 4, SIZE - 4);
    for (int i = 0; i < n; i++)
        ui_disc(SCR_BOT, X + SIZE / 2 + (g_pts[i].x - mid.x) * ZOOM, Y + SIZE / 2 + (g_pts[i].y - mid.y) * ZOOM, 2,
                C_ACC);
    ui_clip_off();
    ui_text_center(SCR_BOT, &font_small, SCR_W / 2, Y + SIZE + 6, C_DIM, "Spread of the readings, magnified 8x");
    touch_top(ICO_HOLD, "Steady hold", "Each dot is one reading. The closer together they are, the better.");
    phrase(b, sizeof(b), "Spread %d x %d px, touch lost %d {3?time|times}", j->range_x, j->range_y, j->dropouts);
    status(b, C_TEXT);
    plat_snapshot("touch_jitter_result");
    look_at_it();
}

static bool steady_hold(void)
{
    int lost;
    touch_top(ICO_HOLD, "Steady hold", "Press the stylus on the dot and keep it still for 3 seconds.\n\nB: stop");
    faint_grid();
    crosshair(SCR_W / 2, SCR_H / 2, C_ACC);
    status("Waiting for the stylus...", C_DIM);
    plat_snapshot("touch_jitter");
    wait_release();
    do
    {
        plat_frame();
        if ((plat_in()->down & K_B) || plat_quit_requested())
            return false;
    } while (!plat_in()->touching);
    for (int f = 0; f < 10; f++)
        plat_frame(); // it is still landing
    const int n = read_steady(&lost);
    if (n >= 0 && n < 30)
        msg_box("Steady hold", "The stylus was lifted too early. Run the test again and keep it pressed.");
    if (n < 30)
        return false;
    dm_touch_jitter_eval(g_pts, n, lost, &A.touch.jit);
    A.touch.have_jitter = true;
    steady_result(n, &A.touch.jit);
    return true;
}

// ---------------------------------------------------------------------------
// the whole screen

#define CELL 16

static void cell_fill(dm_touch_grid *g, int x, int y)
{
    const int cx = x / CELL, cy = y / CELL;
    if (!g->hit[cy][cx])
        ui_rect(SCR_BOT, cx * CELL + 1, cy * CELL + 1, CELL - 1, CELL - 1, C_ACC);
    dm_touch_grid_add(g, x, y);
}

// Fills the way from one reading to the next, but not a jump: the squares under it did not answer.
static void stroke(dm_touch_grid *g, const dm_tpoint *from, dm_tpoint to)
{
    int steps = 1;
    if (from && far(to.x - from->x, to.y - from->y) < 28 * 28)
        steps = DM_MAX(DM_MAX(abs(to.x - from->x), abs(to.y - from->y)) / 4, 1);
    for (int k = 1; k < steps; k++)
        cell_fill(g, from->x + (to.x - from->x) * k / steps, from->y + (to.y - from->y) * k / steps);
    cell_fill(g, to.x, to.y);
}

static bool paint(void)
{
    enum { ALL = DM_GRID_W * DM_GRID_H };
    dm_touch_grid g = { 0 }; // kept once finished: stopping with B leaves an earlier result alone
    dm_tpoint last = { 0, 0 };
    bool drawing = false;
    int shown = -1;
    uint32_t full_at = 0;
    touch_top(ICO_DRAW, "Paint the screen",
              "Scribble over the whole bottom screen until every square is filled.\n\nA: finish   B: stop");
    grid(CELL, C_PANEL2);
    plat_snapshot("touch_paint_start");
    wait_release();
    for (;;)
    {
        plat_frame();
        const plat_input *in = plat_in();
        if ((in->down & K_B) || plat_quit_requested())
            return false;
        if ((in->down & (K_A | K_START)) || (full_at && plat_frames() - full_at > 45))
            break;
        if (in->touching)
        {
            const dm_tpoint p = { (int16_t)DM_CLAMP(in->px, 0, SCR_W - 1), (int16_t)DM_CLAMP(in->py, 0, SCR_H - 1) };
            stroke(&g, drawing ? &last : NULL, p);
            last = p;
        }
        drawing = in->touching;
        const int n = dm_touch_grid_count(&g);
        if (n == shown)
            continue;
        char b[48];
        phrase(b, sizeof(b), "%d of %d squares (%d%%)", n, ALL, n * 100 / ALL);
        status(b, n == ALL ? C_PASS : C_TEXT);
        shown = n;
        if (n == ALL && !full_at)
            full_at = plat_frames();
    }
    A.touch.grid = g;
    A.touch.have_grid = true;
    plat_snapshot("touch_paint");
    wait_release();
    return true;
}

// ---------------------------------------------------------------------------
// live view

#define TRAIL 48

static void live_top(uint32_t touched, uint32_t frames)
{
    const plat_input *in = plat_in();
    char b[48];
    ui_rect(SCR_TOP, 14, 74, SCR_W - 28, 100, C_PANEL);
    if (!in->touching)
        ui_text(SCR_TOP, &font_text, 18, 78, C_DIM, "Not touching");
    else
    {
        snprintf(b, sizeof(b), "x %3d   y %3d", in->px, in->py);
        int y = value_row(SCR_TOP, 18, 78, SCR_W - 36, "Pixel", b);
        snprintf(b, sizeof(b), "x %4u   y %4u", in->rawx, in->rawy);
        y = value_row(SCR_TOP, 18, y, SCR_W - 36, "As the chip reads it", b);
        snprintf(b, sizeof(b), "%4u   %4u", in->z1, in->z2);
        if (!A.hw.dsi_mode)
            value_row(SCR_TOP, 18, y, SCR_W - 36, "Pressure (z1, z2)", b);
    }
    phrase(b, sizeof(b), "Touched in %lu of %lu frames", (unsigned long)touched, (unsigned long)frames);
    ui_text(SCR_TOP, &font_small, 18, 158, C_DIMMER, b);
}

static void live_bottom(const dm_tpoint *trail, int n)
{
    const plat_input *in = plat_in();
    const int count = DM_MIN(n, TRAIL);
    faint_grid();
    for (int i = 1; i < count; i++)
    {
        const dm_tpoint *a = &trail[(n - count + i - 1) % TRAIL], *b = &trail[(n - count + i) % TRAIL];
        ui_line(SCR_BOT, a->x, a->y, b->x, b->y, ui_mix(C_BG, C_ACC, i * 256 / count));
    }
    if (!in->touching)
        return;
    ui_hline(SCR_BOT, 0, in->py, SCR_W, C_DIMMER);
    ui_vline(SCR_BOT, in->px, 0, SCR_H, C_DIMMER);
    crosshair(in->px, in->py, C_ACC);
}

void touch_live(void)
{
    dm_tpoint trail[TRAIL];
    int n = 0;
    uint32_t touched = 0, start = plat_frames();
    top_page(k_title);
    ui_card(SCR_TOP, 8, 26, SCR_W - 16, 156);
    ui_text(SCR_TOP, &font_big, 18, 31, C_TEXT, "Live view");
    ui_text(SCR_TOP, &font_small, 18, 56, C_DIM, "Drag the stylus around. B: back");
    plat_snapshot("touch_live");
    wait_release();
    for (;;)
    {
        plat_frame();
        if ((plat_in()->down & K_B) || plat_quit_requested())
            break;
        if (plat_in()->touching)
        {
            touched++;
            trail[n++ % TRAIL] = point_now();
        }
        live_bottom(trail, n);
        live_top(touched, plat_frames() - start);
    }
    wait_release();
}

// ---------------------------------------------------------------------------
// the result, and what the menu opens

static void touch_result(uint64_t since)
{
    dm_section *s = sec_begin(SEC_TOUCH);
    dm_touch_report(&A.touch, A.fw_read_ok ? &A.fwi.us : NULL, s);
    sec_end(s);
    s->run_ms = (uint32_t)((dm_time_us() - since) / 1000);
}

bool test_touch(bool deep)
{
    const uint64_t t0 = dm_time_us();
    (void)deep;
    const bool some = accuracy();
    const bool all = some && steady_hold() && paint();
    if (some)
        touch_result(t0);
    return all;
}

// One test alone. The page after it has the latest result of each.
static void one_test(bool (*test)(void))
{
    const uint64_t t0 = dm_time_us();
    if (!test())
        return;
    touch_result(t0);
    view_check(SEC_TOUCH);
}

void touch_accuracy(void)
{
    one_test(accuracy);
}

void touch_steady(void)
{
    one_test(steady_hold);
}

void touch_paint(void)
{
    one_test(paint);
}
