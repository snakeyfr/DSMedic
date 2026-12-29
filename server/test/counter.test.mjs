// The download counter, and what must never be on it.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { LIMITS } from '../src/shared/limits.js';
import { TESTED, TESTS } from '../src/store/tests.js';
import { DOWNLOAD, FILES, RELEASES, releases, sha1, start, updateBlock } from './harness.mjs';

const nds = (size, fill) => Buffer.alloc(size, fill);

// The four numbers of the counter on a page or in its picture.
const counter = (text) => [...text.matchAll(/<dd>([^<]*)<\/dd>|font-weight="700"[^>]*>([^<]*)</g)].map((m) => m[1] ?? m[2]);

// How Shields.io writes a number.
const shieldsText = (n) => (n < 1000 ? String(n) : n < 9950 ? `${(n / 1000).toFixed(1).replace('.0', '')}k` : `${Math.round(n / 1000)}k`);

// A server whose version 9.0.0 is out. GitHub counts here as it does: each
// request to a file, whatever it is for.
async function countingServer(more = []) {
  const bytes = (name) => nds(5000, 1 + FILES.indexOf(name));
  const text = updateBlock('9.0.0', 5000, (name) => sha1(bytes(name)));
  const count = new Map([['v9.0.0 ' + FILES[0], 700], ['v9.0.0 ' + FILES[1], 200], ['v9.0.0 ' + FILES[2], 300], ...more]);
  const up = (tag, name) => count.set(`${tag} ${name}`, (count.get(`${tag} ${name}`) || 0) + 1);
  const github = { api: 'up', pages: 'up' };
  const h = await start({
    updates: text,
    github: (url) => {
      if (url === RELEASES && github.api !== 'up') return new Response('{"message":"API rate limit exceeded"}', { status: 403 });
      if (url === RELEASES) return releases([...count].map(([k, n]) => [...k.split(' '), k.startsWith('v9') ? 5000 : 7, n]));
      const page = /\/releases\/expanded_assets\/(v[\d.]+)$/.exec(url)?.[1];
      if (page && github.pages === 'up' && [...count.keys()].some((k) => k.startsWith(page + ' ')))
        return new Response([...count.keys()].filter((k) => k.startsWith(page + ' ')).map((k) => `<a href="/snakeyfr/DSMedic/releases/download/${k.replace(' ', '/')}" rel="nofollow">`).join('\n')
          + `<a href="/snakeyfr/DSMedic/archive/refs/tags/${page}.zip" rel="nofollow">`);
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
      const r = await h.get('/update/9.0.0/' + file, { headers: { 'User-Agent': 'DSMedic/1.4.1.1 (Nintendo DS)', 'CF-Connecting-IP': '192.0.2.201' } });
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
    assert.equal((await h.ask('updated', '9.0.0 dspico', { ip: '192.0.2.203' })).status, 200);
    assert.deepEqual(await h.store.all("SELECT file, n FROM downloads WHERE place = 'console' ORDER BY file"),
      [{ file: '9.0.0/' + FILES[1], n: 1 }, { file: '9.0.0/' + FILES[2], n: 1 }, { file: '9.0.0/' + FILES[0], n: 2 }]);
    // nothing about the console is kept
    for (const table of ['meta', 'counts', 'used', 'downloads', 'reports', 'feedback'])
      assert.ok(!JSON.stringify(await h.store.all(`SELECT * FROM ${table}`)).includes('192.0.2'), table);
  } finally {
    await h.stop();
  }
});

test('what the server fetches for itself is not on the counter', async () => {
  const h = await countingServer();
  const got = () => FILES.map((name, i) => h.count.get('v9.0.0 ' + name) - [700, 200, 300][i]);
  try {
    assert.deepEqual(await h.shown(), ['1,200', '1,200', '0', '0']);
    assert.deepEqual(got(), [1, 1, 1], 'each file once, before a console asks for it');
    // two consoles at the same moment, and more of them later
    await Promise.all([h.fetchUpdate(FILES[0]), h.fetchUpdate(FILES[0])]);
    for (const name of [...FILES, ...FILES]) await h.fetchUpdate(name);
    assert.deepEqual(got(), [1, 1, 1]);
    // whether GitHub has counted it yet or not
    assert.deepEqual(await h.shown(), ['1,200', '1,200', '0', '0']);
    assert.deepEqual(await h.shown(true), ['1,200', '1,200', '0', '0']);
    // the same when what came was not the right file, and it tries again
    await h.store.all('DELETE FROM kept');
    for (let i = 2; i < 5; i++) {
      h.github.file = () => new Response(nds(5000, 77));
      assert.deepEqual(await h.shown(true), ['1,200', '1,200', '0', '0']);
      assert.deepEqual(got(), [i, i, i]);
    }
    h.github.file = null;
    assert.deepEqual(await h.shown(true), ['1,200', '1,200', '0', '0']);
    assert.deepEqual(await h.shown(true), ['1,200', '1,200', '0', '0']);
    assert.deepEqual(got(), [5, 5, 5]);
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
    assert.deepEqual(await h.shown(true), ['1,203', '1,203', '0', '0']);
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
    for (const name of FILES) h.count.set('v9.0.0 ' + name, 250); // Shields.io gives less than 1000 as it is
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
      assert.equal(github, Math.max(first, least - TESTED - 1 - FILES.length).toLocaleString('en-US'), message); // the click, and the server's own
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
    assert.deepEqual([n, h.count.get('v9.0.0 ' + FILES[1])], [701, 201], 'the server fetched each file once, and never just to look');
  } finally {
    await h.stop();
  }
});
