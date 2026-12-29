// DS Medic server - the sealed channel between a console and this server.
//
// A DS can only open plain http connections (it has no modern TLS), so DS
// Medic encrypts by itself, for this server's public key, which is built
// into the app. Nobody in between can read or change what is sent, or answer
// in this server's place. PROTOCOL.md has every byte.
//
//   request  "DSM1" | E 32 | tag 16 | text      text = "<op>\n<body>"
//   answer   "DSA1" | nonce 24 | tag 16 | text  text = "<status>\n<body>"
//
//   E = the console's one-time X25519 public key, S = this server's
//   K = SHA-512("DSMedic box v1" | X25519(E, S) | E | S)
//   XChaCha20-Poly1305 with K[0..32] for the request, K[32..64] for the answer
// SPDX-License-Identifier: MIT
import { xchacha20poly1305 } from '../../vendor/noble-ciphers/chacha.js';
import { concat, digest, fromUtf8, unhex, utf8 } from './bytes.js';

const REQUEST = utf8('DSM1');
const ANSWER = utf8('DSA1');
const LABEL = utf8('DSMedic box v1');
const X25519 = { name: 'X25519' };
const PKCS8 = unhex('302e020100300506032b656e04220420'); // what comes before a raw key (RFC 8410)
const HEAD = 4 + 32 + 16;
const TAG = 16;

// The key pair of a private key in the PKCS #8 format. use: what it is for.
export async function keyPair(name, pkcs8, use) {
  const readable = await crypto.subtle.importKey('pkcs8', pkcs8, { name }, true, [use]);
  const { x } = await crypto.subtle.exportKey('jwk', readable);
  const pub = Uint8Array.from(atob(x.replace(/-/g, '+').replace(/_/g, '/')), (c) => c.charCodeAt(0));
  const priv = await crypto.subtle.importKey('pkcs8', pkcs8, { name }, false, [use]);
  return { pub, priv };
}

// The key pair that belongs to 32 secret bytes.
export async function keysFromSeed(seed) {
  if (seed.length !== 32) throw new Error('a seed is 32 bytes');
  return keyPair('X25519', concat(PKCS8, seed), 'deriveBits');
}

async function sharedKeys(priv, theirs, e, s) {
  const peer = await crypto.subtle.importKey('raw', theirs, X25519, false, []);
  const shared = new Uint8Array(await crypto.subtle.deriveBits({ name: 'X25519', public: peer }, priv, 256));
  if (shared.every((b) => b === 0)) throw new Error('a key of low order');
  const k = await digest('SHA-512', concat(LABEL, shared, e, s));
  return { request: k.slice(0, 32), answer: k.slice(32) };
}

// Whether this can be a sealed request at all.
export const looksSealed = (box) => box.length >= HEAD + 2 && REQUEST.every((b, i) => box[i] === b);

// Opens a sealed request: { op, body, e, answer (the key for the answer) },
// or null when it was not sealed for this server or was changed on the way.
export async function openBox(keys, box) {
  if (!looksSealed(box)) return null;
  const e = box.slice(4, 36);
  let k, text;
  try {
    k = await sharedKeys(keys.priv, e, e, keys.pub);
    // The nonce can stay zero: every request has its own key.
    const cipher = xchacha20poly1305(k.request, new Uint8Array(24), concat(REQUEST, e));
    text = cipher.decrypt(concat(box.subarray(HEAD), box.subarray(HEAD - TAG, HEAD)));
  } catch {
    return null;
  }
  const end = text.indexOf(10);
  if (end < 0 || end > 64) return null;
  return { op: fromUtf8(text.subarray(0, end)), body: text.slice(end + 1), e, answer: k.answer };
}

// Seals an answer. The nonce must be random: when a request is sent twice
// both answers use the same key.
export function sealAnswer(key, status, body) {
  const nonce = crypto.getRandomValues(new Uint8Array(24));
  const out = xchacha20poly1305(key, nonce, ANSWER).encrypt(concat(utf8(status + '\n'), body));
  return concat(ANSWER, nonce, out.subarray(out.length - TAG), out.subarray(0, out.length - TAG));
}

// ---- the console's side, for the tests -----------------------------------------------------

export async function sealBox(serverPub, op, body, seed = crypto.getRandomValues(new Uint8Array(32))) {
  const mine = await keysFromSeed(seed);
  const k = await sharedKeys(mine.priv, serverPub, mine.pub, serverPub);
  const cipher = xchacha20poly1305(k.request, new Uint8Array(24), concat(REQUEST, mine.pub));
  const out = cipher.encrypt(concat(utf8(op + '\n'), typeof body === 'string' ? utf8(body) : body));
  const box = concat(REQUEST, mine.pub, out.subarray(out.length - TAG), out.subarray(0, out.length - TAG));
  return { box, answer: k.answer };
}

export function openAnswer(key, bytes) {
  if (bytes.length < 44 || !ANSWER.every((b, i) => bytes[i] === b)) return null;
  let text;
  try {
    text = xchacha20poly1305(key, bytes.slice(4, 28), ANSWER).decrypt(
      concat(bytes.subarray(44), bytes.subarray(28, 44)));
  } catch {
    return null;
  }
  const end = text.indexOf(10);
  return { status: Number(fromUtf8(text.subarray(0, end))), body: fromUtf8(text.subarray(end + 1)) };
}
