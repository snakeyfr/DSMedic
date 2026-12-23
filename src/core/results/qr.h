// DS Medic - QR code encoder (byte mode, versions 1-15, ECC level L or M).
//
// Used to hand a short result summary to a phone: the console shows the
// code, the phone's camera reads it. No network needed.
// SPDX-License-Identifier: MIT
#ifndef DM_QR_H
#define DM_QR_H

#include "dm_common.h"

#define DM_QR_MAX_VERSION 15
#define DM_QR_MAX_SIZE (17 + 4 * DM_QR_MAX_VERSION)

enum
{
    DM_QR_ECC_L = 0, // about 7% of the code can be damaged
    DM_QR_ECC_M = 1, // about 15%
};

typedef struct
{
    int version; // 1..DM_QR_MAX_VERSION
    int size;    // modules per side: 17 + 4 * version
    int ecc;
    int mask;
    uint8_t m[DM_QR_MAX_SIZE * DM_QR_MAX_SIZE]; // bit 0: dark, bit 1: function pattern
} dm_qr;

// Encodes len bytes with the smallest version up to max_version that holds
// them. False when they do not fit.
bool dm_qr_encode(const uint8_t *data, size_t len, int ecc, int max_version, dm_qr *out);
// Bytes that fit in byte mode at this version and level.
int dm_qr_capacity(int version, int ecc);

static inline bool dm_qr_dark(const dm_qr *q, int x, int y)
{
    return (q->m[y * q->size + x] & 1) != 0;
}

#endif // DM_QR_H
