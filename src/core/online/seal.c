// DS Medic - the sealed channel to the DS Medic server (see seal.h), device
// IDs and random numbers. The cryptography itself is Monocypher's.
// SPDX-License-Identifier: MIT
#include "seal.h"

#include <stdio.h>

#include "monocypher-ed25519.h"
#include "monocypher.h"

static const char k_label[] = "DSMedic box v1";
#define MAGIC_LEN 4
#define KEY_LEN 32
#define TAG_LEN 16
#define NONCE_LEN 24

static int hexval(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

bool dm_key_from_hex(const char *hex, uint8_t key[32])
{
    if (!hex || strlen(hex) != 64)
        return false;
    for (int i = 0; i < 32; i++)
    {
        int h = hexval(hex[2 * i]), l = hexval(hex[2 * i + 1]);
        if (h < 0 || l < 0)
            return false;
        key[i] = (uint8_t)(h << 4 | l);
    }
    return true;
}

static void sha512_part(crypto_sha512_ctx *c, const void *p, size_t n)
{
    crypto_sha512_update(c, p, n);
}

// The two keys of an exchange: mine is one side's secret, theirs the other
// side's public key. False for a public key that would make the result known
// to everyone.
static bool shared_keys(const uint8_t mine[32], const uint8_t theirs[32], const uint8_t e[32], const uint8_t s[32],
                        uint8_t keys[64])
{
    static const uint8_t zero[32];
    uint8_t shared[32];
    crypto_x25519(shared, mine, theirs);
    bool ok = crypto_verify32(shared, zero) != 0;
    crypto_sha512_ctx c;
    crypto_sha512_init(&c);
    sha512_part(&c, k_label, sizeof(k_label) - 1);
    sha512_part(&c, shared, 32);
    sha512_part(&c, e, 32);
    sha512_part(&c, s, 32);
    crypto_sha512_final(&c, keys);
    crypto_wipe(shared, sizeof(shared));
    return ok;
}

size_t dm_seal_request(const uint8_t server_key[32], const uint8_t random[32], const char *op, const void *body,
                       size_t n, uint8_t *out, size_t cap, uint8_t answer_key[32])
{
    static const uint8_t nonce[NONCE_LEN]; // every request has its own key, so it can stay zero
    size_t ol = strlen(op);
    if (!ol || ol > DM_SEAL_OP_MAX || cap < DM_SEAL_REQUEST_HEAD + ol + 1 || n > cap - DM_SEAL_REQUEST_HEAD - ol - 1)
        return 0;
    uint8_t secret[32], keys[64];
    crypto_blake2b_ctx b;
    crypto_blake2b_keyed_init(&b, sizeof(secret), random, 32);
    crypto_blake2b_update(&b, (const uint8_t *)op, ol + 1);
    if (n)
        crypto_blake2b_update(&b, body, n);
    crypto_blake2b_final(&b, secret);

    uint8_t *e = out + MAGIC_LEN, *tag = e + KEY_LEN, *text = out + DM_SEAL_REQUEST_HEAD;
    if (n)
        memmove(text + ol + 1, body, n);
    memcpy(text, op, ol);
    text[ol] = '\n';
    memcpy(out, "DSM1", MAGIC_LEN);
    crypto_x25519_public_key(e, secret);
    bool ok = shared_keys(secret, server_key, e, server_key, keys);
    if (ok)
    {
        crypto_aead_lock(text, tag, keys, nonce, out, MAGIC_LEN + KEY_LEN, text, ol + 1 + n);
        memcpy(answer_key, keys + 32, 32);
    }
    crypto_wipe(secret, sizeof(secret));
    crypto_wipe(keys, sizeof(keys));
    return ok ? DM_SEAL_REQUEST_HEAD + ol + 1 + n : 0;
}

static const char k_answer[] = "DSA1";

bool dm_seal_is_answer(const void *start, size_t n)
{
    return memcmp(start, k_answer, n < MAGIC_LEN ? n : MAGIC_LEN) == 0;
}

int dm_seal_open(const uint8_t answer_key[32], uint8_t *answer, size_t n, char **body, size_t *blen)
{
    if (n < DM_SEAL_ANSWER_HEAD + 4 || !dm_seal_is_answer(answer, n))
        return -1;
    const uint8_t *nonce = answer + MAGIC_LEN, *tag = nonce + NONCE_LEN;
    uint8_t *text = answer + DM_SEAL_ANSWER_HEAD;
    size_t tl = n - DM_SEAL_ANSWER_HEAD;
    if (crypto_aead_unlock(text, tag, answer_key, nonce, answer, MAGIC_LEN, text, tl) != 0)
        return -1;
    int status = 0;
    for (int i = 0; i < 3; i++)
    {
        if (text[i] < '0' || text[i] > '9')
            return -1;
        status = status * 10 + (text[i] - '0');
    }
    if (text[3] != '\n')
        return -1;
    // one byte to the front, over the line break, makes room for the NUL
    *blen = tl - 4;
    memmove(text + 3, text + 4, *blen);
    text[3 + *blen] = 0;
    *body = (char *)text + 3;
    return status;
}

// ---------------------------------------------------------------------------
// who a report is from

void dm_device_token(const uint8_t secret[16], const uint8_t mac[6], uint8_t console_type, uint8_t token[32])
{
    static const char tag[] = "DSMedic owner v1";
    uint8_t h[64];
    crypto_sha512_ctx c;
    crypto_sha512_init(&c);
    sha512_part(&c, tag, sizeof(tag) - 1);
    sha512_part(&c, secret, 16);
    sha512_part(&c, mac, 6);
    sha512_part(&c, &console_type, 1);
    crypto_sha512_final(&c, h);
    memcpy(token, h, 32);
    crypto_wipe(h, sizeof(h));
}

void dm_device_id(const uint8_t token[32], char out[20])
{
    static const char tag[] = "DSMedic device v2";
    uint8_t h[64];
    crypto_sha512_ctx c;
    crypto_sha512_init(&c);
    sha512_part(&c, tag, sizeof(tag) - 1);
    sha512_part(&c, token, 32);
    crypto_sha512_final(&c, h);
    snprintf(out, 20, "%02X%02X-%02X%02X-%02X%02X-%02X%02X", h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7]);
}

// ---------------------------------------------------------------------------
// random numbers

static void pool_mix(dm_random *r, char what, const void *data, size_t n, uint8_t *out)
{
    crypto_blake2b_ctx b;
    crypto_blake2b_keyed_init(&b, 64, r->pool, sizeof(r->pool));
    crypto_blake2b_update(&b, (const uint8_t *)&what, 1);
    if (n)
        crypto_blake2b_update(&b, data, n);
    crypto_blake2b_final(&b, out);
}

void dm_random_add(dm_random *r, const void *data, size_t n)
{
    pool_mix(r, 'a', data, n, r->pool);
}

void dm_random_get(dm_random *r, void *out, size_t n)
{
    uint8_t *o = out, h[64];
    for (uint32_t block = 0; n; block++)
    {
        pool_mix(r, 'o', &block, sizeof(block), h);
        size_t k = n < sizeof(h) ? n : sizeof(h);
        memcpy(o, h, k);
        o += k;
        n -= k;
    }
    pool_mix(r, 'n', NULL, 0, r->pool);
    crypto_wipe(h, sizeof(h));
}

// ---------------------------------------------------------------------------
// the server's side, for tests

void dm_seal_public_key(const uint8_t seed[32], uint8_t key[32])
{
    crypto_x25519_public_key(key, seed);
}

bool dm_seal_open_request(const uint8_t seed[32], uint8_t *box, size_t n, char **op, char **body, size_t *blen,
                          uint8_t answer_key[32])
{
    static const uint8_t nonce[NONCE_LEN];
    if (n < DM_SEAL_REQUEST_HEAD + 2 || memcmp(box, "DSM1", MAGIC_LEN) != 0)
        return false;
    uint8_t s[32], keys[64];
    const uint8_t *e = box + MAGIC_LEN, *tag = e + KEY_LEN;
    uint8_t *text = box + DM_SEAL_REQUEST_HEAD;
    size_t tl = n - DM_SEAL_REQUEST_HEAD;
    crypto_x25519_public_key(s, seed);
    if (!shared_keys(seed, e, e, s, keys) ||
        crypto_aead_unlock(text, tag, keys, nonce, box, MAGIC_LEN + KEY_LEN, text, tl) != 0)
        return false;
    uint8_t *nl = memchr(text, '\n', tl);
    if (!nl)
        return false;
    *nl = 0;
    *op = (char *)text;
    *body = (char *)nl + 1;
    *blen = tl - (size_t)(nl + 1 - text);
    memcpy(answer_key, keys + 32, 32);
    return true;
}

size_t dm_seal_answer(const uint8_t answer_key[32], const uint8_t nonce[24], int status, const void *body, size_t n,
                      uint8_t *out, size_t cap)
{
    if (cap < DM_SEAL_ANSWER_HEAD + 4 || n > cap - DM_SEAL_ANSWER_HEAD - 4 || status < 100 || status > 999)
        return 0;
    uint8_t *text = out + DM_SEAL_ANSWER_HEAD, *tag = out + MAGIC_LEN + NONCE_LEN;
    if (n)
        memmove(text + 4, body, n);
    text[0] = (uint8_t)('0' + status / 100);
    text[1] = (uint8_t)('0' + status / 10 % 10);
    text[2] = (uint8_t)('0' + status % 10);
    text[3] = '\n';
    memcpy(out, k_answer, MAGIC_LEN);
    memcpy(out + MAGIC_LEN, nonce, NONCE_LEN);
    crypto_aead_lock(text, tag, answer_key, nonce, out, MAGIC_LEN, text, n + 4);
    return DM_SEAL_ANSWER_HEAD + 4 + n;
}
