// The script: reads it, and plays it frame by frame. harness.h lists its commands.
// SPDX-License-Identifier: MIT
#include "harness.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "DSi_I2C.h"
#include "SPI.h"

struct Line
{
    int no;
    std::string cmd;
    std::vector<std::string> a;
};

static std::vector<Line> load_script(const std::string &path)
{
    std::vector<Line> out;
    FILE *f = fopen(path.c_str(), "r");
    if (!f)
    {
        fprintf(stderr, "cannot open script %s\n", path.c_str());
        exit(2);
    }
    char buf[512];
    int no = 0;
    while (fgets(buf, sizeof(buf), f))
    {
        no++;
        char *h = strchr(buf, '#');
        if (h)
            *h = '\0';
        Line l;
        l.no = no;
        for (char *t = strtok(buf, " \t\r\n"); t; t = strtok(nullptr, " \t\r\n"))
        {
            if (l.cmd.empty())
                l.cmd = t;
            else
                l.a.emplace_back(t);
        }
        if (!l.cmd.empty())
            out.push_back(l);
    }
    fclose(f);
    return out;
}

// melonDS key mask bits (active low): A B SELECT START RIGHT LEFT UP DOWN R L X Y
static u32 parse_keys(const std::string &s)
{
    static const char *names[12] = { "A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L", "X", "Y" };
    u32 k = 0;
    size_t i = 0;
    while (i <= s.size())
    {
        size_t j = s.find('+', i);
        if (j == std::string::npos)
            j = s.size();
        std::string t = s.substr(i, j - i);
        bool found = false;
        for (int b = 0; b < 12; b++)
            if (t == names[b])
            {
                k |= 1u << b;
                found = true;
            }
        if (!found)
        {
            fprintf(stderr, "unknown key '%s'\n", t.c_str());
            exit(2);
        }
        i = j + 1;
    }
    return k;
}

static bool name_match(const std::string &pattern, const std::string &name)
{
    if (!pattern.empty() && pattern.back() == '*')
        return name.compare(0, pattern.size() - 1, pattern, 0, pattern.size() - 1) == 0;
    return name == pattern;
}

class Runner
{
public:
    Runner(NDS &nds, const Options &o) : nds(nds), o(o) {}

    // Runs the script; returns the exit code.
    int run(const std::vector<Line> &lines)
    {
        for (const Line &l : lines)
        {
            int rc = step(l);
            if (rc >= 0)
                return rc;
        }
        return finish(0, "end of script");
    }

    long frames = 0;

private:
    NDS &nds;
    const Options &o;
    long until_limit = 30000;
    int shot_no = 0;
    u32 held = 0;
    bool power_held = false; // the POWER button of a DSi

    DSi_BPTWL *bptwl()
    {
        return static_cast<DSi &>(nds).I2C.GetBPTWL();
    }

    int finish(int rc, const std::string &why)
    {
        shot(rc == 0 ? "final" : "aborted");
        FILE *f = fopen((o.out + "/result.txt").c_str(), "w");
        if (f)
        {
            fprintf(f, "rc=%d\nframes=%ld\nreason=%s\nlast_screen=%s\nnand_writes=%ld\n", rc, frames, why.c_str(),
                    g.snaps.empty() ? "-" : g.snaps.back().c_str(), g.nand_writes);
            fclose(f);
        }
        fprintf(stderr, "%s: %s after %ld frames (last screen: %s)\n", rc ? "FAIL" : "done", why.c_str(), frames,
                g.snaps.empty() ? "-" : g.snaps.back().c_str());
        return rc;
    }

    // One emulated frame with the current input. Returns false when the
    // emulation stopped.
    bool frame()
    {
        if (g.stopped || !nds.IsRunning())
            return false;
        nds.SetKeyMask(0xFFF & ~held);
        if (power_held)
            bptwl()->SetPowerButtonHeld((double)frames / 60);
        nds.RunFrame();
        g.frame = ++frames;
        return !g.stopped;
    }

    int run_frames(long n)
    {
        for (long i = 0; i < n; i++)
        {
            if (!frame())
                return stopped();
            if (frames >= o.max_frames)
                return finish(6, "frame limit reached");
        }
        return -1;
    }

    int stopped()
    {
        if (g.power_cut)
        {
            g.power_cut = false; // from here on the files of this run are written
            return finish(0, "power cut");
        }
        if (g.restart)
            return finish(0, "console restarted");
        if (g.stop_reason == Platform::StopReason::PowerOff)
            return finish(0, "console powered off");
        return finish(5, "emulation stopped (reason " + std::to_string((int)g.stop_reason) + ")");
    }

    void shot(const std::string &name)
    {
        std::vector<unsigned char> rgb;
        if (!grab_screens(nds, rgb))
            return;
        char fn[32];
        snprintf(fn, sizeof(fn), "%03d_", shot_no++);
        std::string base = fn;
        for (char c : name)
            base += (c == ' ' || c == '/' || c == '&' || c == '(' || c == ')') ? '_' : c;
        base += ".png";
        write_png(o.out + "/" + base, SCR_W, SCR_H * 2 + GAP, rgb);
        FILE *f = fopen((o.out + "/screens.txt").c_str(), "a");
        if (f)
        {
            fprintf(f, "%s\n", base.c_str());
            fclose(f);
        }
    }

    std::string last_screen()
    {
        return g.snaps.empty() ? "" : g.snaps.back();
    }

    int press(const char *keys, long n)
    {
        g.snap_mark = g.snaps.size();
        held = parse_keys(keys);
        int rc = run_frames(n);
        held = 0;
        return rc >= 0 ? rc : run_frames(4);
    }

    int stroke(int x0, int y0, int x1, int y1, long n)
    {
        g.snap_mark = g.snaps.size();
        int rc = -1;
        for (long i = 0; i <= n && rc < 0; i++)
        {
            nds.TouchScreen((u16)(x0 + (x1 - x0) * i / n), (u16)(y0 + (y1 - y0) * i / n));
            rc = run_frames(1);
        }
        nds.ReleaseScreen();
        return rc >= 0 ? rc : run_frames(4);
    }

    // The same things, as often, as in the simulator: random_action() in src/plat/sim/script.c.
    int random_user(long n, u32 seed)
    {
        static const char *keys[] = { "A", "A", "A", "A", "A", "A", "B", "B", "B", "X", "Y", "L", "R", "L+R+A", "START",
                                      "SELECT", "UP", "UP", "DOWN", "DOWN", "DOWN", "LEFT", "RIGHT", "RIGHT" };
        auto any = [&](int m) {
            seed = seed * 1664525u + 1013904223u;
            return (int)((seed >> 8) % (u32)m);
        };
        bool lid = false, charger = false;
        int rc = -1;
        for (long i = 0; i < n && rc < 0; i++)
        {
            int what = any(100);
            if (last_screen() == "ask Exit")
                rc = press("B", 4);
            else if (what < 62)
            {
                const char *k = keys[any(sizeof(keys) / sizeof(keys[0]))];
                rc = press(k, any(12) ? 4 : 4 + any(60));
            }
            else if (what < 84)
            {
                int x = any(SCR_W), y = any(SCR_H);
                rc = stroke(x, y, x, y, 3 + any(4));
            }
            else if (what < 88)
            {
                int x0 = any(SCR_W), y0 = any(SCR_H), x1 = any(SCR_W), y1 = any(SCR_H);
                rc = stroke(x0, y0, x1, y1, 5 + any(40));
            }
            else
            {
                if (what == 97)
                    nds.SetLidClosed(lid = !lid);
                else if (what == 98 && o.dsi)
                    bptwl()->SetBatteryCharging(charger = !charger);
                else if (what == 99)
                    g.mic_level = any(9000);
                rc = run_frames(any(6) ? 1 + any(40) : 1 + any(1500));
            }
        }
        nds.SetLidClosed(false);
        return rc;
    }

    // The user looks for the way back. Most screens go back with B, a few want it held, or something else.
    int go_home()
    {
        const std::string start = "DS Medic"; // the name of the start screen
        for (int i = 0; i < 600; i++)
        {
            int rc = run_frames(20);
            if (rc < 0 && last_screen() == start)
            {
                // is it still alive? Then B asks whether to leave, and B again stays
                rc = press("B", 4);
                for (int k = 0; k < 60 && rc < 0 && last_screen() != "ask Exit"; k++)
                    rc = run_frames(1);
                if (rc < 0 && last_screen() == "ask Exit")
                    rc = press("B", 4);
                for (int k = 0; k < 60 && rc < 0 && last_screen() != start; k++)
                    rc = run_frames(1);
                if (rc < 0 && last_screen() == start)
                    return -1;
            }
            else if (rc < 0 && i % 5 == 3 && last_screen().compare(0, 4, "ask ") == 0 && last_screen() != "ask Exit")
                rc = press("A", 4); // "Cancel?"
            else if (rc < 0 && i % 10 == 4)
                rc = press("B", 130);
            else if (rc < 0 && i % 10 == 7)
                rc = press("SELECT", 4);
            else if (rc < 0 && i % 10 == 9)
                rc = press("START+SELECT", 130);
            else if (rc < 0)
                rc = press("B", 4);
            if (rc >= 0)
                return rc;
        }
        return finish(4, "no way back to the start screen");
    }

    int step(const Line &l)
    {
        auto arg = [&](size_t i, long def) -> long { return i < l.a.size() ? std::stol(l.a[i]) : def; };
        const std::string &c = l.cmd;
        if (c == "press" || c == "tap" || c == "drag" || c == "scribble")
            g.snap_mark = g.snaps.size();
        if (c == "wait")
            return run_frames(arg(0, 1));
        if (c == "press")
        {
            if (l.a.empty())
                return finish(2, "press without keys (line " + std::to_string(l.no) + ")");
            held = parse_keys(l.a[0]);
            int rc = run_frames(arg(1, 4));
            held = 0;
            return rc >= 0 ? rc : run_frames(4);
        }
        if (c == "tap")
        {
            nds.TouchScreen((u16)arg(0, 128), (u16)arg(1, 96));
            int rc = run_frames(arg(2, 4));
            nds.ReleaseScreen();
            return rc >= 0 ? rc : run_frames(4);
        }
        if (c == "drag")
        {
            long x0 = arg(0, 0), y0 = arg(1, 0), x1 = arg(2, 0), y1 = arg(3, 0), n = std::max(1L, arg(4, 30));
            for (long i = 0; i <= n; i++)
            {
                nds.TouchScreen((u16)(x0 + (x1 - x0) * i / n), (u16)(y0 + (y1 - y0) * i / n));
                int rc = run_frames(1);
                if (rc >= 0)
                    return rc;
            }
            nds.ReleaseScreen();
            return run_frames(4);
        }
        if (c == "scribble")
        {
            // same path as the simulator: rows 8 px apart, 15 px steps
            for (int f = 0; f < 25 * 18; f++)
            {
                int row = f / 18, col = f % 18;
                int x = (row & 1) ? 253 - col * 15 : 2 + col * 15;
                int y = std::min(2 + row * 8, SCR_H - 2);
                nds.TouchScreen((u16)x, (u16)y);
                int rc = run_frames(1);
                if (rc >= 0)
                    return rc;
            }
            nds.ReleaseScreen();
            return run_frames(4);
        }
        if (c == "until")
        {
            std::string want;
            for (size_t i = 0; i < l.a.size(); i++)
                want += (i ? " " : "") + l.a[i];
            for (long n = 0;; n++)
            {
                for (size_t i = g.snap_mark; i < g.snaps.size(); i++)
                    if (name_match(want, g.snaps[i]))
                        return run_frames(4); // let the screen settle and pass wait_release()
                if (n >= until_limit)
                    return finish(4, "timeout waiting for screen '" + want + "'");
                int rc = run_frames(1);
                if (rc >= 0)
                    return rc;
            }
        }
        if (c == "limit")
        {
            until_limit = arg(0, 30000);
            return -1;
        }
        if (c == "lid")
        {
            nds.SetLidClosed(!l.a.empty() && l.a[0] == "close");
            return -1;
        }
        if (c == "mic")
        {
            g.mic_level = (int)arg(0, 0);
            return -1;
        }
        if (c == "battery") // DSi: 0-15 as the power chip gives it, DS: 0 = low, 1 = fine
        {
            if (o.dsi)
                bptwl()->SetBatteryLevel((u8)arg(0, 15));
            else
                nds.SPI.GetPowerMan()->SetBatteryLevelOkay(arg(0, 1) != 0);
            return -1;
        }
        if ((c == "charger" || c == "power") && !o.dsi)
            return finish(2, "'" + c + "' needs a DSi (line " + std::to_string(l.no) + ")");
        if (c == "charger")
        {
            bptwl()->SetBatteryCharging(!l.a.empty() && l.a[0] == "on");
            return -1;
        }
        if (c == "power") // the POWER button, held for N frames
        {
            power_held = true;
            int rc = run_frames(arg(0, 10));
            power_held = false;
            if (rc >= 0)
                return rc;
            bptwl()->SetPowerButtonReleased((double)frames / 60);
            return run_frames(1);
        }
        if (c == "random")
            return random_user(arg(0, 100), (u32)arg(1, 1));
        if (c == "home")
            return go_home();
        if (c == "shot")
        {
            shot(l.a.empty() ? "shot" : l.a[0]);
            return -1;
        }
        if (c == "quit")
            return finish(0, "quit");
        return finish(2, "unknown command '" + c + "' (line " + std::to_string(l.no) + ")");
    }
};

int run_script(NDS &nds, const Options &o)
{
    std::vector<Line> lines;
    if (!o.script.empty())
        lines = load_script(o.script);
    return Runner(nds, o).run(lines);
}
