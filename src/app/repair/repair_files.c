// DS Medic - Repair Mode: files on the card.
//
// Two repairs that change no file system: the hidden files that a Mac leaves are
// moved out of the way, and missing or damaged files of a menu or loader are
// replaced.
// SPDX-License-Identifier: MIT
#include "repairmode.h"
#include "lang.h"

#include <string.h>

// Nothing is deleted: DSMedic/Junk/list.txt says where each file was.
void fix_run_junk(const fix_item *it)
{
    char why[320];
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        fix_refused(it, why);
        return;
    }
    int n = junk_count();
    if (n <= 0)
    {
        fix_refused(it, "The list of files is gone: run the storage check again first.");
        return;
    }
    char t[200];
    phrase(t, sizeof(t), "Move %d {1?file or folder|files and folders} from a Mac to DSMedic/Junk on the card?", n);
    if (!ask_yes_no("Files from a Mac", t, "Move them", "Cancel"))
        return;
    work_begin("Files from a Mac", "Moving the files to DSMedic/Junk...");
    int failed = 0;
    char where[DM_PATH_MAX];
    int moved = junk_move(&failed, where, sizeof(where));
    work_end();
    if (moved < 0)
    {
        repair_log(ST_FAIL, "%s: the DSMedic/Junk folder could not be made", it->title);
        result_box(ST_FAIL, "Not repaired", "The folder DSMedic/Junk could not be made on the card. Nothing was moved.");
        return;
    }
    repair_log(failed ? ST_WARN : ST_PASS, "%s: %d moved to DSMedic/Junk, %d could not be moved", it->title, moved,
               failed);
    char res[DM_FIX_TEXT];
    if (failed)
        phrase(res, sizeof(res),
               "%d {1?item|items} moved to DSMedic/Junk; %d could not be moved (read-only or in use). list.txt there says "
               "where each one was.",
               moved, failed);
    else
        phrase(res, sizeof(res), "%d {1?item|items} moved to DSMedic/Junk. list.txt there says where each one was.", moved);
    if (moved > 0)
        fix_list_done(it, res);
    run_storage(A.stor && A.stor->chk_ran); // look again
    result_box(failed ? ST_WARN : ST_PASS, failed ? "Not all moved" : "Moved", res);
}

// Gets new copies of missing or damaged files from the DS Medic server.
void fix_run_files(const fix_item *it)
{
    char why[320];
    if (app_cannot(DM_NEED_WRITE, why, sizeof(why)))
    {
        fix_refused(it, why);
        return;
    }
    const char *lines[8];
    int n = fix_list_files(lines, DM_ARRAY_LEN(lines));
    char q[200];
    phrase(q, sizeof(q),
           "Connect with your Wi-Fi settings and get new copies of the files for %d {1?problem|problems} from the DS Medic "
           "server?",
           n);
    if (!ask_yes_no("Get new files", q, "Get them", "Cancel"))
        return;
    int failed = 0;
    char res[DM_FIX_TEXT];
    int done = tools_fix_files(lines, n, &failed, res, sizeof(res));
    if (done < 0)
    {
        repair_log(ST_WARN, "%s: no new files (%.120s)", it->title, res);
        result_box(ST_INFO, "Not repaired", res);
        return;
    }
    repair_log(failed ? ST_WARN : ST_PASS, "%s: %d {2?file|files} now right, %d not", it->title, done, failed);
    if (done > 0)
        fix_list_done(it, res);
    run_setup(false); // look again
    result_box(failed ? ST_WARN : ST_PASS, failed ? (done ? "Partly repaired" : "Not repaired") : "Repaired", res);
}
