// The sealed channel to the DS Medic server, device IDs and random numbers:
// against the published test vectors, against values worked out by the
// server's own code (server/src/shared/seal.js), and against tampering.
// SPDX-License-Identifier: MIT
#include "monocypher-ed25519.h"
#include "monocypher.h"
#include "seal.h"
#include "tt.h"

static size_t unhex(const char *h, uint8_t *out)
{
    size_t n = 0;
    for (; h[0] && h[1]; h += 2)
    {
        unsigned v = 0;
        sscanf(h, "%2x", &v);
        out[n++] = (uint8_t)v;
    }
    return n;
}

static bool is_hex(const uint8_t *p, const char *h)
{
    uint8_t want[256];
    size_t n = unhex(h, want);
    return memcmp(p, want, n) == 0;
}

static void test_seal_primitives(void)
{
    // XChaCha20-Poly1305: draft-irtf-cfrg-xchacha, A.3.1
    static const char msg[] = "Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the "
                              "future, sunscreen would be it.";
    uint8_t key[32], nonce[24], ad[12], out[sizeof(msg)], tag[16];
    unhex("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f", key);
    unhex("404142434445464748494a4b4c4d4e4f5051525354555657", nonce);
    unhex("50515253c0c1c2c3c4c5c6c7", ad);
    crypto_aead_lock(out, tag, key, nonce, ad, sizeof(ad), (const uint8_t *)msg, sizeof(msg) - 1);
    CHECK(is_hex(tag, "c0875924c1c7987947deafd8780acf49"));
    CHECK(is_hex(out, "bd6d179d3e83d43b9576579493c0e939"));
    // X25519: RFC 7748, 6.1
    uint8_t alice[32], bob_pub[32], pub[32], shared[32];
    unhex("77076d0a7318a57d3c16c17251b26645df4c2f87ebc0992ab177fba51db92c2a", alice);
    unhex("de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f", bob_pub);
    dm_seal_public_key(alice, pub);
    CHECK(is_hex(pub, "8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a"));
    crypto_x25519(shared, alice, bob_pub);
    CHECK(is_hex(shared, "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742"));
    // SHA-512: FIPS 180-2, "abc"
    uint8_t h[64];
    crypto_sha512(h, (const uint8_t *)"abc", 3);
    CHECK(is_hex(h, "ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a"
                    "2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f"));
}

static void test_seal_key_hex(void)
{
    uint8_t k[32];
    CHECK(dm_key_from_hex("13be4feaeaf204c7fd3358fc9c00721881d174278128227ec674f37f7fe97b6d", k));
    CHECK(k[0] == 0x13 && k[31] == 0x6d);
    CHECK(dm_key_from_hex("13BE4FEAEAF204C7FD3358FC9C00721881D174278128227EC674F37F7FE97B6D", k));
    CHECK(!dm_key_from_hex("", k));
    CHECK(!dm_key_from_hex(NULL, k));
    CHECK(!dm_key_from_hex("13be4feaeaf204c7fd3358fc9c00721881d174278128227ec674f37f7fe97b6", k));
    CHECK(!dm_key_from_hex("13be4feaeaf204c7fd3358fc9c00721881d174278128227ec674f37f7fe97b6d0", k));
    CHECK(!dm_key_from_hex("13be4feaeaf204c7fd3358fc9c00721881d174278128227ec674f37f7fe97bxy", k));
}

// Made by the server's code: server/src/shared/seal.js with the server's secret
// bytes all 7 and the console's one-time key all 9.
static void test_seal_matches_server(void)
{
    uint8_t server[32], pub[32], akey[32], buf[256];
    memset(server, 7, sizeof(server));
    dm_seal_public_key(server, pub);
    CHECK(is_hex(pub, "13be4feaeaf204c7fd3358fc9c00721881d174278128227ec674f37f7fe97b6d"));
    size_t n = unhex("44534d3157db4b359f23ae5e146e4e2512056704722506348c150c14753d0c933d04d4211f8740802b9d70c0103aa0"
                     "b10a4f4cfabccadcd04ac9f7d04476deb08ab9857c099a17ea4d",
                     buf);
    char *op = NULL, *body = NULL;
    size_t bl = 0;
    CHECK(dm_seal_open_request(server, buf, n, &op, &body, &bl, akey));
    CHECK_STR(op, "upload");
    CHECK(bl == 14 && !memcmp(body, "{\"hello\":\"DS\"}", 14));
    CHECK(is_hex(akey, "0af6e21b71e0c02745e447e179c20c09ea23d35726f73c5e41b9a023cbc7ccb4"));
    n = unhex("4453413169b3e1fc2bcb4de92820ff50114b58a484f7fd897264ee588de0a5dfd7bc812e1f20bc7dd38ce6f2407aebcb39b7"
              "185ddef5b918324f41d14d5dbe825918dbafce9c50e3dbe17ab0b21fb2",
              buf);
    CHECK_EQ(dm_seal_open(akey, buf, n, &body, &bl), 200);
    CHECK_STR(body, "{\"ok\":true,\"id\":\"DM-7K3F-9QXC\"}");
    CHECK_EQ(bl, 31);
}

static void test_seal_round_trip(void)
{
    uint8_t server[32], pub[32], rnd[32], k1[32], k2[32], box[4096], nonce[24], ans[512];
    memset(server, 3, sizeof(server));
    memset(rnd, 5, sizeof(rnd));
    memset(nonce, 1, sizeof(nonce));
    dm_seal_public_key(server, pub);
    static char body[3000];
    for (size_t i = 0; i < sizeof(body); i++)
        body[i] = (char)(i * 7);
    static const size_t sizes[] = { 0, 1, 15, 16, 17, 63, 64, 65, 1000, 3000 };
    for (size_t i = 0; i < DM_ARRAY_LEN(sizes); i++)
    {
        size_t n = dm_seal_request(pub, rnd, "upload", body, sizes[i], box, sizeof(box), k1);
        CHECK_EQ(n, DM_SEAL_REQUEST_HEAD + 7 + sizes[i]);
        CHECK(!memcmp(box, "DSM1", 4));
        char *op, *b;
        size_t bl;
        CHECK(dm_seal_open_request(server, box, n, &op, &b, &bl, k2));
        CHECK_STR(op, "upload");
        CHECK(bl == sizes[i] && !memcmp(b, body, bl));
        CHECK(!memcmp(k1, k2, 32));
        size_t an = dm_seal_answer(k2, nonce, 503, body, i * 9, ans, sizeof(ans));
        CHECK_EQ(an, DM_SEAL_ANSWER_HEAD + 4 + i * 9);
        CHECK_EQ(dm_seal_open(k1, ans, an, &b, &bl), 503);
        CHECK(bl == i * 9 && !memcmp(b, body, bl) && b[bl] == 0);
    }
    // in place: the message already lies in the buffer
    uint8_t box2[128];
    size_t n = dm_seal_request(pub, rnd, "feedback", "typed by hand", 13, box, sizeof(box), k1);
    memcpy(box2 + 20, "typed by hand", 13);
    CHECK_EQ(dm_seal_request(pub, rnd, "feedback", box2 + 20, 13, box2, sizeof(box2), k2), n);
    CHECK(!memcmp(box, box2, n) && !memcmp(k1, k2, 32));
    // does not fit, or no usable request
    CHECK_EQ(dm_seal_request(pub, rnd, "upload", body, 100, box, DM_SEAL_REQUEST_HEAD + 106, k1), 0);
    CHECK_EQ(dm_seal_request(pub, rnd, "upload", body, 100, box, 10, k1), 0);
    CHECK_EQ(dm_seal_request(pub, rnd, "", body, 1, box, sizeof(box), k1), 0);
    CHECK_EQ(dm_seal_request(pub, rnd, "an operation with a name that is too long", body, 1, box, sizeof(box), k1), 0);
    CHECK_EQ(dm_seal_answer(k2, nonce, 200, body, 100, ans, 100), 0);
}

static void test_seal_hedged_keys(void)
{
    // the same (bad) random number with two messages: never the same key
    uint8_t server[32], pub[32], rnd[32] = { 0 }, k[32], a[256], b[256];
    memset(server, 3, sizeof(server));
    dm_seal_public_key(server, pub);
    size_t n = dm_seal_request(pub, rnd, "upload", "one", 3, a, sizeof(a), k);
    CHECK_EQ(dm_seal_request(pub, rnd, "upload", "two", 3, b, sizeof(b), k), n);
    CHECK(memcmp(a + 4, b + 4, 32) != 0);
    CHECK_EQ(dm_seal_request(pub, rnd, "upload", "one", 3, b, sizeof(b), k), n);
    CHECK(!memcmp(a, b, n));
    rnd[31] = 1;
    CHECK_EQ(dm_seal_request(pub, rnd, "upload", "one", 3, b, sizeof(b), k), n);
    CHECK(memcmp(a + 4, b + 4, 32) != 0);
    // op and body cannot be mixed up
    dm_seal_request(pub, rnd, "ab", "c", 1, a, sizeof(a), k);
    dm_seal_request(pub, rnd, "a", "bc", 2, b, sizeof(b), k);
    CHECK(memcmp(a + 4, b + 4, 32) != 0);
}

static void test_seal_is_answer(void)
{
    // as it arrives, byte by byte
    CHECK(dm_seal_is_answer("", 0));
    CHECK(dm_seal_is_answer("D", 1));
    CHECK(dm_seal_is_answer("DSA", 3));
    CHECK(dm_seal_is_answer("DSA1xyz", 7));
    CHECK(!dm_seal_is_answer("<", 1));
    CHECK(!dm_seal_is_answer("DSM1", 4));
    CHECK(!dm_seal_is_answer("<!DOCTYPE html>", 15));
}

static void test_seal_tampering(void)
{
    uint8_t server[32], other[32], pub[32], rnd[32], k1[32], k2[32], box[256], ans[128], t[256];
    memset(server, 3, sizeof(server));
    memset(other, 4, sizeof(other));
    memset(rnd, 5, sizeof(rnd));
    uint8_t nonce[24] = { 1 };
    dm_seal_public_key(server, pub);
    size_t n = dm_seal_request(pub, rnd, "get tools.txt", NULL, 0, box, sizeof(box), k1);
    char *op, *b;
    size_t bl;
    for (size_t i = 0; i < n; i++)
    {
        memcpy(t, box, n);
        t[i] ^= 1;
        // the top bit of a public key is the only bit X25519 does not look
        // at; it is part of what is authenticated, so it counts as well
        CHECK(!dm_seal_open_request(server, t, n, &op, &b, &bl, k2));
    }
    memcpy(t, box, n);
    t[35] ^= 0x80;
    CHECK(!dm_seal_open_request(server, t, n, &op, &b, &bl, k2));
    for (size_t cut = 0; cut < n; cut++)
    {
        memcpy(t, box, n);
        CHECK(!dm_seal_open_request(server, t, cut, &op, &b, &bl, k2));
    }
    memcpy(t, box, n);
    CHECK(!dm_seal_open_request(other, t, n, &op, &b, &bl, k2));
    memcpy(t, box, n);
    CHECK(dm_seal_open_request(server, t, n, &op, &b, &bl, k2));

    size_t an = dm_seal_answer(k2, nonce, 200, "list", 4, ans, sizeof(ans));
    for (size_t i = 0; i < an; i++)
    {
        memcpy(t, ans, an);
        t[i] ^= 0x10;
        CHECK_EQ(dm_seal_open(k1, t, an, &b, &bl), -1);
    }
    for (size_t cut = 0; cut < an; cut++)
    {
        memcpy(t, ans, an);
        CHECK_EQ(dm_seal_open(k1, t, cut, &b, &bl), -1);
    }
    // the answer to another request
    uint8_t k3[32];
    rnd[0] = 9;
    dm_seal_request(pub, rnd, "get tools.txt", NULL, 0, box, sizeof(box), k3);
    memcpy(t, ans, an);
    CHECK_EQ(dm_seal_open(k3, t, an, &b, &bl), -1);
    memcpy(t, ans, an);
    CHECK_EQ(dm_seal_open(k1, t, an, &b, &bl), 200);

    // public keys that give everybody the same shared secret
    static const char *const k_bad[] = {
        "0000000000000000000000000000000000000000000000000000000000000000",
        "0100000000000000000000000000000000000000000000000000000000000000",
        "e0eb7a7c3b41b8ae1656e3faf19fc46ada098deb9c32b1fd866205165f49b800",
        "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f",
    };
    for (size_t i = 0; i < DM_ARRAY_LEN(k_bad); i++)
    {
        unhex(k_bad[i], pub);
        CHECK_EQ(dm_seal_request(pub, rnd, "upload", "x", 1, box, sizeof(box), k3), 0);
    }
}

static void test_seal_device_id(void)
{
    // the token and the ID as server/src/store/consoles.js works it out
    uint8_t secret[16], token[32], again[32];
    static const uint8_t mac[6] = { 0x00, 0x09, 0xBF, 0x12, 0x34, 0x56 };
    for (int i = 0; i < 16; i++)
        secret[i] = (uint8_t)(i + 1);
    char id[20], id2[20];
    dm_device_token(secret, mac, 0x57, token);
    CHECK(is_hex(token, "6e61efb053a411439c9282ce13b9f8f5d3cea73d0540c6b735c40d3a459a7833"));
    dm_device_id(token, id);
    CHECK_STR(id, "0F95-D44C-7842-153A");
    dm_device_token(secret, mac, 0x57, again);
    CHECK(!memcmp(token, again, 32));
    // another console, another card
    dm_device_token(secret, mac, 0x20, again);
    CHECK(memcmp(token, again, 32) != 0);
    dm_device_id(again, id2);
    CHECK(strcmp(id, id2) != 0);
    secret[0]++;
    dm_device_token(secret, mac, 0x57, again);
    CHECK(memcmp(token, again, 32) != 0);
}

static void test_seal_random(void)
{
    dm_random r, r2;
    memset(&r, 0, sizeof(r));
    memset(&r2, 0, sizeof(r2));
    uint8_t a[100], b[100];
    dm_random_get(&r, a, sizeof(a));
    dm_random_get(&r2, b, sizeof(b));
    CHECK(!memcmp(a, b, sizeof(a))); // the same start, the same bytes
    CHECK(memcmp(a, a + 50, 50) != 0);
    dm_random_get(&r, a, sizeof(a));
    CHECK(memcmp(a, b, sizeof(a)) != 0); // and never the same twice
    // anything added changes what comes, and is not forgotten
    dm_random_get(&r2, b, sizeof(b));
    CHECK(!memcmp(a, b, sizeof(a)));
    dm_random_add(&r, "x", 1);
    for (int i = 0; i < 3; i++)
    {
        dm_random_add(&r, "same", 4);
        dm_random_add(&r2, "same", 4);
    }
    dm_random_get(&r, a, sizeof(a));
    dm_random_get(&r2, b, sizeof(b));
    CHECK(memcmp(a, b, 32) != 0);
    // about half of the bits are set
    int ones = 0;
    for (size_t i = 0; i < sizeof(a); i++)
        for (int k = 0; k < 8; k++)
            ones += a[i] >> k & 1;
    CHECK(ones > 330 && ones < 470);
}

const tt_case seal_tests[] = {
    TT_CASE(test_seal_primitives), TT_CASE(test_seal_key_hex),     TT_CASE(test_seal_matches_server),
    TT_CASE(test_seal_round_trip), TT_CASE(test_seal_hedged_keys), TT_CASE(test_seal_tampering),
    TT_CASE(test_seal_is_answer),
    TT_CASE(test_seal_device_id),  TT_CASE(test_seal_random),      { NULL, NULL },
};
