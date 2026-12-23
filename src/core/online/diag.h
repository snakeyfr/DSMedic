// DS Medic - diagnostics upload: privacy scrubber, JSON payload and what the
// server answers.
//
// The payload holds test results (the status lines of the health checks),
// scores, errors and basic facts about the console: model, system version
// and, when the console has one, its serial number. It never holds Wi-Fi
// network names or passwords, IP or MAC addresses, card serial numbers, the
// DSi console ID, or the user's nickname, birthday or message. Every text
// that goes in passes dm_scrub(), which removes the private strings this
// session knows about and anything that looks like an address or a long
// hardware ID.
//
//   scrub.c         takes out what is private
//   json.c          the text form it is sent in
//   diag.c          what is in a report
//   diag_answer.c   what the server says to it
// SPDX-License-Identifier: MIT
#ifndef DM_DIAG_H
#define DM_DIAG_H

#include "dm_common.h"
#include "report.h"

#define DM_DIAG_SCHEMA "dsmedic-diag/1"

// ---- privacy scrubber ----------------------------------------------------------------

#define DM_SECRETS_MAX 64
typedef struct
{
    int n;
    char s[DM_SECRETS_MAX][40];
} dm_secrets;

void dm_secrets_init(dm_secrets *k);
// Adds a private string. Strings shorter than 3 characters are ignored:
// they would hide ordinary words. Longer ones are also added cut to 16
// characters, the width some screens show.
void dm_secrets_add(dm_secrets *k, const char *s);
// Copies 'in' to 'out' with every private part replaced by "(hidden)": the
// secrets (whole words, any case), MAC addresses, IPv4 addresses, runs of
// 12 or more hex digits (hardware IDs) and DSi-style serial numbers.
void dm_scrub(const dm_secrets *k, const char *in, char *out, size_t outlen);

// ---- device ID ------------------------------------------------------------------------

// The device ID up to DS Medic 1.2.0. dm_device_id() (seal.h) replaced it, so
// that "Delete my data" can prove whose reports it asks for; this one is only
// needed to find it in reports that still wait on a card.
void dm_diag_old_id(const uint8_t secret[16], const uint8_t mac[6], uint8_t console_type, char out[20]);

// ---- JSON writer ------------------------------------------------------------------------

typedef struct
{
    char *buf;
    size_t cap, len;
    bool overflow;
    bool need_comma;
} dm_json;

void dm_json_init(dm_json *j, char *buf, size_t cap);
void dm_json_obj(dm_json *j, const char *key); // { (key NULL inside arrays and at the top)
void dm_json_end_obj(dm_json *j);              // }
void dm_json_arr(dm_json *j, const char *key); // [
void dm_json_end_arr(dm_json *j);              // ]
void dm_json_str(dm_json *j, const char *key, const char *v); // NULL v -> null
void dm_json_int(dm_json *j, const char *key, long long v);
void dm_json_bool(dm_json *j, const char *key, bool v);

// ---- payload ---------------------------------------------------------------------------------

typedef struct
{
    const char *app_version;
    const char *edition;
    const char *trigger;      // "after-test:storage", "menu", ...
    uint32_t session;         // random per start of DS Medic
    uint32_t seq;             // uploads in this session
    uint32_t uptime_s;
    const char *console_time; // "2026-12-20T10:00:04" (console clock) or NULL

    // device (no personal data)
    const char *device_id;
    const char *serial;       // console serial number (DSi), NULL when unknown
    const char *model;
    const char *model_no;     // "TWL-001", NULL when unknown
    const char *board;        // motherboard revision, e.g. "C/TWL-CPU-01"
    const char *board_sure;   // "Likely", "Best guess", ...
    const char *mode;         // "DSi" / "DS"
    bool basic;
    const char *unit;         // "retail", "development", NULL
    const char *emulator;     // NULL/"" on real hardware
    const char *region;       // NULL when unknown
    const char *language;     // console language setting
    const char *system_version; // DSi System Menu, e.g. "1.4.5U"; NULL when unknown
    const char *firmware;
    int console_type;         // firmware byte, -1 unknown
    int ram_mb;
    const char *storage;      // "DSi SD card", "Flashcart (DLDI)", ...
    const char *flashcart;    // identified flashcart, NULL
    int battery_pct;          // -1 unknown
    int charging;             // -1 unknown
    uint32_t heap_free_kb;
    uint32_t fifo_errors;

    int overall; // -1 = nothing scored
    int fails;

    dm_section *const *secs;
    int nsecs;
    const dm_section *repairs; // may be NULL
    const char *const *errors;
    int nerrors;
    const dm_secrets *secrets;
} dm_diag_input;

// Builds the JSON document. Long results are cut so it fits: past 40 lines
// per section first, then passing lines. Returns the length, or 0 when even
// the smallest form does not fit.
size_t dm_diag_payload(const dm_diag_input *in, char *out, size_t cap);

// Counts what the payload will hold: result lines and, of them, problems
// (WARN/FAIL).
int dm_diag_count_lines(const dm_diag_input *in, int *problems);

// Short plain-text summary for a QR code (at most cap-1 characters):
// "DS Medic 1.2.0|DSi|92|nand:P100|storage:W90 ...". Same privacy rules.
size_t dm_diag_summary(const dm_diag_input *in, char *out, size_t cap);

// ---- the server's answer -------------------------------------------------------------------------

// Upload ID in a JSON answer such as {"ok":true,"id":"A1B2"}: letters,
// digits, '-' and '_' only, at most 32 characters. False when there is none.
bool dm_diag_answer_id(const char *body, char *out, size_t len);
// What went wrong, in the server's words: {"ok":false,"error":"..."}. Plain
// characters only, and without a period at the end. False when there is none.
bool dm_diag_answer_error(const char *body, char *out, size_t len);
// A number such as {"ok":true,"deleted":3}, -1 when it is not there.
long dm_diag_answer_number(const char *body, const char *key);

#endif // DM_DIAG_H
