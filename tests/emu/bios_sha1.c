// SHA-1 for melonDS's free DSi boot ROM.
//
// The SDK works out how a DSi's NAND is encrypted with a function of the boot ROM (SWI 27h, SHA-1). melonDS comes with
// a free boot ROM, so that no copy of a real one is needed, but this function is missing in it. The emulator tests add
// it: harness/console.cpp copies this code into an empty part of the free ROM (0x2100) and enters it into the ROM's list
// of functions.
//
//     r0: where the 20 bytes of the hash go    r1: the data    r2: its length in bytes
//
// SPDX-License-Identifier: MIT

// Has to stand first in the file. The ROM's way back stands behind it; the harness fills it in.
__asm__(".text\n"
        ".arm\n"
        "    stmfd sp!, {r0-r3, r12, lr}\n"
        "    bl sha1\n"
        "    ldmfd sp!, {r0-r3, r12, lr}\n"
        "    ldr pc, back\n"
        "back:\n"
        "    .word 0\n");

typedef unsigned int u32;
typedef unsigned char u8;

static u32 rol(u32 x, int n)
{
    return x << n | x >> (32 - n);
}

static u8 byte_at(const u8 *data, u32 len, u32 blocks, u32 i)
{
    if (i < len)
        return data[i];
    if (i == len)
        return 0x80;
    u32 end = blocks * 64 - 4; // the length in bits, the high byte first
    return i >= end ? (u8)(len << 3 >> (24 - 8 * (i - end))) : 0;
}

__attribute__((used)) void sha1(u8 *out, const u8 *data, u32 len)
{
    u32 h[5] = { 0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0 };
    u32 blocks = (len + 8) / 64 + 1;
    for (u32 b = 0; b < blocks; b++)
    {
        u32 w[16], s[5];
        for (int i = 0; i < 16; i++)
        {
            w[i] = 0;
            for (int j = 0; j < 4; j++)
                w[i] = w[i] << 8 | byte_at(data, len, blocks, b * 64 + (u32)(i * 4 + j));
        }
        for (int i = 0; i < 5; i++)
            s[i] = h[i];
        for (int i = 0; i < 80; i++)
        {
            if (i >= 16)
                w[i & 15] = rol(w[(i + 13) & 15] ^ w[(i + 8) & 15] ^ w[(i + 2) & 15] ^ w[i & 15], 1);
            u32 f, k;
            if (i < 20)
                f = (s[1] & s[2]) | (~s[1] & s[3]), k = 0x5A827999;
            else if (i < 40)
                f = s[1] ^ s[2] ^ s[3], k = 0x6ED9EBA1;
            else if (i < 60)
                f = (s[1] & s[2]) | (s[1] & s[3]) | (s[2] & s[3]), k = 0x8F1BBCDC;
            else
                f = s[1] ^ s[2] ^ s[3], k = 0xCA62C1D6;
            u32 t = rol(s[0], 5) + f + s[4] + k + w[i & 15];
            s[4] = s[3];
            s[3] = s[2];
            s[2] = rol(s[1], 30);
            s[1] = s[0];
            s[0] = t;
        }
        for (int i = 0; i < 5; i++)
            h[i] += s[i];
    }
    for (int i = 0; i < 20; i++)
        out[i] = (u8)(h[i / 4] >> (24 - 8 * (i % 4)));
}
