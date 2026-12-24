// DS Medic - evaluation of the interactive hardware tests: buttons and lid
// switch, microphone and cameras.
// SPDX-License-Identifier: MIT
#ifndef DM_IOTESTS_H
#define DM_IOTESTS_H

#include "dm_common.h"
#include "report.h"

// ---- buttons ---------------------------------------------------------------
// Button i is bit i of the key state (libnds layout).
enum
{
    DM_BTN_A = 0,
    DM_BTN_B,
    DM_BTN_SELECT,
    DM_BTN_START,
    DM_BTN_RIGHT,
    DM_BTN_LEFT,
    DM_BTN_UP,
    DM_BTN_DOWN,
    DM_BTN_R,
    DM_BTN_L,
    DM_BTN_X,
    DM_BTN_Y,
    DM_BTN_COUNT
};
#define DM_BTN_LID_BIT 13
// Every switch bounces: its contact opens and closes a few times when it is
// pressed or let go. Data sheets of new push buttons allow 5 ms (Omron B3F,
// https://omronfs.omron.com/en_US/ecb/products/pdf/en-b3f.pdf) to 10 ms (C&K
// PTS645, https://www.farnell.com/datasheets/2631234.pdf), so that much is not
// counted. See also Jack Ganssle, "A
// Guide to Debouncing".
#define DM_BOUNCE_MIN_US 10000u
// Up to this long after a release, a new contact is taken for the switch and
// not for the finger. DS Medic's own limit: the fastest known button mashing is
// about 16 presses a second (https://en.wikipedia.org/wiki/Takahashi_Meijin),
// so 62 ms for each press and release.
#define DM_CHATTER_US 25000u
// Read as pressed for this long, and never let go.
#define DM_STUCK_MS 15000u

typedef struct
{
    uint16_t presses; // genuine presses
    uint16_t chatter; // new contacts right after a release
    bool down;
    bool seen;     // pressed at least once (after the test started)
    bool released; // released after a press
    bool held_at_start;
    uint32_t last_release_us;
    uint32_t press_start_us;
    uint32_t longest_hold_ms;
} dm_btn_stat;

typedef struct
{
    dm_btn_stat b[DM_BTN_COUNT];
    uint32_t state;
    uint32_t t_start_us, t_last_us;
    uint32_t samples;
    uint16_t opposite_lr, opposite_ud; // times that both sides of the D-pad were on
    bool lid_closed;
    bool lid_closed_at_start;
    uint16_t lid_closes; // close+open cycles
} dm_btn_test;

void dm_btn_init(dm_btn_test *t, uint32_t state, uint32_t now_us);
// state: key bits; valid: which bits of 'state' this sample measured (fast
// ARM9 register samples only see A/B/SELECT/START/D-pad/R/L).
void dm_btn_feed(dm_btn_test *t, uint32_t state, uint32_t valid, uint32_t now_us);
int dm_btn_tested(const dm_btn_test *t); // buttons pressed and released
const char *dm_btn_name(int i);
// user_pressed_missing: the user said they pressed the buttons that never
// registered (so those are dead rather than untested).
void dm_btn_report(const dm_btn_test *t, bool user_pressed_missing, bool lid_tested, dm_section *s);

// ---- microphone --------------------------------------------------------------
typedef struct
{
    bool started;    // capture worked
    int quiet_rms, quiet_peak; // ambient (user silent)
    int loud_rms, loud_peak;   // user blowing / speaking
    int readings;
} dm_mic_result;

// The microphone works when a sound is at least twice as loud as the quiet
// before it. DS Medic's own limit.
#define DM_MIC_RISE_DB10 60
void dm_mic_report(const dm_mic_result *m, dm_section *s);
// 20*log10(num/den) in tenths of a dB (integer only), den > 0.
int dm_db20_10(uint32_t num, uint32_t den);

// ---- cameras -------------------------------------------------------------------
typedef struct
{
    bool tested;
    bool present;   // the camera answered its init/select
    int frames;     // complete frames received
    uint32_t ms;    // time window for 'frames'
    int mean_luma;  // 0..255 of the last frame
    int sd_luma;    // standard deviation
    int min_luma, max_luma;
    int user_ok;    // 1 looked right, 0 looked wrong, -1 not asked
} dm_cam_result;

void dm_cam_frame_stats(const uint16_t *px, int w, int h, dm_cam_result *r);
void dm_cam_report(const dm_cam_result *inner, const dm_cam_result *outer, dm_section *s);

#endif // DM_IOTESTS_H
