// What consoles are offered: the lists, and the files on them. With GitHub as
// it should be, and slow, silent, wrong or strange.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { after, before, test } from 'node:test';
import { ask } from '../src/ask.js';
import { LIMITS } from '../src/shared/limits.js';
import { DOWNLOAD, FILES, RELEASES, ROOT, browser, give, madeUp, releases, sha1, start, updateBlock } from './harness.mjs';

const NOT_YET = 'The server is still getting its files. Try again in a few minutes.';

// DS Medic's own files, made up, and the list of versions that goes with them.
const bytes = (version, name) => Buffer.alloc(5000, `${version} ${name} `);
const block = (version, names = FILES) => updateBlock(version, 5000, (name) => sha1(bytes(version, name)), { names, notes: [version] });

// GitHub, with these versions of DS Medic on its releases page and these files
// of other projects.
function gitHub(versions, files = new Map()) {
  const web = {
    out: new Set(versions),
    files,
    asked: [],
    instead: null, // (address) => another answer than the right one, or nothing
    answer: async (url, request) => {
      web.asked.push(url);
      const other = await web.instead?.(url);
      if (other) return other;
      if (url === RELEASES) return releases([...web.out].flatMap((v) => FILES.map((name) => ['v' + v, name, 5000])));
      const [, version, name] = /\/snakeyfr\/DSMedic\/releases\/download\/v([\d.]+)\/([\w.]+)$/.exec(url) || [];
      if (version) return web.out.has(version) ? give(bytes(version, name), request) : new Response('no', { status: 404 });
      return files.has(url) ? give(files.get(url), request) : new Response('no', { status: 404 });
    },
  };
  return web;
}
const isFile = (url) => url.includes('/releases/download/');
const version = (r) => (r.status === 200 ? /^version = (\S+)$/m.exec(r.text)[1] : `${r.status} ${r.json.error}`);

// One server with the tools of this repository. Their files are made up.
let s;
let tools;
let web;
before(async () => {
  tools = JSON.parse(await readFile(join(ROOT, 'server/content/tools.json'), 'utf8'));
  web = gitHub(['9.0.0'], madeUp(tools));
  s = await start({ github: web.answer, changeTools: () => tools, updates: block('9.0.0') });
});
after(() => s?.stop());

const toolFile = (t) => (t.entry || t.asset).replace('.nds', `-${t.version}.nds`);
const get = async (server, path, ip = '192.0.2.140') => {
  const r = await server.get(path, { headers: { 'CF-Connecting-IP': ip } });
  return { status: r.status, length: r.headers.get('Content-Length'), data: Buffer.from(await r.arrayBuffer()) };
};

test('the lists are the ones in the repository', async () => {
  const ip = '192.0.2.120';
  const fixes = await s.ask('get fixes.txt', '', { ip });
  assert.equal(fixes.text, await readFile(join(ROOT, 'tools/fixes.txt'), 'utf8'));
  const list = await s.ask('get tools.txt', '', { ip });
  assert.equal(list.status, 200);
  assert.equal(list.text.match(/^\[tool\]$/gm).length, tools.tools.length);
  assert.equal(list.text.match(/^\[link\]$/gm).length, tools.links.length);
  for (const t of tools.tools) assert.ok(list.text.includes(`file = ${toolFile(t)}\nsize = ${t.size}\nsha1 = ${t.sha1}\n`), t.id);
  assert.ok(list.text.length < 48 * 1024 && fixes.text.length < 64 * 1024, 'what a console can take');
  assert.ok(/^[\x20-\x7e\n]*$/.test(list.text), 'plain ASCII');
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
  assert.equal(blocks.length, tools.tools.length + tools.links.length);
  for (const b of blocks) {
    const get = (k) => [...b.matchAll(new RegExp(`^${k} = (.*)$`, 'gm'))].map((m) => m[1]).join(' ');
    const nand = get('nand') === 'yes';
    const all = b.startsWith('tool]') ? lines(get('about')) + 1 + nand : lines(get('about') + (nand ? ' It changes the NAND.' : '')) + 1;
    assert.ok(all <= 6 && get('name').length <= 38, `${get('id')}: ${all} lines`);
  }
});

test('the server gets each file once, before a console asks for it, and hands it out whole', async () => {
  const update = await s.ask('get update.txt');
  assert.equal(version(update), '9.0.0');
  assert.equal(update.text.match(/^\[update\]$/gm).length, 1);
  const fetched = web.asked.filter(isFile);
  assert.deepEqual([...fetched].sort(), [...tools.tools.map((t) => `https://github.com/${t.repo}/releases/download/${t.tag}/${t.asset}`),
    ...FILES.map((name) => `${DOWNLOAD}v9.0.0/${name}`)].sort());
  // one is so big that it is kept in parts, and two come out of one archive
  assert.ok(tools.tools.some((t) => t.size > 1e6) && tools.tools.filter((t) => t.entry).length > 1);
  const wanted = [...tools.tools.map((t) => [`/tools/${toolFile(t)}`, t.size, t.sha1]),
    ...FILES.map((name) => [`/update/9.0.0/${name}`, 5000, sha1(bytes('9.0.0', name))])];
  for (let i = 0; i < 2; i++)
    for (const [path, size, sum] of wanted) {
      const r = await get(s, path);
      assert.deepEqual([r.status, r.length, r.data.length, sha1(r.data)], [200, String(size), size, sum], path);
      const head = await s.get(path, { method: 'HEAD' });
      assert.equal(head.headers.get('Content-Length'), String(size));
    }
  assert.deepEqual(web.asked.filter(isFile), fetched, 'nothing was fetched again');
});

test('only names on the lists can be fetched', async () => {
  const before = web.asked.length;
  for (const p of ['/tools/x.nds', '/tools/https://example.com/x', '/tools/..%2f..%2fkey', '/tools/', '/tools//etc/passwd',
    '/update/9.9.9/DSMedic_TWL.nds', '/update/9.0.0/other.nds', '/update/9.0.0/'])
    assert.equal((await s.get(p)).status, 404, p);
  assert.equal((await get(s, '/tools/SafeNANDManager-1.1.1.nds?url=https://example.com/x')).status, 200);
  assert.equal(web.asked.length, before);
});

test('downloads have a limit too', async () => {
  let last;
  for (let i = 0; i <= LIMITS.address.file[0]; i++) last = await get(s, '/tools/SafeNANDManager-1.1.1.nds', '192.0.2.160');
  assert.equal(last.status, 429);
  assert.equal((await get(s, '/tools/SafeNANDManager-1.1.1.nds', '192.0.2.161')).status, 200);
});

test('a version is offered once its files are on the releases page', async () => {
  const w = gitHub(['8.0.0']);
  // 9.1.0 is still being prepared: it has no files yet
  const h = await start({ github: w.answer, updates: '# a comment\n\n' + block('9.1.0', []) + block('9.0.0') + block('8.0.0') });
  const only = await start({ github: gitHub(['9.1.0']).answer, updates: block('9.1.0', []) });
  try {
    const store = await h.store();
    const now = async () => (await store.forgetReleases(), version(await h.ask('get update.txt')));
    assert.equal(await now(), '8.0.0');
    assert.equal((await get(h, '/update/9.0.0/' + FILES[0])).status, 404);
    w.out.add('9.0.0').add('9.1.0');
    assert.equal(version(await h.ask('get update.txt')), '8.0.0', 'it looks every ten minutes');
    assert.equal(await now(), '9.0.0');
    assert.equal((await get(h, '/update/9.0.0/' + FILES[0])).status, 200);
    // GitHub does not answer: what was true stays true
    w.instead = () => new Response('busy', { status: 503 });
    assert.equal(await now(), '9.0.0');
    // a release that was taken down
    w.instead = null;
    w.out.delete('9.0.0');
    assert.equal(await now(), '8.0.0');
    assert.equal((await get(h, '/update/9.0.0/' + FILES[0])).status, 404);
    w.out.clear();
    assert.equal(await now(), '404 The server has no update to offer.');
    assert.equal(version(await only.ask('get update.txt')), '404 The server has no update to offer.');
  } finally {
    await Promise.all([h.stop(), only.stop()]);
  }
});

// The first 1.4.0 files were replaced by a newer build before they were out. They
// say 1.4.0 about themselves, and compare that with the four numbers here.
test('a newer build of the same version is offered, and only with its own files', async () => {
  const sum = (b) => createHash('sha256').update(b).digest('hex');
  const w = gitHub([]);
  const h = await start({ github: w.answer, updates: updateBlock('9.0.0.2', 5000, (name) => sha1(bytes('9.0.0.2', name)), { sha256Of: (name) => sum(bytes('9.0.0.2', name)) }) });
  try {
    const store = await h.store();
    const b = browser(h);
    await b.login();
    // the release has the tag v9.0.0. First somebody puts the older files there.
    const put = (version) => {
      w.instead = (url) => (url === RELEASES ? releases(FILES.map((name) => ['v9.0.0', name, 5000, 3, bytes(version, name)]))
        : url.startsWith(DOWNLOAD + 'v9.0.0/') && new Response(bytes(version, url.split('/').pop())));
    };
    const now = async () => (await store.forgetReleases(), version(await h.ask('get update.txt')));
    put('9.0.0');
    assert.equal(await now(), '404 The server has no update to offer.');
    for (const page of ['/admin', '/admin/updates']) assert.match((await b.get(page)).text, /v9\.0\.0 is on GitHub, but its files are not\s+the ones that this server knows/);
    put('9.0.0.2');
    assert.equal(await now(), '9.0.0.2');
    assert.ok(!(await b.get('/admin')).text.includes('its files are not'));
    assert.equal(sha1((await get(h, '/update/9.0.0.2/' + FILES[0])).data), sha1(bytes('9.0.0.2', FILES[0])));
    assert.match(String((await get(h, '/')).data), /releases\/tag\/v9\.0\.0">Version 9\.0\.0<\/a>/);
    assert.equal((await h.get('/get/' + FILES[0], { method: 'HEAD' })).headers.get('Location'), `${DOWNLOAD}v9.0.0/${FILES[0]}`);
  } finally {
    await h.stop();
  }
});

test('a console only hears of files that are here', async () => {
  const list = structuredClone(tools);
  const w = gitHub(['9.0.0'], madeUp(list));
  const h = await start({ github: w.answer, changeTools: () => list, updates: block('9.1.0') + block('9.0.0') });
  try {
    const store = await h.store();
    const now = async () => (await store.forgetReleases(), version(await h.ask('get update.txt')));
    const files = async () => [...(await h.ask('get tools.txt')).text.matchAll(/^file = (.*)$/gm)].map((m) => m[1]);
    const gone = list.tools.find((t) => t.id === 'godmode9i');
    const all = list.tools.map(toolFile);
    // the project of one tool has deleted its file
    w.instead = (url) => url.includes(gone.asset) && new Response('no', { status: 404 });
    assert.equal(await now(), '9.0.0');
    assert.deepEqual(await files(), all.filter((name) => name !== toolFile(gone)));
    // a new version is out, but one of its files does not come, or is not the right one
    w.out.add('9.1.0');
    const right = bytes('9.1.0', FILES[1]);
    const answers = [
      () => new Response('busy', { status: 503 }),
      () => new Response(bytes('9.0.0', FILES[1])),
      () => new Response(right.subarray(0, 4999)),
      () => new Response(Buffer.concat([right, right])),
      () => new Response(new Blob([right, right]).stream()),
      () => new Response(new ReadableStream({ start: (c) => (c.enqueue(right.subarray(0, 100)), c.error(new Error('the line broke'))) })),
    ];
    for (const answer of answers) {
      w.instead = (url) => (url === `${DOWNLOAD}v9.1.0/${FILES[1]}` || url.includes(gone.asset)) && answer();
      assert.equal(await now(), '9.0.0');
      assert.equal((await get(h, '/update/9.0.0/' + FILES[1])).status, 200);
      assert.equal((await get(h, '/update/9.1.0/' + FILES[1], '192.0.2.141')).status, 502, 'somebody asks for it all the same');
    }
    assert.ok(!(await files()).includes(toolFile(gone)));
    // whoever runs the server can see it
    const b = browser(h);
    await b.login();
    const [page, updatesNow] = [(await b.get('/admin')).text, (await b.get('/admin/updates')).text];
    assert.match(page, new RegExp(`${toolFile(gone).replaceAll('.', '\\.')} could not be fetched`));
    assert.match(page, new RegExp(`9\\.1\\.0/${FILES[1].replace('.', '\\.')} could not be fetched`));
    assert.ok(!page.includes(`9.1.0/${FILES[0]} could not`));
    const main = (text) => /<h2>Main<\/h2><p class="big">([^<]*)<\/p>\s*<p class="quiet">([^<]*)<\/p>/.exec(text).slice(1);
    assert.equal(main(updatesNow)[0], '9.0.0');
    assert.match(main(updatesNow)[1], /9\.1\.0 is out, but the server does not have its files yet\./);
    // and then all is well
    w.instead = null;
    assert.equal(await now(), '9.1.0');
    assert.deepEqual(await files(), all);
    for (const name of FILES) assert.equal(sha1((await get(h, '/update/9.1.0/' + name)).data), sha1(bytes('9.1.0', name)));
    const after = main((await b.get('/admin/updates')).text);
    assert.equal(after[0], '9.1.0');
    assert.ok(!after[1].includes('is out'), after[1]);
  } finally {
    await h.stop();
  }
});

test('no console waits for a silent GitHub', async () => {
  const list = structuredClone(tools);
  const w = gitHub(['9.0.0'], madeUp(list));
  const h = await start({ github: w.answer, changeTools: () => list, updates: block('9.0.0') });
  let speak;
  try {
    assert.equal(version(await h.ask('get update.txt')), '9.0.0');
    const silence = new Promise((done) => (speak = done));
    w.instead = () => silence;
    w.asked = [];
    await (await h.store()).forgetReleases();
    const took = async (what) => {
      const from = performance.now();
      const r = await what();
      assert.ok(performance.now() - from < 4000, `${Math.round(performance.now() - from)} ms`);
      return r;
    };
    // all at the same time, and again while the server is still waiting
    for (let i = 0; i < 2; i++) {
      const [u, t, f, g, page, picture] = await Promise.all([
        took(() => h.ask('get update.txt')), took(() => h.ask('get tools.txt')), took(() => get(h, '/update/9.0.0/' + FILES[0])),
        took(() => get(h, `/tools/${toolFile(list.tools[0])}`)), took(() => get(h, '/')), took(() => get(h, '/downloads.svg'))]);
      assert.equal(version(u), '9.0.0');
      assert.equal(t.text.match(/^\[tool\]$/gm).length, list.tools.length);
      assert.equal(sha1(f.data), sha1(bytes('9.0.0', FILES[0])));
      assert.equal(sha1(g.data), list.tools[0].sha1);
      assert.match(String(page.data), />Version 9\.0\.0<\/a>/);
      assert.match(String(picture.data), /^<svg/);
    }
    assert.deepEqual(w.asked, [RELEASES], 'and it asks only once');
  } finally {
    speak?.();
    await h.stop();
  }
});

test('a strange answer from GitHub changes nothing', async () => {
  const w = gitHub(['9.0.0']);
  const h = await start({ github: w.answer, updates: block('9.0.0') });
  try {
    const store = await h.store();
    assert.equal(version(await h.ask('get update.txt')), '9.0.0');
    const strange = [
      '', 'null', '[', '{"message":"Moved"}', '[null]', '[{}]', '[{"tag_name":"v9.0.0"}]', '[{"tag_name":"v9.0.0","assets":[null]}]',
      '<!doctype html><title>Unicorn!</title>', '7', '"x"', '[{"tag_name":"v9.0.0","assets":7}]',
    ];
    for (const text of strange) {
      w.instead = (url) => !isFile(url) && new Response(text);
      w.asked = [];
      await store.forgetReleases();
      for (let i = 0; i < 3; i++) assert.equal(version(await h.ask('get update.txt')), '9.0.0', text);
      assert.match(String((await get(h, '/')).data), />Version 9\.0\.0<\/a>/, text);
      assert.equal(w.asked.filter((url) => url === RELEASES).length, 1, `not again with every request: ${text}`);
    }
  } finally {
    await h.stop();
  }
});

test('after a new start the files are still there, and new ones come at once', async () => {
  const keep = await mkdtemp(join(tmpdir(), 'dsmedic-kept-'));
  const old = structuredClone(tools);
  const list = structuredClone(tools);
  const [changed] = list.tools.filter((t) => t.id === 'safe-nand-manager');
  Object.assign(changed, { version: '9.9', tag: 'v9.9', size: 1234 });
  const w = gitHub(['9.0.0'], new Map([...madeUp(old), ...madeUp(list)]));
  let h = await start({ github: w.answer, keep, changeTools: () => old, updates: block('9.0.0') });
  try {
    assert.equal(version(await h.ask('get update.txt')), '9.0.0');
    const key = Buffer.from(h.key).toString('hex');
    await h.stop();
    // a new version of the server, with another version of one tool
    w.asked = [];
    h = await start({ github: w.answer, keep, changeTools: () => list, updates: block('9.1.0') + block('9.0.0') });
    assert.equal(Buffer.from(h.key).toString('hex'), key, 'the same key');
    assert.deepEqual([...(await h.ask('get tools.txt')).text.matchAll(/^file = (.*)$/gm)].map((m) => m[1]), list.tools.map(toolFile));
    assert.equal(version(await h.ask('get update.txt')), '9.0.0');
    assert.equal(sha1((await get(h, '/tools/SafeNANDManager-9.9.nds')).data), changed.sha1);
    assert.equal((await get(h, '/tools/SafeNANDManager-1.1.1.nds')).status, 404);
    assert.deepEqual(w.asked, [`https://github.com/${changed.repo}/releases/download/v9.9/${changed.asset}`], 'only what is new');
    // once a day it forgets what is on no list any more
    const store = await h.store();
    const kept = async () => (await store.all('SELECT count(DISTINCT sha1) AS n FROM kept'))[0].n;
    assert.equal(await kept(), list.tools.length + FILES.length + 1);
    await store.cleanUp(Date.now());
    assert.equal(await kept(), list.tools.length + FILES.length);
    assert.equal(version(await h.ask('get update.txt')), '9.0.0');
  } finally {
    await h.stop();
    await rm(keep, { recursive: true, force: true });
  }
});

test('when the store starts anew in the middle of a question, it is asked again', async () => {
  const lost = (more) => Object.assign(new Error('Durable Object reset because its code was updated.'), more);
  const run = async (errors) => {
    let connections = 0;
    const asked = [];
    const answer = await ask(() => ++connections, async (store) => {
      asked.push(store);
      const e = errors[asked.length - 1];
      if (e) throw e;
      return 'answer';
    }, [0, 1, 1]).catch((e) => e.message);
    return [answer, asked];
  };
  const other = new TypeError('The RPC receiver does not implement the method "download".'); // the store is of another version
  assert.deepEqual(await run([]), ['answer', [1]]);
  assert.deepEqual(await run([lost({ retryable: true })]), ['answer', [1, 2]], 'over a new connection');
  assert.deepEqual(await run([other, other, lost({ retryable: true })]), ['answer', [1, 2, 3, 4]]);
  assert.deepEqual(await run(Array(9).fill(other)), [other.message, [1, 2, 3, 4]], 'not for ever');
  assert.equal((await run([lost({ retryable: true, overloaded: true })]))[1].length, 1, 'that would make it worse');
  // as it is: within a few seconds
  const from = performance.now();
  await assert.rejects(ask(() => 1, async () => { throw other; }), other);
  const took = performance.now() - from;
  assert.ok(took > 2900 && took < 4500, `${took} ms`);
});
