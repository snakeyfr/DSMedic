// DS Medic - pictures that fill both screens, and the screen that goes through
// them (test_pictures.h).
// SPDX-License-Identifier: MIT
#include "test_pictures.h"
#include "lang.h"

#define LABEL_FRAMES 180 // then the label goes, so that the whole screen can be looked at

void picture_red(int scr)
{
    ui_clear(scr, RGB15C(255, 0, 0));
}

void picture_green(int scr)
{
    ui_clear(scr, RGB15C(0, 255, 0));
}

void picture_blue(int scr)
{
    ui_clear(scr, RGB15C(0, 0, 255));
}

void picture_white(int scr)
{
    ui_clear(scr, C_WHITE);
}

void picture_black(int scr)
{
    ui_clear(scr, C_BLACK);
}

void picture_gray(int scr)
{
    ui_clear(scr, gray15(16));
}

void picture_bars(int scr)
{
    static const uint16_t k_bars[8] = {
        RGB15C(255, 255, 255), RGB15C(255, 255, 0), RGB15C(0, 255, 255), RGB15C(0, 255, 0),
        RGB15C(255, 0, 255),   RGB15C(255, 0, 0),   RGB15C(0, 0, 255),   RGB15C(0, 0, 0),
    };
    for (int i = 0; i < 8; i++)
        ui_rect(scr, i * 32, 0, 32, SCR_H, k_bars[i]);
}

void picture_ramps(int scr)
{
    for (int x = 0; x < SCR_W; x++)
    {
        const int v = x * 32 / SCR_W;
        ui_vline(scr, x, 0, 48, gray15(v));
        ui_vline(scr, x, 48, 48, (uint16_t)(v | 0x8000));
        ui_vline(scr, x, 96, 48, (uint16_t)(v << 5 | 0x8000));
        ui_vline(scr, x, 144, 48, (uint16_t)(v << 10 | 0x8000));
    }
}

void picture_checkerboard(int scr)
{
    uint16_t *fb = ui_fb(scr);
    ui_clear(scr, C_BLACK);
    for (int y = 0; y < SCR_H; y++)
        for (int x = (y & 1) ^ 1; x < SCR_W; x += 2)
            fb[y * SCR_W + x] = C_WHITE;
}

void picture_edges(int scr)
{
    ui_clear(scr, C_BLACK);
    ui_frame(scr, 0, 0, SCR_W, SCR_H, C_WHITE);
    ui_frame(scr, 2, 2, SCR_W - 4, SCR_H - 4, RGB15C(255, 0, 0));
    for (int x = 16; x < SCR_W; x += 16)
        ui_vline(scr, x, 4, SCR_H - 8, gray15(8));
    for (int y = 16; y < SCR_H; y += 16)
        ui_hline(scr, 4, y, SCR_W - 8, gray15(8));
    ui_line(scr, 0, 0, SCR_W - 1, SCR_H - 1, C_ACC);
    ui_line(scr, SCR_W - 1, 0, 0, SCR_H - 1, C_ACC);
}

// ---------------------------------------------------------------------------

static void label_draw(const test_picture *p, int i, int n)
{
    char b[48], look[3][UI_LINE];
    const int lines = ui_wrap(&font_text, p->look, 220, look, 3);
    const int y = 156 - lines * font_text.step;
    ui_card(SCR_BOT, 8, y, SCR_W - 16, 184 - y);
    phrase(b, sizeof(b), "%d/%d  %s", i + 1, n, p->name);
    ui_text_fit(SCR_BOT, &font_bold, 18, y + 5, 220, C_ACC_L, b);
    for (int k = 0; k < lines; k++)
        ui_text_raw(SCR_BOT, &font_text, 18, y + 22 + k * font_text.step, C_TEXT, look[k]);
}

bool pictures_show(const test_picture *list, int n)
{
    int i = 0;
    bool label = true, fresh = true;
    uint32_t since = 0;
    wait_release();
    for (;;)
    {
        const test_picture *p = &list[i];
        if (fresh)
        {
            p->draw(SCR_TOP);
            p->draw(SCR_BOT);
            if (label)
                label_draw(p, i, n);
            plat_snapshot(p->name);
            since = plat_frames();
            fresh = false;
        }
        if (p->move && !label)
            p->move((int)(plat_frames() - since));
        plat_frame();
        const uint32_t down = plat_in()->down;
        if ((down & K_B) || plat_quit_requested())
            break;
        if (down & (K_A | K_RIGHT | K_TOUCH))
        {
            if (++i == n)
                break;
            label = fresh = true;
        }
        else if ((down & K_LEFT) && i > 0)
        {
            i--;
            label = fresh = true;
        }
        else if ((down & K_Y) || (label && plat_frames() - since > LABEL_FRAMES))
        {
            label = !label;
            fresh = true;
        }
    }
    wait_release();
    return i == n;
}
