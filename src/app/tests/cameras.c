// DS Medic - the camera test (DSi mode): live pictures of both cameras.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <string.h>

static const char k_title[] = "Camera Test";

#define NO_PICTURE_US 4000000 // give up on a camera that has sent nothing for this long
#define READY_US 1000000      // "Looks good" counts once the picture has been there for a second

typedef struct
{
    uint64_t start, first, last; // when the test began, and the first and the latest picture came
    int frames;
} arrivals;

static const page_button k_wait[] = { { K_B, "Stop", false } };
static const page_button k_ready[] = { { K_B, "Stop", false }, { K_A, "Looks good / next", true } };

static void screens_draw(int which)
{
    ui_clear(SCR_TOP, C_BLACK);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 90, C_WHITE, "Starting camera...");
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, FOOT_Y - 9);
    ui_round(SCR_BOT, 16, 14, 32, 32, 9, C_ACC);
    ui_icon(SCR_BOT, ICO_CAMERA, UI_BIG, 20, 18, C_ON_ACC);
    ui_text(SCR_BOT, &font_big, 58, 18, C_TEXT, which ? "Outer camera" : "Inner camera");
    ui_text(SCR_BOT, &font_text, 16, 58, C_TEXT, "The live picture is on the top screen.");
    ui_text(SCR_BOT, &font_text, 16, 74, C_TEXT, which ? "Point it at something bright." : "It should show your face.");
    buttons_draw(k_wait, 1);
    plat_snapshot(which ? "camera_outer_start" : "camera_inner_start");
}

// Takes a picture when one has arrived.
static void take_picture(arrivals *a)
{
    uint16_t *fb = ui_fb(SCR_TOP);
    if (!plat_cam_poll(fb))
        return;
    for (int i = 0; i < SCR_W * SCR_H; i++)
        fb[i] |= 0x8000;
    ui_mark(SCR_TOP, 0, SCR_H);
    a->last = dm_time_us();
    if (!a->frames++)
        a->first = a->last;
}

static void count_draw(const arrivals *a)
{
    const uint32_t ms = (uint32_t)((a->last - a->first) / 1000);
    const uint32_t fps10 = a->frames > 1 && ms ? (uint32_t)(a->frames - 1) * 10000u / ms : 0;
    char b[48];
    ui_rect(SCR_BOT, 14, 104, SCR_W - 28, 22, C_PANEL);
    phrase(b, sizeof(b), "%d {1?picture|pictures}, %lu.%lu fps", a->frames, (unsigned long)(fps10 / 10),
           (unsigned long)(fps10 % 10));
    ui_text(SCR_BOT, &font_bold, 16, 106, C_DIM, b);
}

// Shows the live picture until the user goes on. False: B.
static bool watch(arrivals *a)
{
    bool ready = false;
    *a = (arrivals){ .start = dm_time_us() };
    for (int f = 0;; f++)
    {
        take_picture(a);
        plat_frame();
        const uint32_t key = buttons_input(k_ready, ready ? 2 : 0);
        if (key == K_B || (plat_in()->down & K_B) || (!ready && buttons_input(k_wait, 1)) || plat_quit_requested())
            return false;
        if (key == K_A || (!a->frames && dm_time_us() - a->start > NO_PICTURE_US))
            return true;
        if (!ready && a->frames && dm_time_us() - a->first >= READY_US)
        {
            ready = true;
            buttons_draw(k_ready, 2);
        }
        if (f % 60 == 59)
            count_draw(a);
    }
}

// Tests one camera. False: the user stopped, and there is no result (r->tested is false).
static bool camera_run(int which, dm_cam_result *r)
{
    arrivals a;
    *r = (dm_cam_result){ .tested = true, .user_ok = -1, .present = plat_cam_select(which) };
    if (!r->present)
        return true;
    screens_draw(which);
    if (!watch(&a))
    {
        r->tested = false;
        return false;
    }
    r->frames = a.frames > 1 ? a.frames - 1 : a.frames;
    r->ms = (uint32_t)((a.last - a.first) / 1000);
    if (a.frames)
        dm_cam_frame_stats(ui_fb(SCR_TOP), SCR_W, SCR_H, r);
    plat_snapshot(which ? "camera_outer" : "camera_inner");
    if (a.frames)
    {
        char q[96];
        phrase(q, sizeof(q), "Did the %s show a clear, live picture with normal colours?",
               which ? "outer camera" : "inner camera");
        r->user_ok = ask_yes_no(which ? "Outer camera" : "Inner camera", q, "Yes", "No");
    }
    return true;
}

bool test_cameras(bool deep)
{
    (void)deep;
    if (!app_dsi())
        return false;
    dm_cam_result inner = { 0 }, outer = { 0 };
    dm_section *s = sec_begin(SEC_CAMERA);
    work_begin(k_title, "Powering on the cameras...");
    const bool on = plat_cam_init();
    work_end();
    if (!on)
    {
        sec_fail(s, "The camera hardware did not start");
        sec_note(s, "When neither camera answers, their connector or the cable to them may be broken.");
        sec_end(s);
        return true;
    }
    const bool done = camera_run(0, &inner) && camera_run(1, &outer);
    plat_cam_stop();
    wait_release();
    dm_cam_report(&inner, &outer, s);
    if (!done)
        sec_stopped(s, "Camera test stopped early");
    sec_end(s);
    return true;
}
