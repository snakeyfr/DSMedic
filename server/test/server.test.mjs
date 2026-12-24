// Messages from consoles, the limits, and the pages for people.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { after, before, test } from 'node:test';
import { LIMITS, DAY } from '../src/limits.js';
import { PICTURES } from '../src/pages.js';
import { DOWNLOAD, FILES, RELEASES, ROOT, browser, deviceId, feedback, releases, report, start, token, updateBlock } from './harness.mjs';

const HEX = (b) => Buffer.from(b).toString('hex');
let s;

before(async () => {
  s = await start();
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
  const tables = (await store.all("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE '\\_cf\\_%' ESCAPE '\\'")).map((t) => t.name);
  assert.ok(tables.length >= 7 && tables.includes('meta') && tables.includes('counts'), tables.join(' '));
  for (const table of tables) assert.ok(!JSON.stringify(await store.all(`SELECT * FROM "${table}"`)).includes('198.51.100'), table);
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
  const ai = await s.get('/ai');
  assert.equal(ai.status, 200);
  assert.ok(ai.headers.get('Content-Security-Policy').startsWith("default-src 'none'"));
  const answer = await ai.text();
  for (const words of ['Yes. Claude, an AI assistant,', 'The checks only read', 'only been tried on simulated', '<a href="/feedback">on this website</a>', 'href="https://ds.example/ai"'])
    assert.ok(answer.includes(words), words);
  const plain = await s.mf.dispatchFetch('http://ds.example/privacy', { redirect: 'manual' });
  assert.deepEqual([plain.status, plain.headers.get('Location')], [301, 'https://ds.example/privacy']);
  const admin = await s.mf.dispatchFetch('http://ds.example/admin/login', { method: 'POST', body: 'password=x', redirect: 'manual' });
  assert.equal(admin.status, 303, 'a password is never taken over http');
  assert.equal((await s.get('/nothing')).status, 404);
  assert.match(await (await s.get('/robots.txt')).text(), /Disallow: \/admin/);
  assert.match(await (await s.get('/style.css')).text(), /--bg/);
});

test('light or dark: as the device is set, until somebody chooses', async () => {
  const b = browser(s);
  const css = async () => (await b.get('/look.css')).text;
  assert.match(await css(), /^@media \(prefers-color-scheme: dark\) \{\s*:root \{ color-scheme: dark; --bg: #/);
  const press = (look, headers) => b.post('/look/' + look, {}, headers);
  const dark = await press('dark', { Referer: 'https://ds.example/feedback?sent=DM-2345-6789' });
  assert.deepEqual([dark.status, dark.where], [303, 'https://ds.example/feedback?sent=DM-2345-6789'], 'back to the same page');
  assert.match(dark.set, /^look=dark; Path=\/; Max-Age=31536000; Secure; HttpOnly; SameSite=Lax$/);
  assert.match(await css(), /^\s*:root \{ color-scheme: dark; --bg: #/);
  assert.equal((await press('light')).where, 'https://ds.example/');
  assert.equal(await css(), '', 'light is what style.css has');
  const r = await b.get('/look.css');
  assert.deepEqual([r.headers.get('Cache-Control'), r.headers.get('Content-Type')], ['no-store', 'text/css; charset=utf-8']);
  // only from a page of this site, and only to one
  assert.equal((await press('dark', { Referer: 'https://evil.example/x' })).where, 'https://ds.example/');
  assert.equal((await press('dark', { Referer: 'https://ds.example//evil.example/' })).where, 'https://ds.example//evil.example/');
  assert.equal((await press('dark', { Origin: 'https://evil.example', 'Sec-Fetch-Site': 'cross-site' })).set, null);
  assert.equal((await b.get('/look/dark')).status, 404);
  assert.equal((await press('pink')).status, 404);
  // every colour of the light look has a dark one, or is named here
  const names = (text) => new Set([...text.matchAll(/(--[\w-]+): #/g)].map((m) => m[1]));
  const light = names(await (await s.get('/style.css')).text());
  b.cookie = 'look=dark';
  const both = names(await css());
  assert.deepEqual([...light].filter((x) => !both.has(x)), ['--pass', '--warn', '--fail'], 'the same in both: white text is on them');
  for (const page of ['/', '/privacy', '/ai', '/beta', '/feedback', '/nothing', '/admin/login'])
    assert.match((await b.get(page)).text, /<link rel="stylesheet" href="\/look\.css">[^]*formaction="\/look\/dark"[^]*formaction="\/look\/light"/, page);
});

// The values of an attribute in a page, each once.
const values = (page, name) => [...new Set([...page.matchAll(new RegExp(`\\s${name}="([^"]*)"`, 'g'))].map((m) => m[1]))];
const PROJECT = 'https://github.com/snakeyfr/DSMedic';

// The part of the home page for each kind of console: { file, note, other }.
// file: the one that fits. note and other: what it says below about another
// card, and the file for that.
function waysOf(page) {
  const ways = page.slice(page.indexOf('id="download"'), page.indexOf('id="features"'));
  return Object.fromEntries([...ways.matchAll(/<section class="card">\s*<h3>([^<]+)<\/h3>(.*?)<\/section>/gs)].map(([, console, card]) => {
    const [, note, other] = /<div class="also"><h4>(.*?)<\/p>.*?<a class="button plain" href="\/get\/([^"]+)"/s.exec(card) || [];
    return [console, { file: /<ol>\s*<li><a class="button" href="\/get\/([^"]+)" rel="nofollow">Download <span>\1, 646 KB<\/span>/.exec(card)?.[1], note, other }];
  }));
}

test('the home page offers the newest release that is out', async () => {
  const block = (version, date) => updateBlock(version, 661504, () => 'a'.repeat(40), { date, notes: ['Better than before ' + version, 'Fixed: "A" & <b>'] });
  let looked = 0;
  const h = await start({
    updates: block('9.1.0', '2027-02-03') + block('9.0.0', '2027-01-09'),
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
    // each console with the file that fits. On a DSi, 3DS or 2DS, the DSpico is the only flashcart that is
    // compatible, and the page says so next to its file
    const ways = waysOf(page);
    assert.deepEqual(Object.entries(ways).map(([console, w]) => [console, w.file, w.other]),
      [['DSi or DSi XL', FILES[0], FILES[1]], ['DS or DS Lite', FILES[2], FILES[1]], ['3DS or 2DS', FILES[0], FILES[1]]]);
    for (const console of ['DSi or DSi XL', '3DS or 2DS'])
      assert.match(ways[console].note, /^On a flashcart<\/h4>\s*<p class="quiet">Only compatible with the <b>DSpico<\/b>\./);
    assert.match(ways['DS or DS Lite'].note, /^On a DSpico<\/h4>/);
    assert.match(page, /<summary>Which flashcarts work\?<\/summary>\s*<p>[^<]*On a DSi, DSi XL, 3DS or 2DS, DS Medic is\s+only compatible with the <b>DSpico<\/b>/);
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

test('a release without a file for the DSpico: the one for flashcarts is right for it', async () => {
  const two = [FILES[0], FILES[2]]; // as it was until 1.3.2
  const h = await start({
    updates: updateBlock('9.0.0', 661504, () => 'a'.repeat(40), { names: two }),
    github: (url) => (url === RELEASES ? releases(two.map((name) => ['v9.0.0', name, 661504])) : new Response('no', { status: 404 })),
  });
  try {
    const page = await (await h.get('/')).text();
    assert.match(page, />Version 9\.0\.0<\/a>/);
    assert.ok(!page.includes(FILES[1]) && !page.includes('Download for DSpico') && page.includes('DSi, 3DS, 2DS: DSpico only'));
    const ways = waysOf(page);
    assert.deepEqual(Object.values(ways).map((w) => [w.file, w.other]), [[two[0], two[1]], [two[1], undefined], [two[0], two[1]]]);
    // somebody has the address all the same
    assert.equal((await h.get('/get/' + FILES[1])).headers.get('Location'), `${DOWNLOAD}v9.0.0/${FILES[2]}`);
    assert.deepEqual((await (await h.store()).all("SELECT file, n FROM downloads WHERE place = 'website'")), [{ file: '9.0.0/' + FILES[2], n: 1 }]);
  } finally {
    await h.stop();
  }
});

test('everything the home page points to is there', async () => {
  const page = await (await s.get('/')).text();
  const pictures = values(page, 'src');
  assert.ok(pictures.length >= 8, pictures.join(' '));
  const social = values(page, 'content').find((x) => x.includes('/social.png'))?.slice('https://ds.example'.length);
  for (const path of [...pictures, social]) {
    const r = await s.get(path);
    assert.equal(r.status, 200, path);
    assert.match(r.headers.get('Content-Type'), /^image\//, path);
    assert.equal(r.headers.get('X-Content-Type-Options'), 'nosniff', path);
    assert.match(r.headers.get('Cache-Control'), /^public, max-age=3600$/, path);
    const bytes = Buffer.from(await r.arrayBuffer());
    if (path.startsWith('/screenshots/')) assert.deepEqual([bytes.readUInt32BE(16), bytes.readUInt32BE(20)], [512, 780], path);
    if (path === social) assert.deepEqual([bytes.readUInt32BE(16), bytes.readUInt32BE(20)], [1200, 630]);
  }
  assert.equal(page.match(/<img /g).length, page.match(/<img [^>]*alt="/g).length, 'every picture is described');
  const ids = values(page, 'id');
  for (const to of values(page, 'href')) {
    if (to.startsWith('#') || to.startsWith('/#')) assert.ok(ids.includes(to.split('#')[1]), to);
    else if (to.startsWith('/')) assert.equal((await s.get(to, { method: 'HEAD' })).status, to.startsWith('/get/') ? 302 : 200, to);
    else assert.match(to, /^https:\/\//);
  }
  assert.match(page, /<h2 id="made">How it is made<\/h2>\s*<ul class="news">\s*<li>Claude, an AI assistant, helped write the code, the tests, and the website\./);
  // the browser would refuse these, because of the page's own rules
  assert.ok(!/<script|<style|\sstyle=|\son\w+=/i.test(page));
  // what changes gets a new address, or browsers would show the old one for a while
  const all = readdirSync(join(ROOT, 'docs/screenshots')).sort().map((f) => 'docs/screenshots/' + f).concat('docs/social.png');
  const sum = createHash('sha256').update(Buffer.concat(all.map((f) => readFileSync(join(ROOT, f))))).digest('hex').slice(0, 8);
  assert.equal(PICTURES, sum, `the pictures have changed: PICTURES in src/pages.js has to be '${sum}'`);
  for (const path of pictures) assert.match(path, path.startsWith('/icon') ? /^\/icon\.svg\?v=[0-9a-f]{6,8}$/ : new RegExp(`^/screenshots/\\w+\\.png\\?v=${sum}$`));
  const style = values(page, 'href').find((x) => x.startsWith('/style.css'));
  assert.match(style, /^\/style\.css\?v=[0-9a-f]{6,8}$/);
  assert.match(await (await s.get(style)).text(), /\.hero/);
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
