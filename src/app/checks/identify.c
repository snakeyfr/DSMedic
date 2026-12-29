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

static const struct
{
    const char *id, *title;
} k_secs[SEC_COUNT] = {
    [SEC_NAND] = { "nand", "NAND Health" },
    [SEC_FIRMWARE] = { "firmware", "Firmware & Settings" },
    [SEC_STORAGE] = { "storage", "Storage / SD Card" },
    [SEC_SPEED] = { "speed", "Storage Speed" },
    [SEC_POWER] = { "power", "Battery & Power" },
    [SEC_CLOCK] = { "clock", "Clock (RTC)" },
    [SEC_MEMORY] = { "memory", "Memory Test" },
    [SEC_CHIPS] = { "chips", "Chip Test" },
    [SEC_TOUCH] = { "touch", "Touch Screen" },
    [SEC_INPUT] = { "input", "Buttons & Hinge" },
    [SEC_DISPLAY] = { "display", "Display" },
    [SEC_HINGE] = { "hinge", "Hinge Cable" },
    [SEC_AUDIO] = { "audio", "Audio" },
    [SEC_LOOP] = { "loop", "Speakers & Microphone" },
    [SEC_CAMERA] = { "camera", "Cameras" },
    [SEC_WIFI] = { "wifi", "Wi-Fi Scan" },
    [SEC_NETWORK] = { "network", "Network" },
    [SEC_SETUP] = { "setup", "Setup Check" },
    [SEC_SLOTS] = { "slots", "Slot-1 / Slot-2" },
    [SEC_DRIFT] = { "drift", "Clock Accuracy" },
    [SEC_STRESS] = { "stress", "Stress Test" },
};

// ---------------------------------------------------------------------------
// identification

void app_identify(void)
{
    for (int i = 0; i < SEC_COUNT; i++)
        sec_init(&A.sec[i], k_secs[i].id, k_secs[i].title);
    sec_init(&A.repairs, "repairs", "Repair Mode");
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
    // The serial number in the NAND tells a DSi from a DSi XL.
    if (app_dsi())
        app_identity();
    app_board_update();
    battery_load_log();
    A.identified = true;
}

void app_board_update(void)
{
    const char *serial = A.ident_serial, *made = A.ident_made;
    if (!serial[0] && A.nand && A.nand_done && A.nand->hwinfo_ok)
    {
        serial = A.nand->serial;
        made = A.nand->made;
    }
    dm_board_guess(&A.con, A.fw_read_ok ? &A.fwi : NULL, &A.hw, serial, made, &A.board);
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
        dm_strlcpy(A.ident_made, A.nand->made, sizeof(A.ident_made));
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
        dm_strlcpy(A.ident_made, id.made, sizeof(A.ident_made));
        A.ident_settings = id.settings_ok;
        A.ident_language = id.language;
        A.ident_color = id.color;
    }
    else if (bd)
        app_error("Console identity could not be read from the NAND");
    if (A.identified)
        app_board_update();
}
