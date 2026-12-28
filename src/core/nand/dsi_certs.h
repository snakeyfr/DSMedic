// DS Medic - /sys/cert.sys on a DSi's NAND: Nintendo's certificates.
//
// They stand one behind the other. Each one says who signed it and whose key
// is in it (GBATEK, "DSi SD/MMC Firmware dev.kp and cert.sys Certificate
// Files"; the sizes of every kind: https://wiibrew.org/wiki/Certificate_chain):
//
//   signature   its type, the signature, zeros
//   signed by   40h bytes, "Root-CA00000001" for example
//   key         its type, whose it is (40h bytes, "CP00000007" for example),
//               4 bytes, the key, zeros
//
// A new DSi has three. More were added when it was used with the DSi Shop, so
// the file is not the same on every console. What the DSi's own menu (1.4.2)
// thinks of a changed file was tried out in an emulator: it starts as long as
// CA00000001 and CP00000007 are whole. The order, how many others there are
// and what comes behind them make no difference to it.
// SPDX-License-Identifier: MIT
#ifndef DM_DSI_CERTS_H
#define DM_DSI_CERTS_H

#include "dm_common.h"

#define DM_CERTS_MAX 12

typedef struct
{
    int count;                   // how many could be read
    char name[DM_CERTS_MAX][12]; // whose keys they hold, "?" for a damaged one
    bool menu;                   // the two that the DSi's own menu needs are whole
    bool all;                    // so is everything else, and nothing is missing
} dm_certs;

// Reads the whole file. The signatures are not checked: a lost sector shows
// anyway, because every sector has something in it that is always the same.
void dm_certs_read(const uint8_t *file, uint32_t size, dm_certs *out);

#endif // DM_DSI_CERTS_H
