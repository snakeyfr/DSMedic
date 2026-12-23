// DS Medic - what the files of the diagnostics reports share.
// SPDX-License-Identifier: MIT
#ifndef DM_DIAG_PARTS_H
#define DM_DIAG_PARTS_H

#include "app.h"

#define DIAG_MAX (44 * 1024)      // a report; the DS Medic server takes up to 48 KB
#define DIAG_FILE_MAX (64 * 1024) // one that waits on the card, maybe from an older version
#define DIAG_ANSWER_MAX 2048      // the server's answer
#define DIAG_WAITING_MAX 10       // reports kept waiting on the card

// ---- diag_report.c: what goes into a report ------------------------------------------

typedef struct
{
    dm_diag_input in;
    dm_secrets secrets; // what must not be in it: names, network names, addresses
    dm_section *secs[SEC_COUNT];
    const char *errs[DM_ERRORS_MAX];
    char errbuf[DM_ERRORS_MAX][112];
    char devid[20];
    char when[24];
} diag_data;
extern diag_data diag_now;
// Fills diag_now from the current results. The texts stay valid until the next call.
void diag_fill(const char *trigger);

// ---- diag_view.c ---------------------------------------------------------------------

void diag_view(const char *trigger); // "View data"

// ---- diag_outbox.c: reports waiting on the card, and the log -----------------------------

typedef struct
{
    char name[24]; // "report_00012.json"
} ob_name;
int outbox_list(ob_name *out, int max); // the oldest first
bool outbox_path(const char *name, char *out, size_t len);
int outbox_count(void);
bool outbox_add(const char *json, size_t n, char *name, size_t namelen);
int outbox_clear(void); // deletes them all; returns how many there were
// Adds a line to DSMedic/diag_log.txt.
void diag_log(const char *fmt, ...) DM_PRINTF(1, 2);

// ---- diag_send.c ---------------------------------------------------------------------

// Top screen: what a report holds, what it never holds, and where it goes.
void top_diag_info(void);

#endif // DM_DIAG_PARTS_H
