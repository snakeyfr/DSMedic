// DS Medic - what the files behind Install Tools and Updates share.
// SPDX-License-Identifier: MIT
#ifndef DM_INSTALL_H
#define DM_INSTALL_H

#include "app.h"
#include "tools.h"
#include "update.h"

// ---- install.c: files from the DS Medic server onto the card ------------------------------

extern dm_tools *tool_list; // tools.txt, as it was last downloaded in this session

// Whether there is a server to ask; if not, why says so and what to do.
bool have_server(char *why, size_t wl);
// Connects to Wi-Fi on the work screen. false: why says why (or "Cancelled").
bool net_up(const char *title, char *why, size_t wl);
void net_down(void);
// Downloads and reads tools.txt, with the network up.
bool fetch_list(char *why, size_t wl);

// A place in the list ("/_nds/x.nds") as a path on this card. false: no card, or too long.
bool card_path(const char *install, char *out, size_t len);
const char *base_name(const char *path);
typedef enum
{
    ON_CARD_NO = 0,
    ON_CARD_SAME_SIZE,
    ON_CARD_OTHER,
} on_card;
on_card card_state(const char *install, uint32_t size);
// The file at `path` is exactly the tool (size and SHA-1).
bool same_on_card(const dm_tool *t, const char *path);

typedef enum
{
    INST_OK = 0,
    INST_SAME,   // that exact file is already there
    INST_FAIL,   // nothing was changed
    INST_CANCEL, // nothing was changed
} inst_rc;
// Downloads one tool from <server><dir>/<file> to `path` (on DS Medic's card)
// and puts it in place, with the network up. msg says what happened.
inst_rc install_one(const dm_tool *t, const char *dir, const char *path, char *msg, size_t ml);

// One line in DSMedic/install_log.txt.
void install_log(const dm_tool *t, const char *path, const char *result);
void install_log_line(const char *id, const char *version, const char *path, const char *result);

// ---- update.c: a newer DS Medic, or another build of it -------------------------------------

// Where this copy's updates come from. The user chooses it in More > Updates.
dm_branch update_branch(void);
void top_update(void); // the top screen while it asks
// Whether there is a server to ask. If not, the phone can look instead.
bool update_server(const char *title);
// Asks what is new on the branch of this copy. false: why says why not. When
// there is something for this copy, the connection stays up for its download.
bool fetch_update(dm_update *up, const char *title, const char *edition, char *why, size_t wl);
// For when fetch_update() did not work.
void update_failed(const char *title, const char *why);
// The newer version that update_along() found, for the question about it. NULL: there is none, or the user was asked.
const dm_update *update_unasked(void);
void update_asked(void);     // the user knows now what there is
void update_installed(void); // and has it: it starts the next time
// Whether this copy of DS Medic can become the version that the server has.
bool can_update(const dm_update *up, const char *edition);
// Where this copy is on the card ("/DSMedic_TWL.nds"), from the path it was
// started with. false: not known, not on this card, or a name with characters
// the updater does not write to.
bool self_path(char *out, size_t len);
// Downloads f, a file of up, to path. back: it is older than this copy.
inst_rc update_install(const char *title, const dm_update *up, const dm_update_file *f, const char *path,
                       bool back, char *msg, size_t ml);
// Tells the server's download counter, with the network up. When that fails,
// the new version tries again (update_tell_late).
void update_tell(const char *version, const char *edition);
// The releases page as a QR code, for the phone.
void releases_qr(void);

#endif // DM_INSTALL_H
