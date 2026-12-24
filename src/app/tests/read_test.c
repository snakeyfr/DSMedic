// DS Medic - All Tests > Card > Read Test (an unlocked feature): asks how
// much to read, reads it and says what came out. The test itself is in
// src/core/storage/readtest.c.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

static const char k_title[] = "Read Test";

static void tell(const dm_readtest *r)
{
    char t[400], done[16], total[16];
    dm_fmt_size(done, sizeof(done), (uint64_t)r->done * 512);
    dm_fmt_size(total, sizeof(total), (uint64_t)r->total * 512);
    const dm_status st = dm_readtest_status(r);
    if (st == ST_FAIL)
    {
        phrase(t, sizeof(t),
               "%lu {1?sector|sectors} cannot be read, %lu of them in use.\n\n%sCopy your files to a PC now, and use "
               "another card.",
               (unsigned long)r->bad, (unsigned long)r->bad_used,
               r->gave_up ? "DS Medic stopped there, because there may be many more. " : "");
        result_box(st, "The card is failing", t);
    }
    else if (st == ST_WARN)
    {
        phrase(t, sizeof(t),
               "%lu {1?place|places} could only be read the second time. All the data came back.\n\nSwitch the console "
               "off, take the card out, put it in again and repeat the test. If it stays like this, copy your files to "
               "a PC.",
               (unsigned long)r->second_try);
        result_box(st, "Not every read worked", t);
    }
    else if (st == ST_INFO)
    {
        phrase(t, sizeof(t), "Up to there, everything could be read: %s of %s.", done, total);
        result_box(st, "Stopped before the end", t);
    }
    else
    {
        phrase(t, sizeof(t),
               "%s, at %lu KB/s. The card reported no error.\n\nIt cannot tell whether a file was already damaged when it "
               "was copied to the card.",
               done, (unsigned long)dm_readtest_speed(r));
        result_box(st, r->whole ? "The whole card can be read" : "All your files can be read", t);
    }
}

void read_test(void)
{
    const dm_blockdev *card = plat_bd_card();
    if (!card)
    {
        msg_box(k_title, "DS Medic cannot read the sectors of this card.");
        return;
    }
    int c = ask_choice3(k_title,
                        "Reads the card and counts the sectors that it does not give back. It never writes.\n\nThe whole "
                        "card can take hours, so connect the charger for that. B stops it.",
                        "Files only", "Whole card", "Back");
    if (c < 0)
        return;
    dm_readtest r;
    plat_sleep_allowed(false);
    work_begin(k_title, "Looking at what is in use...");
    bool ok = dm_readtest_run(card, c == 1, work_progress_cb, NULL, &r);
    work_end();
    plat_sleep_allowed(true);
    if (!ok)
    {
        if (r.error[0])
            msg_box(k_title, r.error);
        return;
    }
    A.readtest = r;
    storage_again();
    tell(&r);
}
