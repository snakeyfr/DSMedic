// DS Medic - which console is this? Reads its hardware and settings at the
// start and works out the model, the motherboard and the card. Also what
// cannot be done here, and why, and the privacy mode.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdlib.h>
#include <string.h>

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

static const char *const k_sec_ids[SEC_COUNT] = {
    "nand", "firmware", "storage", "speed", "power", "clock", "memory", "touch",
    "input", "display", "audio", "camera", "wifi", "network", "setup", "slots", "extra",
};
static const char *const k_sec_titles[SEC_COUNT] = {
    "NAND Health",      "Firmware & Settings", "Storage / SD Card", "Storage Speed", "Battery & Power",
    "Clock (RTC)",      "Memory Test",         "Touch Screen",      "Buttons & Hinge", "Display",
    "Audio",            "Cameras",             "Wi-Fi Scan",        "Network",       "Setup Check",
    "Slot-1 / Slot-2",  "More Tests",
};
static const int k_sec_weights[SEC_COUNT] = { 25, 15, 12, 4, 10, 8, 10, 8, 8, 4, 4, 4, 4, 3, 6, 0, 4 };

// ---------------------------------------------------------------------------
// identification

void app_identify(void)
{
    for (int i = 0; i < SEC_COUNT; i++)
        sec_init(&A.sec[i], k_sec_ids[i], k_sec_titles[i], k_sec_weights[i]);
    sec_init(&A.repairs, "repairs", "Repair Mode", 0);
    plat_hwinfo(&A.hw);
    dm_dldi_info dl;
    plat_dldi(&dl);
    // in DSi mode with no card at all, the empty driver is not a flashcart's fault either
    dm_flashcart_identify(&dl, app_on_dsi_sd() || (A.hw.dsi_mode && !plat_root()[0] && !dm_dldi_patched(&dl)), &A.fc);
    A.fc.ds_only = DM_DS_ONLY;

    uint8_t hdr[0x40] = { 0 };
    plat_firmware_read(0, hdr, sizeof(hdr));
    uint32_t size = dm_fw_read_size(A.hw.arm7_ok && A.hw.a7.fw_ok ? A.hw.a7.jedec : 0, hdr);
    free(A.fw);
    A.fw = malloc(size);
    A.fw_size = size;
    A.fw_read_ok = A.fw && plat_firmware_read(0, A.fw, size);
    memset(&A.fwi, 0, sizeof(A.fwi));
    if (A.fw_read_ok)
        dm_fw_parse(A.fw, size, &A.fwi);
    dm_console_identify(&A.hw, A.fw_read_ok ? &A.fwi : NULL, &A.con);
    // What only a DSi has (NAND, cameras, SD slot) is switched off in DS mode, and not in the Flashcart build:
    // run the stripped-down Basic Health Check there.
    A.basic = !app_dsi();
    // The serial number (read-only, from the NAND) tells a DSi from a DSi XL,
    // and the Wi-Fi module byte tells the board revision.
    if (app_dsi())
        app_identity();
    app_board_update();
    battery_load_log();
    A.identified = true;
}

void app_board_update(void)
{
    const char *serial = NULL;
    if (A.ident_serial[0])
        serial = A.ident_serial;
    else if (A.nand && A.nand_done && A.nand->hwinfo_ok && A.nand->serial[0])
        serial = A.nand->serial;
    dm_board_guess(&A.con, A.fw_read_ok ? &A.fwi : NULL, &A.hw, serial, &A.board);
    dm_console_refine(&A.con, &A.board);
}

// ---------------------------------------------------------------------------
// privacy mode

void app_privacy(bool on)
{
    A.privacy = on;
    A.info_built = false; // System Info is made again when it is needed
    if (A.nand_done && A.info[INFO_NAND].ran)
        nand_page();
    dm_sdcard_privacy(&A.hw, &A.sec[SEC_STORAGE], on);
    wifi_scan_again();
    net_results_again();
}

// ---------------------------------------------------------------------------
// identity

void app_identity(void)
{
    if (A.ident_done)
        return;
    A.ident_done = true;
    A.ident_region = -1;
    if (!app_dsi())
        return;
    if (A.nand && A.nand_done && A.nand->hwinfo_ok)
    {
        dm_strlcpy(A.ident_serial, A.nand->serial, sizeof(A.ident_serial));
        dm_strlcpy(A.ident_sysver, A.nand->sysver, sizeof(A.ident_sysver));
        A.ident_region = A.nand->region;
        return;
    }
    const dm_blockdev *bd = plat_bd_nand();
    dm_nand_ident id;
    if (bd && dm_nand_identity(bd, &id))
    {
        if (id.hwinfo_ok)
        {
            dm_strlcpy(A.ident_serial, id.serial, sizeof(A.ident_serial));
            A.ident_region = id.region;
        }
        dm_strlcpy(A.ident_sysver, id.sysver, sizeof(A.ident_sysver));
        A.ident_settings = id.settings_ok;
        A.ident_language = id.language;
        A.ident_color = id.color;
    }
    else if (bd)
        app_error("Console identity could not be read from the NAND");
    if (A.identified)
        app_board_update();
}
