// Checks a DS Medic server that is online, the way a console uses it.
//
//   node server/test/live.mjs http://dsmedic.<name>.workers.dev/ [public key [the one for signatures]]
//
// It reads the key, the lists and the pages, downloads every file that the
// lists offer, and sends two made-up reports, which it deletes again. None of
// that changes the download counter. What takes more than 10 seconds is a
// problem too, because a console gives up after 20. Give it the public keys that
// DS Medic was built with to be sure that the server still has them.
// Node.js 22 or later is enough, there is nothing to install.
//
// Use the http:// address, because that is what a console uses. Behind a proxy
// that only lets https:// through, the https:// address checks all the rest.
// SPDX-License-Identifier: MIT
import { createHash, createPublicKey, randomBytes, verify } from 'node:crypto';
import { readFileSync } from 'node:fs';
import { openAnswer, sealBox } from '../src/shared/seal.js';

const [given, ...wanted] = process.argv.slice(2);
if (!/^https?:\/\/[^/]+\/?$/.test(given || '') || wanted.some((x) => !/^[0-9a-f]{64}$/i.test(x))) {
  console.error('node server/test/live.mjs http://<the server>/ [public key [the one for signatures]]');
  process.exit(2);
}
const base = given.replace(/\/?$/, '/');
const plain = base.startsWith('http://');
const local = /^http:\/\/(127\.0\.0\.1|localhost)[:/]/.test(base);
const pages = local ? base : base.replace('http://', 'https://');

let bad = 0;
function say(good, text) {
  if (!good) bad++;
  console.log(`${good ? 'ok ' : 'BAD'}  ${text}`);
  return good;
}

const get = (url, init = {}) =>
  fetch(url, {
    redirect: 'manual',
    signal: AbortSignal.timeout(60000),
    ...init,
    headers: { 'User-Agent': 'DSMedic/1.5.0.1 (Nintendo DS)', Connection: 'close', ...init.headers },
  });

// ---- the key ---------------------------------------------------------------

const k = await get(base + 'key').catch((e) => ({ status: 0, text: async () => String(e.cause?.message || e.message) }));
const key = (await k.text()).trim();
if (!say(k.status === 200 && /^[0-9a-f]{64}$/.test(key), `${base}key: ${k.status} ${key.slice(0, 200)}`)) {
  if (plain && k.status >= 300 && k.status < 400) console.log('A DS cannot follow to https://. See "Put it online" in server/README.md.');
  process.exit(1);
}
if (plain) say(true, 'plain http:// works, which is what a console needs');
if (wanted[0]) say(key === wanted[0].toLowerCase(), 'the key is the one DS Medic was built with');
const signKey = (await (await get(base + 'sign-key')).text()).trim();
say(/^[0-9a-f]{64}$/.test(signKey), `${base}sign-key: ${signKey.slice(0, 200)}`);
if (wanted[1]) say(signKey === wanted[1].toLowerCase(), 'the key for signatures is the one DS Medic was built with');

// ---- sealed requests -------------------------------------------------------

async function ask(op, body = '', version = '1.5.0.1') {
  const { box, answer } = await sealBox(Buffer.from(key, 'hex'), op, body);
  const from = performance.now();
  const r = await get(base + 'box', { method: 'POST', body: box,
    headers: { 'Content-Type': 'application/octet-stream', 'User-Agent': `DSMedic/${version} (Nintendo DS)` } });
  const bytes = new Uint8Array(await r.arrayBuffer());
  const got = openAnswer(answer, bytes);
  const ms = Math.round(performance.now() - from);
  const what = `${ms} ms`;
  if (ms > 10_000) say(false, `${op}: that took too long, ${what}`);
  if (!got) return { status: 0, text: `HTTP ${r.status}, not sealed: ${Buffer.from(bytes).toString().slice(0, 200)}`, what };
  return { status: got.status, text: got.body, what };
}

const lists = {};
for (const [name, block] of [['fixes', 'fix'], ['tools', 'tool'], ['update', 'update']]) {
  const r = await ask(`get ${name}.txt`);
  const n = r.text.split(`[${block}]`).length - 1;
  // no update is offered until its files are on the releases page
  const none = name === 'update' && r.status === 404;
  lists[name] = r.status === 200 ? r.text : '';
  say((r.status === 200 && n > 0) || none, none ? `${name}.txt: ${r.text}` : `${name}.txt: ${r.status}, ${n} x [${block}], ${r.text.length} bytes, ${r.what}`);
}

// a tool is only on the list when the server has its file
const all = JSON.parse(readFileSync(new URL('../content/tools.json', import.meta.url))).tools;
const missing = all.filter((t) => !lists.tools.includes(`\nid = ${t.id}\n`) || !lists.tools.includes(`\nsha1 = ${t.sha1}\n`));
say(!missing.length, missing.length ? `tools that it does not offer: ${missing.map((t) => t.id).join(', ')}` : `all ${all.length} tools of this repository are on the list`);

const token = randomBytes(32);
const id = createHash('sha512').update('DSMedic device v2').update(token).digest('hex').slice(0, 16).toUpperCase().match(/.{4}/g).join('-');

// A made-up report. The biggest that DS Medic makes is about 44 KB.
const report = (tests, lines) =>
  JSON.stringify({
    schema: 'dsmedic-diag/1',
    app: { name: 'DS Medic', version: '1.3.0', edition: 'TWiLight' },
    upload: { trigger: 'menu', session: randomBytes(4).toString('hex').toUpperCase(), seq: 1, uptime_s: 9, console_time: '2026-12-20T10:00:03' },
    device: { id, serial: null, model: 'Server check', mode: 'DSi' },
    overall: { fails: 0, warns: 0, good: 1 },
    results: Array.from({ length: tests }, (_, i) => ({
      id: `t${i}`, title: `Test ${i}`, status: 'PASS', ms: 5, pass: lines, warn: 0, fail: 0, summary: 'made up',
      lines: Array.from({ length: lines }, (_, j) => ['PASS', `Line ${j}: ${'x'.repeat(90)}`]), cut: 0,
    })),
    repairs: [],
    errors: [],
  });

// this console is not on the list of testers, and the server forgets that it asked
const hello = await ask('hello', `version = 1.4.0\nedition = twl\ntoken = ${token.toString('hex')}\n`);
say(hello.status === 200 && /^\[unlocked\]\ntester = no\n/.test(hello.text), `unlocked features: ${hello.status} ${hello.text.trim().replaceAll('\n', ', ').slice(0, 200)}, ${hello.what}`);
// what DS Medic checks before it unlocks anything: signed by this server, for this console
const [, signed, sign] = /^(\[unlocked\]\n(?:.+\n)*?)sign = ([0-9a-f]{128})\n/.exec(hello.text) || [];
const spki = Buffer.from('302a300506032b6570032100' + signKey, 'hex'); // RFC 8410
say(Boolean(sign) && signed.includes(`\ndevice = ${id}\n`) && verify(null, Buffer.from(signed), createPublicKey({ key: spki, format: 'der', type: 'spki' }), Buffer.from(sign, 'hex')),
  'the answer is signed for this console only');

// older versions are told about the newest one, each in the way that it can show (outdated.js)
const newest = /^version = ([\d.]+)\.\d+$/m.exec(lists.update)?.[1];
if (newest) {
  const words = (r) => r.text.trim().replaceAll('\n', ', ').slice(0, 160);
  const stopped = await ask('get update.txt', '', '1.3.1');
  say(stopped.status === 403 && /1\.3\.2\+/.test(stopped.text), `1.3.1 asks for an update: ${stopped.status} ${words(stopped)}`);
  const link = await ask('get tools.txt', '', '1.3.2');
  say(link.text.includes(`\nname = DS Medic ${newest} is out\n`), `1.3.2 has the update on top of its tools: ${newest}`);
  const old = await ask('hello', `version = 1.4.1.1\nedition = twl\ntoken = ${token.toString('hex')}\n`, '1.4.1.1');
  const message = old.text.split('[message]\n')[1] || '';
  say(message.includes(`DS Medic ${newest} is out. You have 1.4.1.`), `1.4.1 gets a message: ${message.trim().replaceAll('\n', ', ').slice(0, 160)}`);
}

const applied = await ask('apply', `version = 2.0.0.1\nedition = twl\ntoken = ${token.toString('hex')}\nmodel = Server check\nname = Server check\ntext = Made up, and deleted again\n`);
say(applied.status === 200 || applied.status === 503, `a request to be a tester: ${applied.status} ${applied.text.trim()}, ${applied.what}`);

let sent = 0;
try {
  for (const [name, doc] of [['a small report', report(1, 2)], ['the biggest report', report(38, 9)]]) {
    const r = await ask('upload', doc);
    if (say(r.status === 200, `${name} (${doc.length} bytes): ${r.status} ${r.text.trim()}, ${r.what}`)) sent++;
  }
} finally {
  const r = await ask('forget', token.toString('hex'));
  say(r.status === 200 && JSON.parse(r.text).deleted === sent, `deleted again: ${r.status} ${r.text.trim()}, ${r.what}`);
}

// ---- files -----------------------------------------------------------------

async function file(dir, block) {
  const of = (name) => (new RegExp(`^${name}\\s*=\\s*(\\S+)`, 'm').exec(block) || [])[1];
  const from = performance.now();
  const r = await get(base + dir + '/' + of('file'));
  const data = Buffer.from(await r.arrayBuffer());
  const same = data.length === Number(of('size')) && createHash('sha1').update(data).digest('hex') === of('sha1');
  const ms = Math.round(performance.now() - from);
  say(r.status === 200 && same && ms < 10_000, `${dir}/${of('file')}: ${r.status}, ${data.length} bytes, ${same ? 'exactly as listed' : 'NOT AS LISTED'}, ${ms} ms`);
}
for (const block of lists.tools.split('[tool]').slice(1)) await file('tools', block.split('[link]')[0]);
for (const block of lists.update.split('[file]').slice(1)) await file('update', block.split('[update]')[0]);

// ---- what it must refuse, and the pages for people -------------------------

const old = await get(base + 'upload', { method: 'POST' });
say(old.status === 426, `a report that is not encrypted: ${old.status} ${(await old.text()).trim()}`);
// as a stream, because fetch sends other bodies again by itself after a 421
const junk = await get(base + 'box', { method: 'POST', body: new Blob(['DSM1', randomBytes(200)]).stream(), duplex: 'half' });
say(junk.status === 421, `a message for another server: ${junk.status} ${(await junk.text()).trim()}`);
for (const path of ['', 'beta', 'privacy', 'ai', 'feedback']) {
  const r = await get(pages + path);
  const page = await r.text();
  say(r.status === 200 && /DS Medic/.test(page), `${pages}${path}: ${r.status}`);
  const pictures = [...new Set([...page.matchAll(/<img src="([^"]+)"/g)].map((m) => m[1]))];
  const there = await Promise.all(pictures.map(async (p) => {
    const a = await get(new URL(p, pages));
    return (await a.arrayBuffer()).byteLength > 0 && a.status === 200 && /^image\//.test(a.headers.get('Content-Type'));
  }));
  if (pictures.length) say(there.every(Boolean), `its pictures: ${there.filter(Boolean).length} of ${pictures.length}`);
}
const picture = await get(pages + 'downloads.svg');
const title = /<title>DS Medic: ([^<]*)<\/title>/.exec(await picture.text())?.[1];
say(picture.status === 200 && /^image\/svg/.test(picture.headers.get('Content-Type')) && title, `the download counter: ${picture.status}, ${title}`);
for (const name of ['DSMedic_TWL.nds', 'DSMedic_DSpico.nds', 'DSMedic_Flashcart.nds']) {
  const r = await get(pages + 'get/' + name, { method: 'HEAD' }); // HEAD is not counted
  const to = r.headers.get('Location') || '';
  // up to 1.3.2, a DSpico has the file for flashcarts
  const right = to.endsWith('/' + name) || (name === 'DSMedic_DSpico.nds' && to.endsWith('/DSMedic_Flashcart.nds'));
  say(r.status === 302 && /^https:\/\/github\.com\/[^/]+\/[^/]+\/releases\//.test(to) && right, `get/${name}: ${r.status} to ${to}`);
}
const admin = await get(pages + 'admin');
const words = (await admin.text()).replace(/<(style|title)[^>]*>.*?<\/\1>|<[^>]+>/gs, ' ').replace(/\s+/g, ' ').trim();
say(admin.status !== 200, `${pages}admin without the password: ${admin.status} ${admin.headers.get('Location') || words.slice(0, 160)}`);

console.log(bad ? `${bad} problem${bad === 1 ? '' : 's'}` : plain ? 'The server works.' : 'The server works over https. Check the http:// address too: that is what a console uses.');
process.exit(bad ? 1 : 0);
