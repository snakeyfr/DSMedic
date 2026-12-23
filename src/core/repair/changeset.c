// DS Medic - change sets: the sectors that a repair wants to change, with
// their new contents. Nothing is written here.
// SPDX-License-Identifier: MIT
#include "repair.h"

#include <stdlib.h>
#include <string.h>

void dm_cs_init(dm_changeset *cs, const dm_blockdev *bd)
{
    memset(cs, 0, sizeof(*cs));
    cs->bd = bd;
}

void dm_cs_free(dm_changeset *cs)
{
    for (uint32_t i = 0; i < cs->n; i++)
        free(cs->e[i].data);
    free(cs->e);
    cs->e = NULL;
    cs->n = cs->cap = 0;
}

static dm_cs_ent *cs_find(dm_changeset *cs, uint32_t sector)
{
    if (cs->last < cs->n && cs->e[cs->last].sector == sector)
        return &cs->e[cs->last];
    for (uint32_t i = 0; i < cs->n; i++)
        if (cs->e[i].sector == sector)
        {
            cs->last = i;
            return &cs->e[i];
        }
    return NULL;
}

static dm_cs_ent *cs_add(dm_changeset *cs, uint32_t sector)
{
    if (cs->n == cs->cap)
    {
        uint32_t ncap = cs->cap ? cs->cap * 2 : 16;
        dm_cs_ent *ne = (dm_cs_ent *)realloc(cs->e, ncap * sizeof(dm_cs_ent));
        if (!ne)
        {
            cs->failed = true;
            return NULL;
        }
        cs->e = ne;
        cs->cap = ncap;
    }
    uint8_t *d = (uint8_t *)malloc(512);
    if (!d)
    {
        cs->failed = true;
        return NULL;
    }
    dm_cs_ent *e = &cs->e[cs->n];
    e->sector = sector;
    e->data = d;
    cs->last = cs->n;
    cs->n++;
    return e;
}

uint8_t *dm_cs_sector(dm_changeset *cs, uint32_t sector)
{
    dm_cs_ent *e = cs_find(cs, sector);
    if (e)
        return e->data;
    uint8_t tmp[512];
    if (!dm_bd_read(cs->bd, sector, 1, tmp))
    {
        cs->failed = true;
        return NULL;
    }
    e = cs_add(cs, sector);
    if (!e)
        return NULL;
    memcpy(e->data, tmp, 512);
    return e->data;
}

bool dm_cs_put(dm_changeset *cs, uint32_t sector, const uint8_t data[512])
{
    dm_cs_ent *e = cs_find(cs, sector);
    if (!e)
        e = cs_add(cs, sector);
    if (!e)
        return false;
    memcpy(e->data, data, 512);
    return true;
}

uint32_t dm_cs_changes(const dm_changeset *cs)
{
    uint8_t now[512];
    uint32_t n = 0;
    for (uint32_t i = 0; i < cs->n; i++)
        n += !dm_bd_read(cs->bd, cs->e[i].sector, 1, now) || memcmp(now, cs->e[i].data, 512) != 0;
    return n;
}

static uint32_t fat_denorm(const dm_fat *v, uint32_t val)
{
    if (v->type == DM_FS_FAT32)
        return val & 0x0FFFFFFFu;
    uint32_t top = v->type == DM_FS_FAT16 ? 0xFFF0u : 0xFF0u;
    if (val >= 0x0FFFFFF0u)
        return top | (val & 0xF);
    return val & (v->type == DM_FS_FAT16 ? 0xFFFFu : 0xFFFu);
}

static bool fat_set_one(dm_changeset *cs, const dm_fat *v, int copy, uint32_t c, uint32_t val)
{
    uint32_t base = v->fat_lba + (uint32_t)copy * v->fat_size;
    uint32_t raw = fat_denorm(v, val);
    if (v->type == DM_FS_FAT32 || v->type == DM_FS_FAT16)
    {
        uint32_t esz = v->type == DM_FS_FAT32 ? 4 : 2;
        uint32_t off = c * esz;
        if (off / 512 >= v->fat_size)
            return false;
        uint8_t *p = dm_cs_sector(cs, base + off / 512);
        if (!p)
            return false;
        p += off % 512;
        if (esz == 4)
            dm_wr32le(p, (dm_rd32le(p) & 0xF0000000u) | raw); // keep the 4 reserved bits
        else
            dm_wr16le(p, (uint16_t)raw);
        return true;
    }
    uint32_t off = c + c / 2;
    if ((off + 1) / 512 >= v->fat_size)
        return false;
    uint8_t *p0 = dm_cs_sector(cs, base + off / 512);
    if (!p0)
        return false;
    uint8_t *p1 = dm_cs_sector(cs, base + (off + 1) / 512);
    if (!p1)
        return false;
    uint8_t *b0 = p0 + off % 512;
    uint8_t *b1 = p1 + (off + 1) % 512;
    if (c & 1)
    {
        *b0 = (uint8_t)((*b0 & 0x0F) | ((raw & 0x0F) << 4));
        *b1 = (uint8_t)(raw >> 4);
    }
    else
    {
        *b0 = (uint8_t)raw;
        *b1 = (uint8_t)((*b1 & 0xF0) | ((raw >> 8) & 0x0F));
    }
    return true;
}

bool dm_cs_fat_set(dm_changeset *cs, const dm_fat *v, int copy, uint32_t cluster, uint32_t value)
{
    if (!dm_fat_clus_ok(v, cluster))
        return false;
    int first = copy < 0 ? 0 : copy;
    int last = copy < 0 ? v->num_fats - 1 : copy;
    for (int k = first; k <= last; k++)
        if (!fat_set_one(cs, v, k, cluster, value))
            return false;
    return true;
}

uint32_t dm_cs_fat_get(dm_changeset *cs, const dm_fat *v, int copy, uint32_t c)
{
    if (!dm_fat_clus_ok(v, c) || copy < 0 || copy >= v->num_fats)
        return DM_FAT_ERR;
    uint32_t base = v->fat_lba + (uint32_t)copy * v->fat_size;
    uint32_t r;
    if (v->type == DM_FS_FAT32 || v->type == DM_FS_FAT16)
    {
        uint32_t esz = v->type == DM_FS_FAT32 ? 4 : 2;
        uint32_t off = c * esz;
        const uint8_t *p = dm_cs_sector(cs, base + off / 512);
        if (!p)
            return DM_FAT_ERR;
        p += off % 512;
        if (esz == 4)
            return dm_rd32le(p) & 0x0FFFFFFFu;
        r = dm_rd16le(p);
    }
    else
    {
        uint32_t off = c + c / 2;
        const uint8_t *p0 = dm_cs_sector(cs, base + off / 512);
        const uint8_t *p1 = p0 ? dm_cs_sector(cs, base + (off + 1) / 512) : NULL;
        if (!p0 || !p1)
            return DM_FAT_ERR;
        uint32_t val = (uint32_t)p0[off % 512] | ((uint32_t)p1[(off + 1) % 512] << 8);
        r = (c & 1) ? (val >> 4) : (val & 0xFFF);
    }
    uint32_t top = v->type == DM_FS_FAT16 ? 0xFFF0u : 0xFF0u;
    if (r >= top)
        return 0x0FFFFFF0u | (r & 0xF);
    return r;
}
