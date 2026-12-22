// The whole server, as a console sees it.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { after, before, test } from 'node:test';
import { LIMITS, DAY } from '../src/limits.js';
import { TESTED, TESTS } from '../src/tests.js';
import { DOWNLOAD, RELEASES, ROOT, archive, deviceId, feedback, releases, report, sha1, start, token } from './harness.mjs';

const TOOLS = JSON.parse(readFileSync(join(ROOT, 'server/content/tools.json')));
const HEX = (b) => Buffer.from(b).toString('hex');
let s;
let asked = [];
let released = new Set(['v1.2.0']);
let github = 'up';

// GitHub's release pages: the real sizes, made-up bytes.
const nds = (size, fill) => Buffer.alloc(size, fill);
function gitHub(url, request) {
  asked.push(url);
  if (github === 'down') return new Response('busy', { status: 503 });
  if (url === RELEASES)
    return releases([...released].flatMap((tag) => ['DSMedic_TWL.nds', 'DSMedic_Flashcart.nds'].map((name) => [tag, name, 661504])));
  const range = /^bytes=(\d+)-(\d+)$/.exec(request.headers.get('Range') || '');
  const give = (body) => {
    if (!range) return new Response(body, { headers: { 'Content-Length': String(body.length) } });
    const [from, to] = [Number(range[1]), Number(range[2])];
    return new Response(body.subarray(from, to + 1), { status: 206, headers: { 'Content-Range': `bytes ${from}-${to}/${body.length}` } });
  };
  const own = /snakeyfr\/DSMedic\/releases\/download\/(v[0-9.]+)\/(DSMedic_\w+\.nds)$/.exec(url);
  if (own) return released.has(own[1]) ? give(nds(661504, 1)) : new Response('no', { status: 404 });
  const tool = TOOLS.tools.find((t) => url === `https://github.com/${t.repo}/releases/download/${t.tag}/${t.asset}`);
  if (tool && !tool.entry) return give(nds(tool.size, 2));
  if (tool) return give(nds(1212693, 3)); // not the zip the server expects
  return new Response('no', { status: 404 });
}

before(async () => {
  const updates = readFileSync(join(ROOT, 'server/content/update.txt'), 'utf8').replace(/^(sha1\s*=).*$/gm, `$1 ${sha1(nds(661504, 1))}`);
  s = await start({ github: gitHub, updates });
});
after(() => s?.stop());

test('a report is stored once, even when it is sent twice', async () => {
  const doc = report(await deviceId(token()));
  const a = await s.ask('upload', doc);
  assert.equal(a.status, 200, a.text);
  assert.match(a.json.id, /^DM-[2-9A-HJ-NP-Z]{4}-[2-9A-HJ-NP-Z]{4}$/);
  const again = await s.ask('upload', doc);
  assert.equal(again.json.id, a.json.id);
  const other = await s.ask('upload', report(doc.device.id));
  assert.notEqual(other.json.id, a.json.id);
});

test('a request that was not sealed for this server is refused in the clear', async () => {
  const r = await s.ask('upload', '{}', { change: (b) => ((b[60] ^= 1), b) });
  assert.equal(r.sealed, false);
  assert.equal(r.http, 421);
  assert.ok(!(await s.get('/box')).ok);
  const plain = await s.get('/box', { method: 'POST', body: '{"schema":"dsmedic-diag/1"}' });
  assert.equal(plain.status, 421);
});

test('mistakes are answered with a reason, sealed', async () => {
  assert.deepEqual([(await s.ask('upload', '{oops')).status, (await s.ask('upload', '{oops')).json.error], [400, 'The message is damaged.']);
  assert.equal((await s.ask('dance')).status, 404);
  assert.equal((await s.ask('get secrets.txt')).status, 404);
  assert.equal((await s.ask('forget', 'zz')).status, 400);
});

test('too much is refused before it is read', async () => {
  const r = await s.get('/box', { method: 'POST', body: new Uint8Array(LIMITS.box + 1) });
  assert.equal(r.status, 413);
  // without a length: the server counts for itself
  let left = 40;
  const stream = new ReadableStream({
    pull(c) {
      if (left-- > 0) c.enqueue(new Uint8Array(16384));
      else c.close();
    },
  });
  const unsaid = await s.get('/box', { method: 'POST', body: stream, duplex: 'half' }).catch((e) => e.cause?.code);
  assert.ok(unsaid === 'EPIPE' || unsaid === 'ECONNRESET' || unsaid.status === 413, 'it stops listening');
});

test('"Delete my data" deletes that console\'s reports and works once', async () => {
  const mine = token();
  const id = await deviceId(mine);
  const ip = '198.51.100.20';
  for (let i = 0; i < 3; i++) assert.equal((await s.ask('upload', report(id), { ip })).status, 200);
  await s.ask('upload', report(await deviceId(token())), { ip });
  const store = await s.store();
  const count = async () => (await store.all('SELECT count(*) AS n FROM reports WHERE device = ?', id))[0].n;
  assert.equal(await count(), 3);
  const wrong = await s.ask('forget', HEX(token()), { ip });
  assert.deepEqual(wrong.json, { ok: true, deleted: 0 });
  const seed = new Uint8Array(32).fill(3);
  const gone = await s.ask('forget', HEX(mine), { ip, seed });
  assert.deepEqual(gone.json, { ok: true, deleted: 3 });
  assert.equal(await count(), 0);
  // new reports later, and somebody who recorded the request sends it again
  await s.ask('upload', report(id), { ip });
  assert.deepEqual((await s.ask('forget', HEX(mine), { ip, seed })).json, { ok: true, deleted: 0 });
  assert.equal(await count(), 1);
});

test('feedback is stored, and a copy of the same request is not', async () => {
  const seed = new Uint8Array(32).fill(5);
  const a = await s.ask('feedback', feedback('More themes please'), { seed });
  assert.equal(a.status, 200, a.text);
  assert.equal((await s.ask('feedback', feedback('More themes please'), { seed })).json.id, a.json.id);
  assert.notEqual((await s.ask('feedback', feedback('More themes please'))).json.id, a.json.id);
});

test('no address is stored anywhere', async () => {
  const ip = '198.51.100.99';
  await s.ask('upload', report(await deviceId(token())), { ip });
  await s.ask('feedback', feedback('hello there'), { ip });
  await s.ask('forget', HEX(token()), { ip });
  const store = await s.store();
  for (const table of ['meta', 'reports', 'feedback', 'counts', 'used', 'downloads'])
    assert.ok(!JSON.stringify(await store.all(`SELECT * FROM ${table}`)).includes('198.51.100'), table);
});

test('one address can only send so much', async () => {
  const ip = '198.51.100.30';
  const got = [];
  for (let i = 0; i < LIMITS.address.upload[0] + 2; i++) got.push((await s.ask('upload', report(await deviceId(token())), { ip })).status);
  assert.deepEqual(got.slice(-3), [200, 429, 429]);
  assert.equal((await s.ask('upload', report(await deviceId(token())), { ip: '198.51.100.31' })).status, 200);
  let last;
  for (let i = 0; i < LIMITS.address.box[0]; i++) last = await s.ask('get fixes.txt', '', { ip });
  assert.deepEqual([last.http, last.sealed], [429, false]);
});

test('one console can only send so much in a day', async () => {
  const id = await deviceId(token());
  const got = [];
  for (let i = 0; i < LIMITS.perConsoleDay + 1; i++) got.push((await s.ask('upload', report(id), { ip: `192.0.2.${i}` })).status);
  assert.deepEqual(got.slice(-2), [200, 429]);
});

test('the day\'s limit and a full server keep what is there', async () => {
  const store = await s.store();
  const now = Date.now();
  const before = (await store.all('SELECT count(*) AS n FROM reports'))[0].n;
  await store.count('reports', now, LIMITS.reportsDay);
  const r = await s.ask('upload', report(await deviceId(token())), { ip: '192.0.2.101' });
  assert.deepEqual([r.status, r.json.ok], [503, false]);
  await store.count('reports', now, -LIMITS.reportsDay);
  await store.count('bytes', now, LIMITS.bytesDay);
  assert.equal((await s.ask('upload', report(await deviceId(token())), { ip: '192.0.2.102' })).status, 503);
  await store.count('bytes', now, -LIMITS.bytesDay);
  assert.equal((await s.ask('upload', report(await deviceId(token())), { ip: '192.0.2.103' })).status, 200);
  assert.equal((await store.all('SELECT count(*) AS n FROM reports'))[0].n, before + 1);
});

test('old data is deleted by itself', async () => {
  const id = await deviceId(token());
  const r = await s.ask('upload', report(id), { ip: '192.0.2.110' });
  const f = await s.ask('feedback', feedback('soon gone'), { ip: '192.0.2.110' });
  const store = await s.store();
  const there = async () => [
    (await store.all('SELECT id FROM reports WHERE id = ?', r.json.id)).length,
    (await store.all('SELECT id FROM feedback WHERE id = ?', f.json.id)).length,
  ];
  await store.cleanUp(Date.now() + (LIMITS.keepDays - 1) * DAY);
  assert.deepEqual(await there(), [1, 1]);
  await store.cleanUp(Date.now() + (LIMITS.keepDays + 1) * DAY);
  assert.deepEqual(await there(), [0, 0]);
  assert.equal(await store.nextCleanup(Date.UTC(2026, 11, 22, 3, 59)), Date.UTC(2026, 11, 22, 4));
  assert.equal(await store.nextCleanup(Date.UTC(2026, 11, 22, 4)), Date.UTC(2026, 11, 23, 4));
});

test('the lists are the ones in the repository', async () => {
  const ip = '192.0.2.120';
  const fixes = await s.ask('get fixes.txt', '', { ip });
  assert.equal(fixes.text, readFileSync(join(ROOT, 'tools/fixes.txt'), 'utf8'));
  const tools = await s.ask('get tools.txt', '', { ip });
  assert.equal(tools.status, 200);
  assert.equal(tools.text.match(/^\[tool\]$/gm).length, TOOLS.tools.length);
  assert.equal(tools.text.match(/^\[link\]$/gm).length, TOOLS.links.length);
  for (const t of TOOLS.tools) assert.ok(tools.text.includes(`sha1 = ${t.sha1}\n`));
  assert.ok(tools.text.length < 48 * 1024 && fixes.text.length < 64 * 1024, 'what a console can take');
  assert.ok(/^[\x20-\x7e\n]*$/.test(tools.text), 'plain ASCII');
});

// The console shows a tool in a box of 6 lines with 39 characters each, and
// adds a line for the size and one more when it changes the NAND.
test('what the tools list says about each tool fits on the screen of a DS', async () => {
  const lines = (words) => {
    let n = 1;
    let at = 0;
    for (const w of words.split(' ')) {
      if (at && at + 1 + w.length > 39) (n++, (at = 0));
      at += (at ? 1 : 0) + w.length;
    }
    return n;
  };
  const list = (await s.ask('get tools.txt')).text;
  const blocks = list.split(/^\[(?=tool\]|link\])/m).slice(1);
  assert.equal(blocks.length, TOOLS.tools.length + TOOLS.links.length);
  for (const b of blocks) {
    const get = (k) => [...b.matchAll(new RegExp(`^${k} = (.*)$`, 'gm'))].map((m) => m[1]).join(' ');
    const nand = get('nand') === 'yes';
    const all = b.startsWith('tool]') ? lines(get('about')) + 1 + nand : lines(get('about') + (nand ? ' It changes the NAND.' : '')) + 1;
    assert.ok(all <= 6 && get('name').length <= 38, `${get('id')}: ${all} lines`);
  }
});

test('a version that is still being prepared is not offered', async () => {
  const block = (v, files) => `[update]\nversion = ${v}\nnotes = ${v}\n` + (files ? `[file]\nedition = twl\nfile = ${v}/DSMedic_TWL.nds\nsize = 5\nsha1 = ${'0'.repeat(40)}\n` : '') + '\n';
  const github = (url) => (url === RELEASES ? releases(['v9.1.0', 'v9.0.0', 'v8.0.0'].map((tag) => [tag, 'DSMedic_TWL.nds', 5])) : new Response('no', { status: 404 }));
  const some = await start({ github, updates: '# a comment\n\n' + block('9.1.0', false) + block('9.0.0', true) + block('8.0.0', true) });
  const only = await start({ github, updates: block('9.1.0', false) });
  try {
    assert.match((await some.ask('get update.txt')).text, /^version = 9\.0\.0$/m);
    assert.equal((await only.ask('get update.txt')).status, 404);
  } finally {
    await Promise.all([some.stop(), only.stop()]);
  }
});

test('an update is offered once its files are on the releases page', async () => {
  const ip = '192.0.2.130';
  const u = await s.ask('get update.txt', '', { ip });
  assert.equal(u.status, 200, u.text);
  assert.equal(u.text.match(/^\[update\]$/gm).length, 1);
  assert.match(u.text, /^version = 1\.2\.0$/m);
  // GitHub does not answer: what was true stays true
  const store = await s.store();
  github = 'down';
  await store.forgetReleases();
  assert.equal((await s.ask('get update.txt', '', { ip })).status, 200);
  github = 'up';
  // the release was taken down
  released = new Set();
  await store.forgetReleases();
  const none = await s.ask('get update.txt', '', { ip });
  assert.deepEqual([none.status, none.json.error], [404, 'The server has no update to offer.']);
  assert.equal((await s.get('/update/1.2.0/DSMedic_TWL.nds', { headers: { 'CF-Connecting-IP': ip } })).status, 404);
  released = new Set(['v1.2.0']);
  await store.forgetReleases();
  await s.ask('get update.txt', '', { ip });
});

test('update and tool files come from the official release, with their size', async () => {
  const ip = { 'CF-Connecting-IP': '192.0.2.140' };
  asked = [];
  const u = await s.get('/update/1.2.0/DSMedic_TWL.nds', { headers: ip });
  assert.equal(u.status, 200);
  assert.equal(u.headers.get('Content-Length'), '661504');
  assert.equal(sha1(Buffer.from(await u.arrayBuffer())), sha1(nds(661504, 1)));
  assert.deepEqual(asked, ['https://github.com/snakeyfr/DSMedic/releases/download/v1.2.0/DSMedic_TWL.nds']);
  const t = TOOLS.tools.find((x) => x.id === 'godmode9i');
  const g = await s.get(`/tools/GodMode9i-${t.version}.nds`, { headers: ip });
  assert.equal(g.status, 200);
  assert.equal((await g.arrayBuffer()).byteLength, t.size);
  const head = await s.get(`/tools/GodMode9i-${t.version}.nds`, { method: 'HEAD', headers: ip });
  assert.equal(head.headers.get('Content-Length'), String(t.size));
});

test('only names on the lists can be fetched', async () => {
  asked = [];
  for (const p of ['/tools/x.nds', '/tools/https://example.com/x', '/tools/..%2f..%2fkey', '/tools/', '/tools//etc/passwd',
    '/update/9.9.9/DSMedic_TWL.nds', '/update/1.2.0/other.nds', '/update/1.2.0/'])
    assert.equal((await s.get(p)).status, 404, p);
  assert.deepEqual(asked, []);
  await s.get('/tools/SafeNANDManager-1.1.1.nds?url=https://example.com/x').then((r) => r.arrayBuffer());
  assert.equal(asked.length, 1);
  assert.match(asked[0], /^https:\/\/github\.com\/[\w./-]+\.nds$/);
});

test('a tool in a zip whose bytes are not the pinned ones is not handed out', async () => {
  const r = await s.get(`/tools/nds-bootstrap-release-${TOOLS.tools[0].version}.nds`, { headers: { 'CF-Connecting-IP': '192.0.2.150' } });
  assert.equal(r.status, 502);
});

test('downloads have a limit too', async () => {
  const ip = { 'CF-Connecting-IP': '192.0.2.160' };
  let last;
  for (let i = 0; i <= LIMITS.address.file[0]; i++) {
    last = await s.get('/tools/SafeNANDManager-1.1.1.nds', { headers: ip });
    await last.arrayBuffer();
  }
  assert.equal(last.status, 429);
});

test('messages that are not encrypted are turned away', async () => {
  for (const [p, m] of [['/upload', 'POST'], ['/feedback', 'POST'], ['/tools.txt', 'GET'], ['/update.txt', 'GET'], ['/fixes.txt', 'GET']]) {
    const r = await s.mf.dispatchFetch('http://ds.example' + p, { method: m, body: m === 'POST' ? '{}' : undefined });
    assert.equal(r.status, 426, p);
    assert.match((await r.json()).error, /update DS Medic/);
  }
});

test('pages are for people: over https, without scripts, and honest about the data', async () => {
  const home = await s.get('/');
  assert.equal(home.status, 200);
  const csp = home.headers.get('Content-Security-Policy');
  assert.ok(csp.startsWith("default-src 'none'") && !csp.includes('script') && !csp.includes('unsafe'));
  assert.equal(home.headers.get('X-Content-Type-Options'), 'nosniff');
  const privacy = await (await s.get('/privacy')).text();
  for (const words of ['serial number', '180 days', 'never shared', 'Delete my data', 'IP address is not stored'])
    assert.ok(privacy.includes(words), words);
  const plain = await s.mf.dispatchFetch('http://ds.example/privacy', { redirect: 'manual' });
  assert.deepEqual([plain.status, plain.headers.get('Location')], [301, 'https://ds.example/privacy']);
  const admin = await s.mf.dispatchFetch('http://ds.example/admin/login', { method: 'POST', body: 'password=x', redirect: 'manual' });
  assert.equal(admin.status, 303, 'a password is never taken over http');
  assert.equal((await s.get('/nothing')).status, 404);
  assert.match(await (await s.get('/robots.txt')).text(), /Disallow: \/admin/);
  assert.match(await (await s.get('/style.css')).text(), /--bg/);
});

// The values of an attribute in a page, each once.
const values = (page, name) => [...new Set([...page.matchAll(new RegExp(`\\s${name}="([^"]*)"`, 'g'))].map((m) => m[1]))];
const PROJECT = 'https://github.com/snakeyfr/DSMedic';
const FILES = ['DSMedic_TWL.nds', 'DSMedic_Flashcart.nds'];

test('the home page offers the newest release that is out', async () => {
  const block = (version, date) => `[update]
version = ${version}
date    = ${date}
notes   = Better than before ${version}
notes   = Fixed: "A" & <b>
[file]
edition = twl
file    = ${version}/DSMedic_TWL.nds
size    = 661504
sha1    = ${'a'.repeat(40)}
[file]
edition = flashcart
file    = ${version}/DSMedic_Flashcart.nds
size    = 661504
sha1    = ${'b'.repeat(40)}
`;
  let looked = 0;
  const h = await start({
    updates: block('9.1.0', '2027-02-03') + '\n' + block('9.0.0', '2027-01-09'),
    github: (url) => {
      looked++;
      return url === RELEASES ? releases(FILES.map((name) => ['v9.0.0', name, 661504])) : new Response('no', { status: 404 });
    },
  });
  try {
    const page = await (await h.get('/')).text();
    assert.match(page, />Version 9\.0\.0<\/a>, 9 January 2027\./);
    assert.ok(!page.includes('9.1.0'), 'a release that is not out yet is not on the page');
    const news = /<h2 id="new">New in 9\.0\.0<\/h2>\s*<ul class="news">(.*?)<\/ul>/s.exec(page)[1];
    assert.deepEqual([...news.matchAll(/<li>(.*?)<\/li>/g)].map((m) => m[1]), ['Better than before 9.0.0', 'Fixed: &quot;A&quot; &amp; &lt;b&gt;']);
    assert.ok(values(page, 'href').includes('#new') && values(page, 'href').includes(`${PROJECT}/releases/tag/v9.0.0`));
    for (const file of FILES) {
      assert.ok(values(page, 'href').includes(`/get/${file}`), file);
      const r = await h.get(`/get/${file}`);
      assert.deepEqual([r.status, r.headers.get('Location')], [302, `${DOWNLOAD}v9.0.0/${file}`]);
    }
    assert.equal(page.match(/646 KB/g).length, 2);
    const before = looked;
    for (let i = 0; i < 5; i++) await (await h.get('/')).text();
    assert.equal(looked, before, 'not every visitor makes the server ask GitHub');
  } finally {
    await h.stop();
  }
  // GitHub does not answer, and the server has not seen a release yet
  const b = await start({ github: () => new Response('busy', { status: 503 }) });
  try {
    const r = await b.get('/');
    const page = await r.text();
    assert.equal(r.status, 200);
    assert.ok(!/Version \d/.test(page) && !page.includes('undefined') && !page.includes('null'));
    assert.ok(!page.includes('NaN') && !page.includes('#new') && !page.includes('New in'));
    for (const file of FILES) assert.equal((await b.get(`/get/${file}`)).headers.get('Location'), `${PROJECT}/releases/latest/download/${file}`);
  } finally {
    await b.stop();
  }
});

test('everything the home page points to is there', async () => {
  const page = await (await s.get('/')).text();
  const pictures = values(page, 'src');
  assert.ok(pictures.length >= 8, pictures.join(' '));
  for (const path of [...pictures, '/social.png']) {
    const r = await s.get(path);
    assert.equal(r.status, 200, path);
    assert.match(r.headers.get('Content-Type'), /^image\//, path);
    assert.equal(r.headers.get('X-Content-Type-Options'), 'nosniff', path);
    assert.match(r.headers.get('Cache-Control'), /^public, max-age=3600$/, path);
    const bytes = Buffer.from(await r.arrayBuffer());
    if (path.startsWith('/screenshots/')) assert.deepEqual([bytes.readUInt32BE(16), bytes.readUInt32BE(20)], [512, 780], path);
    if (path === '/social.png') assert.deepEqual([bytes.readUInt32BE(16), bytes.readUInt32BE(20)], [1200, 630]);
  }
  assert.ok(values(page, 'content').includes('https://ds.example/social.png'), 'chats need the whole address');
  assert.equal(page.match(/<img /g).length, page.match(/<img [^>]*alt="/g).length, 'every picture is described');
  const ids = values(page, 'id');
  for (const to of values(page, 'href')) {
    if (to.startsWith('#') || to.startsWith('/#')) assert.ok(ids.includes(to.split('#')[1]), to);
    else if (to.startsWith('/')) assert.equal((await s.get(to, { method: 'HEAD' })).status, to.startsWith('/get/') ? 302 : 200, to);
    else assert.match(to, /^https:\/\//);
  }
  // the browser would refuse these, because of the page's own rules
  assert.ok(!/<script|<style|\sstyle=|\son\w+=/i.test(page));
  // a new look has a new address
  const style = values(page, 'href').find((x) => x.startsWith('/style.css'));
  assert.match(style, /^\/style\.css\?v=[0-9a-f]{6,8}$/);
  assert.match(await (await s.get(style)).text(), /\.hero/);
});

// The four numbers of the counter on a page or in its picture.
const counter = (text) => [...text.matchAll(/<dd>([^<]*)<\/dd>|font-weight="700"[^>]*>([^<]*)</g)].map((m) => m[1] ?? m[2]);

// How Shields.io writes a number.
const shieldsText = (n) => (n < 1000 ? String(n) : n < 9950 ? `${(n / 1000).toFixed(1).replace('.0', '')}k` : `${Math.round(n / 1000)}k`);

// A server whose version 9.0.0 is out. GitHub counts here as it does: each
// request to a file, whatever it is for.
async function countingServer(more = []) {
  const bytes = (name) => nds(5000, 1 + FILES.indexOf(name));
  const text = `[update]\nversion = 9.0.0\ndate = 2027-01-09\nnotes = Better\n` +
    [['twl', FILES[0]], ['flashcart', FILES[1]]].map(([ed, name]) => `[file]\nedition = ${ed}\nfile = 9.0.0/${name}\nsize = 5000\nsha1 = ${sha1(bytes(name))}\n`).join('');
  const count = new Map([['v9.0.0 ' + FILES[0], 700], ['v9.0.0 ' + FILES[1], 500], ...more]);
  const up = (tag, name) => count.set(`${tag} ${name}`, (count.get(`${tag} ${name}`) || 0) + 1);
  const github = { api: 'up', pages: 'up' };
  const h = await start({
    updates: text,
    github: (url) => {
      if (url === RELEASES && github.api !== 'up') return new Response('{"message":"API rate limit exceeded"}', { status: 403 });
      if (url === RELEASES) return releases([...count].map(([k, n]) => [...k.split(' '), k.startsWith('v9') ? 5000 : 7, n]));
      const page = /\/releases\/expanded_assets\/(v[\d.]+)$/.exec(url)?.[1];
      if (page && github.pages === 'up' && [...count.keys()].some((k) => k.startsWith(page + ' ')))
        return new Response([...count.keys()].filter((k) => k.startsWith(page + ' ')).map((k) => `<a href="/snakeyfr/DSMedic/releases/download/${k.replace(' ', '/')}" rel="nofollow">`).join('\n'));
      if (url === 'https://img.shields.io/github/downloads/snakeyfr/DSMedic/total.json') {
        const n = [...count.values()].reduce((a, b) => a + b, 0);
        return github.shields === 'down' ? new Response('no', { status: 503 })
          : Response.json({ label: 'downloads', message: github.shields === undefined ? shieldsText(n) : github.shields });
      }
      if (!url.startsWith(DOWNLOAD)) return new Response('no', { status: 404 });
      const [tag, name] = url.slice(DOWNLOAD.length).split('/');
      up(tag, name);
      return github.file?.() || new Response(bytes(name), { headers: { 'Content-Length': '5000' } });
    },
  });
  const store = await h.store();
  return {
    ...h, store, count, github,
    // what people see. GitHub is asked first, as it would be ten minutes later
    shown: async (later = false) => {
      if (later) await store.forgetReleases();
      const [page, picture] = [await (await h.get('/')).text(), await (await h.get('/downloads.svg')).text()];
      assert.deepEqual(counter(page), counter(picture), 'the page and the picture say the same');
      return counter(page);
    },
    // a click on a button: the browser goes on to GitHub
    click: async (file, headers = {}, method = 'GET') => {
      const r = await h.get('/get/' + file, { method, headers: { 'CF-Connecting-IP': '192.0.2.200', ...headers } });
      assert.deepEqual([r.status, r.headers.get('Location')], [302, `${DOWNLOAD}v9.0.0/${file}`]);
      if (method === 'GET') up('v9.0.0', file);
    },
    // DS Medic downloads the update. Whether it was installed is another thing
    fetchUpdate: async (file) => {
      const r = await h.get('/update/9.0.0/' + file, { headers: { 'User-Agent': 'DSMedic/1.3.0 (Nintendo DS)', 'CF-Connecting-IP': '192.0.2.201' } });
      assert.equal(r.status, 200);
      assert.equal(sha1(Buffer.from(await r.arrayBuffer())), sha1(bytes(file)));
    },
  };
}

test('the download counter tells GitHub, the website and consoles apart', async () => {
  const h = await countingServer([['v8.0.0 DSMedic_Pico.nds', 34]]);
  try {
    assert.deepEqual(await h.shown(), ['1,234', '1,234', '0', '0']);
    const picture = await h.get('/downloads.svg');
    assert.match(picture.headers.get('Content-Type'), /^image\/svg\+xml/);
    assert.equal(picture.headers.get('Cache-Control'), 'public, max-age=300');
    assert.match(await picture.text(), /<title>DS Medic: 1,234 downloads, 1,234 on GitHub, 0 on the website, 0 updates on a DS<\/title>/);
    // the buttons count at once, and not again when GitHub has counted them too
    await h.click(FILES[0]);
    await h.click(FILES[1], { 'Sec-Fetch-Dest': 'document', 'Sec-Fetch-Mode': 'navigate' });
    assert.deepEqual(await h.shown(), ['1,236', '1,234', '2', '0']);
    assert.deepEqual(await h.shown(true), ['1,236', '1,234', '2', '0']);
    // what is no download: neither here nor on GitHub's part
    await h.click(FILES[0], {}, 'HEAD');
    await h.click(FILES[0], { 'User-Agent': 'Mozilla/5.0 (compatible; Googlebot/2.1; +http://www.google.com/bot.html)' });
    await h.click(FILES[0], { 'Sec-Purpose': 'prefetch;prerender' });
    await h.click(FILES[0], { 'Sec-Fetch-Dest': 'image' });
    assert.equal((await h.get('/get/other.nds')).status, 404);
    assert.deepEqual(await h.shown(true), ['1,236', '1,234', '2', '0']);
    // GitHub's part goes up with its count, and never down: not when an old
    // release is deleted, not when GitHub refuses
    for (let i = 0; i < 10; i++) h.count.set('v9.0.0 ' + FILES[1], h.count.get('v9.0.0 ' + FILES[1]) + 1);
    assert.deepEqual(await h.shown(true), ['1,246', '1,244', '2', '0']);
    h.count.delete('v8.0.0 DSMedic_Pico.nds');
    assert.deepEqual(await h.shown(true), ['1,246', '1,244', '2', '0']);
    h.github.api = 'busy';
    assert.deepEqual(await h.shown(true), ['1,246', '1,244', '2', '0']);
    h.github.api = 'up';
    // one address cannot push it up without end, but still gets its file
    for (let i = 0; i < LIMITS.address.count[0] + 5; i++) await h.click(FILES[0]);
    assert.deepEqual(await h.shown(true), ['1,254', '1,244', String(LIMITS.address.count[0]), '0']);
  } finally {
    await h.stop();
  }
});

test('an update on a console counts once it is installed, not before', async () => {
  const h = await countingServer();
  const seed = new Uint8Array(32).fill(77);
  const ip = '192.0.2.202';
  try {
    assert.deepEqual(await h.shown(), ['1,200', '1,200', '0', '0']);
    // looking for updates, and a download that is not installed in the end
    assert.equal((await h.ask('get update.txt', '', { ip })).status, 200);
    await h.fetchUpdate(FILES[0]);
    assert.deepEqual(await h.shown(), ['1,200', '1,200', '0', '0']);
    assert.deepEqual(await h.shown(true), ['1,200', '1,200', '0', '0']);
    // one that is
    await h.fetchUpdate(FILES[0]);
    const r = await h.ask('updated', '9.0.0 twl', { ip, seed });
    assert.deepEqual([r.status, r.json], [200, { ok: true }]);
    assert.deepEqual(await h.shown(), ['1,201', '1,200', '0', '1']);
    assert.deepEqual(await h.shown(true), ['1,201', '1,200', '0', '1']);
    // the same message sent again by somebody who recorded it
    assert.equal((await h.ask('updated', '9.0.0 twl', { ip, seed })).status, 200);
    // what is no version of DS Medic, or not out
    for (const text of ['', '9.0.0', '9.0.0 ', '9.0.0 pico', '9.1.0 twl', '9.0.0 twl x', ' 9.0.0 twl', '9.0.0\ntwl', 'x'.repeat(500)])
      assert.equal((await h.ask('updated', text, { ip })).status, text === '9.0.0 twl x' ? 200 : 400, JSON.stringify(text));
    assert.equal((await h.shown())[3], '2');
    assert.equal((await h.ask('updated', '9.0.0 flashcart', { ip: '192.0.2.203' })).status, 200);
    assert.deepEqual(await h.store.all("SELECT file, n FROM downloads WHERE place = 'console' ORDER BY file"),
      [{ file: '9.0.0/' + FILES[1], n: 1 }, { file: '9.0.0/' + FILES[0], n: 2 }]);
    // nothing about the console is kept
    for (const table of ['meta', 'counts', 'used', 'downloads', 'reports', 'feedback'])
      assert.ok(!JSON.stringify(await h.store.all(`SELECT * FROM ${table}`)).includes('192.0.2'), table);
  } finally {
    await h.stop();
  }
});

test('the server gets an update from GitHub once, and keeps it', async () => {
  const h = await countingServer();
  const got = () => [h.count.get('v9.0.0 ' + FILES[0]) - 700, h.count.get('v9.0.0 ' + FILES[1]) - 500];
  const status = async (file) => {
    const r = await h.get('/update/9.0.0/' + file, { headers: { 'CF-Connecting-IP': '192.0.2.206' } });
    await r.arrayBuffer();
    return r.status;
  };
  try {
    assert.deepEqual(await h.shown(), ['1,200', '1,200', '0', '0']);
    // two consoles at the same moment, and more of them later
    await Promise.all([h.fetchUpdate(FILES[0]), h.fetchUpdate(FILES[0])]);
    for (let i = 0; i < 3; i++) await h.fetchUpdate(FILES[0]);
    assert.deepEqual(got(), [1, 0]);
    // nothing of it is on the counter, whether GitHub has counted it yet or not
    assert.deepEqual(await h.shown(), ['1,200', '1,200', '0', '0']);
    assert.deepEqual(await h.shown(true), ['1,200', '1,200', '0', '0']);
    // what is not the right file is not kept, and no console gets it
    for (const answer of [
      () => new Response(nds(5000, 1), { headers: { 'Content-Length': '5000' } }),
      () => new Response(nds(4999, 2), { headers: { 'Content-Length': '4999' } }),
      () => new Response(nds(6000, 2), { headers: { 'Content-Length': '6000' } }),
      () => new Response(new Blob([nds(6000, 2)]).stream()),
      () => new Response(new ReadableStream({ start: (c) => (c.enqueue(nds(100, 2)), c.error(new Error('the line broke'))) })),
      () => new Response('busy', { status: 503 }),
    ]) {
      h.github.file = answer;
      assert.equal(await status(FILES[1]), 502);
    }
    assert.deepEqual(await h.store.all('SELECT count(*) AS n FROM files'), [{ n: 1 }]);
    h.github.file = null;
    await h.fetchUpdate(FILES[1]);
    await h.fetchUpdate(FILES[1]);
    assert.deepEqual(got(), [1, 7]);
  } finally {
    await h.stop();
  }
});

test('downloads that were tests are not on the counter', async () => {
  const [twl, zip] = [TESTS['1.3.0/' + FILES[0]], TESTS['1.0.0/DSMedic_v1.0.0.zip']];
  assert.ok(twl > 0 && zip > 1);
  const h = await countingServer([['v1.3.0 ' + FILES[0], twl + 3], ['v1.0.0 DSMedic_v1.0.0.zip', zip - 1]]);
  try {
    // of the archive GitHub counted fewer than there were tests: none is left
    assert.deepEqual(await h.shown(), ['1,203', '1,203', '0', '0']);
    // with another list of tests it starts anew, so that it can go down
    await h.store.setMeta('github', '12:4000');
    assert.deepEqual(await h.shown(), ['1,203', '1,203', '0', '0']);
    assert.deepEqual(await h.shown(true), ['1,203', '1,203', '0', '0']);
  } finally {
    await h.stop();
  }
});

test('without GitHub\'s list the counter gets the sum from Shields.io', async () => {
  const h = await countingServer([['v1.3.0 ' + FILES[0], 13], ['v1.2.0 ' + FILES[0], 100]]);
  const sum = () => [...h.count.values()].reduce((a, b) => a + b, 0);
  try {
    h.github.api = 'busy';
    for (const name of FILES) h.count.set('v9.0.0 ' + name, 300); // Shields.io gives less than 1000 as it is
    const first = sum() - TESTED;
    assert.deepEqual((await h.shown()).slice(1), [first.toLocaleString('en-US'), '0', '0']);
    // a click and an update are still kept apart
    await h.click(FILES[0]);
    await h.fetchUpdate(FILES[1]);
    assert.equal((await h.ask('updated', '9.0.0 flashcart', { ip: '192.0.2.205' })).status, 200);
    assert.deepEqual(await h.shown(true), [first + 2, first, 1, 1].map((n) => n.toLocaleString('en-US')));
    // rounded numbers: the least they can be, and never less than it was
    for (const [message, least] of [['1.2k', 1150], ['2k', 1950], ['12k', 11500], ['1.5M', 1450000], ['3k', 1450000]]) {
      h.github.shields = message;
      const [, github] = await h.shown(true);
      assert.equal(github, Math.max(first, least - TESTED - 2).toLocaleString('en-US'), message);
    }
    // what is no number changes nothing
    const before = await h.shown();
    for (const message of ['invalid', 'repo not found', 'rate limited by upstream service', '-5', '1e9', '', 7, null]) {
      h.github.shields = message;
      assert.deepEqual(await h.shown(true), before, String(message));
    }
  } finally {
    await h.stop();
  }
});

test('without GitHub\'s list the server looks at the pages of the versions', async () => {
  const h = await countingServer();
  try {
    h.github.api = 'busy';
    h.github.shields = 'down';
    h.github.pages = 'down';
    assert.equal((await h.ask('get update.txt')).status, 404);
    assert.ok(!/Version \d/.test(await (await h.get('/')).text()));
    // the counter does without GitHub's number until there is one
    assert.deepEqual(counter(await (await h.get('/downloads.svg')).text()), ['-', '-', '0', '0']);
    h.github.pages = 'up';
    assert.equal((await h.ask('get update.txt')).status, 404, 'not again within 10 minutes');
    await h.store.forgetReleases();
    assert.match((await h.ask('get update.txt')).text, /^version = 9\.0\.0$/m);
    // a page without an answer takes nothing back, one without the files does
    h.github.pages = 'down';
    await h.store.forgetReleases();
    assert.equal((await h.ask('get update.txt')).status, 200);
    h.github.pages = 'up';
    const n = h.count.get('v9.0.0 ' + FILES[0]);
    h.count.delete('v9.0.0 ' + FILES[0]);
    await h.store.forgetReleases();
    assert.equal((await h.ask('get update.txt')).status, 404);
    assert.deepEqual([n, h.count.get('v9.0.0 ' + FILES[1])], [700, 500], 'GitHub had nothing to count');
  } finally {
    await h.stop();
  }
});

test('the folder that Cloudflare hands out holds pictures only', () => {
  // A file there comes before the server: docs/key would answer consoles that
  // ask for /key. And whatever is there is public.
  const all = readdirSync(join(ROOT, 'docs'), { recursive: true, withFileTypes: true }).filter((f) => f.isFile());
  assert.ok(all.length > 8);
  for (const f of all) assert.match(f.name, /^(_headers|[\w-]+\.png)$/);
  const folders = readdirSync(join(ROOT, 'docs'), { withFileTypes: true }).filter((f) => f.isDirectory()).map((f) => f.name);
  assert.deepEqual(folders, ['screenshots']);
  const settings = readFileSync(join(ROOT, 'wrangler.jsonc'), 'utf8');
  assert.match(settings, /"assets": \{ "directory": "\.\/docs", "html_handling": "none" \}/, 'as in harness.mjs');
});

test('the same key after a restart, and SERVER_SEED brings a key back', async () => {
  const store = await s.store();
  assert.equal(await store.publicKey(), HEX(s.key));
  const b = await start({ vars: { SERVER_SEED: '07'.repeat(32) } });
  try {
    const { keysFromSeed } = await import('../src/seal.js');
    assert.equal(HEX(b.key), HEX((await keysFromSeed(new Uint8Array(32).fill(7))).pub));
    assert.notEqual(HEX(b.key), HEX(s.key));
  } finally {
    await b.stop();
  }
});

test('a tool that its project packs in a zip comes out whole, once', async () => {
  const good = Buffer.from(Array.from({ length: 300000 }, (_, i) => (i * i) >> 7));
  const bad = Buffer.from(good).fill(9, 1000, 1010);
  const [a, b] = [archive(good), archive(bad)];
  const fetched = [];
  const z = await start({
    changeTools: (doc) => {
      const base = { ...doc.tools[0], version: '1.0', size: good.length, sha1: sha1(good) };
      doc.tools = [{ ...base, id: 'good', entry: 'good.nds', asset: 'good.zip', at: a.at, packed: a.packed },
        { ...base, id: 'bad', entry: 'bad.nds', asset: 'bad.zip', at: b.at, packed: b.packed }];
      return doc;
    },
    github: (url, request) => {
      const [from, to] = request.headers.get('Range').match(/\d+/g).map(Number);
      fetched.push(url);
      return new Response((url.endsWith('good.zip') ? a : b).bytes.subarray(from, to + 1), { status: 206 });
    },
  });
  try {
    for (let i = 0; i < 2; i++) {
      const r = await z.get('/tools/good-1.0.nds');
      assert.equal(r.status, 200);
      assert.equal(r.headers.get('Content-Length'), String(good.length));
      assert.equal(sha1(Buffer.from(await r.arrayBuffer())), sha1(good));
    }
    assert.equal(fetched.length, 1, 'the second one comes from memory');
    const r = await z.get('/tools/bad-1.0.nds');
    assert.equal(r.status, 502, 'other bytes than the pinned ones');
  } finally {
    await z.stop();
  }
});
