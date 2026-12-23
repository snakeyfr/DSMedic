// DS Medic - which console this is, and what its chips say.
//
//   console.c    which console this is
//   chips.c      the registers of its chips, for System Info
//   chip_ids.c   what the NAND chip and the SD card say about themselves
// SPDX-License-Identifier: MIT
#ifndef DM_CONSOLE_H
#define DM_CONSOLE_H

#include "dm_common.h"
#include "firmware.h"
#include "hwinfo.h"
#include "report.h"

typedef enum
{
    DM_MODEL_UNKNOWN = 0,
    DM_MODEL_DS,          // original "Phat" DS
    DM_MODEL_DS_LITE,     // DS Lite
    DM_MODEL_IQUE_DS,     // iQue DS (China)
    DM_MODEL_IQUE_LITE,   // iQue DS Lite
    DM_MODEL_DSI,         // DSi / DSi XL
    DM_MODEL_3DS,         // 3DS/2DS family in DSi or DS mode
    DM_MODEL_DSI_FAMILY,  // DSi-family running in DS mode, exact model unknown
} dm_model;

typedef struct
{
    dm_model model;
    char name[40];         // "Nintendo DSi"
    char short_name[12];   // "DSi"
    bool dsi_mode;         // running with DSi extensions enabled
    bool dsi_family;       // hardware is DSi/3DS even if in DS mode
    bool is_3ds;
    bool cpu20;            // late original DS with the DS Lite power chip (brightness levels)
    bool retail;           // SCFG_OP says retail unit (DSi)
    bool dev_unit;
    int ram_mb;
    int cpu_mhz;
    // feature flags used by the menu and checks
    bool has_nand;         // DSi NAND accessible
    bool has_sd;           // DSi SD slot accessible
    bool has_cameras;
    bool has_bptwl;
    bool has_wpa;          // Wi-Fi with WPA/WPA2 (DSi mode)
    int backlight_levels;  // 2 (on/off), 4 (DS Lite) or 5 (DSi)
    bool battery_levels;   // true = 0..15 level, false = high/low only
    char emulator[24];     // non-empty when an emulator was detected
} dm_console;

void dm_console_identify(const dm_hwinfo *hw, const dm_fw_info *fw, dm_console *out);
// The 16 bytes at 04FFFA00h, where emulators write their name. "" when it is none: a console has zeros there.
void dm_emulator_id(const uint8_t raw[16], char out[17]);

// Decoders (all return static strings or fill buffers).
const char *dm_model_name(dm_model m);
const char *dm_region_name(int region); // HWINFO region byte 0..5
void dm_rtc_decode_datetime(const uint8_t dt[7], int *year, int *mon, int *day, int *wday, int *hour, int *min,
                            int *sec, bool *valid);
const char *dm_weekday_name(int wday);

typedef struct
{
    bool valid;
    uint8_t mid;      // manufacturer
    uint8_t oid;      // OEM / application
    char pnm[7];      // product name
    uint8_t prv;      // revision (BCD-ish major.minor)
    uint32_t psn;     // serial (never displayed in full)
    int month, year;  // manufacturing date
} dm_mmc_cid;

// Decodes an MMC CID given as 16 bytes in big-endian bit order (byte 0 =
// bits 127..120). dm_cid_from_raw converts the DSi controller order.
bool dm_cid_decode(const uint8_t be[16], dm_mmc_cid *out);
void dm_cid_from_raw(const uint8_t raw[16], uint8_t be[16]);
// The DSi eMMC's CID from the ARM7 data, whichever byte order it came in.
bool dm_emmc_cid(const dm_hwinfo *hw, dm_mmc_cid *out);
const char *dm_mmc_vendor(uint8_t mid);

// SD card CID (different field layout from MMC).
typedef struct
{
    bool valid;
    uint8_t mid;
    char oid[3];
    char pnm[6];
    uint8_t prv;
    uint32_t psn;
    int month, year;
} dm_sd_cid;

bool dm_sd_cid_decode(const uint8_t be[16], dm_sd_cid *out);
const char *dm_sd_vendor(uint8_t mid);
void dm_sdcard_describe(const dm_hwinfo *hw, dm_section *s, bool privacy);
void dm_sdcard_privacy(const dm_hwinfo *hw, dm_section *s, bool privacy); // hides or shows the serial in those lines

// System Info listing (unscored).
void dm_console_describe(const dm_hwinfo *hw, const dm_console *c, dm_section *s, bool privacy);
void dm_scfg_describe(const dm_hwinfo *hw, dm_section *s);
void dm_pm_describe(const dm_hwinfo *hw, const dm_console *c, dm_section *s);
void dm_bptwl_describe(const dm_hwinfo *hw, dm_section *s);
void dm_rtc_describe(const dm_hwinfo *hw, dm_section *s);
void dm_emmc_describe(const dm_hwinfo *hw, dm_section *s, bool privacy);

#endif // DM_CONSOLE_H
