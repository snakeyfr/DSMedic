// DS Medic server - signatures. A console keeps what the server said about it
// on its memory card (testers.js). The signature shows it later, without a
// connection, that the text came from this server and that nobody changed it.
//
// Ed25519, as in RFC 8032. The key pair is made from the same 32 secret bytes
// as the one of the sealed channel (store.js, seed()), so one backup has both.
// SPDX-License-Identifier: MIT
import { concat, digest, unhex, utf8 } from './bytes.js';
import { keyPair } from './seal.js';

const PKCS8 = unhex('302e020100300506032b657004220420'); // what comes before a raw key (RFC 8410)

// raw: 32 secret bytes. sign(text) resolves to the 64 bytes of the signature.
export async function signer(raw) {
  const { pub, priv } = await keyPair('Ed25519', concat(PKCS8, raw), 'sign');
  return { pub, sign: async (text) => new Uint8Array(await crypto.subtle.sign('Ed25519', priv, utf8(text))) };
}

export const signerFromSeed = async (seed) =>
  signer((await digest('SHA-512', concat(utf8('DSMedic sign v1'), seed))).slice(0, 32));
