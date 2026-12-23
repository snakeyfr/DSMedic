// DS Medic - battery and power checks, battery runtime test analysis.
// SPDX-License-Identifier: MIT
#ifndef DM_POWER_H
#define DM_POWER_H

#include "console.h"
#include "dm_common.h"
#include "report.h"

typedef struct
{
    bool valid;
    uint8_t raw;        // getBatteryLevel() value
    uint8_t level;      // 0..15
    bool charging;      // charger connected
    bool ds_style;      // only high/low available
    // Not known (-1) on a DSi that is charging: its gauge then moves towards
    // full, whatever the battery holds (GBATEK, "BPTWL Chip").
    int bars;           // 0..4 (DSi icon), DS: 4 high / 1 low
    int percent_approx; // coarse
} dm_battery;

void dm_battery_decode(uint8_t raw, bool dsi_mode, dm_battery *b);

// Before anything is written to the NAND: the charger is connected, or the
// battery has at least this much. The gauge only has steps, so that is 3 of
// its 4 bars.
#define DM_NAND_POWER_PCT 70
bool dm_battery_ok_for_nand(const dm_battery *b);

// Battery runtime log, stored as CSV on the SD card while the test runs:
//   # DSMedic battery log v1,<model>,<backlight>,<dsi_mode>
//   <seconds>,<raw level>,<charging>
#define DM_BATTLOG_MAX 1024
typedef struct
{
    uint16_t t_min10; // time in 6-second units (0.1 min)
    uint8_t level;
    uint8_t charging;
} dm_batt_sample;

typedef struct
{
    char model[12];
    int backlight;
    bool dsi_mode;
    bool finished; // test stopped by the user (not by power loss)
    int n;
    dm_batt_sample s[DM_BATTLOG_MAX];
} dm_battlog;

typedef struct
{
    bool have_result;
    bool complete;        // reached low battery or power loss
    uint32_t runtime_min; // from full to low (or to power loss)
    uint32_t nominal_min;
    int health_pct;       // runtime vs nominal, 0..120
    char basis[48];
} dm_batt_health;

bool dm_battlog_parse(const char *text, dm_battlog *log);
int dm_battlog_format_header(char *out, size_t len, const char *model, int backlight, bool dsi_mode);
int dm_battlog_format_sample(char *out, size_t len, uint32_t seconds, uint8_t raw, bool charging);
void dm_battlog_analyze(const dm_battlog *log, dm_batt_health *h);
uint32_t dm_nominal_runtime_min(const char *model, int backlight, bool dsi_mode);

void dm_power_check(const dm_battery *b, const dm_batt_health *h, const dm_hwinfo *hw, const dm_console *c,
                    dm_section *s);

#endif // DM_POWER_H
