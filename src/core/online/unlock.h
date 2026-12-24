// DS Medic - unlocked features: what whoever runs the DS Medic server lets
// single consoles use before everybody gets it. server/PROTOCOL.md has the
// messages, and server/src/testers.js is the other side.
//
// When DS Medic is online anyway, it says who it is. A DSi goes by a code made
// from its serial number. A DS or DS Lite has its number on the label only,
// where no program can read it, so it goes by its DS Medic ID. The answer says
// what this console may use now, and replaces what was known before.
//
// The answer can also say that the server has blocked this console. Then DS
// Medic asks it for nothing more (src/app/online/server.c).
//
// This decides what the app shows. It protects nothing: the features are in
// the source, and anyone can build a DS Medic that shows them.
// SPDX-License-Identifier: MIT
#ifndef DM_UNLOCK_H
#define DM_UNLOCK_H

#include "dm_common.h"
#include "update.h"

typedef enum
{
    DM_FEAT_UPDATES = 0, // the Tester branch in Updates
    DM_FEAT_HISTORY,     // Health History
    DM_FEAT_FILES,       // File Check
    DM_FEAT_THEME,       // two more colour themes
    DM_FEAT_GAMECARD,    // Game Card Test
    DM_FEAT_SIGNAL,      // Signal Meter
    DM_FEAT_READTEST,    // Read Test
    DM_FEAT_SPACE,       // Card Space
    DM_FEAT_COUNT
} dm_feature;

typedef struct
{
    bool tester;       // this console is on the server's list
    bool blocked;      // the server takes nothing more from it
    uint32_t features; // one bit for each dm_feature
    uint32_t msg_id;   // a message for the user; 0: there is none
    char msg_title[32];
    char msg[480];     // as msg_box() shows it: up to 11 lines of 40 characters
} dm_unlock;

// The name that the server knows a feature by ("history"), and the ones for
// people: what it is called, and where it is.
const char *dm_feature_id(dm_feature f);
const char *dm_feature_name(dm_feature f);
const char *dm_feature_where(dm_feature f);

// "updates history" and back, for the settings file. Unknown names are left out.
void dm_features_text(uint32_t features, char *out, size_t len);
uint32_t dm_features_read(const char *text);

// What is sent in place of a serial number: 32 hex digits.
void dm_serial_code(const char *serial, char out[33]);
// What DS Medic says about itself. edition: "twl", "dspico" or "flashcart"; branch: where its updates come from;
// token: from dm_device_token(); serial: "" when it is not known. Returns the length, 0 when it does not fit.
size_t dm_hello(char *out, size_t len, const char *edition, dm_branch branch, const uint8_t token[32],
                const char *serial);
// Reads the server's answer. False when it is not one: u is empty then.
bool dm_unlock_parse(dm_unlock *u, const char *text, size_t len);

#endif // DM_UNLOCK_H
