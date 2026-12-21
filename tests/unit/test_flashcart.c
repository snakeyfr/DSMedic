// DS Medic - flashcart tests: finding the card from its DLDI driver (names
// and io types of real drivers) and the "not possible on this card" answers.
// SPDX-License-Identifier: MIT
#include "tt.h"

#include "flashcart.h"

static dm_flashcart fc_of(const char *name, const char *io, uint32_t features)
{
    dm_dldi_info d;
    memset(&d, 0, sizeof(d));
    d.present = true;
    dm_strlcpy(d.name, name, sizeof(d.name));
    memcpy(d.io_type, io, 4);
    d.features = features;
    dm_flashcart fc;
    dm_flashcart_identify(&d, &fc);
    return fc;
}

static void test_fc_identify(void)
{
    static const struct
    {
        const char *driver, *io;
        uint32_t feat;
        const char *model;
    } k[] = {
        { "DSpico", "PICO", 0x23, "DSpico" },
        { "R4(DS) - Revolution for DS (v3)", "R4TF", 0x23, "Original R4 / M3 Simply" },
        { "Acekard AK2 (v2)", "RPGS", 0x23, "Acekard 2 / 2i (or a clone)" },
        { "Acekard RPG SD (v2)", "RPGS", 0x23, "Acekard RPG" },
        { "Acekard RPG DISK", "RPGN", 0x23, "Acekard RPG" },
        { "TTCARD IO Library", "TTIO", 0x23, "DSTT (or a clone)" },
        { "R4iTT - Revolution for DS", "TTIO", 0x23, "R4iTT (DSTT clone)" },
        { "DSTWO(Slot-1)", "DSI2", 0x23, "SuperCard DSTWO" },
        { "DSONE (Slot-1)", "SCDS", 0x23, "SuperCard DSONE" },
        { "EZ-Flash Parallel", "EZ5N", 0x23, "EZ-Flash Parallel" },
        { "EZ-Flash Vi", "EZ5i", 0x23, "EZ-Flash Vi" },
        { "R4iDSN (v2)", "R4i ", 0x23, "R4iDSN" },
        { "Ace3DS+", "ACEP", 0x23, "Ace3DS+ (or a clone)" },
        { "M3DS Real (SD Card)", "M3DS", 0x23, "M3 DS Real / M3i Zero" },
        { "CycloDS Evolution v1.3", "CEVO", 0x23, "CycloDS Evolution / iEvolution" },
        { "Mati DLDI based on CCITT table", "Mati", 0x23, "iSmart Premium" },
        { "G6 Lite DLDI V0.19", "g6fl", 0x13, "G6 DS Real / G6 Lite" },
        { "SuperCard (SD Card)", "SCSD", 0x13, "SuperCard (slot-2)" },
        { "EZ Flash 4 (SD Card)", "EZSD", 0x13, "EZ-Flash IV / 3-in-1" },
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k); i++)
    {
        dm_flashcart fc = fc_of(k[i].driver, k[i].io, k[i].feat);
        CHECK(fc.present && fc.patched);
        CHECK(fc.model != NULL);
        CHECK_STR(fc.name, k[i].model);
    }
    // the slot comes from the driver's own bits
    CHECK(fc_of("G6 Lite DLDI V0.19", "g6fl", 0x13).slot2);
    CHECK(!fc_of("G6 DS DLDI V0.19", "g6fl", 0x23).slot2);
    CHECK(fc_of("SuperCard (SD Card)", "SCSD", 0x13).slot2);
    CHECK(fc_of("SuperCard (SD Card)", "SCSD", 0x00).slot2 == false); // unpatched: no slot
    // only the DSpico starts apps in DSi mode
    CHECK(fc_of("DSpico", "PICO", 0x23).dsi_mode);
    CHECK(!fc_of("TTCARD IO Library", "TTIO", 0x23).dsi_mode);
    // an unlisted card keeps its driver's name and abilities
    dm_flashcart u = fc_of("Brand New Card", "BNC1", 0x23);
    CHECK(u.model == NULL);
    CHECK_STR(u.name, "Brand New Card");
    CHECK(u.can_read && u.can_write && !u.slot2);
    // the empty default driver
    dm_flashcart e = fc_of("Default (No interface)", "DLDI", 0x00);
    CHECK(e.present && !e.patched && !e.can_read && !e.can_write);
    // no driver at all (the DSi's own SD card)
    dm_dldi_info none;
    memset(&none, 0, sizeof(none));
    dm_flashcart n;
    dm_flashcart_identify(&none, &n);
    CHECK(!n.present);
    dm_flashcart_identify(NULL, &n);
    CHECK(!n.present);
    // every model has a name and an io type of 4 characters per entry
    int count;
    const dm_fc_model *m = dm_fc_models(&count);
    CHECK(count >= 40);
    for (int i = 0; i < count; i++)
    {
        CHECK(m[i].name && m[i].name[0] && strlen(m[i].name) < 48);
        size_t l = strlen(m[i].io);
        CHECK(l % 5 == 4);
        for (size_t p = 4; p < l; p += 5)
            CHECK(m[i].io[p] == '|');
    }
}

static void test_fc_cannot(void)
{
    char why[320];
    dm_flashcart r4 = fc_of("R4(DS) - Revolution for DS (v3)", "R4TF", 0x23);
    dm_flashcart pico = fc_of("DSpico", "PICO", 0x23);
    dm_flashcart ro = fc_of("NEO Flash MK5 (NAND Flash)", "MK5N", 0x21);
    dm_flashcart sc = fc_of("SuperCard (SD Card)", "SCSD", 0x13);
    dm_flashcart unp = fc_of("Default (No interface)", "DLDI", 0x00);
    dm_flashcart none;
    memset(&none, 0, sizeof(none));

    // writing
    CHECK(!dm_flashcart_cannot(&r4, DM_NEED_WRITE, true, false, why, sizeof(why)));
    CHECK_STR(why, "");
    CHECK(dm_flashcart_cannot(&ro, DM_NEED_WRITE, false, false, why, sizeof(why)));
    CHECK(strstr(why, "can only read") && strstr(why, "Use a supported card"));
    CHECK(dm_flashcart_cannot(&unp, DM_NEED_WRITE, false, false, why, sizeof(why)));
    CHECK(strstr(why, "dlditool") != NULL);
    CHECK(!dm_flashcart_cannot(&none, DM_NEED_WRITE, true, true, why, sizeof(why)));

    // DSi mode
    CHECK(!dm_flashcart_cannot(&pico, DM_NEED_DSI, true, true, why, sizeof(why)));
    CHECK(dm_flashcart_cannot(&r4, DM_NEED_DSI, true, false, why, sizeof(why)));
    CHECK(strstr(why, "Not possible on your Original R4") && strstr(why, "Use a supported card: a DSpico"));
    CHECK(dm_flashcart_cannot(&pico, DM_NEED_DSI, true, false, why, sizeof(why)));
    CHECK(strstr(why, "Your DSpico can start apps in DSi mode") != NULL);
    CHECK(dm_flashcart_cannot(&none, DM_NEED_DSI, true, false, why, sizeof(why)));
    CHECK(strstr(why, "TWiLight Menu++") != NULL);
    CHECK(dm_flashcart_cannot(&r4, DM_NEED_DSI, false, false, why, sizeof(why)));
    CHECK(strstr(why, "only a DSi") != NULL);

    // the GBA slot
    CHECK(!dm_flashcart_cannot(&r4, DM_NEED_SLOT2, false, false, why, sizeof(why)));
    CHECK(dm_flashcart_cannot(&sc, DM_NEED_SLOT2, false, false, why, sizeof(why)));
    CHECK(strstr(why, "SuperCard (slot-2) sits in the GBA slot") != NULL);
    CHECK(dm_flashcart_cannot(&r4, DM_NEED_SLOT2, true, false, why, sizeof(why)));

    // every answer fits a report line and a message box
    dm_flashcart longest = fc_of("Datel Slot-1 (SDHC) with a very long driver name", "GMTF", 0x21);
    CHECK(dm_flashcart_cannot(&longest, DM_NEED_WRITE, false, false, why, sizeof(why)));
    CHECK(strlen(why) < 400 - 1);
    CHECK(strlen(why) + 1 < sizeof(why));
}

const tt_case flashcart_tests[] = {
    TT_CASE(test_fc_identify),
    TT_CASE(test_fc_cannot),
    { NULL, NULL },
};
