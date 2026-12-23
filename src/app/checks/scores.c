// DS Medic - scores: over everything, the worst of several checks, and how a
// score is shown.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>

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
