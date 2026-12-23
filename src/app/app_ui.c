// DS Medic - shared screen elements, dialogs and the progress screen.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "qr.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>

dm_app A;

// ---------------------------------------------------------------------------
// common chrome

#define HEAD_H 52
// The clock and the battery in the top right corner of the header.
#define STAT_X 216 // right of the logo
#define STAT_Y 4
#define STAT_W (SCR_W - STAT_X)
#define STAT_H 34
static struct
{
    bool have;    // read at least once
    uint64_t us;  // when
    char clock[8];
    dm_battery b;
    bool shown;   // drawn by the last top_header()
    uint32_t sum; // of the corner's pixels then
} T;

// Reads the clock and the battery, at most once a second. True when what they show changed.
static bool status_read(void)
{
    uint64_t now = dm_time_us();
    if (T.have && now - T.us < 1000000)
        return false;
    char clock[8] = "";
    dm_battery b;
    dm_rtc_sample r;
    dm_datetime d;
    if (app_rtc_time(&r) && r.ok && dm_rtc_to_datetime(&r, &d))
        snprintf(clock, sizeof(clock), "%02d:%02d", d.hour, d.min);
    dm_battery_decode(plat_battery_raw(), A.hw.dsi_mode, &b);
    bool changed = !T.have || strcmp(clock, T.clock) != 0 || b.valid != T.b.valid || b.bars != T.b.bars ||
                   b.charging != T.b.charging;
    T.have = true;
    T.us = now;
    dm_strlcpy(T.clock, clock, sizeof(T.clock));
    T.b = b;
    return changed;
}

static uint32_t status_sum(void)
{
    const uint16_t *fb = ui_fb(SCR_TOP);
    uint32_t h = 2166136261u;
    for (int y = STAT_Y; y < STAT_Y + STAT_H; y++)
        for (int x = STAT_X; x < STAT_X + STAT_W; x++)
            h = (h ^ fb[y * SCR_W + x]) * 16777619u;
    return h;
}

static void status_draw(void)
{
    if (T.b.valid)
    {
        int x = SCR_W - 27, y = 9;
        ui_frame(SCR_TOP, x, y, 20, 10, C_TEXT);
        ui_rect(SCR_TOP, x + 20, y + 3, 2, 4, C_TEXT);
        if (T.b.bars >= 0)
        {
            uint16_t c = T.b.bars >= 2 ? C_TEXT : (T.b.bars == 1 ? C_WARN : C_FAIL);
            ui_rect(SCR_TOP, x + 2, y + 2, T.b.bars == 0 ? 2 : T.b.bars * 4, 6, c);
        }
        if (T.b.charging)
        {
            // a small lightning bolt: in the battery when its level is not known, else left of it
            int bx = T.b.bars < 0 ? x + 14 : x;
            ui_line(SCR_TOP, bx - 3, y, bx - 6, y + 5, C_WARN);
            ui_line(SCR_TOP, bx - 6, y + 5, bx - 2, y + 5, C_WARN);
            ui_line(SCR_TOP, bx - 2, y + 5, bx - 5, y + 10, C_WARN);
        }
    }
    if (T.clock[0])
        ui_text(SCR_TOP, &font_small, SCR_W - 5 - (int)strlen(T.clock) * 6, 25, C_TEXT, T.clock);
    T.shown = true;
    T.sum = status_sum();
}

// The header's background, or a part of it.
static void head_bg(int x, int y, int w, int h)
{
    uint16_t low = ui_mix(C_HEADER, C_BG, 128);
    for (int j = y; j < y + h; j++)
        ui_rect(SCR_TOP, x, j, w, 1, ui_mix(C_HEADER, low, j * 256 / (HEAD_H - 1)));
}

void top_header(void)
{
    ui_clear(SCR_TOP, C_BG);
    head_bg(0, 0, SCR_W, HEAD_H);
    // the logo moves left to make room for the clock and the battery
    ui_image_draw(SCR_TOP, &img_logo, A.identified ? 4 : (SCR_W - img_logo.w) / 2, 4);
    ui_hline(SCR_TOP, 0, HEAD_H, SCR_W, C_ACC_D);
    ui_hline(SCR_TOP, 0, HEAD_H + 1, SCR_W, C_ACC);
    T.shown = false;
    if (A.identified)
    {
        status_read();
        status_draw();
    }
}

void top_refresh(void)
{
    if (!T.shown || !status_read())
        return;
    if (status_sum() != T.sum)
    {
        T.shown = false; // another screen has taken the header's place
        return;
    }
    head_bg(STAT_X, STAT_Y, STAT_W, STAT_H);
    status_draw();
}

void top_identity(int y)
{
    char line[64];
    snprintf(line, sizeof(line), "%s", A.con.name[0] ? A.con.name : "Nintendo DS");
    ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, y, C_TEXT, line);
    phrase(line, sizeof(line), "%s mode " G_BULLET " %s%s", A.hw.dsi_mode ? "DSi" : "DS", DM_EDITION_NAME,
           A.basic ? " " G_BULLET " Basic" : "");
    ui_text_center(SCR_TOP, &font_small, SCR_W / 2, y + 14, C_DIM, line);
}

void bot_title(const char *title, const char *right)
{
    ui_rect(SCR_BOT, 0, 0, SCR_W, 17, C_HEADER);
    ui_image_draw(SCR_BOT, &img_badge, 3, 0);
    ui_text(SCR_BOT, &font_bold, 23, 2, C_ACC_L, title);
    if (right && right[0])
        ui_text_right(SCR_BOT, &font_small, SCR_W - 4, 4, C_DIM, right);
    ui_hline(SCR_BOT, 0, 17, SCR_W, C_ACC);
}

void bot_footer(const char *hint)
{
    ui_rect(SCR_BOT, 0, SCR_H - 12, SCR_W, 12, C_PANEL);
    ui_hline(SCR_BOT, 0, SCR_H - 13, SCR_W, C_LINE);
    ui_textn(SCR_BOT, &font_small, 4, SCR_H - 11, C_DIM, tr(hint), 42);
}

void bot_button(int x, int y, int w, int h, const char *label, bool hot)
{
    ui_round_rect(SCR_BOT, x, y, w, h, hot ? C_ACC : C_PANEL2);
    ui_frame(SCR_BOT, x + 1, y + 1, w - 2, h - 2, hot ? C_ACC_L : C_LINE);
    ui_text_center(SCR_BOT, &font_small, x + w / 2, y + (h - 10) / 2, hot ? C_BLACK : C_TEXT, label);
}

bool hit(int x, int y, int w, int h)
{
    const plat_input *in = plat_in();
    if (!(in->down & K_TOUCH))
        return false;
    return in->px >= x && in->px < x + w && in->py >= y && in->py < y + h;
}

void wait_release(void)
{
    for (int i = 0; i < 600; i++)
    {
        plat_frame();
        if ((plat_in()->held & (K_ALL_BUTTONS | K_TOUCH)) == 0)
            return;
    }
}

// ---------------------------------------------------------------------------
// progress screen

static struct
{
    char title[40];
    char what[64];
    int pct;
    uint64_t last_us;
    uint64_t start_us;
    bool cancelled;
    bool locked; // repair in progress: B does nothing
    bool net;    // the network is in use
    int spin;
} W;

static void work_draw(void)
{
    ui_rect(SCR_BOT, 0, 18, SCR_W, SCR_H - 31, C_BG);
    ui_text_center(SCR_BOT, &font_bold, SCR_W / 2, 50, C_TEXT, W.title);
    char lines[3][64];
    int n = ui_wrap(W.what, 40, lines, 3);
    for (int i = 0; i < n; i++)
        ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 72 + i * 11, C_DIM, lines[i]);
    if (W.pct >= 0)
    {
        ui_bar(SCR_BOT, 28, 112, 200, 12, W.pct, C_ACC, C_PANEL2);
        char p[8];
        snprintf(p, sizeof(p), "%d%%", W.pct);
        ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 128, C_ACC_L, p);
    }
    else
    {
        // indeterminate: moving block
        ui_rect(SCR_BOT, 28, 112, 200, 12, C_PANEL2);
        int x = (W.spin * 6) % 170;
        ui_rect(SCR_BOT, 29 + x, 113, 30, 10, C_ACC);
    }
    uint32_t secs = (uint32_t)((dm_time_us() - W.start_us) / 1000000);
    char t[24];
    phrase(t, sizeof(t), "%lu:%02lu elapsed", (unsigned long)(secs / 60), (unsigned long)(secs % 60));
    ui_text_center(SCR_BOT, &font_small, SCR_W / 2, 150, C_DIMMER, t);
    // heartbeat on the top screen
    int beat = (W.spin / 4) % 8;
    ui_rect(SCR_TOP, 100, 150, 56, 20, C_BG);
    for (int i = 0; i < 3; i++)
        ui_circle(SCR_TOP, 112 + i * 16, 160, i == beat % 3 ? 5 : 3, i == beat % 3 ? C_ACC : C_ACC_D, true);
}

static void work_start(const char *title, const char *what, bool locked, const char *heading, const char *sub)
{
    memset(&W, 0, sizeof(W));
    dm_strlcpy(W.title, title, sizeof(W.title));
    dm_strlcpy(W.what, what ? what : "", sizeof(W.what));
    W.pct = -1;
    W.locked = locked;
    W.start_us = dm_time_us();
    top_header();
    top_identity(62);
    if (locked)
    {
        ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 104, C_WARN, G_WARN " Repair in progress " G_WARN);
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 122, C_TEXT, "Do not turn the console off");
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 134, C_TEXT, "or take out the SD card.");
    }
    else
    {
        ui_text_center(SCR_TOP, &font_bold, SCR_W / 2, 110, C_ACC_L, heading);
        ui_text_center(SCR_TOP, &font_small, SCR_W / 2, 126, C_DIM, sub);
    }
    ui_clear(SCR_BOT, C_BG);
    bot_title(title, "");
    bot_footer(locked ? "Please wait..." : "B: Cancel");
    work_draw();
    plat_snapshot(locked ? "work repair" : "work");
    plat_frame();
    W.last_us = dm_time_us();
}

void work_begin(const char *title, const char *what)
{
    work_start(title, what, false, "Running diagnostics...", "Please keep the console powered on.");
}

void work_begin_net(const char *title, const char *what)
{
    work_start(title, what, false, "Using the network...", "Keep the console near your access point.");
    W.net = true;
}

void work_begin_repair(const char *title, const char *what)
{
    work_start(title, what, true, "", "");
}

bool work_tick(int pct, const char *what)
{
    if (pct >= 0)
        W.pct = DM_CLAMP(pct, 0, 100);
    if (what && what[0])
        dm_strlcpy(W.what, what, sizeof(W.what));
    uint64_t now = dm_time_us();
    if (now - W.last_us < 50000)
        return !W.cancelled;
    W.last_us = now;
    W.spin++;
    work_draw();
    if (!W.locked && !W.net) // a repair and the network have the console to themselves
        top_refresh();
    plat_frame();
    if ((plat_in()->down & K_B) && !W.locked)
        W.cancelled = true;
    return !W.cancelled;
}

const char *work_what(void)
{
    return W.what;
}

void work_cancel(void)
{
    if (!W.locked)
        W.cancelled = true;
}

bool work_progress_cb(void *ctx, int pct, const char *what)
{
    (void)ctx;
    return work_tick(pct, what);
}

void work_end(void)
{
    wait_release();
    // The result may be a message on the bottom screen: "Running..." and "Do
    // not turn the console off" must not stay above it.
    top_header();
    top_identity(62);
}

// ---------------------------------------------------------------------------
// QR codes

bool qr_screen(const char *title, const char *payload, const char *explain, const char *below)
{
    static dm_qr q;
    size_t n = strlen(payload);
    if (!n || !dm_qr_encode((const uint8_t *)payload, n, DM_QR_ECC_L, DM_QR_MAX_VERSION, &q))
        return false;
    ui_clear(SCR_TOP, C_WHITE);
    int scale = SCR_H / (q.size + 6);
    if (scale < 1)
        scale = 1;
    int px = q.size * scale;
    int x0 = (SCR_W - px) / 2, y0 = (SCR_H - px) / 2;
    for (int y = 0; y < q.size; y++)
        for (int x = 0; x < q.size; x++)
            if (dm_qr_dark(&q, x, y))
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

// ---------------------------------------------------------------------------
// scores

void draw_score_panel(int scr, int x, int y, int w, int score, const char *caption)
{
    ui_round_rect(scr, x, y, w, 52, C_PANEL);
    ui_text(scr, &font_small, x + 8, y + 5, C_DIM, caption);
    char num[8];
    uint16_t col = ui_score_color(score);
    if (score >= 0)
        snprintf(num, sizeof(num), "%d", score);
    else
        dm_strlcpy(num, "--", sizeof(num));
    int nx = ui_text(scr, &font_big, x + 8, y + 18, col, num);
    ui_text(scr, &font_small, nx + 2, y + 27, C_DIM, "/100");
    if (score >= 0)
    {
        ui_text(scr, &font_bold, x + 84, y + 18, col, dm_verdict(score));
        ui_bar(scr, x + 84, y + 34, w - 92, 8, score, col, C_PANEL2);
    }
    else
        ui_text(scr, &font_small, x + 84, y + 22, C_DIM, "Run a check to see it");
}

int app_overall(int *fails)
{
    dm_section *list[SEC_COUNT];
    for (int i = 0; i < SEC_COUNT; i++)
        list[i] = &A.sec[i];
    return dm_overall_score(list, SEC_COUNT, fails);
}

int app_worst(uint32_t secs)
{
    static const uint8_t k_rank[] = { [ST_PASS] = 1, [ST_WARN] = 2, [ST_FAIL] = 3, [ST_SKIP] = 0 };
    int worst = -1;
    for (int i = 0; i < SEC_COUNT; i++)
        if ((secs & SEC_BIT(i)) && A.sec[i].ran &&
            (worst < 0 || k_rank[A.sec[i].status] > k_rank[A.sec[worst].status]))
            worst = i;
    return worst;
}

bool app_on_dsi_sd(void)
{
    return strstr(plat_root_name(), "DSi SD") != NULL;
}

bool app_cannot(dm_fc_need need, char *why, size_t len)
{
    why[0] = 0;
    if (need == DM_NEED_WRITE && (app_on_dsi_sd() || !plat_root()[0]))
        return false; // the DSi's own SD card, or no card at all (said elsewhere)
    return dm_flashcart_cannot(&A.fc, need, A.con.dsi_family && !A.con.is_3ds, app_dsi(), why, len);
}

const char *sec_short_status(const dm_section *s, char *buf, size_t len)
{
    if (!s->ran)
        dm_strlcpy(buf, "", len);
    else if (s->scored && s->score >= 0)
        snprintf(buf, len, "%d", s->score);
    else
        dm_strlcpy(buf, dm_status_tag(s->status), len);
    return buf;
}

// ---------------------------------------------------------------------------
// generic menu

#define MENU_ROW_H 15
#define MENU_Y0 21
#define MENU_ROWS 10

void top_describe(const char *label, const char *desc, int sec)
{
    top_header();
    top_identity(58);
    ui_round_rect(SCR_TOP, 6, 88, SCR_W - 12, 98, C_PANEL);
    ui_text(SCR_TOP, &font_bold, 14, 93, C_ACC_L, label);
    char lines[6][64];
    int n = ui_wrap(desc ? desc : "", 39, lines, 6);
    for (int i = 0; i < n; i++)
        ui_text(SCR_TOP, &font_small, 14, 110 + i * 11, C_TEXT, lines[i]);
    if (sec >= 0 && sec < SEC_COUNT && A.sec[sec].ran)
    {
        const dm_section *s = &A.sec[sec];
        int y = 172;
        ui_hline(SCR_TOP, 12, y - 4, SCR_W - 24, C_LINE);
        int x = 14;
        x += ui_status_tag(SCR_TOP, x, y, s->status) + 4;
        // the summary starts with the score when there is one
        ui_textn(SCR_TOP, &font_small, x, y, s->scored && s->score >= 0 ? ui_score_color(s->score) : C_DIM,
                 sec_summary_shown(s), (SCR_W - 14 - x) / 6);
    }
}

#define FOOT_X 4
#define FOOT_Y 174
#define FOOT_W (SCR_W - 8)
#define FOOT_H 17

static void menu_draw(const char *title, const menu_item *items, int n, int sel, int first, const menu_footer *ft)
{
    ui_clear(SCR_BOT, C_BG);
    char right[16];
    snprintf(right, sizeof(right), "%d/%d", sel + 1, n);
    bot_title(title, right);
    for (int r = 0; r < MENU_ROWS && first + r < n; r++)
    {
        int i = first + r;
        const menu_item *it = &items[i];
        int y = MENU_Y0 + r * MENU_ROW_H;
        bool on = i == sel;
        if (on)
        {
            ui_round_rect(SCR_BOT, 2, y, SCR_W - 10, MENU_ROW_H - 1, C_SEL);
            ui_text(SCR_BOT, &font_small, 6, y + 2, C_ACC, G_CURSOR);
        }
        uint16_t col = it->disabled ? C_DIMMER : (on ? C_WHITE : C_TEXT);
        ui_text(SCR_BOT, &font_small, 16, y + 2, col, it->label);
        if (it->sec >= 0 && it->sec < SEC_COUNT && A.sec[it->sec].ran)
        {
            const dm_section *s = &A.sec[it->sec];
            if (s->scored && s->score >= 0)
            {
                char b[8];
                snprintf(b, sizeof(b), "%d", s->score);
                ui_text_right(SCR_BOT, &font_small, SCR_W - 42, y + 2, ui_score_color(s->score), b);
            }
            ui_status_tag(SCR_BOT, SCR_W - 38, y + 2, s->status);
        }
        else if (it->disabled)
            ui_text_right(SCR_BOT, &font_small, SCR_W - 12, y + 2, C_DIMMER, "n/a");
    }
    // scrollbar
    if (n > MENU_ROWS)
    {
        int track = MENU_ROWS * MENU_ROW_H;
        int h = DM_MAX(track * MENU_ROWS / n, 8);
        int y = MENU_Y0 + (track - h) * first / (n - MENU_ROWS);
        ui_rect(SCR_BOT, SCR_W - 5, MENU_Y0, 3, track, C_PANEL2);
        ui_rect(SCR_BOT, SCR_W - 5, y, 3, h, C_ACC_D);
    }
    if (ft)
        bot_button(FOOT_X, FOOT_Y, FOOT_W, FOOT_H, ft->label, false);
    else
        bot_footer("A/tap: open  B: back  " G_UP G_DOWN ": move");
}

int menu_pick(const char *title, const menu_item *items, int n, int *sel, void (*draw_top)(int idx))
{
    return menu_pick_ex(title, items, n, sel, draw_top, NULL);
}

int menu_pick_ex(const char *title, const menu_item *items, int n, int *sel, void (*draw_top)(int idx),
                 const menu_footer *ft)
{
    int cur = DM_CLAMP(*sel, 0, n - 1);
    int first = 0;
    bool redraw = true;
    wait_release();
    for (;;)
    {
        if (cur < first)
            first = cur;
        if (cur >= first + MENU_ROWS)
            first = cur - MENU_ROWS + 1;
        if (redraw)
        {
            if (draw_top) // first: the colour picker changes the colours there
                draw_top(cur);
            else
                top_describe(items[cur].label, items[cur].disabled && items[cur].why ? items[cur].why : items[cur].desc,
                             items[cur].sec);
            menu_draw(title, items, n, cur, first, ft);
            plat_snapshot(title);
            redraw = false;
        }
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down)
            app_entropy(in, sizeof(*in));
        if (ft && ((in->down & ft->key) || hit(FOOT_X, FOOT_Y, FOOT_W, FOOT_H)))
        {
            *sel = cur;
            wait_release();
            return MENU_FOOTER;
        }
        int old = cur;
        int choose = -1;
        if (in->repeat & K_DOWN)
            cur = (cur + 1) % n;
        if (in->repeat & K_UP)
            cur = (cur + n - 1) % n;
        if (in->repeat & K_RIGHT)
            cur = DM_MIN(cur + MENU_ROWS, n - 1);
        if (in->repeat & K_LEFT)
            cur = DM_MAX(cur - MENU_ROWS, 0);
        if (in->down & K_TOUCH)
        {
            if (in->px < SCR_W - 8 && in->py >= MENU_Y0 && in->py < MENU_Y0 + MENU_ROWS * MENU_ROW_H)
            {
                int i = first + (in->py - MENU_Y0) / MENU_ROW_H;
                if (i < n)
                {
                    if (i == cur)
                        choose = i;
                    cur = i;
                }
            }
            else if (in->px >= SCR_W - 8 && n > MENU_ROWS)
            {
                // scrollbar: jump
                int rel = DM_CLAMP(in->py - MENU_Y0, 0, MENU_ROWS * MENU_ROW_H - 1);
                cur = rel * n / (MENU_ROWS * MENU_ROW_H);
            }
        }
        if (in->down & K_A)
            choose = cur;
        if (cur != old)
            redraw = true;
        if (choose >= 0)
        {
            *sel = choose;
            if (items[choose].disabled)
            {
                msg_box(items[choose].label, items[choose].why ? items[choose].why : "Not available here.");
                redraw = true;
                continue;
            }
            wait_release();
            return choose;
        }
        if (in->down & K_B)
        {
            *sel = cur;
            wait_release();
            return -1;
        }
    }
}

// ---------------------------------------------------------------------------
// tiles

#define TILE_Y0 21
#define TILE_GAP 2
#define TILE_MAX_H 52
#define WIDE_H 34

typedef struct
{
    int x, y, w, h;
} tile_rect;

static tile_rect tile_at(int i, int n, int cols, bool wide, bool footer)
{
    int y0 = TILE_Y0, bottom = footer ? FOOT_Y - 3 : SCR_H - 15;
    if (wide)
    {
        if (i == 0)
            return (tile_rect){ 4, y0, SCR_W - 8, WIDE_H };
        y0 += WIDE_H + TILE_GAP;
        i--;
        n--;
    }
    int rows = (n + cols - 1) / cols;
    int w = (SCR_W - 8 + TILE_GAP) / cols, h = DM_MIN((bottom - y0 + TILE_GAP) / rows, TILE_MAX_H);
    return (tile_rect){ 4 + i % cols * w, y0 + i / cols * h, w - TILE_GAP, h - TILE_GAP };
}

static void tile_draw(const app_tile *t, tile_rect r, bool wide, bool on)
{
    // the wide one is what to do first: it is in the accent colour
    uint16_t bg = wide ? (on ? C_ACC : C_ACC_D) : on ? C_SEL : C_PANEL;
    uint16_t text = wide ? (on ? C_BLACK : C_WHITE) : t->why ? C_DIMMER : on ? C_WHITE : C_TEXT;
    ui_round_rect(SCR_BOT, r.x, r.y, r.w, r.h, on ? C_ACC_L : wide ? C_ACC : C_LINE);
    ui_round_rect(SCR_BOT, r.x + 1, r.y + 1, r.w - 2, r.h - 2, bg);
    uint16_t ico = wide || t->why ? text : C_ACC_L;
    int sec = app_worst(t->secs);
    if (!t->why && sec >= 0)
        ico = ui_status_color(A.sec[sec].status);
    if (r.w < 90) // three columns: the icon above the label
    {
        int mid = r.x + r.w / 2, y = r.y + (r.h - UI_ICON - font_bold.h) / 2;
        ui_icon(SCR_BOT, t->icon, mid - UI_ICON / 2, y, ico, bg);
        ui_text_center(SCR_BOT, &font_bold, mid, y + UI_ICON, text, t->label);
        return;
    }
    ui_icon(SCR_BOT, t->icon, r.x + 6, r.y + (r.h - UI_ICON) / 2, ico, bg);
    const ui_font *f = wide ? &font_big : &font_bold;
    int x = r.x + 12 + UI_ICON, h = f->h + (t->note ? font_small.h : 0), y = r.y + (r.h - h) / 2;
    ui_text(SCR_BOT, f, x, y, text, t->label);
    if (t->note)
        ui_text(SCR_BOT, &font_small, x, y + f->h, wide || on ? text : C_DIM, t->note);
}

// Where the d-pad goes from tile cur.
static int tile_move(int cur, uint32_t keys, int n, int cols, bool wide)
{
    int lead = wide ? 1 : 0, count = n - lead, i = cur - lead;
    if (i < 0) // the wide tile is above all columns
        return keys & (K_DOWN | K_RIGHT) ? lead : keys & (K_UP | K_LEFT) ? n - 1 : cur;
    if (keys & K_RIGHT)
        return cur + 1 < n ? cur + 1 : 0;
    if (keys & K_LEFT)
        return cur > 0 ? cur - 1 : n - 1;
    if (keys & K_DOWN)
        return i + cols < count ? cur + cols : wide ? 0 : i % cols;
    if (keys & K_UP)
    {
        if (i >= cols)
            return cur - cols;
        if (wide)
            return 0;
        int last = (count - 1) / cols * cols + i;
        return last < count ? last : last - cols;
    }
    return cur;
}

int tiles_pick(const char *title, const app_tile *tiles, int n, int cols, bool wide, int *sel,
               void (*draw_top)(int idx), const menu_footer *ft)
{
    int cur = DM_CLAMP(*sel, 0, n - 1);
    bool redraw = true;
    wait_release();
    for (;;)
    {
        if (redraw)
        {
            draw_top(cur);
            ui_clear(SCR_BOT, C_BG);
            bot_title(title, wide ? DM_VERSION_STR : "");
            for (int i = 0; i < n; i++)
                tile_draw(&tiles[i], tile_at(i, n, cols, wide, ft), wide && i == 0, i == cur);
            if (ft)
                bot_button(FOOT_X, FOOT_Y, FOOT_W, FOOT_H, ft->label, false);
            else
                bot_footer("A/tap: open  B: back");
            plat_snapshot(title);
            redraw = false;
        }
        top_refresh();
        plat_frame();
        const plat_input *in = plat_in();
        if (in->down)
            app_entropy(in, sizeof(*in));
        if (ft && ((in->down & ft->key) || hit(FOOT_X, FOOT_Y, FOOT_W, FOOT_H)))
        {
            *sel = cur;
            wait_release();
            return MENU_FOOTER;
        }
        int old = cur, choose = in->down & K_A ? cur : -1;
        cur = tile_move(cur, in->repeat, n, cols, wide);
        for (int i = 0; i < n; i++)
        {
            tile_rect r = tile_at(i, n, cols, wide, ft);
            if (hit(r.x, r.y, r.w, r.h))
                choose = cur = i;
        }
        if (cur != old)
        {
            redraw = true;
            if (choose >= 0) // show what was tapped
            {
                tile_draw(&tiles[old], tile_at(old, n, cols, wide, ft), wide && old == 0, false);
                tile_draw(&tiles[cur], tile_at(cur, n, cols, wide, ft), wide && cur == 0, true);
            }
        }
        if (choose < 0 && !(in->down & K_B))
            continue;
        *sel = cur;
        wait_release();
        if (choose < 0)
            return -1;
        if (!tiles[choose].why)
            return choose;
        msg_box(tiles[choose].name ? tiles[choose].name : tiles[choose].label, tiles[choose].why);
        redraw = true;
    }
}
