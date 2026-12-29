// What older versions of DS Medic are told about the newest one, each in the way that it can show.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { after, before, beforeEach, test } from 'node:test';
import { DAY } from '../src/shared/limits.js';
import { FILES, RELEASES, browser, deviceId, feedback, give, madeUp, releases, report, sha1, start, token, updateBlock } from './harness.mjs';

const WORDS = 'Please get 1.3.2+ for updates to function as intended.';
const PAGE = 'https://github.com/snakeyfr/DSMedic/releases';
const bytes = (tag, name) => Buffer.alloc(5000, `${tag} ${name} `);
const block = (version, tag, branch) => updateBlock(version, 5000, (name) => sha1(bytes(tag, name)), { branch });

// 1.5.0 is out for everybody, and 2.0.0 as a beta, when it is on the releases page.
let s;
let b;
let store;
let out;
let ips = 0;
before(async () => {
  let tools; // their files are made up
  s = await start({
    changeTools: (doc) => {
      tools = madeUp(doc);
      return doc;
    },
    updates: block('2.0.0.1', 'v2.0.0-beta.1', 'beta') + block('1.5.0.1', 'v1.5.0'),
    github: (url, request) => {
      if (url === RELEASES) return releases(out.flatMap((tag) => FILES.map((name) => [tag, name, 5000])));
      const [, tag, name] = /\/releases\/download\/([^/]+)\/(DSMedic_\w+\.nds)$/.exec(url) || [];
      if (out.includes(tag)) return give(bytes(tag, name), request);
      return tools.has(url) ? give(tools.get(url), request) : new Response('no', { status: 404 });
    },
  });
  b = browser(s);
  await b.login();
  store = await s.store();
});
after(() => s?.stop());
beforeEach(() => onGitHub('v1.5.0'));

async function onGitHub(...tags) {
  if (String(out) === String(tags)) return;
  out = tags;
  await b.act({ act: 'look' });
  for (const branch of ['update', 'beta']) await ask('2.0.0.1', `get ${branch}.txt`);
}

const agent = (version) => `DSMedic/${version} (Nintendo DS)`;
const ask = (version, op, body) => s.ask(op, body, { agent: agent(version), ip: `198.51.${100 + (++ips >> 8)}.${ips & 255}` });
const field = (text, k) => [...text.matchAll(new RegExp(`^${k} = (.*)$`, 'gm'))].map((m) => m[1]);

// The message that a console gets with the answer to its hello, or null.
async function hello(version, { branch = 'main', tok = token() } = {}) {
  const r = await ask(version, 'hello', `version = ${version}\nedition = twl\nbranch = ${branch}\ntoken = ${tok.toString('hex')}\n`);
  assert.equal(r.status, 200, r.text);
  const [id] = field(r.text, 'id');
  return id ? { id: Number(id), title: field(r.text, 'title')[0], text: field(r.text, 'text').join('').replaceAll('\\n', '\n') } : null;
}
const today = () => Math.floor(Date.now() / DAY) * 86400;
const upload = async (version) => (await ask(version, 'upload', report(await deviceId(token())))).json.id;

test('1.3.0 and 1.3.1 get no update, but a sentence that says why', async () => {
  for (const version of ['1.3.0', '1.3.1']) {
    const r = await ask(version, 'get update.txt');
    assert.deepEqual([r.status, r.json.error], [403, WORDS], version);
    const file = await s.get('/update/1.5.0.1/DSMedic_TWL.nds', { headers: { 'User-Agent': agent(version) } });
    assert.deepEqual([file.status, (await file.text()).trim()], [403, WORDS], 'nor the file');
  }
  for (const version of ['1.3.2', '1.4.0.2', '1.5.0.1', '2.0.0.1']) {
    const r = await ask(version, 'get update.txt');
    assert.match(r.text, /^\[update\]\nversion = 1\.5\.0\.1\n/m, version);
    const file = await s.get('/update/1.5.0.1/DSMedic_TWL.nds', { headers: { 'User-Agent': agent(version) } });
    assert.equal((await file.arrayBuffer()).byteLength, 5000);
  }
  assert.equal((await s.ask('get update.txt')).status, 200, 'and so does somebody who does not say a version');
});

test('up to 1.5.0, Install Tools begins with the update, as a link', async () => {
  for (const [version, says] of [['1.3.0', WORDS], ['1.3.1', WORDS], ['1.3.2', 'Get it under Updates'], ['1.4.1.1', 'Get it under Updates']]) {
    const { text } = await ask(version, 'get tools.txt');
    const [head, first] = text.split(/^(?=\[)/m);
    assert.match(head, /^\[tools\]\nupdated = [\d-]+\n\n$/);
    assert.ok(first.startsWith(`[link]\nid = update\nname = DS Medic 1.5.0 is out\nurl = ${PAGE}\n`), first);
    assert.ok(first.includes(`about = Update available. You have ${version.split('.').slice(0, 3).join('.')}. ${says}`), first);
    assert.ok(text.split('\n').every((x) => x.length < 200 && /^[\x20-\x7e]*$/.test(x)), 'in lines that a DS can read');
  }
  const [now, before] = [await ask('1.5.0.1', 'get tools.txt'), await s.ask('get tools.txt')];
  assert.equal(now.text, before.text, 'the newest one gets the list as it is');
  assert.ok(!now.text.includes('id = update'));
});

test('the ID of a report or of feedback says it to those that have no messages', async () => {
  const note = /^DM-[2-9A-Z]{4}-[2-9A-Z]{4}_UPDATE-1-5-0$/;
  const plain = /^DM-[2-9A-Z]{4}-[2-9A-Z]{4}$/;
  for (const [version, reports] of [['1.3.0', note], ['1.3.2', note], ['1.4.0.2', plain], ['1.4.1.1', plain], ['1.5.0.1', plain], ['2.0.0.1', plain]])
    assert.match(await upload(version), reports, version);
  for (const [version, words] of [['1.3.1', note], ['1.4.1.1', note], ['1.5.0.1', plain], ['2.0.0.1', plain]]) {
    const { id } = (await ask(version, 'feedback', feedback('Nice'))).json;
    assert.match(id, words, version);
    assert.ok(id.length <= 27, 'it fits in one line');
    // it is still found by what the screen showed
    const found = (await b.get('/admin/feedback?q=' + id)).text;
    assert.ok(found.includes(`/admin/feedback/${id.slice(0, 12)}"`), id);
  }
  const id = await upload('1.3.2');
  assert.equal((await b.get('/admin/reports?q=' + id)).where, '/admin/reports/' + id.slice(0, 12));
  assert.match(await b.done(b.act({ act: 'tester-add', who: id.toLowerCase() })), /is a tester now/);
});

test('from 1.4.0 on, a message says it once a day', async () => {
  for (const [version, name] of [['1.4.0', '1.4.0'], ['1.4.0.2', '1.4.0'], ['1.4.1.1', '1.4.1']])
    assert.deepEqual(await hello(version), { id: today(), title: 'Update available', text: `DS Medic 1.5.0 is out. You have ${name}.\nGet it under More > Updates.` });
  for (const version of ['1.5.0.1', '1.5.0.2', '2.0.0.1', '1.0.0.1.9']) assert.equal(await hello(version).catch(() => null), null, version);
});

test('on the Beta branch it is about the beta, when one is out', async () => {
  assert.equal(await hello('1.5.0.1', { branch: 'beta' }), null);
  assert.match((await hello('1.4.1.1', { branch: 'beta' })).text, /^DS Medic 1\.5\.0 is out/);
  await onGitHub('v1.5.0', 'v2.0.0-beta.1');
  assert.equal((await hello('1.5.0.1', { branch: 'beta' })).text, 'DS Medic 2.0.0 beta 1 is out. You have 1.5.0.\nGet it under More > Updates.');
  assert.equal(await hello('1.5.0.1'), null, 'Main stays on 1.5.0');
  assert.equal(await hello('1.5.0.1', { branch: 'tester' }), null, 'and so does one that only says it is a tester');
  assert.equal(await hello('2.0.0.1', { branch: 'beta' }), null);
  assert.match(await upload('1.3.2'), /_UPDATE-1-5-0$/);
});

test('news stand below it for a week, and nothing gets lost', async () => {
  const news = (title, text) => b.done(b.act({ act: 'news-save', title, text, app: 'everyone' }));
  const age = async (days) => store.all('UPDATE news SET at = ?, id = id - ?', Date.now() - days * DAY, days * 86400);
  await news('A new page', 'Have a look at the website.');
  const both = await hello('1.4.1.1');
  assert.equal(both.text, 'DS Medic 1.5.0 is out. You have 1.4.1.\nGet it under More > Updates.\n\nA new page\nHave a look at the website.');
  assert.ok(both.id > today() && both.id < 2 ** 32, 'also for one that saw the words about the update today');
  assert.deepEqual([(await hello('1.5.0.1')).title, (await hello('1.5.0.1')).id], ['A new page', both.id], 'the newest version only gets the news');
  await age(3);
  assert.deepEqual([(await hello('1.4.1.1')).text === both.text, (await hello('1.4.1.1')).id], [true, today()]);
  await age(8);
  assert.doesNotMatch((await hello('1.4.1.1')).text, /new page/);
  await store.all('DELETE FROM news');
  // no room for both: first the news, and the next day the update
  await news('A long one', 'word '.repeat(80));
  assert.equal((await hello('1.4.1.1')).title, 'A long one');
  await age(2);
  assert.equal((await hello('1.4.1.1')).title, 'Update available');
  await store.all('DELETE FROM news');
});

test('a letter comes first, and again on the same day', async () => {
  const tok = token();
  const [who, version] = [await deviceId(tok), '1.4.1.1'];
  await ask(version, 'upload', report(who));
  const write = (title) => b.done(b.act({ act: 'letter', to: who, title, text: 'Hello.' }));
  await write('One');
  await write('Two');
  const titles = [];
  for (let i = 0; i < 3; i++) titles.push((await hello(version, { tok })).title);
  assert.deepEqual(titles, ['One', 'Two', 'Two'], 'the last one again, in case the answer got lost');
  await store.all('UPDATE letters SET sent = sent - ?', DAY + 1000);
  assert.equal((await hello(version, { tok })).title, 'Update available');
  await write('Three');
  const three = await hello(version, { tok });
  assert.ok(three.title === 'Three' && three.id > today(), 'and one that is written after it has a higher number');
});

test('nothing is kept about who was told', async () => {
  const tables = (await store.all("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE '\\_%' ESCAPE '\\'")).map((t) => t.name);
  const all = async () => Object.fromEntries(await Promise.all(tables.filter((t) => t !== 'counts').map(async (t) => [t, await store.all(`SELECT * FROM ${t}`).catch(() => null)])));
  await hello('1.4.1.1');
  const before = await all();
  await hello('1.4.1.1');
  await ask('1.3.1', 'get update.txt');
  await ask('1.3.1', 'get tools.txt');
  assert.deepEqual(await all(), before);
});

test('while updates are turned off, nobody is told about one', async () => {
  await b.act({ act: 'switch', name: 'updates', to: '0' });
  assert.equal(await hello('1.4.1.1'), null);
  assert.ok(!(await ask('1.3.2', 'get tools.txt')).text.includes('id = update'));
  assert.match(await upload('1.3.2'), /^DM-\w{4}-\w{4}$/);
  assert.equal((await ask('1.3.1', 'get update.txt')).json.error, WORDS);
  await b.act({ act: 'switch', name: 'updates', to: '1' });
});
