// DS Medic - the undo journal: a file on the card with the old and the new
// contents of every sector that a repair changes. With it a repair that was
// cut off can be taken back.
// SPDX-License-Identifier: MIT
#include "repair.h"
#include "journal.h"
#include "hash.h"

#include <string.h>

typedef struct
{
    uint32_t sector, crc_orig, crc_new, flags;
} j_ent;

bool dm_j_read(const dm_jstore *js, uint32_t off, void *buf, uint32_t len)
{
    return js && js->read && js->read(js->ctx, off, buf, len);
}

bool dm_j_write(const dm_jstore *js, uint32_t off, const void *buf, uint32_t len)
{
    return js && js->write && js->write(js->ctx, off, buf, len);
}

void dm_j_head_make(uint8_t h[512], const dm_jinfo *i, uint32_t table_crc)
{
    memset(h, 0, 512);
    memcpy(h, J_MAGIC, 16);
    dm_wr32le(h + 16, J_VERSION);
    dm_wr32le(h + 20, i->state);
    dm_wr32le(h + 24, i->device);
    dm_wr32le(h + 28, i->count);
    dm_wr32le(h + 32, i->dev_sectors);
    dm_wr32le(h + 36, i->fingerprint);
    dm_wr32le(h + 40, i->time);
    dm_wr32le(h + 44, table_crc);
    dm_wr32le(h + 48, i->seq);
    memcpy(h + 52, i->title, 63);
    dm_wr32le(h + 508, dm_crc32(h, 508));
}

bool dm_j_head_read(const uint8_t h[512], dm_jinfo *i, uint32_t *table_crc)
{
    memset(i, 0, sizeof(*i));
    if (memcmp(h, J_MAGIC, 16) != 0 || dm_rd32le(h + 16) != J_VERSION || dm_rd32le(h + 508) != dm_crc32(h, 508))
        return false;
    i->state = dm_rd32le(h + 20);
    i->device = dm_rd32le(h + 24);
    i->count = dm_rd32le(h + 28);
    i->dev_sectors = dm_rd32le(h + 32);
    i->fingerprint = dm_rd32le(h + 36);
    i->time = dm_rd32le(h + 40);
    if (table_crc)
        *table_crc = dm_rd32le(h + 44);
    i->seq = dm_rd32le(h + 48);
    memcpy(i->title, h + 52, 63);
    i->title[63] = '\0';
    for (int k = 0; i->title[k]; k++)
        if ((uint8_t)i->title[k] < 0x20 || (uint8_t)i->title[k] > 0x7E)
            i->title[k] = '?';
    i->valid = i->state <= DM_J_DAMAGED && i->count <= DM_J_MAX_ENTRIES;
    return i->valid;
}

bool dm_journal_info(const dm_jstore *js, dm_jinfo *out)
{
    uint8_t h[512];
    memset(out, 0, sizeof(*out));
    if (!dm_j_read(js, 0, h, 512))
        return false;
    return dm_j_head_read(h, out, NULL);
}

bool dm_journal_set_state(const dm_jstore *js, uint32_t state)
{
    uint8_t h[512], chk[512];
    dm_jinfo i;
    uint32_t tcrc = 0;
    if (!dm_j_read(js, 0, h, 512) || !dm_j_head_read(h, &i, &tcrc))
        return false;
    i.state = state;
    dm_j_head_make(h, &i, tcrc);
    if (!dm_j_write(js, 0, h, 512))
        return false;
    return dm_j_read(js, 0, chk, 512) && memcmp(h, chk, 512) == 0;
}

const char *dm_jstate_name(uint32_t state)
{
    switch (state)
    {
        case DM_J_CLEAN:
            return "clean";
        case DM_J_ARMED:
            return "prepared";
        case DM_J_WRITING:
            return "writing";
        case DM_J_DONE:
            return "finished";
        case DM_J_UNDONE:
            return "rolled back";
        case DM_J_DAMAGED:
            return "not fully rolled back";
        default:
            return "unknown";
    }
}

const char *dm_tx_result_name(dm_tx_result r)
{
    switch (r)
    {
        case DM_TX_OK:
            return "repaired and verified";
        case DM_TX_NOCHANGE:
            return "nothing to change";
        case DM_TX_ABORTED:
            return "not started (nothing was changed)";
        case DM_TX_ROLLED_BACK:
            return "failed - everything was put back";
        case DM_TX_DAMAGED:
            return "failed - could not put everything back";
        default:
            return "?";
    }
}
