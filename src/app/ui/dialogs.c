// DS Medic - dialogs: messages, questions, the warning before something
// experimental, and QR codes.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"
#include "qrcodegen.h"

#include <stdio.h>
#include <string.h>

// A name for the tests, e.g. "ask Display test".
static void snap_named(const char *kind, const char *title)
{
    char n[72];
    snprintf(n, sizeof(n), "%s %s", kind, title);
    plat_snapshot(n);
}

// The card that every dialog is, with its title and text. h: how high it is.
static void dialog_draw(const char *title, const char *text, int h)
{
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, h);
    ui_text_fit(SCR_BOT, &font_bold, 14, 10, SCR_W - 28, C_ACC_L, title);
    ui_hline(SCR_BOT, 14, 26, SCR_W - 28, C_LINE);
    longtext_draw(31, h - 30, text);
}

// Waits for one of the buttons. The Wi-Fi may be on meanwhile (wifi.c).
static uint32_t wait_button(const page_button *b, int n)
{
    wait_release();
    for (;;)
    {
        top_refresh();
        app_wifi_idle();
        plat_frame();
        longtext_input();
        const plat_input *in = plat_in();
        if (in->down)
            app_entropy(in, sizeof(*in));
        const uint32_t key = buttons_input(b, n);
        if (key)
        {
            wait_release();
            return key;
        }
        if (plat_quit_requested())
            return K_B;
    }
}

#define TEXT_H (FOOT_Y - 9)

void msg_box(const char *title, const char *text)
{
    static const page_button k_ok[] = { { K_A, "OK", true } };
    dialog_draw(title, text, TEXT_H);
    buttons_draw(k_ok, 1);
    snap_named("msg", title);
    wait_release();
    for (;;)
    {
        top_refresh();
        plat_frame();
        longtext_input();
        const plat_input *in = plat_in();
        if (in->down)
            app_entropy(in, sizeof(*in));
        if (buttons_input(k_ok, 1) || (in->down & K_B))
            break;
    }
    wait_release();
}

void result_box(dm_status st, const char *headline, const char *text)
{
    const uint16_t c = ui_status_color(st);
    top_page(NULL);
    ui_card(SCR_TOP, 20, 50, SCR_W - 40, 92);
    ui_disc(SCR_TOP, SCR_W / 2, 80, 20, ui_mix(C_PANEL, c, ui_is_light() ? 40 : 70));
    ui_icon(SCR_TOP, ui_status_icon(st), UI_BIG, SCR_W / 2 - 12, 68, c);
    ui_para_center(SCR_TOP, &font_bold, SCR_W / 2, 108, SCR_W - 60, 2, C_TEXT, headline);
    msg_box(headline, text);
}

uint32_t ask_buttons(const char *title, const char *text, const page_button *b, int n)
{
    dialog_draw(title, text, TEXT_H);
    buttons_draw(b, n);
    snap_named("ask", title);
    return wait_button(b, n);
}

bool ask_yes_no(const char *title, const char *text, const char *yes, const char *no)
{
    const page_button b[] = { { K_B, no, false }, { K_A, yes, true } };
    return ask_buttons(title, text, b, 2) == K_A;
}

int ask_choice3(const char *title, const char *text, const char *a, const char *y, const char *b)
{
    enum { AY = 114, YY = 139, H = 22 };
    const page_button back[] = { { K_B, b, false } };
    dialog_draw(title, text, AY - 11);
    button_draw(5, AY, SCR_W - 10, H, "A", a, true);
    button_draw(5, YY, SCR_W - 10, H, "Y", y, false);
    buttons_draw(back, 1);
    snap_named("ask3", title);
    int answer = 2;
    wait_release();
    while (answer == 2)
    {
        top_refresh();
        app_wifi_idle();
        plat_frame();
        longtext_input();
        const plat_input *in = plat_in();
        if (in->down)
            app_entropy(in, sizeof(*in));
        if ((in->down & K_A) || hit(5, AY, SCR_W - 10, H))
            answer = 0;
        else if ((in->down & K_Y) || hit(5, YY, SCR_W - 10, H))
            answer = 1;
        else if (buttons_input(back, 1) || plat_quit_requested())
            answer = -1;
    }
    wait_release();
    return answer;
}

// ---------------------------------------------------------------------------
// warnings

// Two buttons where a press of A alone is not enough.
static bool strong_agreed(const page_button *b)
{
    wait_release();
    for (;;)
    {
        top_refresh();
        plat_frame();
        longtext_input();
        const plat_input *in = plat_in();
        const uint32_t key = buttons_input(b, 2);
        if (key == K_B || plat_quit_requested())
        {
            wait_release();
            return false;
        }
        const bool lr = (in->held & (K_L | K_R)) == (K_L | K_R);
        if ((in->down & K_A) && lr)
        {
            wait_release();
            return true;
        }
        if (key || (in->down & K_A))
        {
            ui_round(SCR_BOT, 20, FOOT_Y - 24, SCR_W - 40, 20, 10, C_WARN);
            ui_text_inside(SCR_BOT, &font_bold, 20, FOOT_Y - 24, SCR_W - 40, 20, C_PANEL,
                           "Hold L and R, then press A");
        }
    }
}

bool app_strong_yes(const char *yes, const char *no)
{
    const page_button b[] = { { K_B, no, true }, { K_L | K_R | K_A, yes, false } };
    buttons_draw(b, 2);
    return strong_agreed(b);
}

static void warning_top(bool strong, const char *title, const char *risk)
{
    const uint16_t c = strong ? C_FAIL : C_WARN;
    top_page(title);
    ui_card(SCR_TOP, 8, 26, SCR_W - 16, 158);
    ui_round(SCR_TOP, 8, 26, SCR_W - 16, 26, 7, c);
    ui_rect(SCR_TOP, 8, 42, SCR_W - 16, 10, c);
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 32, C_PANEL, G_WARN " WARNING: EXPERIMENTAL " G_WARN);
    ui_text_box(SCR_TOP, 18, 58, SCR_W - 36, 122, C_TEXT, risk);
}

bool app_warning(bool strong, const char *title, const char *risk, const char *text, const char *go)
{
    warning_top(strong, title, risk);
    bot_page();
    ui_card(SCR_BOT, 5, 5, SCR_W - 10, TEXT_H);
    ui_text_fit(SCR_BOT, &font_bold, 14, 10, SCR_W - 28, strong ? C_FAIL : C_WARN,
                strong ? "DS Medic is NOT responsible" : "Use at your own risk");
    const int y = ui_para(SCR_BOT, &font_small, 14, 25, SCR_W - 28, 2, C_DIM,
                          strong ? "for damage to your console or your data."
                                 : "DS Medic is not responsible for lost data.");
    ui_hline(SCR_BOT, 14, y + 2, SCR_W - 28, C_LINE);
    longtext_draw(y + 7, TEXT_H - y - 6, text);
    plat_snapshot(strong ? "warning strong" : "warning");
    if (strong)
        return app_strong_yes(go, "Cancel");
    const page_button b[] = { { K_B, "Cancel", false }, { K_A, go, true } };
    buttons_draw(b, 2);
    return wait_button(b, 2) == K_A;
}

// ---------------------------------------------------------------------------
// QR codes

bool qr_screen(const char *title, const char *payload, const char *explain, const char *below)
{
    static const page_button k_back[] = { BACK_BUTTON };
    static uint8_t data[qrcodegen_BUFFER_LEN_FOR_VERSION(QR_MAX_VERSION)], code[sizeof(data)];
    const size_t n = strlen(payload);
    if (!n || n > QR_MAX_BYTES)
        return false;
    memcpy(data, payload, n);
    if (!qrcodegen_encodeBinary(data, n, code, qrcodegen_Ecc_LOW, 1, QR_MAX_VERSION, qrcodegen_Mask_AUTO, true))
        return false;
    // black on white in every look, with nothing else on the screen: phones read it best that way
    ui_clear(SCR_TOP, C_WHITE);
    const int size = qrcodegen_getSize(code), scale = SCR_H / (size + 6);
    const int x0 = (SCR_W - size * scale) / 2, y0 = (SCR_H - size * scale) / 2;
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++)
            if (qrcodegen_getModule(code, x, y))
                ui_rect(SCR_TOP, x0 + x * scale, y0 + y * scale, scale, scale, C_BLACK);

    char lines[2][UI_LINE];
    const int low = below && below[0] ? ui_wrap(&font_small, below, SCR_W - 28, lines, 2) * font_small.step + 6 : 0;
    dialog_draw(title, explain, TEXT_H - low);
    if (low)
        ui_para(SCR_BOT, &font_small, 14, FOOT_Y - low, SCR_W - 28, 2, C_DIM, below);
    buttons_draw(k_back, 1);
    plat_snapshot("qr");
    wait_release();
    do
    {
        plat_frame();
        longtext_input();
    } while (!buttons_input(k_back, 1) && !(plat_in()->down & K_A) && !plat_quit_requested());
    wait_release();
    return true;
}
