// DS Medic - boot protection for NAND repairs.
//
// A NAND repair that is stopped by a power cut is undone the next time DS
// Medic starts. So that it does start, the TWiLight Menu++ edition (run from
// the DSi's SD card) can turn on TWiLight Menu++'s autorun for itself while
// the repair runs: TWiLight then starts DS Medic at power-on (holding B
// skips it). The settings file is saved byte for byte first and put back
// right after the repair, or at the next start if the power failed.
//
// Elsewhere (the Flashcart edition, or TWiLight from a flashcart) this is not
// possible safely, so DS Medic only recommends Unlaunch, which can start the
// console from the SD card even when the NAND does not boot.
// SPDX-License-Identifier: MIT
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TWLM_MAX (64 * 1024)
#define BACKUP_NAME "twlm_settings.bak"

static bool g_on; // autorun is on for this repair

static void twlm_path(char *out, size_t len)
{
    snprintf(out, len, "%s_nds/TWiLightMenu/settings.ini", plat_root());
}

// Whole file, NUL-terminated. NULL if missing or too big.
static char *read_all(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    char *b = malloc(TWLM_MAX + 1);
    size_t n = b ? fread(b, 1, TWLM_MAX + 1, f) : 0;
    bool err = ferror(f) != 0;
    fclose(f);
    if (!b || err || n > TWLM_MAX)
    {
        free(b);
        return NULL;
    }
    b[n] = 0;
    *len = n;
    return b;
}

// Writes the file and reads it back.
static bool write_verified(const char *path, const char *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    bool ok = fwrite(data, 1, len, f) == len;
    if (fclose(f) != 0)
        ok = false;
    if (!ok)
        return false;
    size_t rl = 0;
    char *back = read_all(path, &rl);
    ok = back && rl == len && memcmp(back, data, len) == 0;
    free(back);
    return ok;
}

// TWiLight Menu++'s autorun can be used for this start.
static bool autorun_possible(void)
{
    char p[DM_PATH_MAX];
    twlm_path(p, sizeof(p));
    FILE *f;
    if (!A.hw.dsi_mode || !app_on_dsi_sd() || !dm_twlm_path_ok(A.hw.argv0) || !(f = fopen(p, "rb")))
        return false;
    fclose(f);
    return true;
}

// Puts the saved settings back. true when nothing is left to do.
static bool restore(void)
{
    char bk[DM_PATH_MAX], p[DM_PATH_MAX];
    if (!repair_path(BACKUP_NAME, bk, sizeof(bk)))
        return true;
    size_t len = 0;
    char *saved = read_all(bk, &len);
    if (!saved)
        return true; // no backup: nothing was changed
    twlm_path(p, sizeof(p));
    bool ok = write_verified(p, saved, len);
    free(saved);
    if (ok)
        remove(bk);
    return ok;
}

static void recommend(void)
{
    bool unl = A.nand_done && A.nand && A.nand->unl.installed;
    if (unl)
        msg_box("Boot protection",
                "Unlaunch is installed: if the NAND stops the console from starting, hold A and B while switching "
                "on to get Unlaunch's menu, and start DS Medic from the SD card.\n\nIf the power fails during the "
                "repair, start DS Medic again: it undoes the repair first.");
    else
        msg_box("Boot protection",
                "Recommended: install Unlaunch before repairing the NAND, so the console can start from the SD "
                "card even if the NAND stops it from starting.\n\nIf the power fails during the repair, start DS "
                "Medic again: it undoes the repair first.");
}

bool bootguard_begin(void)
{
    g_on = false;
    if (!autorun_possible())
    {
        recommend();
        return true;
    }
    if (!ask_yes_no("Boot protection",
                    "If the power fails during the repair, DS Medic must start again to undo it.\n\nLet TWiLight "
                    "Menu++ start DS Medic at power-on until the repair is done? Its settings are saved first and "
                    "put back after. Hold B at power-on to skip it.",
                    "Turn on", "Not now"))
    {
        repair_log(ST_INFO, "Boot protection: not used");
        return true;
    }
    char p[DM_PATH_MAX], bk[DM_PATH_MAX];
    twlm_path(p, sizeof(p));
    size_t len = 0;
    char *ini = read_all(p, &len);
    char *out = malloc(TWLM_MAX + 512);
    size_t n = (ini && out && strlen(ini) == len) ? dm_twlm_autorun(ini, A.hw.argv0, out, TWLM_MAX + 512) : 0;
    bool ok = n > 0 && repair_path(BACKUP_NAME, bk, sizeof(bk)) && write_verified(bk, ini, len);
    if (ok)
    {
        ok = write_verified(p, out, n);
        if (!ok)
            restore(); // a half-written settings file is put back at once
    }
    free(ini);
    free(out);
    if (!ok)
    {
        repair_log(ST_INFO, "Boot protection: TWiLight Menu++'s settings could not be changed");
        return ask_yes_no("Boot protection",
                          "TWiLight Menu++'s settings could not be changed (nothing was changed).\n\nRepair without "
                          "boot protection?",
                          "Repair", "Cancel");
    }
    g_on = true;
    repair_log(ST_INFO, "Boot protection: TWiLight Menu++ autorun on for %s", A.hw.argv0);
    return true;
}

void bootguard_end(void)
{
    if (!g_on)
        return;
    g_on = false;
    if (restore())
        repair_log(ST_INFO, "Boot protection: TWiLight Menu++'s settings put back");
    else
    {
        repair_log(ST_WARN, "Boot protection: TWiLight Menu++'s settings could not be put back yet");
        msg_box("Boot protection",
                "TWiLight Menu++'s settings could not be put back yet, so it may start DS Medic at power-on. DS "
                "Medic tries again at its next start (hold B at power-on to skip it).");
    }
}

void bootguard_startup(void)
{
    char bk[DM_PATH_MAX];
    FILE *f;
    if (!plat_root()[0] || !repair_path(BACKUP_NAME, bk, sizeof(bk)) || !(f = fopen(bk, "rb")))
        return;
    fclose(f);
    top_header(); // not the repair screen any more
    top_identity(56);
    if (restore())
    {
        repair_log(ST_INFO, "Boot protection: TWiLight Menu++'s settings put back at start-up");
        msg_box("Boot protection",
                "TWiLight Menu++'s settings, changed to protect a NAND repair that did not finish normally, are "
                "back as they were.");
    }
    else
        msg_box("Boot protection",
                "TWiLight Menu++'s settings, saved before a NAND repair, could not be put back. They are kept in "
                "DSMedic/" BACKUP_NAME " on the SD card; DS Medic tries again at its next start.");
}
