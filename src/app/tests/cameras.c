// DS Medic - the camera test (DSi mode): live pictures of both cameras.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

#include <string.h>

// Shows one camera until A is pressed. Returns false when the user stopped with
// B: then there is no result (r->tested is false).
static bool camera_preview(int which, dm_cam_result *r)
{
    memset(r, 0, sizeof(*r));
    r->tested = true;
    r->user_ok = -1;
    r->present = plat_cam_select(which);
    if (!r->present)
        return true;
    const char *name = which ? "Outer camera" : "Inner camera";
    ui_clear(SCR_BOT, C_BG);
    bot_title("Camera Test", name);
    ui_text(SCR_BOT, &font_small, 8, 30, C_TEXT, "The live picture is on the top screen.");
    ui_text(SCR_BOT, &font_small, 8, 42, C_TEXT, which ? "Point it at something bright."
                                                       : "It should show your face.");
    bot_button(60, 120, 136, 30, "A: Looks good / next", false);
    bot_footer("A: continue  B: stop");
    ui_clear(SCR_TOP, C_BLACK);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 90, C_ACC_L, "Starting camera...");
    plat_snapshot(which ? "camera_outer_start" : "camera_inner_start");
    uint16_t *fb = ui_fb(SCR_TOP);
    uint64_t t0 = dm_time_us();
    uint64_t first = 0, last = 0;
    int frames = 0;
    bool ready = false; // A counts once the picture has been there for a second
    for (int f = 0;; f++)
    {
        if (plat_cam_poll(fb))
        {
            for (int i = 0; i < SCR_W * SCR_H; i++)
                fb[i] |= 0x8000;
            ui_mark(SCR_TOP);
            if (!first)
                first = dm_time_us();
            last = dm_time_us();
            frames++;
        }
        plat_frame();
        const plat_input *in = plat_in();
        if (ready && ((in->down & K_A) || hit(60, 120, 136, 30)))
            break;
        if (in->down & K_B)
        {
            r->tested = false;
            return false;
        }
        if (!ready && frames > 0 && dm_time_us() - first >= 1000000)
        {
            ready = true;
            bot_button(60, 120, 136, 30, "A: Looks good / next", true);
        }
        // no picture after 4 s: give up on this camera
        if (frames == 0 && dm_time_us() - t0 > 4000000)
            break;
        // update stats display every second
        if (f % 60 == 59)
        {
            ui_rect(SCR_BOT, 8, 60, 240, 40, C_BG);
            uint32_t ms = (uint32_t)((last - first) / 1000);
            uint32_t fps10 = frames > 1 && ms ? (uint32_t)(frames - 1) * 10000u / ms : 0;
            char b[48];
            phrase(b, sizeof(b), "%d {1?picture|pictures}, %lu.%lu fps", frames, (unsigned long)(fps10 / 10),
                   (unsigned long)(fps10 % 10));
            ui_text(SCR_BOT, &font_small, 8, 64, C_DIM, b);
        }
    }
    r->frames = frames > 1 ? frames - 1 : frames;
    r->ms = (uint32_t)((last - first) / 1000);
    if (frames > 0)
        dm_cam_frame_stats(fb, SCR_W, SCR_H, r);
    plat_snapshot(which ? "camera_outer" : "camera_inner");
    if (frames > 0)
    {
        char q[96];
        phrase(q, sizeof(q), "Did the %s show a clear, live picture with normal colours?", which ? "outer camera" : "inner camera");
        r->user_ok = ask_yes_no(name, q, "Yes", "No") ? 1 : 0;
    }
    return true;
}

static void cameras_run(void)
{
    dm_section *s = sec_begin(SEC_CAMERA);
    if (!app_dsi())
    {
        sec_skip(s, "Cameras need DSi mode");
        sec_unscored(s);
        sec_end(s);
        return;
    }
    dm_cam_result in, out;
    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));
    work_begin("Cameras", "Powering on the cameras...");
    bool ok = plat_cam_init();
    work_end();
    if (!ok)
    {
        sec_fail(s, 50, "The camera hardware did not start");
        sec_note(s, "Both cameras share one connection; a damaged ribbon cable stops them both.");
        sec_end(s);
        return;
    }
    bool finished = camera_preview(0, &in) && camera_preview(1, &out);
    plat_cam_stop();
    wait_release();
    dm_cam_report(&in, &out, s);
    if (!finished)
        sec_stopped(s, "Camera test stopped early");
    sec_end(s);
}

static void rerun_cameras(int idx)
{
    (void)idx;
    cameras_run();
}

void test_cameras(void)
{
    cameras_run();
    view_section(&A.sec[SEC_CAMERA], rerun_cameras);
}
