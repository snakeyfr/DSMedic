// A tester's own download page: how somebody with DS Medic 1.3.2 or older, or
// without Wi-Fi, gets a version for testers.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { after, before, test } from 'node:test';
import { DOWNLOAD, FILES, PASSWORD, RELEASES, browser, releases, rom, sha1, start, updateBlock, wrongTags } from './harness.mjs';

const NAMES = ['TWiLight Menu++', 'DSpico', 'Flashcart'];
const out = (name) => Buffer.alloc(5000, FILES.indexOf(name) + 1);
const github = async (url) => {
  if (url === RELEASES) return releases(FILES.map((name) => ['v9.0.0', name, 5000, 10]));
  const name = url.startsWith(DOWNLOAD + 'v9.0.0/') && url.slice(DOWNLOAD.length + 7);
  return FILES.includes(name) ? new Response(out(name), { headers: { 'Content-Length': '5000' } }) : new Response('no', { status: 404 });
};
const updates = updateBlock('9.0.0', 5000, (name) => sha1(out(name)), { notes: ['Better & faster'] });

let s;
let b;
let keep;
let ips = 0;
before(async () => {
  keep = await mkdtemp(join(tmpdir(), 'dsmedic-kept-'));
  s = await start({ github, updates, keep });
  b = browser(s);
  await b.login();
});
after(async () => {
  await s?.stop();
  await rm(keep, { recursive: true, force: true });
});

const files = (version) => Object.fromEntries(FILES.map((name, i) => [name, rom(s.key.toString('hex'), { version, edition: NAMES[i] })]));
const get = (path, init) => s.get(path, { headers: { 'CF-Connecting-IP': `198.51.110.${++ips}` }, ...init });
const act = (fields) => b.done(b.act(fields));
const push = (version, to) => act({ act: 'version', version, to, notes: 'A <new> test', password: PASSWORD });
// The address that the admin page shows for a tester.
async function pageOf(who) {
  const { text } = await b.get('/admin/testers/' + who);
  assert.deepEqual(wrongTags(text), []);
  return /<code class="pick">https:\/\/ds\.example(\/test\/[0-9a-f]{24})<\/code>/.exec(text)[1];
}
async function look(path) {
  const r = await get(path);
  const text = await r.text();
  if (r.status === 200) assert.deepEqual(wrongTags(text), []);
  return { status: r.status, headers: r.headers, text, links: [...text.matchAll(/href="(\/test\/[^"]+)"/g)].map((m) => m[1]) };
}

test("a tester's page has the newest version for this tester, and nobody else's does", async () => {
  assert.match(await act({ act: 'tester-add', who: 'TW1000000001', name: 'Sam' }), /DS Medic 1\.3\.2 and older cannot: send its owner the address/);
  await act({ act: 'tester-add', who: 'TW1000000002', name: 'Kim' });
  const [sam, kim] = [await pageOf('TW1000000001'), await pageOf('TW1000000002')];
  assert.notEqual(sam, kim);

  // no test version yet: the one for everybody
  let p = await look(sam);
  assert.equal(p.status, 200);
  assert.match(p.text, /DS Medic 9\.0\.0[^]*There is no test version right now[^]*<li>Better &amp; faster<\/li>/);
  assert.ok(!p.text.includes('badge') && !p.text.includes('Sam') && !p.text.includes('TW1000000001'), 'it does not say whose it is');
  assert.deepEqual([...new Set(p.links)].sort(), FILES.map((name) => `${sam}/${name}`).sort());
  assert.deepEqual([p.headers.get('Cache-Control'), p.headers.get('X-Robots-Tag')], ['no-store', 'noindex, nofollow']);

  await b.upload('version', files('9.1.0'));
  assert.match((await look(sam)).text, /DS Medic 9\.0\.0/, 'a draft is not shown');
  assert.match(await push('9.1.0', 'testers'), /^Testers are offered DS Medic 9\.1\.0/);
  p = await look(sam);
  assert.match(p.text, /DS Medic 9\.1\.0 <span class="badge info">Test version<\/span>[^]*Only testers have it so far[^]*A &lt;new&gt; test/);
  for (const [i, name] of FILES.entries()) {
    const r = await get(`${sam}/${name}`);
    assert.deepEqual([r.status, r.headers.get('Content-Disposition'), r.headers.get('Cache-Control')], [200, 'attachment', 'no-store, no-transform']);
    assert.equal(sha1(Buffer.from(await r.arrayBuffer())), sha1(files('9.1.0')[name]), NAMES[i]);
  }
  const head = await get(`${sam}/${FILES[0]}`, { method: 'HEAD' });
  assert.deepEqual([head.status, Number(head.headers.get('Content-Length'))], [200, files('9.1.0')[FILES[0]].length]);

  // a tester who gets no test versions sees the one for everybody
  await act({ act: 'tester-save', who: 'TW1000000002', name: 'Kim', all: '0' });
  assert.match((await look(kim)).text, /DS Medic 9\.0\.0/);
  assert.equal(sha1(Buffer.from(await (await get(`${kim}/${FILES[0]}`)).arrayBuffer())), sha1(out(FILES[0])));
});

test('nobody finds such a page by chance', async () => {
  const sam = await pageOf('TW1000000001');
  for (const path of ['/test', '/test/', '/test/' + '0'.repeat(24), sam.slice(0, -1), sam + '0', sam.toUpperCase(), `${sam}/nothing.nds`, `${sam}/../..`, `/test/${'0'.repeat(24)}/${FILES[0]}`])
    assert.equal((await get(path)).status, path.endsWith('..') ? 200 : 404, path); // the last one is the home page
  for (const path of ['/', '/privacy', '/ai']) assert.ok(!(await (await get(path)).text()).includes('/test/'), path);
  assert.match(await (await get('/robots.txt')).text(), /^Disallow: \/test\/$/m);
  const plain = await s.mf.dispatchFetch('http://ds.example' + sam, { redirect: 'manual' });
  assert.deepEqual([plain.status, plain.headers.get('Location')], [301, 'https://ds.example' + sam]);
  assert.equal((await get(sam, { method: 'POST', body: 'x' })).status, 404);
});

test('it is not on the public counter, and the admin page says how many there were', async () => {
  const count = async () => {
    const { github, website, console: updated } = await (await s.store()).downloads();
    return { github, website, updated };
  };
  const was = await count();
  assert.match((await b.get('/admin/updates/9.1.0')).text, /From testers' pages<\/th><td>3 downloads</);
  await (await get(`${await pageOf('TW1000000001')}/${FILES[2]}`)).arrayBuffer();
  assert.match((await b.get('/admin/updates/9.1.0')).text, /From testers' pages<\/th><td>4 downloads</);
  assert.deepEqual(await count(), was);
});

test('while updates are turned off, there is nothing to download', async () => {
  const sam = await pageOf('TW1000000001');
  await act({ act: 'switch', name: 'updates', to: '0' });
  assert.match((await look(sam)).text, /There is nothing to download right now/);
  assert.equal((await get(`${sam}/${FILES[0]}`)).status, 503);
  await act({ act: 'switch', name: 'updates', to: '1' });
  assert.match((await look(sam)).text, /DS Medic 9\.1\.0/);
});

test('an address that got around is replaced, and a revoked tester has none', async () => {
  const old = await pageOf('TW1000000001');
  assert.match(await act({ act: 'tester-link', who: 'TW1000000001' }), /The old one does not work any more/);
  const now = await pageOf('TW1000000001');
  assert.notEqual(now, old);
  assert.deepEqual([(await get(old)).status, (await get(`${old}/${FILES[0]}`)).status, (await get(now)).status], [404, 404, 200]);
  await act({ act: 'tester-remove', who: 'TW1000000001' });
  assert.deepEqual([(await get(now)).status, (await get(`${now}/${FILES[0]}`)).status], [404, 404]);
  assert.match(await act({ act: 'tester-link', who: 'TW1000000001' }), /not on the list any more/);
  assert.deepEqual(await (await s.store()).all('SELECT who FROM links'), [{ who: 'TW1000000002' }]);
});

test('testers from before get a page when the new server starts', async () => {
  const kim = await pageOf('TW1000000002');
  const store = await s.store();
  await store.all("INSERT INTO testers (who, name, at) VALUES ('TW1000000003', 'Old', 5)");
  await s.stop();
  s = await start({ github, updates, keep });
  b = browser(s);
  await b.login();
  assert.equal(await pageOf('TW1000000002'), kim, 'and the others keep theirs');
  assert.equal((await get(await pageOf('TW1000000003'))).status, 200);
});
