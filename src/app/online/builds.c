// DS Medic - from the Flashcart build to the one that does more on this
// console or card.
// SPDX-License-Identifier: MIT
#include "install.h"
#include "lang.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>

const char *build_better(const char **name)
{
    if (!DM_DS_ONLY)
        return NULL;
    bool sd = app_on_dsi_sd();
    if (!sd && !A.hw.dsi_mode && !A.fc.dsi_mode)
        return NULL;
    *name = sd ? "TWiLight Menu++ build" : "DSpico build";
    return sd ? "twl" : "dspico";
}

// Where it goes: this copy's place. A copy with the usual name of its build
// makes room for one with the usual name of the other build. *self: this copy,
// "" when it is not known where that is.
static void build_place(const char *file, char *path, size_t pl, char *self, size_t sl)
{
    if (!self_path(self, sl))
    {
        self[0] = 0;
        snprintf(path, pl, "/DSMedic/Downloads/%s", file);
        return;
    }
    const char *name = base_name(self);
    if (strcasecmp(name, DM_EDITION_FILE) == 0)
        snprintf(path, pl, "%.*s%s", (int)(name - self), self, file);
    else
        dm_strlcpy(path, self, pl);
}

// The other build is in place under its own name: this copy steps aside.
static bool step_aside(const char *self)
{
    char full[DM_PATH_MAX], bak[DM_PATH_MAX + 8];
    if (!card_path(self, full, sizeof(full)))
        return false;
    snprintf(bak, sizeof(bak), "%s.bak", full);
    remove(bak);
    return rename(full, bak) == 0;
}

void build_get(const char *edition, const char *name)
{
    char why[480], path[DM_PATH_MAX], self[DM_PATH_MAX], sz[16], msg[400], t[600];
    top_update();
    if (!update_server(name))
        return;
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        msg_box(name, why);
        return;
    }
    static dm_update up;
    bool ok = fetch_update(&up, name, edition, why, sizeof(why));
    top_update();
    if (!ok)
    {
        update_failed(name, why);
        return;
    }
    if (!can_update(&up, edition))
    {
        phrase(t, sizeof(t),
               "The DS Medic server does not have the %s yet.\n\nThe releases page on your phone lists every file.",
               name);
        if (ask_yes_no(name, t, "Show QR code", "Back"))
            releases_qr();
        return;
    }
    const dm_update_file *f = dm_update_file_for(&up, edition);
    dm_tool_size(sz, sizeof(sz), f->size);
    build_place(base_name(f->file), path, sizeof(path), self, sizeof(self));
    phrase(t, sizeof(t),
           "DS Medic %s, %s (%s).\n\nIt goes to %s and is checked first. %s\n\nIt counts as one download.", up.version,
           name, sz, path, self[0] ? "This copy is kept as .bak." : "Copy it over your DS Medic file later.");
    if (!ask_yes_no(name, t, "Get it", "Not now"))
    {
        app_wifi_off();
        return;
    }
    inst_rc rc = update_install(name, &up, f, path, false, msg, sizeof(msg));
    bool moved = strcmp(path, self) != 0;
    if (rc == INST_OK || rc == INST_SAME)
    {
        moved = moved && self[0] && step_aside(self);
        if (rc == INST_OK && self[0])
            update_tell(up.version, edition);
    }
    net_down();
    top_update();
    switch (rc)
    {
    case INST_OK:
    case INST_SAME:
        if (!self[0])
        {
            phrase(t, sizeof(t), "%s\n\nCopy it over your DS Medic file with a PC, or start it from there.", msg);
            msg_box("Saved", t);
            return;
        }
        phrase(t, sizeof(t), "%s%s%s%s\n\nLeave DS Medic now and start %s?", msg, moved ? " This copy is now " : "",
               moved ? base_name(self) : "", moved ? ".bak." : "", base_name(path));
        A.leave = ask_yes_no(name, t, "Leave", "Stay");
        break;
    case INST_CANCEL:
        msg_box("Cancelled", "Nothing was changed.");
        break;
    default:
        app_error("%s %s: %s", name, up.version, msg);
        phrase(t, sizeof(t), "%s.\n\nNothing on the card was changed: this copy of DS Medic stays.", msg);
        msg_box("Not updated", t);
        break;
    }
}
