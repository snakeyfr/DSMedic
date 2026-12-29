// DS Medic server - what a DS Medic file (.nds) says about itself: which build
// it is, its version and which server it talks to. So nobody has to type that when
// they push an update, and no other file can be pushed by mistake.
// SPDX-License-Identifier: MIT
import { concat, readBytes } from '../shared/bytes.js';
import { Refused } from '../shared/check.js';
import { LIMITS } from '../shared/limits.js';
import { compareVersions } from '../shared/text.js';

// The three builds, by the names that consoles, the releases page and the
// website use. Until 1.3.2 there was none for the DSpico.
export const EDITIONS = {
  twl: { file: 'DSMedic_TWL.nds', name: 'TWiLight Menu++' },
  dspico: { file: 'DSMedic_DSpico.nds', name: 'DSpico' },
  flashcart: { file: 'DSMedic_Flashcart.nds', name: 'Flashcart' },
};
// Their names in a sentence, for example "DSpico and Flashcart".
export const buildNames = (keys) => keys.map((k) => EDITIONS[k].name).join(', ').replace(/, ([^,]*)$/, ' and $1');
// The builds that are not among files.
export const missingFrom = (files) => Object.keys(EDITIONS).filter((k) => !files.some((f) => f.edition === k));

const latin1 = new TextDecoder('latin1');
const utf16 = new TextDecoder('utf-16le');

// The checksum of a DS header (CRC-16/MODBUS).
function crc16(bytes) {
  let c = 0xffff;
  for (const b of bytes) {
    c ^= b;
    for (let i = 0; i < 8; i++) c = c & 1 ? (c >>> 1) ^ 0xa001 : c >>> 1;
  }
  return c;
}

// { edition, version }, or it is refused with the reason. key and signKey: this
// server's public keys, which DS Medic has built in (the second one from 1.5.0 on).
export function readRom(name, bytes, key, signKey) {
  const no = (why) => {
    throw new Refused(400, `${name.slice(0, 60)} ${why}`);
  };
  if (bytes.length > LIMITS.rom) no('is too big to be DS Medic.');
  const at = (offset) => (offset + 4 <= bytes.length ? new DataView(bytes.buffer, bytes.byteOffset).getUint32(offset, true) : 0);
  if (bytes.length < 0x4000 || crc16(bytes.subarray(0, 0x15e)) !== (at(0x15e) & 0xffff)) no('is not a DS file, or it is damaged.');
  if (at(0x80) > bytes.length) no('is not complete.');
  const banner = at(0x68);
  const [title, , edition] = utf16.decode(bytes.slice(banner + 0x340, banner + 0x440)).split('\0')[0].split('\n');
  if (title !== 'DS Medic') no('is a DS file, but not DS Medic.');
  const words = latin1.decode(bytes);
  const version = /DSMedic\/(\d{1,4}(?:\.\d{1,4}){1,3}) \(Nintendo DS\)/.exec(words)?.[1];
  const which = Object.keys(EDITIONS).find((k) => edition?.startsWith(EDITIONS[k].name));
  if (!version || !which) no('does not say which DS Medic it is.');
  if (!words.includes(key)) no('was built for another server. Consoles that took it could not get updates from this one any more.');
  if (compareVersions(version, '1.5.0') >= 0 && !words.includes(signKey))
    no('was built without SERVER_SIGN_KEY (server/README.md), so testers would lose their features.');
  return { edition: which, version };
}

// The .nds files in a .zip, such as the one of a release: [{ name, bytes }].
export async function unzip(name, bytes) {
  const no = () => {
    throw new Refused(400, `${name.slice(0, 60)} is not a .zip that can be opened.`);
  };
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.length);
  let end = bytes.length - 22;
  while (end >= 0 && v.getUint32(end, true) !== 0x06054b50) end--;
  if (end < 0) no();
  const out = [];
  let at = v.getUint32(end + 16, true);
  for (let n = v.getUint16(end + 10, true); n > 0; n--) {
    if (at + 46 > bytes.length || v.getUint32(at, true) !== 0x02014b50) no();
    const [method, packed, size] = [v.getUint16(at + 10, true), v.getUint32(at + 20, true), v.getUint32(at + 24, true)];
    const [nameLength, more, comment, head] = [v.getUint16(at + 28, true), v.getUint16(at + 30, true), v.getUint16(at + 32, true), v.getUint32(at + 42, true)];
    const file = latin1.decode(bytes.subarray(at + 46, at + 46 + nameLength)).split('/').pop();
    at += 46 + nameLength + more + comment;
    if (!/\.nds$/i.test(file) || out.length >= 4) continue;
    if (size > LIMITS.rom || head + 30 > bytes.length || v.getUint32(head, true) !== 0x04034b50) no();
    const from = head + 30 + v.getUint16(head + 26, true) + v.getUint16(head + 28, true);
    const data = bytes.slice(from, from + packed);
    const opened = method === 0 ? data : method === 8
      ? await readBytes(new Response(new Blob([data]).stream().pipeThrough(new DecompressionStream('deflate-raw'))), size).catch(() => null) : null;
    if (opened?.length !== size) no();
    out.push({ name: file, bytes: concat(opened) });
  }
  return out;
}
