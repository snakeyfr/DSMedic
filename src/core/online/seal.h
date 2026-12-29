// DS Medic - the sealed channel to the DS Medic server.
//
// The DS has no modern TLS, so its connections are plain http. Whatever DS
// Medic sends or asks is therefore encrypted here, for the server's public
// key, which is built into the app: nobody in between can read it, change it,
// or answer in the server's place. server/PROTOCOL.md has every byte, and
// server/src/shared/seal.js is the other side.
//
//   request  "DSM1" | E 32 | tag 16 | text      text = "<op>\n<body>"
//   answer   "DSA1" | nonce 24 | tag 16 | text  text = "<status>\n<body>"
//
//   E = a one-time X25519 public key, S = the server's
//   K = SHA-512("DSMedic box v1" | X25519(E, S) | E | S)
//   XChaCha20-Poly1305 with K[0..32] for the request, K[32..64] for the answer
// SPDX-License-Identifier: MIT
#ifndef DM_SEAL_H
#define DM_SEAL_H

#include "dm_common.h"

#define DM_SEAL_REQUEST_HEAD 52 // bytes before the encrypted text
#define DM_SEAL_ANSWER_HEAD 44
#define DM_SEAL_OP_MAX 31

// "9c62...8e2a" (64 hex digits) to 32 bytes.
bool dm_key_from_hex(const char *hex, uint8_t key[32]);

// Seals "<op>\n<body>" into out and keeps what opens the answer in
// answer_key. random: 32 bytes nobody can guess. The one-time key comes from
// them and from the message, so a weak random number never makes two different
// messages share a key. Returns the length, 0 when it does not fit or the
// server's key cannot be one.
size_t dm_seal_request(const uint8_t server_key[32], const uint8_t random[32], const char *op, const void *body,
                       size_t n, uint8_t *out, size_t cap, uint8_t answer_key[32]);

// Can these first n bytes of an answer be a sealed one?
bool dm_seal_is_answer(const void *start, size_t n);
// Opens an answer in place. Returns the server's status (200, 400, ...), with
// body and blen the text after it (NUL-terminated: the last byte moves up),
// or -1 when this server did not make it for this request.
int dm_seal_open(const uint8_t answer_key[32], uint8_t *answer, size_t n, char **body, size_t *blen);

// ---- who a report is from ----------------------------------------------------------------------

// What proves that reports came from this console and card, for "Delete my
// data": a one-way mix of a random secret kept on the card and the console's
// MAC address. It is only sent, encrypted, to delete the reports.
void dm_device_token(const uint8_t secret[16], const uint8_t mac[6], uint8_t console_type, uint8_t token[32]);
// The device ID in reports, "XXXX-XXXX-XXXX-XXXX": a one-way mix of the
// token, so that somebody who sees the ID can neither delete anything nor
// find out the MAC address. The same console and card always give the same ID.
void dm_device_id(const uint8_t token[32], char out[20]);

// ---- random numbers -------------------------------------------------------------------------------

// A pool that collects whatever cannot be predicted (times of key presses,
// card and network delays). Everything put in stays in: nothing takes away
// from what was there before.
typedef struct
{
    uint8_t pool[64];
} dm_random;

void dm_random_add(dm_random *r, const void *data, size_t n);
// Random bytes. The pool changes so that earlier bytes cannot be found again.
void dm_random_get(dm_random *r, void *out, size_t n);

// ---- the server's side, for tests ------------------------------------------------------------------

// The public key of 32 secret bytes.
void dm_seal_public_key(const uint8_t seed[32], uint8_t key[32]);
// Opens a request in place: op and body point into it. False when it was not
// sealed for this server.
bool dm_seal_open_request(const uint8_t seed[32], uint8_t *box, size_t n, char **op, char **body, size_t *blen,
                          uint8_t answer_key[32]);
// Seals an answer into out. Returns its length, 0 when it does not fit.
size_t dm_seal_answer(const uint8_t answer_key[32], const uint8_t nonce[24], int status, const void *body, size_t n,
                      uint8_t *out, size_t cap);

#endif // DM_SEAL_H
