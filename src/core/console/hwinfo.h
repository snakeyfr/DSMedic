// DS Medic - raw hardware snapshot shared between the ARM7 and the ARM9.
//
// The ARM7 fills dm_arm7_info in main RAM when the ARM9 asks for it; the
// ARM9 adds its own registers to dm_hwinfo. The host simulator fills the
// same structures with synthetic values, so every decoder can be tested.
// SPDX-License-Identifier: MIT
#ifndef DM_HWINFO_H
#define DM_HWINFO_H

#include <stdbool.h>
#include <stdint.h>

#define DM_ARM7_MAGIC 0x49374D44u // "DM7I"

// FIFO commands (FIFO_USER_01). The ARM9 sends a dm_a7_req data message
// holding the address of a dm_arm7_info; the ARM7 fills it and replies with
// the sequence number.
enum
{
    DM_CMD_PROBE = 1,     // static identity: W_ID, PM, SCFG, JEDEC, CID...
    DM_CMD_RTC = 2,       // RTC status + date/time
    DM_CMD_BPTWL = 3,     // DSi power controller register dump
    DM_CMD_LED = 4,       // the power LED: 0 as always, 1 blinks slowly (DSi: red), 2 fast (DSi: blue)
    DM_CMD_TEMP = 5,      // TSC temperature (DS mode only)
    DM_CMD_PM = 6,        // power management registers
    // Repair Mode only:
    DM_CMD_RTC_WRITE = 7,   // data[0] status 1, data[1] status 2, data[2..8] BCD date/time;
                            // arg bit 0: reset the chip first (clears the power-loss flags)
    DM_CMD_NAND_FOOTER = 8, // DSi: 64-byte no$gba footer for a NAND backup file
    DM_CMD_RTC_TIME = 9,    // RTC date/time only: one quick read, for timing the clock's seconds
    DM_CMD_HOLD = 10,       // arg: 1 = something is being written, so the POWER button has to wait; 0 = done
    // the check for bad blocks:
    DM_CMD_NAND_STATUS = 11, // DSi: the NAND chip's answer to the last read. arg: 1 = that read failed
};

#define DM_A7_REQ_DATA 12
typedef struct
{
    uint32_t magic;
    uint32_t cmd;
    uint32_t arg;
    uint32_t addr;
    uint32_t seq;
    uint8_t data[DM_A7_REQ_DATA];
} dm_a7_req;

#define DM_BPTWL_NREGS 32
extern const uint8_t dm_bptwl_regs[DM_BPTWL_NREGS];

// The version of a DSi's main chip, from the upper half of its console ID:
// 1 = "CPU TWL", 2 = "CPU TWL A", 0 = not known.
uint8_t dm_dsi_chip_version(uint32_t id_high);

typedef struct dm_arm7_info
{
    uint32_t magic;
    uint32_t seq;
    uint32_t last_cmd;
    uint8_t dsi_mode;
    uint8_t pm_ok;
    uint8_t pm[8]; // SPI power management registers 0..5
    uint16_t wifi_id;
    uint16_t pad0;
    // DSi SCFG as seen from the ARM7
    uint8_t scfg_ok;
    uint8_t pad1;
    uint16_t scfg_rom7;
    uint16_t scfg_clk7;
    uint16_t scfg_jtag;
    uint32_t scfg_ext7;
    uint16_t scfg_mc;
    uint16_t scfg_card_insert_delay;
    uint16_t scfg_card_pwroff_delay;
    uint16_t scfg_wl;
    uint16_t scfg_op;
    uint16_t pad2;
    // SPI firmware flash
    uint32_t jedec; // 24-bit JEDEC ID (manufacturer << 16 | type << 8 | capacity)
    uint8_t fw_status;
    uint8_t fw_ok;
    // RTC
    uint8_t rtc_ok;
    uint8_t rtc_stat1, rtc_stat2;
    uint8_t rtc_dt[7]; // BCD: year, month, day, weekday, hour, minute, second
    uint8_t rtc_alarm1[3], rtc_alarm2[3];
    uint8_t rtc_adjust;
    uint8_t rtc_free;
    // DSi BPTWL (I2C 4Ah)
    uint8_t bptwl_ok;
    uint8_t bptwl[DM_BPTWL_NREGS];
    // TSC (DS mode only)
    uint8_t tsc_ok;
    int32_t tsc_temp; // 20.12 fixed point degrees Celsius
    uint16_t tsc_temp1, tsc_temp2;
    // DSi codec / eMMC / console ID
    uint8_t cdc_ok;
    uint8_t cid_ok;
    uint8_t cid[16]; // raw CID as returned by the controller (NAND crypto order)
    uint8_t cid_parsed_ok;
    uint8_t cid_parsed[16]; // big-endian MMC CID, CRC byte zeroed
    uint8_t consoleid_ok; // the console ID itself is never copied out,
    uint8_t chip_version; // only what it says about the main chip: dm_dsi_chip_version()
    uint32_t emmc_sectors;
    uint8_t emmc_status;
    uint8_t sd_status;
    uint8_t sd_cid_ok;
    uint8_t sd_cid[16]; // DSi SD slot card CID, big-endian
    uint32_t sd_sectors;
    uint32_t arm7_vcount_ticks;
    uint32_t arm7_frames;     // VBlank counter on the ARM7
    uint32_t fifo_errors;
    // DM_CMD_NAND_FOOTER only. Holds the console ID: it is written into the
    // NAND backup file (where restore tools need it) and wiped right after.
    uint8_t footer_ok;
    uint8_t footer[64];
    uint32_t nand_status; // DM_CMD_NAND_STATUS only: "Card status" of the MMC standard
} dm_arm7_info;

typedef struct dm_hwinfo
{
    bool dsi_mode;
    bool arm7_ok;
    dm_arm7_info a7;
    // ARM9 registers (DSi only)
    bool scfg9_ok;
    uint8_t scfg_rom9;
    uint16_t scfg_clk9;
    uint32_t scfg_ext9;
    uint16_t scfg_mc9;
    // memory
    uint32_t ram_bytes;       // detected main RAM size
    uint32_t heap_free;       // free heap
    uint32_t heap_total;      // total heap
    uint32_t stack_free;      // DTCM stack headroom (approx.)
    // emulator detection
    char emulator_id[17];     // what an emulator says it is ("no$gba v3.05"), "" on a console
    // NAND (DSi)
    bool nand_ok;
    uint32_t nand_sectors;
    bool nand_ncsd; // 3DS TWL NAND
    // boot
    char argv0[96];
    bool dldi_present;
    char dldi_name[48];
    char dldi_iotype[5];
    uint32_t dldi_features;
    // video/sound misc
    uint16_t powcnt1;
    uint16_t exmemcnt;
} dm_hwinfo;

#endif // DM_HWINFO_H
