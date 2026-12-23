// DS Medic - Reports: everything that can be done with the results of the
// checks. Save them, send them, show them to a phone, or see how they went over time.
// SPDX-License-Identifier: MIT
#include "app.h"

void reports_menu(void)
{
    static int sel;
    while (!A.leave)
    {
        const menu_item items[] = {
            { "Generate Full Report",
              "Runs every automatic check and saves DSMedic_Report.txt on the card, ready to share for help.", -1,
              false, NULL },
            { "Send Device Diagnostics Info",
              "Sends your test results and basic console info to help improve DS Medic, over your saved Wi-Fi. "
              "Nothing personal is sent, and it is never shared. You can read the data first.",
              -1, false, NULL },
            { "Share with a phone",
              "A short summary of the results as a QR code: your phone's camera reads it from the screen, with no "
              "Wi-Fi needed.",
              -1, false, NULL },
            { "Health History (beta)",
              "The health score of every check, as a graph: see whether your console, its battery or its card gets "
              "worse over time. It stays on your card.",
              -1, false, NULL },
        };
        int n = DM_ARRAY_LEN(items) - !unlocked(DM_FEAT_HISTORY); // the last one is not for everybody yet
        switch (menu_pick("Reports", items, n, &sel, NULL))
        {
        case 0:
            menu_open(full_report, "report");
            break;
        case 1:
            menu_open(diag_menu, NULL);
            break;
        case 2:
            menu_open(diag_share_qr, NULL);
            break;
        case 3:
            menu_open(history_screen, NULL);
            break;
        default:
            return;
        }
    }
}
