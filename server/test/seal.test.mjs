// The sealed channel, the checks and the limits by themselves.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { createHash, diffieHellman, createPrivateKey, createPublicKey } from 'node:crypto';
import { test } from 'node:test';
import { xchacha20poly1305 } from '../vendor/noble-ciphers/chacha.js';
import { hex, unhex, utf8 } from '../src/shared/bytes.js';
import { Refused, checkFeedback, checkReport, problemsOf, scrub } from '../src/shared/check.js';
import { LIMITS, MINUTE, RateLimiter, addressKey } from '../src/shared/limits.js';
import { keysFromSeed, openAnswer, openBox, sealAnswer, sealBox } from '../src/shared/seal.js';
import { signer, signerFromSeed } from '../src/shared/sign.js';
import { feedback, report } from './harness.mjs';

const seed = (n) => new Uint8Array(32).fill(n);

test('XChaCha20-Poly1305 gives the result in the IETF draft (A.3.1)', () => {
  const key = unhex('808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f');
  const nonce = unhex('404142434445464748494a4b4c4d4e4f5051525354555657');
  const text = utf8("Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.");
  const out = xchacha20poly1305(key, nonce, unhex('50515253c0c1c2c3c4c5c6c7')).encrypt(text);
  assert.equal(hex(out.subarray(-16)), 'c0875924c1c7987947deafd8780acf49');
  assert.equal(hex(out.subarray(0, 16)), 'bd6d179d3e83d43b9576579493c0e939');
});

test('the key pair is the X25519 one (RFC 7748, 6.1)', async () => {
  const bob = await keysFromSeed(unhex('5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb'));
  assert.equal(hex(bob.pub), 'de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f');
});

test('the signatures are the ones of Ed25519 (RFC 8032, 7.1, test 2)', async () => {
  const { pub, sign } = await signer(unhex('4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb'));
  assert.equal(hex(pub), '3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c');
  assert.equal(hex(await sign('\x72')), '92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da'
    + '085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00');
  // the server's own key is made from its seed, and is another one than the key of the sealed channel
  const mine = await signerFromSeed(seed(7));
  const raw = createHash('sha512').update('DSMedic sign v1').update(seed(7)).digest().subarray(0, 32);
  assert.equal(hex(mine.pub), hex((await signer(raw)).pub));
  assert.notEqual(hex(mine.pub), hex((await keysFromSeed(seed(7))).pub));
});

test('a request and its answer make the round trip', async () => {
  const keys = await keysFromSeed(seed(7));
  const { box, answer } = await sealBox(keys.pub, 'upload', '{"a":1}\nsecond line', seed(9));
  const got = await openBox(keys, box);
  assert.equal(got.op, 'upload');
  assert.equal(Buffer.from(got.body).toString(), '{"a":1}\nsecond line');
  const reply = sealAnswer(got.answer, 200, utf8('{"ok":true}'));
  assert.deepEqual(openAnswer(answer, reply), { status: 200, body: '{"ok":true}' });
  // the same request twice: two different answers
  assert.notDeepEqual(sealAnswer(got.answer, 200, utf8('x')), sealAnswer(got.answer, 200, utf8('x')));
});

test('the bytes on the wire are the ones in PROTOCOL.md', async () => {
  // worked out a second time with Node's own X25519 and SHA-512
  const S = await keysFromSeed(seed(7));
  const { box } = await sealBox(S.pub, 'upload', 'hello', seed(9));
  const pkcs8 = (s) => Buffer.concat([Buffer.from('302e020100300506032b656e04220420', 'hex'), s]);
  const spki = (p) => Buffer.concat([Buffer.from('302a300506032b656e032100', 'hex'), p]);
  const E = box.slice(4, 36);
  const shared = diffieHellman({
    privateKey: createPrivateKey({ key: pkcs8(seed(7)), format: 'der', type: 'pkcs8' }),
    publicKey: createPublicKey({ key: spki(E), format: 'der', type: 'spki' }),
  });
  const K = createHash('sha512').update('DSMedic box v1').update(shared).update(E).update(S.pub).digest();
  const cipher = xchacha20poly1305(K.subarray(0, 32), new Uint8Array(24), Buffer.concat([Buffer.from('DSM1'), E]));
  const plain = cipher.decrypt(Buffer.concat([box.slice(52), box.slice(36, 52)]));
  assert.equal(Buffer.from(plain).toString(), 'upload\nhello');
  assert.equal(Buffer.from(box.slice(0, 4)).toString(), 'DSM1');
  assert.equal(box.length, 52 + 'upload\nhello'.length);
});

test('anything changed on the way is refused', async () => {
  const keys = await keysFromSeed(seed(7));
  const { box, answer } = await sealBox(keys.pub, 'upload', 'x'.repeat(100), seed(9));
  for (let i = 0; i < box.length; i++) {
    const bad = box.slice();
    bad[i] ^= i === 35 ? 0x40 : 1; // the top bit of an X25519 key does not count
    assert.equal(await openBox(keys, bad), null, 'byte ' + i);
  }
  for (const n of [0, 3, 51, 52, 53, box.length - 1]) assert.equal(await openBox(keys, box.slice(0, n)), null);
  assert.equal(await openBox(await keysFromSeed(seed(8)), box), null, 'sealed for another server');
  const reply = sealAnswer((await openBox(keys, box)).answer, 200, utf8('fine'));
  for (let i = 0; i < reply.length; i++) {
    const bad = reply.slice();
    bad[i] ^= 1;
    assert.equal(openAnswer(answer, bad), null, 'answer byte ' + i);
  }
  assert.equal(openAnswer(seed(1), reply), null, 'an answer to somebody else');
});

test('one-time keys of low order are refused', async () => {
  const keys = await keysFromSeed(seed(7));
  const low = ['00'.repeat(32), '01' + '00'.repeat(31), 'e0eb7a7c3b41b8ae1656e3faf19fc46ada098deb9c32b1fd866205165f49b800',
    '5f9c95bca3508c24b1d0b1559c83ef5b04445cc4581c8e86d8224eddd09f1157', 'ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f'];
  for (const e of low) {
    const { box } = await sealBox(keys.pub, 'upload', 'x', seed(9));
    box.set(unhex(e), 4);
    assert.equal(await openBox(keys, box), null, e);
  }
});

test('private things are taken out of every text', () => {
  const hide = {
    'MAC 00:1A:2B:3C:4D:5E here': 'MAC (hidden) here',
    'mac 00-1a-2b-3c-4d-5e': 'mac (hidden)',
    'gateway 192.168.1.254 answered': 'gateway (hidden) answered',
    'dns 8.8.8.8, 1.1.1.1': 'dns (hidden), (hidden)',
    'Connecting...192.168.1.50...': 'Connecting...(hidden)...',
    'v6 fe80::21a:2bff:fe3c:4d5e up': 'v6 (hidden) up',
    'mail me@example.com now': 'mail (hidden) now',
    'CID 150100303032474130 ok': 'CID (hidden) ok',
  };
  for (const [a, b] of Object.entries(hide)) assert.equal(scrub(a), b);
  const keep = ['Date/time valid: 2026-12-20 10:00:01', '203.9 MB free (1631 blocks)', 'DS Medic 1.3.0', 'HWINFO_S: region USA, launcher 484E4145',
    'Copy A: valid, count 20, CRC 6F32', 'VRAM B (128 KB): 128.0 KB OK (5 tests, 0 ms)', 'Seen 10:00:01 and 11:22:33',
    'build 1.192.168.1.50 or 192.168.1.50.1'];
  for (const s of keep) assert.equal(scrub(s), s);
});

test('odd texts cannot make the cleaning slow', () => {
  const t = performance.now();
  for (const c of ['a', '1', 'a:', ':', '1.', 'a@', '@', 'a.', '00:', '0:0'])
    for (let i = 0; i < 300; i++) scrub(c.repeat(264 / c.length) + 'z');
  assert.ok(performance.now() - t < 2000, `${performance.now() - t} ms`);
});

test('a report is rebuilt from the fields DS Medic has', () => {
  const doc = report('115C-F575-2726-4084', { errors: ['Wi-Fi: 10.0.0.1 timed out'] });
  doc.device.mac = '00:1A:2B:3C:4D:5E';
  doc.device.ssid = 'HomeNet';
  doc.owner = 'somebody';
  doc.results[0].extra = { deep: ['x'] };
  doc.results.push({ id: '../etc', title: 'no' }, null, 7);
  const r = checkReport(JSON.stringify(doc));
  const s = JSON.stringify(r);
  for (const bad of ['mac', 'ssid', 'HomeNet', 'owner', 'extra', '../etc', '10.0.0.1']) assert.ok(!s.includes(bad), bad);
  assert.equal(r.device.serial, 'TW1234567890');
  assert.equal(r.results.length, 1);
  assert.deepEqual(problemsOf(r), [['storage', 'WARN', 'FAT# volume with only # clusters']]);
});

test('a report of version 1.3.2 is still taken, without its scores', () => {
  const doc = report('115C-F575-2726-4084');
  delete doc.device.battery;
  doc.device.battery_pct = 75;
  doc.overall = { score: 92, verdict: 'EXCELLENT', fails: 0 };
  doc.results[0].score = 90;
  const r = checkReport(JSON.stringify(doc));
  assert.equal(r.device.battery, '75%');
  assert.deepEqual(r.overall, { fails: 0, warns: null, good: null });
  assert.equal('score' in r.results[0], false);
});

test('wrong types and sizes never get through', () => {
  const doc = report('115C-F575-2726-4084');
  Object.assign(doc.device, { serial: '<b>', region: 5, language: 'x'.repeat(500), battery: 7, battery_pct: 900, ram_mb: '16', basic: 'yes', board: ['a'] });
  doc.results = Array.from({ length: 200 }, (_, i) => ({ id: 's' + i, lines: Array.from({ length: 500 }, () => ['BOO', 'é\u0000\n' + 'y'.repeat(900)]) }));
  const r = checkReport(JSON.stringify(doc));
  assert.equal(r.device.serial, null);
  assert.equal(r.device.region, null);
  assert.equal(r.device.language.length, 24);
  assert.equal(r.device.battery, null);
  assert.equal(r.device.board, null);
  assert.equal(r.results.length, 40);
  assert.equal(r.results[0].lines.length, 60);
  assert.equal(r.results[0].lines[0][0], '');
  assert.ok(/^y+$/.test(r.results[0].lines[0][1]) && r.results[0].lines[0][1].length <= 200);
});

test('what is not a report or feedback is refused', () => {
  const bad = ['', '{', 'null', '[]', '7', '"x"', '{"schema":"dsmedic-diag/9"}', JSON.stringify({ ...report('nope') }),
    JSON.stringify({ ...report('115C-F575-2726-4084'), app: {} }), '{"__proto__":{"schema":"dsmedic-diag/1"}}'];
  for (const b of bad) assert.throws(() => checkReport(b), Refused, b.slice(0, 40));
  for (const b of ['{}', JSON.stringify(feedback('')).replace('"rating":5', '"rating":null'), JSON.stringify(feedback('x', { feedback: { kind: 'rude' } }))])
    assert.throws(() => checkFeedback(b), Refused);
  assert.equal(checkFeedback(JSON.stringify(feedback('mail me@example.com'))).feedback.text, 'mail (hidden)');
});

test('limits count by address and start again in time', () => {
  const l = new RateLimiter({ up: [3, 10 * MINUTE] }, 100);
  assert.deepEqual([1, 2, 3, 4].map(() => l.take('up', 'a', 0)), [true, true, true, false]);
  assert.equal(l.take('up', 'b', 0), true);
  assert.equal(l.take('up', 'a', 10 * MINUTE - 1), false);
  assert.equal(l.take('up', 'a', 10 * MINUTE), true);
  for (let i = 0; i < 5000; i++) l.take('up', 'x' + i, 0);
  assert.ok(l.seen.size <= 100, 'the memory it uses stays small');
});

test('addresses are forgotten when their time is up', () => {
  const l = new RateLimiter();
  for (let i = 0; i < 50; i++) for (const kind of Object.keys(LIMITS.address)) l.take(kind, '192.0.2.' + i, 0);
  assert.equal(l.seen.size, 50 * Object.keys(LIMITS.address).length);
  l.take('box', '198.51.100.1', 61 * MINUTE);
  assert.deepEqual([...l.seen.keys()], ['box 198.51.100.1']);
});

test('one connection is one address', () => {
  assert.equal(addressKey('192.0.2.7'), '192.0.2.7');
  assert.equal(addressKey('::ffff:192.0.2.7'), '192.0.2.7');
  const same = ['2001:db8:1:2::1', '2001:0db8:0001:0002:aaaa:bbbb:cccc:dddd', '2001:DB8:1:2:0:0:0:9'].map(addressKey);
  assert.deepEqual(new Set(same).size, 1);
  assert.notEqual(addressKey('2001:db8:1:3::1'), same[0]);
  assert.equal(addressKey('2001:db8::1'), addressKey('2001:db8:0:0:5::2'));
  assert.equal(addressKey(null), 'unknown');
  assert.ok(LIMITS.box > 64 * 1024);
});
