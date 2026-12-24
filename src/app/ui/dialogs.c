// DS Medic - dialogs: messages, questions, the warning before something
// experimental, and QR codes.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"
#include "qrcodegen.h"

#include <stdio.h>
#include <string.h>

bool qr_screen(const char *title, const char *payload, const char *explain, const char *below)
{
    static uint8_t data[qrcodegen_BUFFER_LEN_FOR_VERSION(QR_MAX_VERSION)], code[sizeof(data)];
    size_t n = strlen(payload);
    if (!n || n > QR_MAX_BYTES)
        return false;
    memcpy(data, payload, n);
    if (!qrcodegen_encodeBinary(data, n, code, qrcodegen_Ecc_LOW, 1, QR_MAX_VERSION, qrcodegen_Mask_AUTO, true))
        return false;
    ui_clear(SCR_TOP, C_WHITE);
    int size = qrcodegen_getSize(code), scale = SCR_H / (size + 6);
    int px = size * scale;
    int x0 = (SCR_W - px) / 2, y0 = (SCR_H - px) / 2;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
            if (qrcodegen_getModule(code, x, y))
                ui_rect(SCR_TOP, x0 + x * scale, y0 + y * scale, scale, scale, C_BLACK);

    ui_clear(SCR_BOT, C_BG);
    bot_title(title, "");
    char lines[13][64];
    int nl = ui_wrap(explain, 40, lines, 12);
    for (int i = 0; i < nl; i++)
        ui_text(SCR_BOT, &font_small, 8, 26 + i * 11, C_TEXT, lines[i]);
    if (below && below[0])
    {
        int bl = ui_wrap(below, 40, lines, 13 - nl > 3 ? 3 : 13 - nl);
        for (int i = 0; i < bl; i++)
            ui_text(SCR_BOT, &font_small, 8, 26 + (nl + 1 + i) * 11, C_DIM, lines[i]);
    }
    bot_footer("B: Back");
    plat_snapshot("qr");
    wait_release();
    for (;;)
    {
        plat_frame();
        const plat_input *in = plat_in();
        if ((in->down & (K_A | K_B | K_TOUCH)) || plat_quit_requested())
            break;
    }
    wait_release();
    return true;
}

// ---------------------------------------------------------------------------
// warnings

int draw_wrapped(int scr, int x, int y, int cols, int max_lines, uint16_t col, const char *text)
{
    char lines[12][64];
    int n = ui_wrap(text, cols, lines, max_lines < 12 ? max_lines : 12);
    for (int i = 0; i < n; i++)
        ui_text(scr, &font_small, x, y + i * 11, col, lines[i]);
    return n;
}

// The answer on a page with two buttons. strong: A counts only while L and R are held.
static bool agreed(bool strong)
{
    wait_release();
    for (;;)
    {
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        bool lr = (in->held & (K_L | K_R)) == (K_L | K_R);
        if ((in->down & K_B) || hit(134, 146, 108, 28) || plat_quit_requested())
        {
            wait_release();
            return false;
        }
        if (!((in->down & K_A) || hit(14, 146, 108, 28)))
            continue;
        if (!strong || ((in->down & K_A) && lr))
        {
            wait_release();
            return true;
        }
        ui_rect(SCR_BOT, 0, SCR_H - 12, SCR_W, 12, C_BG);
        ui_text_center(SCR_BOT, &font_small, SCR_W / 2, SCR_H - 11, C_WARN, "Hold L and R, then press A");
    }
}

bool app_strong_yes(const char *yes, const char *no)
{
    char b[32];
    phrase(b, sizeof(b), "L+R+A: %s", yes);
    bot_button(14, 146, 108, 28, b, false);
    phrase(b, sizeof(b), "B: %s", no);
    bot_button(134, 146, 108, 28, b, true);
    bot_footer("To agree, hold L and R and press A");
    return agreed(true);
}

bool app_warning(bool strong, const char *title, const char *risk, const char *text, const char *go)
{
    top_header();
    ui_round_rect(SCR_TOP, 6, 58, SCR_W - 12, 130, C_PANEL);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 61, strong ? C_FAIL : C_WARN,
                   G_WARN " WARNING: EXPERIMENTAL " G_WARN);
    draw_wrapped(SCR_TOP, 12, 78, 38, 10, C_TEXT, risk);

    ui_clear(SCR_BOT, C_BG);
    bot_title(title, "");
    ui_text(SCR_BOT, &font_bold, 8, 22, strong ? C_FAIL : C_WARN,
            strong ? "DS Medic is NOT responsible" : "Use at your own risk");
    int n = draw_wrapped(SCR_BOT, 8, 37, 40, 2, C_TEXT,
                         strong ? "for damage to your console or your data."
                                : "DS Medic is not responsible for lost data.");
    draw_wrapped(SCR_BOT, 8, 37 + n * 11 + 5, 40, 9 - n, C_TEXT, text);
    plat_snapshot(strong ? "warning strong" : "warning");
    if (strong)
        return app_strong_yes(go, "Cancel");
    char b[32];
    phrase(b, sizeof(b), "A: %s", go);
    bot_button(14, 146, 108, 28, b, true);
    bot_button(134, 146, 108, 28, "B: Cancel", false);
    bot_footer("A: go ahead  B: cancel");
    return agreed(false);
}

// ---------------------------------------------------------------------------
// dialogs

static void draw_text_block(const char *text, int y0, int max_lines)
{
    char lines[14][64];
    int n = ui_wrap(text, 40, lines, max_lines < 14 ? max_lines : 14);
    for (int i = 0; i < n; i++)
        ui_text(SCR_BOT, &font_small, 8, y0 + i * 11, C_TEXT, lines[i]);
}

// Screenshot/test hook named after the dialog, e.g. "ask Display test".
static void snap_named(const char *kind, const char *title)
{
    char n[72];
    snprintf(n, sizeof(n), "%s %s", kind, title);
    plat_snapshot(n);
}

void msg_box(const char *title, const char *text)
{
    ui_clear(SCR_BOT, C_BG);
    bot_title(title, "");
    draw_text_block(text, 26, 11);
    bot_button(88, 150, 80, 24, "A: OK", true);
    bot_footer("A/B: Close");
    snap_named("msg", title);
    wait_release();
    for (;;)
    {
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down)
            app_entropy(in, sizeof(*in));
        if ((in->down & (K_A | K_B)) || hit(88, 150, 80, 24))
            break;
    }
    wait_release();
}

static void result_top(dm_status st, const char *headline)
{
    top_header();
    top_identity(58);
    uint16_t c = ui_status_color(st);
    ui_round_rect(SCR_TOP, 16, 96, SCR_W - 32, 60, C_PANEL);
    char b[64];
    phrase(b, sizeof(b), "%s %s", ui_status_glyph(st), headline);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 112, c, b);
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 132, C_DIM, "Details on the bottom screen");
}

void result_box(dm_status st, const char *headline, const char *text)
{
    result_top(st, headline);
    msg_box(headline, text);
}

bool ask_yes_no(const char *title, const char *text, const char *yes, const char *no)
{
    ui_clear(SCR_BOT, C_BG);
    bot_title(title, "");
    draw_text_block(text, 26, 10);
    char a[32], b[32];
    phrase(a, sizeof(a), "A: %s", yes);
    phrase(b, sizeof(b), "B: %s", no);
    bot_button(14, 146, 108, 28, a, true);
    bot_button(134, 146, 108, 28, b, false);
    bot_footer("A: Yes  B: No");
    snap_named("ask", title);
    wait_release();
    for (;;)
    {
        top_refresh();
        app_wifi_idle();
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down)
            app_entropy(in, sizeof(*in));
        if ((in->down & K_A) || hit(14, 146, 108, 28))
        {
            wait_release();
            return true;
        }
        if ((in->down & K_B) || hit(134, 146, 108, 28))
        {
            wait_release();
            return false;
        }
    }
}

int ask_choice3(const char *title, const char *text, const char *a, const char *y, const char *b)
{
    ui_clear(SCR_BOT, C_BG);
    bot_title(title, "");
    draw_text_block(text, 26, 8);
    char la[40], ly[40], lb[40];
    phrase(la, sizeof(la), "A: %s", a);
    phrase(ly, sizeof(ly), "Y: %s", y);
    phrase(lb, sizeof(lb), "B: %s", b);
    bot_button(14, 116, 228, 20, la, true);
    bot_button(14, 138, 228, 20, ly, false);
    bot_button(14, 160, 228, 18, lb, false);
    snap_named("ask3", title);
    wait_release();
    for (;;)
    {
        top_refresh();
        app_wifi_idle();
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down)
            app_entropy(in, sizeof(*in));
        if ((in->down & K_A) || hit(14, 116, 228, 20))
        {
            wait_release();
            return 0;
        }
        if ((in->down & K_Y) || hit(14, 138, 228, 20))
        {
            wait_release();
            return 1;
        }
        if ((in->down & K_B) || hit(14, 160, 228, 18))
        {
            wait_release();
            return -1;
        }
    }
}
