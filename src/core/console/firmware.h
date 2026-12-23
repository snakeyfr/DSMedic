// DS Medic - NDS/DSi SPI firmware flash parser (header, Wi-Fi calibration,
// access point slots and the two user-settings copies).
//
//   firmware.c         reads it
//   firmware_check.c   checks it
//   firmware_info.c    shows it in System Info
//   firmware_names.c   the names behind its numbers
// SPDX-License-Identifier: MIT
#ifndef DM_FIRMWARE_H
#define DM_FIRMWARE_H

#include "dm_common.h"
#include "report.h"

typedef struct
{
    bool present;      // copy readable
    bool crc_ok;       // base CRC16 (0x00..0x6F)
    bool ext_present;  // extended settings (0x74 == 1)
    bool ext_crc_ok;   // CRC16 of 0x74..0xFD
    uint16_t counter;  // update counter (0x70)
    uint16_t crc_stored, crc_calc;
} dm_us_copy;

typedef struct
{
    uint16_t version;
    uint8_t color;
    uint8_t birth_month, birth_day;
    char name[11];
    char message[27];
    uint8_t alarm_hour, alarm_min;
    bool alarm_on;
    uint16_t cal_adc_x1, cal_adc_y1, cal_adc_x2, cal_adc_y2;
    uint8_t cal_px1, cal_py1, cal_px2, cal_py2;
    uint16_t flags;
    uint8_t language;      // effective language (extended if present)
    uint8_t base_language; // flags bits 0-2
    bool gba_bottom;
    uint8_t brightness; // DS Lite power-on brightness 0..3
    bool autoboot;
    bool settings_lost;
    bool userinfo_ok, language_ok; // the first-time setup asked for these
    uint8_t year;
    uint8_t rtc_adjust;
    int32_t rtc_offset;
    uint16_t lang_mask; // extended settings
} dm_user_settings;

typedef struct
{
    bool configured; // status != 0xFF
    bool crc_ok;
    bool ext_crc_ok; // DSi extended slots only
    bool extended;   // DSi slot 4-6
    uint8_t status;  // 0x00 normal, 0x01 AOSS, 0xFF unused
    uint8_t wep_mode; // 0 none, 1-3 a key in hex, 5-7 the same key sizes as text
    uint8_t security; // extended: WPA mode
    char ssid[33];
    uint8_t ip[4], gateway[4], dns1[4], dns2[4];
    uint8_t subnet_bits;
    uint16_t mtu;
} dm_ap_slot;

typedef struct
{
    bool valid;          // header looked sane
    uint32_t size;       // firmware size in bytes (from settings offset)
    uint32_t user_off;   // offset of user settings copy 0
    uint8_t console_type;
    uint8_t build[5]; // BCD minute, hour, day, month, year
    bool build_valid;
    char version[24];
    char ident[5]; // header 0x08..0x0B
    uint16_t boot_crc, gui_crc, data_crc;
    bool flashme;
    bool generated_by_emulator; // ident "MELN"
    bool dsi_family_fw;          // 0x57 console type or DSi Wi-Fi version
    // Wi-Fi calibration block
    uint16_t wifi_len, wifi_crc_stored, wifi_crc_calc;
    bool wifi_crc_ok;
    uint8_t wifi_version;
    uint8_t mac[6];
    uint16_t channels;
    uint8_t rf_type, rf_bits, rf_entries;
    uint8_t wifi_board, wifi_flash;
    // user settings
    dm_us_copy copy[2];
    int active; // -1 = none valid
    dm_user_settings us;
    // access points
    dm_ap_slot ap[6];
    int n_ap; // 3 on DS, 6 on DSi
} dm_fw_info;

// Parses a full firmware image (fw may be the complete dump; size = bytes
// available). Returns false if the header is unusable.
bool dm_fw_parse(const uint8_t *fw, uint32_t size, dm_fw_info *out);

// Whether a console of the DSi family is a 3DS or 2DS: its firmware chip is
// like a DSi's, but with the settings of another Wi-Fi module.
bool dm_fw_is_3ds(const dm_fw_info *fi);

// Quick look for the colour theme and the language, before the full firmware
// is read: the user settings offset from the first 0x40 bytes (0 if out of
// range), and the favourite colour (0..15) and the language number (0..7) from
// the 512 bytes of user settings there (-1 if neither copy is valid).
uint32_t dm_fw_user_offset(const uint8_t hdr[0x40]);
// How many bytes to read for the whole firmware, from the chip's ID and the
// first 0x40 bytes: 128, 256 or 512 KB.
uint32_t dm_fw_read_size(uint32_t jedec, const uint8_t hdr[0x40]);
int dm_fw_quick_color(const uint8_t us[0x200]);
int dm_fw_quick_language(const uint8_t us[0x200]);

const char *dm_fw_console_type_name(uint8_t t);
const char *dm_color_name(uint8_t c);
const char *dm_language_name(uint8_t l);
const char *dm_wifi_board_name(uint8_t b);
const char *dm_wifi_cfg_name(uint8_t version);
const char *dm_jedec_vendor(uint8_t id);
// The flash chip by its JEDEC ID: its type (or its maker, when the type is not
// known) and its size in KB (0 when not known).
const char *dm_fw_chip(uint32_t jedec, unsigned *kb);

// Health check of the firmware: CRCs, copies, settings flags, calibration.
void dm_fw_check(const dm_fw_info *fi, dm_section *s);
// Detailed listing for the System Info page (no scoring).
void dm_fw_describe(const dm_fw_info *fi, dm_section *s, bool privacy);
// Wi-Fi configuration listing (MAC, channels, AP slots).
void dm_fw_describe_wifi(const dm_fw_info *fi, dm_section *s, bool privacy);

// Touch calibration sanity: returns 0 good, 1 suspicious, 2 broken.
int dm_fw_calibration_quality(const dm_user_settings *us, char *why, size_t whylen);

#endif // DM_FIRMWARE_H
