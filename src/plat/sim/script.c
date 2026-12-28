// DS Medic in the simulator - the user: a script that presses buttons and
// touches the screen. One command per line, # starts a comment:
//
//   wait N                 idle frames
//   press KEYS [N]         hold keys (A, B, X, Y, L, R, START, SELECT, UP,
//                          DOWN, LEFT, RIGHT; join with +) for N frames
//   tap X Y [N]            touch a point for N frames
//   drag X0 Y0 X1 Y1 N     stylus stroke over N frames
//   scribble               paint the whole touch screen (450 frames)
//   lid close|open         lid switch state
//   charger on|off         plug the charger in or out
//   memory N               from now on no piece of memory over N bytes can be
//                          had; "memory all" ends it
//   battery RAW            what the battery's gauge says from now on
//   power                  the POWER button (ends the run, unless DS Medic is
//                          writing something that must not be cut off)
//   mic LEVEL              microphone RMS level from now on
//   bounce KEY             the next press of KEY bounces (switch chatter)
//   shot NAME              save both screens as NAME.png
//   until NAME             idle until the app shows the screen NAME (its
//                          plat_snapshot name, e.g. "results", "ask Exit";
//                          a trailing * matches a prefix); fails the run
//                          with exit code 4 after the frame limit
//   limit N                frame limit for the following until commands
//   random N SEED          N times something that somebody might do: a button,
//                          a tap, a stroke, the lid, the charger. The same
//                          SEED does the same again. It never leaves DS Medic
//   quit                   save the results and exit
// SPDX-License-Identifier: MIT
#include "sim.h"
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXARGS 8

typedef struct
{
    char cmd[16];
    char a[MAXARGS][48];
    int n;
} sline;

static sline *g_lines;
static int g_nlines, g_pc;

// active action
typedef enum
{
    ACT_NONE,
    ACT_WAIT,
    ACT_KEYS,
    ACT_TOUCH,
    ACT_DRAG,
    ACT_SCRIBBLE,
    ACT_GAP,
    ACT_UNTIL,
} act_t;

static struct
{
    act_t act;
    int left, total;
    uint32_t keys;
    int x0, y0, x1, y1;
    int frame;
} S;

// screens shown since the last input action (for "until")
#define SNAPLOG 64
static char g_snaplog[SNAPLOG][72];
static uint32_t g_snap_count, g_snap_mark;
static char g_until[400];
static long g_until_limit = 30000;
static bool g_until_hit;

static bool until_match(const char *name)
{
    size_t n = strlen(g_until);
    if (n && g_until[n - 1] == '*')
        return strncmp(name, g_until, n - 1) == 0;
    return strcmp(name, g_until) == 0;
}

const char *last_screen(void)
{
    return g_snap_count ? g_snaplog[(g_snap_count - 1) % SNAPLOG] : "-";
}

void plat_snapshot(const char *name)
{
    dm_strlcpy(g_snaplog[g_snap_count % SNAPLOG], name, sizeof(g_snaplog[0]));
    g_snap_count++;
    if (S.act == ACT_UNTIL && until_match(name))
        g_until_hit = true;
    if (O.snap_all && screens_hash() != last_shot_hash)
        save_shot(name);
}

static bool g_lid_closed;
int sim_mic_level = 60;
bool sim_charger; // script: "charger on|off"

static uint32_t g_bounce_key;
plat_input sim_in;
uint32_t sim_frames;
static uint32_t g_held_frames[16];
static int g_touch_frames;

void load_script(void)
{
    if (!O.script[0])
        return;
    FILE *f = fopen(O.script, "r");
    if (!f)
        die("cannot open script %s", O.script);
    char line[256];
    int cap = 0;
    while (fgets(line, sizeof(line), f))
    {
        char *p = line;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '#' || *p == '\n' || *p == '\r' || !*p)
            continue;
        if (g_nlines == cap)
        {
            cap = cap ? cap * 2 : 64;
            g_lines = realloc(g_lines, (size_t)cap * sizeof(sline));
        }
        sline *l = &g_lines[g_nlines++];
        memset(l, 0, sizeof(*l));
        char *tok = strtok(p, " \t\r\n");
        dm_strlcpy(l->cmd, tok ? tok : "", sizeof(l->cmd));
        while ((tok = strtok(NULL, " \t\r\n")) && l->n < MAXARGS)
            dm_strlcpy(l->a[l->n++], tok, sizeof(l->a[0]));
    }
    fclose(f);
}

static uint32_t parse_keys(const char *s)
{
    static const struct
    {
        const char *n;
        uint32_t k;
    } names[] = {
        { "A", K_A },         { "B", K_B },         { "X", K_X },       { "Y", K_Y },
        { "L", K_L },         { "R", K_R },         { "START", K_START }, { "SELECT", K_SELECT },
        { "UP", K_UP },       { "DOWN", K_DOWN },   { "LEFT", K_LEFT }, { "RIGHT", K_RIGHT },
    };
    uint32_t k = 0;
    char buf[64];
    dm_strlcpy(buf, s, sizeof(buf));
    for (char *t = strtok(buf, "+"); t; t = strtok(NULL, "+"))
    {
        bool found = false;
        for (unsigned i = 0; i < DM_ARRAY_LEN(names); i++)
            if (strcmp(t, names[i].n) == 0)
            {
                k |= names[i].k;
                found = true;
            }
        if (!found)
            die("unknown key %s", t);
    }
    return k;
}

// "random N SEED": what is left of it.
static struct
{
    int left;
    uint32_t seed;
} g_random;

static int any(int n)
{
    g_random.seed = g_random.seed * 1664525u + 1013904223u;
    return (int)((g_random.seed >> 8) % (uint32_t)n);
}

static void random_action(void)
{
    static const uint32_t k_keys[] = {
        K_A,  K_A,    K_A,    K_A,    K_A,     K_A,     K_B,    K_B,  K_B,     K_X,
        K_Y,  K_L,    K_R,    K_L | K_R | K_A, K_START, K_SELECT, K_UP, K_UP,  K_DOWN,
        K_DOWN, K_DOWN, K_LEFT, K_RIGHT, K_RIGHT,
    };
    g_random.left--;
    g_snap_mark = g_snap_count;
    int what = any(100);
    if (strcmp(last_screen(), "ask Exit") == 0)
    {
        S.act = ACT_KEYS;
        S.keys = K_B;
        S.left = 2;
    }
    else if (what < 62)
    {
        S.act = ACT_KEYS;
        S.keys = k_keys[any(DM_ARRAY_LEN(k_keys))];
        S.left = any(12) ? 2 : 2 + any(60);
    }
    else if (what < 84)
    {
        S.act = ACT_TOUCH;
        S.x0 = any(SCR_W);
        S.y0 = any(SCR_H);
        S.left = 2 + any(4);
        S.frame = 0;
    }
    else if (what < 88)
    {
        S.act = ACT_DRAG;
        S.x0 = any(SCR_W);
        S.y0 = any(SCR_H);
        S.x1 = any(SCR_W);
        S.y1 = any(SCR_H);
        S.total = S.left = 5 + any(40);
        S.frame = 0;
    }
    else
    {
        S.act = ACT_WAIT;
        S.left = any(6) ? 1 + any(40) : 1 + any(1500);
        if (what == 97)
            g_lid_closed = !g_lid_closed;
        else if (what == 98)
            sim_charger = !sim_charger;
        else if (what == 99)
            sim_mic_level = any(9000);
    }
}

// Runs instantaneous commands until one that produces input or waits.
static void next_action(void)
{
    while (g_random.left > 0 || g_pc < g_nlines)
    {
        if (g_random.left > 0)
        {
            random_action();
            return;
        }
        sline *l = &g_lines[g_pc++];
        int n1 = l->n > 0 ? atoi(l->a[0]) : 0;
        if (strcmp(l->cmd, "wait") == 0)
        {
            S.act = ACT_WAIT;
            S.left = n1 > 0 ? n1 : 1;
            return;
        }
        if (strcmp(l->cmd, "until") == 0)
        {
            g_until[0] = '\0';
            for (int i = 0; i < l->n; i++)
            {
                size_t ul = strlen(g_until);
                snprintf(g_until + ul, sizeof(g_until) - ul, "%s%s", i ? " " : "", l->a[i]);
            }
            S.act = ACT_UNTIL;
            S.left = (int)g_until_limit;
            // the screen may already have appeared since the last input action
            g_until_hit = false;
            uint32_t from = g_snap_count - g_snap_mark > SNAPLOG ? g_snap_count - SNAPLOG : g_snap_mark;
            for (uint32_t i = from; i < g_snap_count; i++)
                if (until_match(g_snaplog[i % SNAPLOG]))
                    g_until_hit = true;
            return;
        }
        if (strcmp(l->cmd, "random") == 0)
        {
            g_random.left = n1;
            g_random.seed = l->n > 1 ? (uint32_t)atoi(l->a[1]) : 1;
            continue;
        }
        if (strcmp(l->cmd, "limit") == 0)
        {
            g_until_limit = n1 > 0 ? n1 : 30000;
            continue;
        }
        if (strcmp(l->cmd, "press") == 0 || strcmp(l->cmd, "tap") == 0 || strcmp(l->cmd, "drag") == 0 ||
            strcmp(l->cmd, "scribble") == 0)
            g_snap_mark = g_snap_count;
        if (strcmp(l->cmd, "press") == 0)
        {
            S.act = ACT_KEYS;
            S.keys = parse_keys(l->a[0]);
            S.left = l->n > 1 ? atoi(l->a[1]) : 2;
            return;
        }
        if (strcmp(l->cmd, "tap") == 0)
        {
            S.act = ACT_TOUCH;
            S.x0 = atoi(l->a[0]);
            S.y0 = atoi(l->a[1]);
            S.left = l->n > 2 ? atoi(l->a[2]) : 3;
            S.frame = 0;
            return;
        }
        if (strcmp(l->cmd, "drag") == 0)
        {
            S.act = ACT_DRAG;
            S.x0 = atoi(l->a[0]);
            S.y0 = atoi(l->a[1]);
            S.x1 = atoi(l->a[2]);
            S.y1 = atoi(l->a[3]);
            S.total = S.left = l->n > 4 ? atoi(l->a[4]) : 30;
            S.frame = 0;
            return;
        }
        if (strcmp(l->cmd, "scribble") == 0)
        {
            S.act = ACT_SCRIBBLE;
            S.frame = 0;
            S.left = 25 * 18;
            return;
        }
        if (strcmp(l->cmd, "lid") == 0)
            g_lid_closed = strcmp(l->a[0], "close") == 0;
        else if (strcmp(l->cmd, "mic") == 0)
            sim_mic_level = n1;
        else if (strcmp(l->cmd, "charger") == 0)
            sim_charger = strcmp(l->a[0], "on") == 0;
        else if (strcmp(l->cmd, "memory") == 0)
            sim_memory = strcmp(l->a[0], "all") ? strtoul(l->a[0], NULL, 10) : SIZE_MAX;
        else if (strcmp(l->cmd, "battery") == 0)
            O.battery_raw = (int)strtol(l->a[0], NULL, 0);
        else if (strcmp(l->cmd, "power") == 0)
            power_button();
        else if (strcmp(l->cmd, "bounce") == 0)
            g_bounce_key = parse_keys(l->a[0]);
        else if (strcmp(l->cmd, "unlock") == 0 || strcmp(l->cmd, "says") == 0)
        {
            // the server's side changes: as --unlock and --says
            char *t = l->cmd[0] == 'u' ? O.unlock : O.says;
            size_t len = l->cmd[0] == 'u' ? sizeof(O.unlock) : sizeof(O.says);
            t[0] = 0;
            for (int i = 0; i < l->n; i++)
                snprintf(t + strlen(t), len - strlen(t), "%s%s", i ? " " : "", l->a[i]);
        }
        else if (strcmp(l->cmd, "shot") == 0)
            save_shot(l->n ? l->a[0] : "shot");
        else if (strcmp(l->cmd, "quit") == 0)
            finish(0, "quit");
        else
            die("unknown script command '%s' (line %d)", l->cmd, g_pc);
    }
    finish(0, "end of script");
}

static void set_touch(int x, int y)
{
    // deterministic noise
    static uint32_t seed = 12345;
    int nx = 0, ny = 0;
    if (O.touch_noise)
    {
        seed = seed * 1103515245u + 12345u;
        nx = (int)((seed >> 16) % (2 * O.touch_noise + 1)) - O.touch_noise;
        seed = seed * 1103515245u + 12345u;
        ny = (int)((seed >> 16) % (2 * O.touch_noise + 1)) - O.touch_noise;
    }
    if (O.dead_x1 > O.dead_x0 && x >= O.dead_x0 && x < O.dead_x1 && y >= O.dead_y0 && y < O.dead_y1)
        return; // dead zone: no contact registered
    int px = DM_CLAMP(x + O.touch_dx + nx, 0, SCR_W - 1);
    int py = DM_CLAMP(y + O.touch_dy + ny, 0, SCR_H - 1);
    sim_in.touching = true;
    sim_in.px = (int16_t)px;
    sim_in.py = (int16_t)py;
    // raw ADC through the firmware calibration used by the synthetic firmware
    sim_in.rawx = (uint16_t)(0x02DF + (px - 32) * (0x0D3B - 0x02DF) / (224 - 32));
    sim_in.rawy = (uint16_t)(0x032C + (py - 32) * (0x0CE7 - 0x032C) / (160 - 32));
    if (!prof_dsi_mode())
    {
        int p = DM_MIN(g_touch_frames, 200);
        sim_in.z1 = (uint16_t)(250 + p * 6);
        sim_in.z2 = (uint16_t)(3400 - p * 8);
    }
}

static void script_input(uint32_t *held)
{
    if (S.act == ACT_UNTIL)
    {
        if (g_until_hit)
        {
            // found: two idle frames so the screen's wait_release() passes
            S.act = ACT_GAP;
            S.left = 2;
        }
        else if (--S.left <= 0)
        {
            static char why[480];
            snprintf(why, sizeof(why), "timeout waiting for screen '%s' (last: '%s')", g_until, last_screen());
            finish(4, why);
        }
    }
    if (S.act == ACT_NONE)
        next_action();
    sim_in.touching = false;
    switch (S.act)
    {
    case ACT_WAIT:
        break;
    case ACT_KEYS:
        *held |= S.keys;
        break;
    case ACT_TOUCH:
        set_touch(S.x0, S.y0);
        break;
    case ACT_DRAG:
    {
        int f = S.total - S.left;
        int d = DM_MAX(S.total - 1, 1);
        set_touch(S.x0 + (S.x1 - S.x0) * f / d, S.y0 + (S.y1 - S.y0) * f / d);
        break;
    }
    case ACT_SCRIBBLE:
    {
        // zig-zag rows 8 px apart, 15 px steps, edge to edge
        int f = S.frame++;
        int row = f / 18, col = f % 18;
        int x = (row & 1) ? 253 - col * 15 : 2 + col * 15;
        int y = DM_MIN(2 + row * 8, SCR_H - 2);
        set_touch(x, y);
        break;
    }
    default:
        break;
    }
    if (sim_in.touching)
        *held |= K_TOUCH;
    if (S.act != ACT_NONE && S.act != ACT_GAP && S.act != ACT_UNTIL)
    {
        if (--S.left <= 0)
        {
            // after input actions leave two idle frames so "down" is seen again
            bool input = S.act == ACT_KEYS || S.act == ACT_TOUCH || S.act == ACT_DRAG || S.act == ACT_SCRIBBLE;
            S.act = input ? ACT_GAP : ACT_NONE;
            S.left = 2;
        }
    }
    else if (S.act == ACT_GAP)
    {
        if (--S.left <= 0)
            S.act = ACT_NONE;
    }
}

void plat_frame(void)
{
    sim_frames++;
    if ((long)sim_frames > O.max_frames)
        finish(3, "frame budget exceeded (stuck screen?)");
    // advance virtual time to the next frame boundary
    sim_frame_us += FRAME_US;
    if (sim_us < sim_frame_us)
        sim_us = sim_frame_us;
    else
        sim_frame_us = sim_us;
    for (int s = 0; s < 2; s++)
        ui_clean(s);

    uint32_t held = 0;
    script_input(&held);
    if (g_lid_closed)
        held |= K_LID;
    uint32_t prev = sim_in.held;
    sim_in.held = held;
    sim_in.down = held & ~prev;
    sim_in.up = prev & ~held;
    sim_in.repeat = sim_in.down;
    for (int b = 0; b < 16; b++)
    {
        if (held & (1u << b))
        {
            g_held_frames[b]++;
            if (g_held_frames[b] > 20 && (g_held_frames[b] - 20) % 4 == 0)
                sim_in.repeat |= 1u << b;
        }
        else
            g_held_frames[b] = 0;
    }
    g_touch_frames = sim_in.touching ? g_touch_frames + 1 : 0;
}

const plat_input *plat_in(void)
{
    return &sim_in;
}

uint32_t plat_frames(void)
{
    return sim_frames;
}

bool plat_b_held(void)
{
    return sim_in.held & K_B;
}

int plat_keys_burst(uint16_t *state, uint32_t *t_us, int max)
{
    // A key that was just pressed goes off again after 1 ms, and on 15 ms
    // later: longer than a good switch bounces, and too fast for a finger.
    if (g_bounce_key && (sim_in.held & g_bounce_key) && max >= 2)
    {
        uint16_t base = (uint16_t)(sim_in.held & 0x3FF);
        uint64_t now = sim_us;
        state[0] = (uint16_t)(base & ~g_bounce_key);
        t_us[0] = (uint32_t)(now + 1000);
        state[1] = base;
        t_us[1] = (uint32_t)(now + 16000);
        sim_us = now + 16100;
        g_bounce_key = 0;
        return 2;
    }
    return 0;
}

bool plat_quit_requested(void)
{
    return false;
}

void plat_exit(void)
{
    finish(0, "exit");
}
