// Screenshots as PNG files.
// SPDX-License-Identifier: MIT
#include "harness.h"

#include <cstdio>

#include <zlib.h>

#include "GPU.h"

static void png_chunk(FILE *f, const char *type, const unsigned char *data, uint32_t len)
{
    unsigned char hdr[8] = { (unsigned char)(len >> 24), (unsigned char)(len >> 16), (unsigned char)(len >> 8),
                             (unsigned char)len,         (unsigned char)type[0],    (unsigned char)type[1],
                             (unsigned char)type[2],     (unsigned char)type[3] };
    fwrite(hdr, 1, 8, f);
    if (len)
        fwrite(data, 1, len, f);
    uLong crc = crc32(0, hdr + 4, 4);
    if (len)
        crc = crc32(crc, data, len);
    unsigned char c[4] = { (unsigned char)(crc >> 24), (unsigned char)(crc >> 16), (unsigned char)(crc >> 8),
                           (unsigned char)crc };
    fwrite(c, 1, 4, f);
}

bool write_png(const std::string &path, int w, int h, const std::vector<unsigned char> &rgb)
{
    std::vector<unsigned char> raw;
    raw.reserve((size_t)(w * 3 + 1) * h);
    for (int y = 0; y < h; y++)
    {
        raw.push_back(0);
        raw.insert(raw.end(), rgb.begin() + (size_t)y * w * 3, rgb.begin() + (size_t)(y + 1) * w * 3);
    }
    uLongf zlen = compressBound(raw.size());
    std::vector<unsigned char> z(zlen);
    if (compress2(z.data(), &zlen, raw.data(), raw.size(), 9) != Z_OK)
        return false;
    FILE *f = fopen(path.c_str(), "wb");
    if (!f)
        return false;
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    fwrite(sig, 1, 8, f);
    unsigned char ihdr[13] = { (unsigned char)(w >> 24), (unsigned char)(w >> 16), (unsigned char)(w >> 8),
                               (unsigned char)w,         (unsigned char)(h >> 24), (unsigned char)(h >> 16),
                               (unsigned char)(h >> 8),  (unsigned char)h,         8, 2, 0, 0, 0 };
    png_chunk(f, "IHDR", ihdr, 13);
    png_chunk(f, "IDAT", z.data(), (uint32_t)zlen);
    png_chunk(f, "IEND", nullptr, 0);
    return fclose(f) == 0;
}

// Copies the front buffers (0xAARRGGBB, top then bottom) into rgb.
bool grab_screens(NDS &nds, std::vector<unsigned char> &rgb)
{
    void *top = nullptr, *bot = nullptr;
    if (!nds.GPU.GetFramebuffers(&top, &bot) || !top || !bot)
        return false;
    int h = SCR_H * 2 + GAP;
    rgb.assign((size_t)SCR_W * h * 3, 0x30);
    for (int s = 0; s < 2; s++)
    {
        const u32 *src = static_cast<const u32 *>(s ? bot : top);
        int y0 = s ? SCR_H + GAP : 0;
        for (int y = 0; y < SCR_H; y++)
            for (int x = 0; x < SCR_W; x++)
            {
                u32 c = src[y * SCR_W + x];
                unsigned char *p = &rgb[((size_t)(y0 + y) * SCR_W + x) * 3];
                p[0] = (unsigned char)(c >> 16);
                p[1] = (unsigned char)(c >> 8);
                p[2] = (unsigned char)c;
            }
    }
    return true;
}
