// DS Medic - host test helpers: image-backed block devices.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "tt.h"

int tt_failures, tt_checks;
const char *tt_current = "";

static bool img_read(void *ctx, uint32_t sector, uint32_t count, void *buf)
{
    tt_img *img = (tt_img *)ctx;
    img->reads++;
    if (img->bad_hi > img->bad_lo && sector < img->bad_hi && sector + count > img->bad_lo)
        return false;
    uint64_t off = (uint64_t)sector * 512, len = (uint64_t)count * 512;
    if (off + len > img->size)
        return false;
    if (img->mem)
        memcpy(buf, img->mem + off, len);
    else if (fseeko(img->f, (off_t)off, SEEK_SET) != 0 || fread(buf, 1, len, img->f) != len)
        return false;
    for (int i = 0; i < img->npatch; i++)
        if (img->patch_lba[i] >= sector && img->patch_lba[i] < sector + count)
            memcpy((uint8_t *)buf + (img->patch_lba[i] - sector) * 512, img->patch[i], 512);
    return true;
}

void tt_img_patch(tt_img *img, uint32_t lba, const uint8_t data[512])
{
    for (int i = 0; i < img->npatch; i++)
        if (img->patch_lba[i] == lba)
        {
            memcpy(img->patch[i], data, 512);
            return;
        }
    if (img->npatch < 16)
    {
        img->patch_lba[img->npatch] = lba;
        memcpy(img->patch[img->npatch++], data, 512);
    }
}

bool tt_img_open(tt_img *img, const char *path, bool to_ram)
{
    memset(img, 0, sizeof(*img));
    img->f = fopen(path, "rb");
    if (!img->f)
    {
        fprintf(stderr, "cannot open %s (run make testimg)\n", path);
        return false;
    }
    fseeko(img->f, 0, SEEK_END);
    img->size = (uint64_t)ftello(img->f);
    fseeko(img->f, 0, SEEK_SET);
    if (to_ram)
    {
        img->mem = (uint8_t *)malloc(img->size);
        if (!img->mem || fread(img->mem, 1, img->size, img->f) != img->size)
            return false;
    }
    return true;
}

void tt_img_close(tt_img *img)
{
    if (img->f)
        fclose(img->f);
    free(img->mem);
    memset(img, 0, sizeof(*img));
}

void tt_img_bd(tt_img *img, dm_blockdev *bd)
{
    bd->read = img_read;
    bd->ctx = img;
    bd->num_sectors = (uint32_t)(img->size / 512);
}

const char *tt_path(const char *name)
{
    static char buf[4][256];
    static int i;
    i = (i + 1) & 3;
    const char *dir = getenv("DM_TESTIMG");
    snprintf(buf[i], sizeof(buf[i]), "%s/%s", dir ? dir : "build/testimg", name);
    return buf[i];
}

int tt_find(const dm_section *s, const char *needle)
{
    for (int i = 0; i < s->nlines; i++)
        if (strstr(s->lines[i].text, needle))
            return s->lines[i].status;
    return -1;
}

void tt_dump(const dm_section *s)
{
    fprintf(stderr, "---- %s (%s) status %s\n", s->title, s->id, dm_status_tag(s->status));
    for (int i = 0; i < s->nlines; i++)
        fprintf(stderr, "  [%s] %s\n", dm_status_tag((dm_status)s->lines[i].status), s->lines[i].text);
}

#include <time.h>

static uint64_t g_later; // us that the tests pretend have passed

void tt_time_passes(uint64_t us)
{
    g_later += us;
}

uint64_t dm_time_us(void)
{
#ifdef ARM9
    return g_later += 100;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u + g_later;
#endif
}

bool tt_stop_cb(void *ctx, int pct, const char *what)
{
    tt_stop *s = ctx;
    (void)pct;
    if (++s->calls == s->stop_at && strcmp(what, "Done") != 0)
        s->stopped = true;
    return !s->stopped;
}
