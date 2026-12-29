// The tools of the admin page: messages to one console, the page of a console,
// the inbox, the search, Insights, the backup, and the server's check of itself.
// And the page for visitors that says whether the server works.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { after, before, test } from 'node:test';
import { DAY } from '../src/shared/limits.js';
import { PASSWORD, browser, deviceId, feedback, report, start, token, wrongTags } from './harness.mjs';

let s;
let b;
let ips = 0;
before(async () => {
  s = await start();
  b = browser(s);
  await b.login();
});
after(() => s?.stop());

const newIp = () => `198.51.103.${++ips}`;
const code = (serial) => createHash('sha512').update('DSMedic serial v1' + serial).digest('hex').slice(0, 32);
const send = async (doc) => (await s.ask('upload', doc, { ip: newIp() })).json.id;
// The message that a console gets when it says hello, as DS Medic reads it.
async function hello(tok, { serial, version = '1.5.0.1' } = {}) {
  const r = await s.ask('hello', `version = ${version}\nedition = twl\ntoken = ${tok.toString('hex')}\n${serial ? `serial = ${code(serial)}\n` : ''}`, { ip: newIp() });
  assert.equal(r.status, 200, r.text);
  const [, block] = r.text.split('\n[message]\n');
  return block ? { id: Number(/^id = (\d+)$/m.exec(block)[1]), title: /^title = (.*)$/m.exec(block)[1], text: /^text = (.*)$/m.exec(block)[1] } : null;
}
async function page(path) {
  const r = await b.get(path);
  assert.equal(r.status, 200, path);
  assert.deepEqual(wrongTags(r.text), [], path);
  return r.text;
}

test('a message to one console is shown there, and nowhere else', async () => {
  const [mine, other] = [token(), token()];
  const [id, theirs] = [await deviceId(mine), await deviceId(other)];
  await send(report(id, { serial: 'TW1111111111' }));
  assert.match(await b.done(b.act({ act: 'letter', to: id, title: 'Your report', text: 'Thanks! Try another card.' })), /gets it the next time/);
  assert.match(await page('/admin/consoles/' + id), /<b>Your report<\/b> <span class="quiet">waits since/);
  assert.equal(await hello(other), null);
  assert.equal(await hello(other, { serial: 'TW1111111111' }), null, 'a serial number is no secret, so naming it is not enough');
  const got = await hello(mine);
  assert.deepEqual([got.title, got.text], ['Your report', 'Thanks! Try another card.']);
  assert.match(await page('/admin/consoles/' + id), /sent to the console <time/);
  assert.deepEqual(await hello(mine), got, 'the same one again, in case the answer got lost: it is shown once');
  // news and letters share their numbers: what was not sent yet comes first, the oldest one first
  await b.act({ act: 'letter', to: id, title: 'Second', text: 'x' });
  await b.act({ act: 'news-save', title: 'News', text: 'For all', app: 'everyone' });
  await b.act({ act: 'letter', to: id, title: 'Third', text: 'x' });
  const titles = [];
  let last = got.id;
  for (let i = 0; i < 4; i++) {
    const m = await hello(mine);
    if (m.id > last) titles.push(m.title); // as DS Medic decides whether to show it
    last = Math.max(last, m.id);
  }
  assert.deepEqual(titles, ['Second', 'Third']);
  assert.equal((await hello(other)).title, 'News');
  // what a DS cannot show is refused
  for (const [title, text, why] of [['', 'x', /needs a title/], ['x'.repeat(29), 'x', /28 characters/], ['x', 'word '.repeat(120), /11 lines of 40/], ['日本語', 'テスト', /plain letters/]])
    assert.match(await b.done(b.act({ act: 'letter', to: id, title, text })), why);
  assert.match(await b.done(b.act({ act: 'letter', to: 'TW9999999999', title: 'x', text: 'x' })), /not on the list/);
  // "Delete my data" takes the letters along
  const store = await s.store();
  const count = async (who) => (await store.all('SELECT count(*) AS n FROM letters WHERE who = ?', who))[0].n;
  await b.act({ act: 'letter', to: theirs, title: 'Stays', text: 'x' });
  assert.equal(await count(id), 3);
  assert.deepEqual((await s.ask('forget', mine.toString('hex'), { ip: newIp() })).json, { ok: true, deleted: 1 });
  assert.deepEqual([await count(id), await count(theirs)], [0, 1]);
  const [{ id: letter }] = await store.all('SELECT id FROM letters');
  assert.equal(await b.done(b.act({ act: 'letter-delete', id: letter })), 'Deleted.');
  assert.equal(await count(theirs), 0);
  for (const { id: n } of await store.all('SELECT id FROM news')) await b.act({ act: 'news-delete', id: n });
});

test('a tester gets messages by the list, also with the serial number', async () => {
  const [mine, stranger] = [token(), token()];
  await b.act({ act: 'tester-add', who: 'TW2222222222', name: 'Alex' });
  assert.equal(await hello(mine, { serial: 'TW2222222222' }), null);
  assert.match(await b.done(b.act({ act: 'letter', to: 'TW2222222222', title: 'Hi Alex', text: 'A new test version is out.' })), /gets it the next time/);
  assert.match(await page('/admin/testers/TW2222222222'), /<b>Hi Alex<\/b>/);
  assert.equal(await hello(stranger, { serial: 'TW2222222222' }), null, 'another console with the same number waits, and does not get it');
  assert.equal((await hello(mine)).title, 'Hi Alex', 'also in DS mode, where the serial number cannot be read');
  await b.act({ act: 'tester-remove', who: 'TW2222222222' });
  assert.deepEqual(await (await s.store()).all('SELECT * FROM letters'), []);
});

test('the page of a console says what changed from report to report', async () => {
  const id = await deviceId(token());
  const lines = (...all) => ({ serial: 'TW3333333333', lines: all });
  await send(report(id, lines(['WARN', 'Free space is only 12 MB'])));
  await send(report(id, lines(['WARN', 'Free space is only 9 MB'])));
  const newest = await send(report(id, { ...lines(['FAIL', 'Sector 0x1F40 cannot be read']), app: { name: 'DS Medic', version: '2.0.0.1', edition: 'TWiLight' } }));
  const text = await page('/admin/consoles/' + id);
  assert.match(text, /What changed<\/h2>\n<article class="card"><p><a href="\/admin\/reports\/(DM-[^"]+)">/);
  assert.equal((text.match(/<article class="card"><p><a href="\/admin\/reports\//g) || []).length, 1, 'another number is no change');
  assert.ok(text.includes(newest) && text.includes('<span class="badge warn">New</span></td><td>SD card: Sector # cannot be read') && text.includes('<span class="badge pass">Gone</span></td><td>SD card: Free space is only # MB'));
  assert.match(text, /DS Medic<\/th><td>2\.0\.0\.1, 1\.4\.0</);
  assert.equal((await b.get('/admin/consoles/' + id.toLowerCase())).status, 200);
  assert.equal((await b.get('/admin/consoles/0000-0000-0000-0000')).status, 404);
  assert.equal((await b.get('/admin/consoles/nonsense')).status, 404);
  // another memory card in the same console has another ID
  const second = await deviceId(token());
  await send(report(second, lines(['PASS', 'Fine'])));
  assert.match(await page('/admin/consoles/' + second), new RegExp(`DS Medic ID</th><td><div><code>${second}</code></div><div><code>${id}</code></div><span class="quiet">More than one`));
});

test('the inbox: done, open again, and a note that only the admin page has', async () => {
  const id = (await s.ask('feedback', feedback('The colours are nice'), { ip: newIp() })).json.id;
  const has = async (path) => (await page(path)).includes(`/admin/feedback/${id}">${id}</a>`);
  assert.deepEqual([await has('/admin'), await has('/admin/feedback'), await has('/admin/feedback?box=done')], [true, true, false]);
  assert.match(await page('/admin'), /<span class="open">1<\/span>/);
  assert.equal(await b.done(b.act({ act: 'feedback-note', id, note: 'Answered on GitHub' })), 'Saved.');
  assert.match(await page('/admin/feedback/' + id), /<b>Your note:<\/b> <span class="said">Answered on GitHub</);
  assert.match(await b.done(b.act({ act: 'feedback-done', id })), /is done/);
  assert.deepEqual([await has('/admin'), await has('/admin/feedback'), await has('/admin/feedback?box=done'), await has('/admin/feedback?q=answered')], [false, false, true, true]);
  assert.match(await b.done(b.act({ act: 'feedback-open', id })), /open again/);
  assert.equal(await has('/admin/feedback'), true);
  assert.match(await b.done(b.act({ act: 'feedback-done', id: 'DM-2222-2222' })), /There is no message/);
  assert.equal((await b.get('/admin/feedback/DM-2222-2222')).status, 404);
  const copy = (await b.act({ act: 'export', what: 'feedback', as: 'json' })).text;
  assert.ok(copy.includes('"note":"Answered on GitHub"'));
  await b.act({ act: 'delete-feedback', id });
});

test('one search finds consoles, names and words', async () => {
  const id = await deviceId(token());
  const r = await send(report(id, { serial: 'TW4444444444', model: 'Nintendo DSi XL' }));
  await b.act({ act: 'tester-add', who: 'TW4444444444', name: 'Robin' });
  await b.act({ act: 'block', who: 'TW5555555555', why: 'Only sends junk' });
  const find = async (q) => {
    const text = await page('/admin/search?q=' + encodeURIComponent(q));
    return [`/admin/testers/TW4444444444"`, `<code>TW5555555555</code>`, `<a class="name" href="/admin/consoles/TW4444444444"`].map((x) => text.includes(x));
  };
  assert.deepEqual(await find('tw4444444444'), [true, false, true]);
  assert.deepEqual(await find(id), [true, false, true], 'its reports say which serial number it has');
  assert.deepEqual(await find(r), [true, false, true], 'the ID of a report means its console');
  assert.deepEqual(await find('robin'), [true, false, false]);
  assert.deepEqual(await find('junk'), [false, true, false]);
  assert.deepEqual(await find('no such thing'), [false, false, false]);
  assert.match(await page('/admin/search'), /Type a serial number/);
  await b.act({ act: 'tester-remove', who: 'TW4444444444' });
  await b.act({ act: 'unblock', who: 'TW5555555555' });
});

test('Insights: how often a check finds something, by version, and numbers for each day', async () => {
  const store = await s.store();
  await b.act({ act: 'delete-all', sure: 'DELETE' });
  const checks = (status) => [
    { id: 'drift', title: 'x', status, warn: status === 'WARN' ? 1 : 0, fail: 0, summary: 'x', lines: [[status, `The clock is at 0x02FF4A10, off by ${++ips} s`]] },
    { id: 'chips', title: 'x', status: 'SKIP', warn: 0, fail: 0, summary: 'x', lines: [['SKIP', 'Not on this console']] },
  ];
  const app = (version) => ({ name: 'DS Medic', version, edition: 'TWiLight' });
  for (const [version, status] of [['1.5.0.1', 'PASS'], ['1.5.0.1', 'WARN'], ['1.5.0.1', 'PASS'], ['1.5.0.1', 'PASS'], ['2.0.0.1', 'WARN'], ['2.0.0.1', 'WARN']])
    await send(report(await deviceId(token()), { serial: null, app: app(version), results: checks(status) }));
  const text = await page('/admin/insights');
  assert.match(text, /<th>Check<\/th><th>2\.0\.0\.1<\/th><th>1\.5\.0\.1<\/th>/, 'the newest version first');
  assert.match(text, /<b>Clock accuracy<\/b><\/div><\/td><td data-th="2\.0\.0\.1"><div><a href="\/admin\/reports\?check=drift&amp;version=2\.0\.0\.1">2 of 2<\/a>[^]*?<td data-th="1\.5\.0\.1"><div><a href="[^"]+">1 of 4<\/a>/);
  assert.ok(!text.includes('<b>Chips</b>'), 'a check that was left out does not count');
  assert.match(text, /<div>3<\/div><\/td><td data-th="Check"><div><span class="badge warn">WARN<\/span> Clock accuracy<\/div><\/td><td data-th="Problem"><div><a [^>]+>The clock is at #, off by # s/,
    'the same problem with other numbers is one');
  const link = /href="(\/admin\/reports\?check=drift&amp;version=2\.0\.0\.1)"/.exec(text)[1].replace('&amp;', '&');
  const list = await page(link);
  assert.match(list, /With a problem in Clock accuracy\. From DS Medic 2\.0\.0\.1\./);
  assert.equal((list.match(/form="pick" name="who" value="/g) || []).length, 2, 'the two consoles');
  // the charts
  await store.all("INSERT INTO counts VALUES (?, 'downloads.console', 37)", new Date(Date.now() - 3 * DAY).toISOString().slice(0, 10));
  const charts = await page('/admin/insights');
  assert.match(charts, /<h3>Updates on a DS<\/h3><p class="quiet"><b>37<\/b> updates that a console installed/);
  assert.match(charts, /<title>\d\d-\d\d: 37<\/title>/);
  assert.equal((charts.match(/<section class="card chart">/g) || []).length, 6);
  assert.match(await page('/admin/insights?by=weeks'), /<title>week to \d\d-\d\d: 37<\/title>/);
  assert.ok(!/style="|<script/.test(charts));
});

test('everything that was made on the admin page can be put back on another server', async () => {
  const id = await deviceId(token());
  const report1 = await send(report(id, { serial: 'TW6666666666' }));
  await b.act({ act: 'tester-add', who: report1, name: 'Kim' });
  await b.act([['token', await b.token()], ['act', 'tester-save'], ['who', 'TW6666666666'], ['name', 'Kim'], ['all', '0'], ['gets', 'history'], ['gets', 'space']]);
  await b.act({ act: 'block', who: 'TW7777777777', why: 'Junk' });
  await b.act({ act: 'tip-save', section: 'chips', words: 'timer', title: 'Try again', text: 'Turn it off and on.' });
  await b.act({ act: 'news-save', title: 'Hello', text: 'A message', app: 'everyone', site: '1' });
  await b.act({ act: 'feature', id: 'files', to: 'all' });
  await b.act({ act: 'switch', name: 'site_feedback', to: '0' });
  const file = await b.act({ act: 'backup' });
  assert.match(file.headers.get('Content-Disposition'), /dsmedic-backup-[\d-]+\.json/);
  const backup = JSON.parse(file.text);
  const seed = (await (await s.store()).all("SELECT v FROM meta WHERE k = 'seed'"))[0].v;
  assert.ok(!file.text.includes(seed) && !file.text.includes(report1), 'no key and no reports');
  const lost = await start();
  try {
    const c = browser(lost);
    await c.login();
    const put = (bytes, password = PASSWORD) => c.done(c.upload('backup', { 'backup.json': bytes }, { password }));
    assert.match(await put(file.text, 'wrong password'), /not the password/);
    assert.match(await put('{"a":1}'), /not a backup/);
    assert.match(await put('no JSON'), /not a backup/);
    assert.equal(await put(file.text), 'The backup is back: 1 tester, 1 blocked console, 1 tip and 1 message were missing here.');
    const again = JSON.parse((await c.act({ act: 'backup' })).text);
    for (const x of [backup, again]) {
      delete x.made;
      for (const n of x.news) delete n.id;
      delete x.lastMessage;
    }
    assert.deepEqual(again, backup);
    assert.equal(await put(file.text), 'The backup is back: 0 testers, 0 blocked consoles, 0 tips and 0 messages were missing here.');
    // the numbers of messages go on above the ones that consoles know
    const [{ v: before }] = await (await s.store()).all("SELECT v FROM meta WHERE k = 'news.last'");
    const [{ id: now }] = await (await lost.store()).all('SELECT id FROM news');
    assert.ok(now > Number(before), `${now} > ${before}`);
    // a file that somebody changed
    const odd = { ...JSON.parse(file.text), testers: [{ who: '<b>', name: 5 }, null, 7], blocked: 'x', tips: [{ section: 'nothing', title: 'x', text: 'x' }], news: [{ title: 'x' }], settings: { 'on.reports': 'maybe', seed: 'x', 'feature.files': 'constructor' } };
    assert.equal(await put(JSON.stringify(odd)), 'The backup is back: 0 testers, 0 blocked consoles, 0 tips and 0 messages were missing here.');
    assert.equal((await (await lost.store()).all("SELECT v FROM meta WHERE k = 'feature.files'"))[0].v, 'all');
  } finally {
    await lost.stop();
  }
  for (const [act, who] of [['tester-remove', 'TW6666666666'], ['unblock', 'TW7777777777']]) await b.act({ act, who });
  await b.act({ act: 'switch', name: 'site_feedback', to: '1' });
});

test('the server checks itself', async () => {
  const how = async () => Object.fromEntries([...(await page('/admin/settings/check')).replaceAll('&#39;', "'")
    .matchAll(/<b>([^<]+)<\/b><\/div><\/td><td data-th="How it is"><div><span class="badge (\w+)">/g)].map((m) => [m[1], m[2]]));
  const good = await how();
  assert.deepEqual(Object.keys(good), ['Database', 'Storage', "The server's key", 'Messages from consoles', 'Signatures', 'Files', 'Lists for consoles', 'Daily clean-up', 'GitHub']);
  for (const k of ['Database', 'Storage', "The server's key", 'Messages from consoles', 'Signatures', 'Lists for consoles', 'Daily clean-up']) assert.equal(good[k], 'pass', k);
  assert.equal(good.GitHub, 'warn', 'it does not answer in this test');
  await (await s.store()).setMeta('steps', 1);
  assert.equal((await how()).Database, 'fail');
  await (await s.store()).setMeta('steps', 2);
});

test('visitors can see whether the server works', async () => {
  const get = async () => {
    const r = await s.get('/status');
    const text = await r.text();
    assert.deepEqual([r.status, wrongTags(text), r.headers.get('Cache-Control')], [200, [], 'no-store']);
    return text;
  };
  assert.match(await get(), /Yes, it is online/);
  assert.match(await get(), /Diagnostics reports<\/th><td><span class="badge pass">Works</);
  await b.act({ act: 'switch', name: 'reports', to: '0' });
  assert.match(await get(), /Diagnostics reports<\/th><td><span class="badge warn">Paused</);
  await b.act({ act: 'switch', name: 'reports', to: '1' });
});

test('the form of the website takes a version the way people type it', async () => {
  const typed = async (version) => {
    const once = createHash('sha256').update(version).digest('hex').slice(0, 32);
    const r = await s.get('/feedback', { method: 'POST', headers: { 'CF-Connecting-IP': newIp(), 'Content-Type': 'application/x-www-form-urlencoded', Origin: 'https://ds.example' },
      body: new URLSearchParams({ kind: 'idea', text: 'Version ' + version, console: '', version, once, website: '' }).toString() });
    assert.equal(r.status, 303, version);
    return (await (await s.store()).all('SELECT version FROM feedback ORDER BY n DESC LIMIT 1'))[0].version;
  };
  const all = { 'v1.5.0': '1.5.0', '2.0.0-beta.1': '2.0.0.1', 'v2.0.0 beta 3': '2.0.0.3', '2.0 Beta 2': '2.0.0.2', '2.0.0.1': '2.0.0.1', 'the newest': '' };
  for (const [given, kept] of Object.entries(all)) assert.equal(await typed(given), kept, given);
});
