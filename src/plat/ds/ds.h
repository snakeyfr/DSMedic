// DS Medic on the console - what the files in this folder share. plat.h says
// what they do for the app; they are the only ones that use the DS libraries
// (libnds, DSWiFi) and the hardware directly.
// SPDX-License-Identifier: MIT
#ifndef DM_DS_H
#define DM_DS_H

#include "plat.h"

#include <nds.h>
#include <nds/disc_io.h>

// time.c: from here on dm_time_us() counts.
void ds_timer_start(void);

// frame.c
extern char ds_root[8];   // the card DS Medic keeps its files on: "sd:/", "fat:/", or "" for none
extern char ds_argv0[96]; // where DS Medic was started from, as the loader says it

// arm7_requests.c: sends a request with up to DM_A7_REQ_DATA bytes, and waits for the answer.
bool ds_arm7_call(int cmd, uint32_t arg, const uint8_t *data, uint32_t n, dm_arm7_info *out);
void ds_arm7_wipe(void); // wipes the answer from the shared buffer: one of them holds the console ID

// card.c
const DISC_INTERFACE *ds_card_iface(void); // the driver behind ds_root, NULL: no card
// The drivers need a buffer in the main RAM at an address that is a multiple
// of 32. This reads into any other one, BOUNCE_SECTORS at a time.
#define BOUNCE_SECTORS 64
typedef bool (*sector_reader)(sec_t sector, sec_t count, void *buf);
bool ds_bounce_read(sector_reader rd, uint32_t sector, uint32_t count, void *buf);
extern uint8_t ds_bounce[BOUNCE_SECTORS * 512]; // that buffer, for writing too

// How long a server may take to accept a connection (wifi.c has the times for
// the access point).
#define CONNECT_MS 10000u

// What a loader may lock on a DSi (GBATEK: SCFG).
#define R9_SCFG_ROM (*(vu8 *)0x04004000)
#define R9_SCFG_CLK (*(vu16 *)0x04004004)
#define R9_SCFG_EXT (*(vu32 *)0x04004008)
#define R9_SCFG_MC (*(vu16 *)0x04004010)

#endif // DM_DS_H
