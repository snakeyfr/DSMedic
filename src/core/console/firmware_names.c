// DS Medic - the names behind the numbers in the firmware chip: console types,
// colors, languages, Wi-Fi boards, and the chips themselves.
//
// Sources: GBATEK, and DS-Homebrew's dsbf_dump for the console types and for
// chips that do not state their size.
// SPDX-License-Identifier: MIT
#include "firmware.h"
#include "lang.h"

const char *dm_fw_console_type_name(uint8_t t)
{
    switch (t)
    {
        case 0xFF:
            return "Nintendo DS";
        case 0x20:
            return "Nintendo DS Lite";
        case 0x57:
            return "Nintendo DSi/3DS";
        case 0x43:
            return "iQue DS";
        case 0x63:
            return "iQue DS Lite";
        case 0x35:
            return "Nintendo DS Lite (Korea)";
        case 0x00:
            return "Nintendo DS (prototype)";
        case 0x01:
            return "Nintendo DS Lite (kiosk)";
        default:
            return "Unknown";
    }
}

const char *dm_color_name(uint8_t c)
{
    static const char *names[16] = { "Gray",       "Brown",     "Red",       "Pink",        "Orange",
                                      "Yellow",     "Lime",      "Green",     "Dark green",  "Sea green",
                                      "Light blue", "Blue",      "Dark blue", "Dark purple", "Purple",
                                      "Magenta" };
    return c < 16 ? names[c] : "Unknown";
}

const char *dm_language_name(uint8_t l)
{
    static const char *names[8] = { "Japanese", "English", "French",  "German",
                                    "Italian",  "Spanish", "Chinese", "Korean" };
    return l < 8 ? names[l] : "Unknown";
}

const char *dm_wifi_board_name(uint8_t b)
{
    switch (b)
    {
        case 1:
            return "DWM-W015 (DSi)";
        case 2:
            return "DWM-W024 (DSi)";
        case 3:
            return "DWM-W028 (3DS)";
        default:
            return "Unknown";
    }
}

// The Wi-Fi configuration's version, which goes with the Wi-Fi module.
const char *dm_wifi_cfg_name(uint8_t version)
{
    switch (version)
    {
        case 0:
            return "DS, firmware v1 to v4";
        case 3:
            return "DS, firmware v5";
        case 5:
            return "DS Lite, firmware v6 and v7";
        case 6:
            return "DS Lite, DWM-W006";
        case 15:
            return "DSi, DWM-W015";
        case 24:
            return "DSi, DWM-W024";
        case 34:
            return "New 3DS";
        default:
            return "Unknown";
    }
}

const char *dm_jedec_vendor(uint8_t id)
{
    switch (id)
    {
        case 0x20:
            return "ST/Numonyx/Micron";
        case 0xC2:
            return "Macronix";
        case 0x62:
            return "Sanyo/ON Semi";
        case 0x1F:
            return "Atmel/Adesto";
        case 0xEF:
            return "Winbond";
        case 0xBF:
            return "SST/Microchip";
        case 0x9D:
            return "ISSI/PMC";
        case 0x01:
            return "Spansion/Cypress";
        case 0x37:
            return "AMIC";
        case 0x8C:
            return "ESMT";
        case 0xC8:
            return "GigaDevice";
        case 0x00:
        case 0xFF:
            return "No response";
        default:
            return "Unknown vendor";
    }
}

const char *dm_fw_chip(uint32_t jedec, unsigned *kb)
{
    static const struct
    {
        uint32_t id, mask;
        uint16_t kb;
        const char *name;
    } k_chips[] = {
        { 0x204012, 0xFFFFFF, 256, "ST M45PE20" },
        { 0x205012, 0xFFFFFF, 256, "ST M35PE20" },
        { 0x208013, 0xFFFFFF, 512, "ST M25PE40" },
        { 0x204011, 0xFFFFFF, 128, "ST M45PE10" },
        // the third byte of these two is not their size
        { 0x621100, 0xFFFF00, 512, "Sanyo LE25FW403A" },
        { 0x621600, 0xFFFF00, 256, "Sanyo LE25FW203T" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_chips); i++)
    {
        if ((jedec & k_chips[i].mask) == k_chips[i].id)
        {
            *kb = k_chips[i].kb;
            return k_chips[i].name;
        }
    }
    // the third byte of most chips is their size as a power of two
    unsigned cap = jedec & 0xFF;
    *kb = cap >= 10 && cap <= 24 ? 1u << (cap - 10) : 0;
    return dm_jedec_vendor((uint8_t)(jedec >> 16));
}
