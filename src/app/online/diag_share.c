// DS Medic - a short summary of the results as a QR code for a phone. It needs
// no Wi-Fi.
// SPDX-License-Identifier: MIT
#include "diag_parts.h"
#include "lang.h"

// People post this summary where everybody can read it, so the serial number
// is only in it after "Show IDs" in System Info.
void diag_share_qr(void)
{
    diag_fill("qr");
    if (A.privacy)
        diag_now.in.serial = NULL;
    static char text[480];
    size_t n = dm_diag_summary(&diag_now.in, text, sizeof(text));
    char info[48];
    phrase(info, sizeof(info), "%lu characters", (unsigned long)n);
    if (!n || !qr_screen("Share with a phone", text,
                         A.privacy
                             ? "Point your phone's camera at the top screen: it reads a short summary of the results, "
                               "with no Wi-Fi needed.\n\nThe summary holds the model, system version, device ID and the "
                               "problems found. No serial number, Wi-Fi names, addresses or personal info."
                             : "Point your phone's camera at the top screen: it reads a short summary of the results, "
                               "with no Wi-Fi needed.\n\nThe summary holds the model, system version, serial number, "
                               "device ID and the problems found. No Wi-Fi names, addresses or personal info.",
                         info))
        msg_box("Share with a phone", "The summary could not be turned into a QR code.");
}
