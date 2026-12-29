// DS Medic - settings kept on the card (DSMedic/settings.ini) and a small
// INI editor used for other programs' settings files (TWiLight Menu++).
// SPDX-License-Identifier: MIT
#ifndef DM_SETTINGS_H
#define DM_SETTINGS_H

#include "dm_common.h"

typedef enum
{
    DM_CONSENT_UNSET = -1, // not asked yet
    DM_CONSENT_OUT = 0,    // "Opt out"
    DM_CONSENT_IN = 1,     // "OK"
} dm_consent;

typedef struct
{
    int diag_consent;      // dm_consent
    bool ask_after_tests;  // "Upload info?" after a test
    bool ask_updates;      // "Update available" when DS Medic is online and there is a newer one
    bool thorough;         // the NAND and card checks look closer, and take longer
    bool ask_thorough;     // whether to turn that on, after an update
    char server[160];      // optional: a server of one's own instead of the one built into DS Medic
    char server_key[72];   // optional: that server's public key (64 hex digits); requests to it are sealed
    bool told_server;      // has read that reports now go to the DS Medic server
    uint8_t secret[16];    // random: what the device ID is made from
    bool have_secret;
    uint32_t uploads;      // diagnostics sent so far
    uint32_t reports;      // diagnostics reports made (names the files waiting to be sent)
    char theme[16];        // colour theme name ("ocean", "mint", "console", "pink", ...)
    char language[8];      // "console" (its own), or one from lang.h ("en", "fr", ...)
    char last_version[16]; // version whose "What's new" was shown
    bool no_build_notice;  // Flashcart build: "DSi mode detected" is not shown any more
    bool experimental;     // the experimental tools can be used (off until turned on)
    int branch;            // where updates come from: dm_branch (update.h)
    int unlock;            // unlocked features on or off (dm_consent); not chosen yet: as diagnostics
    bool had_unlocked;     // from DS Medic 1.4, which kept the unlocked features here: only for a hint after the update
    uint32_t last_message; // the server's last message that was shown
    bool blocked;          // the DS Medic server takes nothing from this console
} dm_settings;

void dm_settings_defaults(dm_settings *s);
// Reads "key=value" lines. Unknown keys, comments (;) and bad lines are ignored.
void dm_settings_parse(dm_settings *s, const char *text);
// The file contents. Returns the length (0 if it does not fit).
size_t dm_settings_format(const dm_settings *s, char *out, size_t len);

// ---- INI editing -----------------------------------------------------------------
// Sections are "[NAME]" lines, keys "KEY = VALUE" or "KEY=VALUE" (spaces
// around both are ignored, names compare without case).

// Value of a key (trimmed). Returns its length, or -1 when it is missing.
int dm_ini_get(const char *text, const char *section, const char *key, char *out, size_t outlen);
// Copies text to out with the key set to value. An existing line keeps its
// spacing and line ending; a new key goes at the end of its section, a new
// section at the end of the file. Every other byte is kept. Returns the
// output length, or 0 when it does not fit.
size_t dm_ini_set(const char *text, const char *section, const char *key, const char *value, char *out,
                  size_t outlen);

// ---- TWiLight Menu++ autorun (boot protection during NAND repairs) -----------------
// TWiLight Menu++ starts the app in [SRLOADER] ROM_PATH at power-on when
// AUTORUNGAME = 1 (holding B skips it). LAUNCH_TYPE 2 runs the .nds file
// directly, PREVIOUS_USED_DEVICE 0 is the SD card.

// rom_path: DS Medic's own file on the SD card ("sd:/....nds"). Is it usable?
bool dm_twlm_path_ok(const char *rom_path);
// The settings text with autorun of rom_path turned on. Every other byte is
// kept. Returns the length, 0 when it does not fit or the path is unusable.
size_t dm_twlm_autorun(const char *ini, const char *rom_path, char *out, size_t outlen);
// Does this settings text start rom_path at power-on?
bool dm_twlm_autorun_on(const char *ini, const char *rom_path);

#endif // DM_SETTINGS_H
