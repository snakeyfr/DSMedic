// DS Medic - Memory Card > Fake card test: asks, runs it and says what came
// out. The test itself is in src/core/storage/capacity.c.
// SPDX-License-Identifier: MIT
#include "app.h"
#include "lang.h"

static void tell(const dm_capacity *c)
{
    char t[400], says[16], real[16];
    dm_fmt_size(says, sizeof(says), (uint64_t)c->sectors * 512);
    dm_fmt_size(real, sizeof(real), (uint64_t)dm_capacity_real(c) * 512);
    if (dm_capacity_real(c))
    {
        phrase(t, sizeof(t),
               "The card says it has %s, but it holds about %s. What is saved above that is lost.\n\nCopy your files to a "
               "PC now, and use another card.",
               says, real);
        result_box(ST_FAIL, "This is a fake card", t);
    }
    else if (c->lost && c->lost == c->places)
        result_box(ST_FAIL, "The card is failing",
                   "The card keeps nothing that is written to it. It is worn out or write-protected.\n\nCopy your files to "
                   "a PC now, and use another card.");
    else if (c->lost)
    {
        phrase(t, sizeof(t),
               "%lu of %lu test {2?place|places} lost {1?its|their} data.\n\nCopy your files to a PC now, and use another "
               "card.",
               (unsigned long)c->lost, (unsigned long)c->places);
        result_box(ST_FAIL, "The card is failing", t);
    }
    else if (c->places < DM_CAP_FEW)
        result_box(ST_INFO, "Hardly any free space",
                   "Only free places can be tested, and the card has very few. Those kept their data.\n\nFree up some space "
                   "and test it again to be sure.");
    else if (!dm_capacity_whole(c))
    {
        dm_fmt_size(real, sizeof(real), (uint64_t)c->tested * 512);
        phrase(t, sizeof(t),
               "The card says it has %s, but only the first %s are in use. All the places tested there kept their "
               "data.\n\nThe rest cannot be tested here. Format the card on a PC so that all of it is in use, or test it "
               "there with H2testw or F3.",
               says, real);
        result_box(ST_INFO, "Only a part was tested", t);
    }
    else
    {
        phrase(t, sizeof(t),
               "%lu places all over the card kept their data, so it has the %s it says.\n\nThis finds the usual fake cards. "
               "Only a test that fills the whole card checks every byte: H2testw or F3 on a PC.",
               (unsigned long)c->places, says);
        result_box(ST_PASS, "Not a fake card", t);
    }
}

void fake_card_test(void)
{
    static const char k_title[] = "Fake card test";
    char t[400];
    const dm_blockdev *card = plat_bd_card_rw();
    if (app_cannot(DM_NEED_WRITE, t, sizeof(t)))
    {
        msg_box(k_title, t);
        return;
    }
    if (!card)
    {
        msg_box(k_title, "The card cannot be written to.");
        return;
    }
    if (!ask_yes_no(k_title,
                    "Finds cards that hold less than they say.\n\nIt writes to free places all over the card, reads them "
                    "again and puts back what was there. Your files stay as they are.\n\nLeave the card in. It takes about "
                    "a minute.",
                    "Start", "Cancel"))
        return;
    dm_capacity c;
    uint32_t salt;
    app_random(&salt, sizeof(salt));
    plat_sleep_allowed(false);
    plat_card_prepare();
    work_begin(k_title, "Looking for free places");
    dm_capacity_test(card, salt, work_progress_cb, NULL, &c);
    work_end();
    plat_card_sync();
    plat_sleep_allowed(true);
    if (c.cancelled)
        msg_box(k_title, "Stopped. Everything on the card is as it was before.");
    else if (!c.ran)
    {
        phrase(t, sizeof(t), "%s\n\nNothing was changed.", c.error);
        msg_box(k_title, t);
    }
    else
    {
        A.capacity = c;
        storage_again();
        tell(&c);
    }
}
