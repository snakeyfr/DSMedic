// DS Medic - Send Feedback: the user's message as JSON for the DS Medic
// server, as plain text for a copy on the card, and as a link that opens a
// new issue on the project's GitHub page (a phone reads it from a QR code).
//
// Feedback carries no serial number, MAC address, network name or user name:
// only its kind, the rating, the text the user typed and reviewed, the DS Medic
// version and edition, the console model and system version and, when the user
// agrees, how each test that ran ended. What people post on GitHub also has
// the DS Medic ID, to find the reports of this console. The server does not get
// it with feedback.
// SPDX-License-Identifier: MIT
#ifndef DM_FEEDBACK_H
#define DM_FEEDBACK_H

#include "dm_common.h"

#define DM_FB_SCHEMA "dsmedic-feedback/1"
#define DM_FB_TEXT_MAX 280 // characters in a message

enum
{
    DM_FB_PROBLEM = 0,
    DM_FB_IDEA,
    DM_FB_CONFUSING,
    DM_FB_PRAISE,
    DM_FB_KINDS
};

typedef struct
{
    const char *id; // section id: "nand", "battery", ...
    int status;     // dm_status
} dm_fb_result;

typedef struct
{
    const char *app_version;     // "1.2.0"
    const char *edition;         // which build: "TWiLight", "DSpico", "Flashcart"
    int kind;                    // DM_FB_*
    int rating;                  // 1..5, 0 when not given
    const char *text;            // from dm_fb_clean
    const char *model;           // "Nintendo DSi"
    const char *system_version;  // "1.4.5U", NULL when unknown
    const char *mode;            // "DSi" / "DS"
    const char *flashcart;       // NULL when none
    const char *device;          // the DS Medic ID, "1A2B-3C4D-5E6F-7081"; only for GitHub
    const dm_fb_result *results; // NULL when left out
    int nresults;
} dm_feedback;

const char *dm_fb_kind_key(int kind);  // "problem", "idea", "confusing", "praise"
const char *dm_fb_kind_name(int kind); // "Problem", "Idea", "Confusing", "Praise"

// Tidies typed text: keeps printable ASCII, turns tabs and line breaks into
// spaces, drops other characters, trims, joins runs of spaces and keeps at
// most DM_FB_TEXT_MAX characters. Returns the length.
size_t dm_fb_clean(const char *in, char *out, size_t len);

// The JSON document for the server. Returns its length, 0 when it does not fit.
size_t dm_fb_json(const dm_feedback *f, char *out, size_t cap);

// Plain text for a copy on the card. when: date and time, or NULL.
// project_url: where to send it from a computer, or NULL. Returns the length,
// 0 when it does not fit.
size_t dm_fb_text(const dm_feedback *f, const char *when, const char *project_url, char *out, size_t cap);

// A link that opens a new issue on <project_url> with the feedback filled in,
// at most max_len characters (what a QR code holds). The list of problem tests
// goes first, then the end of the message ("..."; *cut is set). Returns the
// length, 0 when even an empty message does not fit.
size_t dm_fb_issue_url(const dm_feedback *f, const char *project_url, size_t max_len, char *out, size_t cap,
                       bool *cut);

#endif // DM_FEEDBACK_H
