// DS Medic - one list of everything that can be checked or tested.
//
// The Tests tab, the health checks, the page of a result and "Run again" all
// go by this list. A new test needs a line here, and nothing anywhere else.
// SPDX-License-Identifier: MIT
#ifndef DM_CATALOG_H
#define DM_CATALOG_H

#include "ui.h"
#include "unlock.h"

// The parts of the console, one button each on the Tests tab
typedef enum
{
    PART_DISPLAY,
    PART_TOUCH,
    PART_BUTTONS,
    PART_SOUND,
    PART_CAMERAS,
    PART_WIFI,
    PART_CARD,
    PART_NAND,
    PART_POWER,
    PART_CHIPS,
    PART_SLOTS,
    PART_SETUP,
    PART_LIVE,    // the Live Monitor and the Stress Test have a button of their own on consoles without
    PART_STRESS, // cameras and NAND, where there is room for them
    PART_COUNT
} part_id;

typedef struct
{
    const char *label; // on its button
    const char *name;  // in full
    ui_icon_id icon;
    const char *what;
} part_info;

// What a check needs, besides the console
#define NEEDS_DSI 1   // DSi mode, and a build that has it
#define NEEDS_LIGHT 2 // a power light that a program can change
#define NEEDS_BETA(feature) ((1 + (feature)) << 4) // a dm_feature that is unlocked

typedef struct
{
    const char *id;  // the id of its result
    uint8_t part;
    uint8_t needs;
    int8_t sec;      // its result, NO_RESULT: it keeps none
    ui_icon_id icon;
    const char *key; // names it when the user is asked "Upload info?", NULL: that is not asked
    const char *name; // on the page of its result, and in the menu when label is NULL
    const char *what; // what it is good for
    const char *how;  // how it is done: on the page of its result
    // One of the two. run() leaves a result in sec, and returns false when the user stopped it. deep: takes longer and
    // looks closer. open() does everything by itself.
    bool (*run)(bool deep);
    void (*open)(void);
    const char *label;
} check_info;
#define NO_RESULT (-1)

extern const part_info catalog_parts[PART_COUNT];
const char *part_title(part_id p); // its long name, where it has one
extern const check_info catalog[];
extern const int catalog_size;

const check_info *catalog_find(const char *id); // NULL: there is none
const check_info *catalog_of(int sec);          // the check that this result is from
// The icon of any page, also of those that are no check (System Info, About).
ui_icon_id catalog_icon(const char *id);

// Whether this console can do it. When it could in another way, why says how. why may be NULL.
bool check_possible(const check_info *c, char *why, size_t len);
bool part_possible(part_id p, char *why, size_t len);
// The checks of a part that this console can do. Returns how many.
#define PART_CHECKS_MAX 8
int part_checks(part_id p, const check_info *out[PART_CHECKS_MAX]);
uint32_t part_results(part_id p); // where their results are (SEC_BIT)

void check_open(const check_info *c); // runs it, shows its result, and asks "Upload info?"
void part_open(part_id p);            // its only check, or the list of them

#endif // DM_CATALOG_H
