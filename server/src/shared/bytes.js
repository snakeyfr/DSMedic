// DS Medic server - small helpers for bytes and hashes.
// SPDX-License-Identifier: MIT

const enc = new TextEncoder();
const dec = new TextDecoder('utf-8', { fatal: false, ignoreBOM: true });

export const utf8 = (s) => enc.encode(s);
export const fromUtf8 = (b) => dec.decode(b);

export function concat(...parts) {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const p of parts) {
    out.set(p, at);
    at += p.length;
  }
  return out;
}

// The bytes of a request or an answer, or null when there are more than most.
export async function readBytes(from, most) {
  if (Number(from.headers.get('Content-Length')) > most) return null;
  const parts = [];
  let n = 0;
  if (from.body)
    for await (const chunk of from.body) {
      n += chunk.length;
      if (n > most) return null;
      parts.push(chunk);
    }
  return concat(...parts);
}

export const hex = (b) => Array.from(b, (x) => x.toString(16).padStart(2, '0')).join('');

export function unhex(s) {
  if (!/^([0-9a-f]{2})*$/i.test(s)) throw new Error('not hex');
  return Uint8Array.from(s.match(/../g) || [], (x) => parseInt(x, 16));
}

export async function digest(name, bytes) {
  return new Uint8Array(await crypto.subtle.digest(name, bytes));
}

export function same(a, b) {
  return a.length === b.length && crypto.subtle.timingSafeEqual(a, b);
}
