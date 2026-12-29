// The feedback form of the website: into the same list as the feedback from
// consoles, without a script, and without keeping who sent it.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { after, before, test } from 'node:test';
import { browser, deviceId, feedback, report, start, token, wrongTags } from './harness.mjs';

let s;
let admin;
let ips = 0;
before(async () => {
  s = await start();
  admin = browser(s);
  await admin.login();
});
after(() => s?.stop());

const newest = async () => (await (await s.store()).all('SELECT * FROM feedback ORDER BY n DESC LIMIT 1'))[0];
const count = async () => (await (await s.store()).all('SELECT count(*) AS n FROM feedback'))[0].n;
const once = (page) => /name="once" value="([0-9a-f]{32})"/.exec(page)?.[1];

// A visitor who opens the page, fills in the form and sends it.
async function send(fields, headers, visitor = browser(s, `198.51.106.${++ips}`)) {
  const page = (await visitor.get('/feedback')).text;
  return visitor.post('/feedback', { once: once(page), kind: 'idea', text: 'Hello', console: '', version: '', website: '', ...fields }, headers);
}
const problem = (r) => /<p class="note bad" role="alert">([^<]*)<\/p>/.exec(r.text)?.[1];

test('the form: no script, right tags, and nothing in a cache', async () => {
  const r = await browser(s).get('/feedback');
  assert.deepEqual([r.status, r.headers.get('Cache-Control'), wrongTags(r.text)], [200, 'no-store', []]);
  assert.ok(!/<script|style=/.test(r.text));
  assert.match(r.headers.get('Content-Security-Policy'), /default-src 'none'.*form-action 'self'/);
  assert.ok(!/ checked/.test(r.text));
  assert.match((await browser(s).get('/feedback?about=idea')).text, /value="idea" required checked>/);
  assert.notEqual(once(r.text), once((await browser(s).get('/feedback')).text));
  const front = (await browser(s).get('/')).text;
  assert.ok(front.includes('href="/feedback"'), 'the home page leads there');
});

test('a message lands in the list with the feedback from consoles', async () => {
  await s.ask('feedback', feedback('From a console'), { ip: '198.51.100.31' });
  const r = await send({ kind: 'problem', text: 'The clock says:\r\n\r\n\r\n\r\n1.\tJanuary 2000  \r\nWhy? 日本語, é, 👍🏽', console: 'Nintendo DSi XL', version: 'v1.3.2' });
  assert.equal(r.status, 303, problem(r));
  const f = await newest();
  assert.deepEqual([f.kind, f.text, f.model, f.version, f.rating], ['problem', 'The clock says:\n\n1. January 2000\nWhy? 日本語, é, 👍🏽', 'Nintendo DSi XL', '1.3.2', null]);
  assert.equal(r.where, `/feedback?sent=${f.id}`);
  const thanks = await browser(s).get(r.where);
  assert.ok(thanks.text.includes(f.id) && thanks.text.includes('Thank you'));
  assert.deepEqual(wrongTags(thanks.text), []);
  // on the admin page: both, and the one from the website says so
  const page = (await admin.get('/admin/feedback')).text;
  assert.ok(page.includes('From a console') && page.includes(`${f.id}</a>, from the website</span>`) && page.includes('Nintendo DSi XL, DS Medic 1.3.2'));
  assert.deepEqual(wrongTags(page), []);
  const only = (await admin.get('/admin/feedback?kind=website')).text;
  assert.ok(only.includes(f.id) && !only.includes('From a console'));
  assert.deepEqual(wrongTags(only), []);
  assert.ok((await admin.get('/admin')).text.includes(f.id), 'and on the overview');
  const csv = await admin.act({ act: 'export', what: 'feedback', as: 'csv' });
  assert.match(csv.text, /^\ufeff?Feedback,Received,From,Kind/);
  assert.ok(/,website,problem,,"The clock says:\n/.test(csv.text) && /,console,idea,5,From a console/.test(csv.text), csv.text);
});

test('what may be left out can be left out', async () => {
  assert.equal((await send({ text: 'Only this' })).status, 303);
  const f = await newest();
  assert.deepEqual([f.text, f.model, f.version], ['Only this', null, '']);
  assert.ok(!/DS Medic\s*<\/p>/.test((await admin.get('/admin/feedback?q=Only+this')).text));
  // what is no version is not kept, and does not stop the message
  assert.equal((await send({ text: 'Odd version', version: '<latest>', console: 'Game Boy \u00e9' })).status, 303);
  assert.deepEqual([(await newest()).version, (await newest()).model], ['', 'Game Boy']);
});

test('sent twice is there once', async () => {
  const visitor = browser(s, '198.51.107.1');
  const page = (await visitor.get('/feedback')).text;
  const fields = { once: once(page), kind: 'idea', text: 'Twice', console: '', version: '', website: '' };
  const [a, b] = [await visitor.post('/feedback', fields), await visitor.post('/feedback', fields)];
  assert.deepEqual([a.status, a.where], [303, b.where]);
  // the same words from somebody else are a message of their own
  assert.notEqual((await send({ text: 'Twice' })).where, a.where);
});

test('when something is missing, what was typed stays', async () => {
  const before = await count();
  for (const [fields, why] of [[{ text: ' \r\n ' }, /write a message/], [{ text: '\u202e\u200b' }, /write a message/], [{ kind: '' }, /what it is about/], [{ kind: 'rude' }, /what it is about/],
    [{ once: '' }, /once more/], [{ text: 'x'.repeat(2001) }, /too long: 2000/], [{ website: 'https://spam.example' }, /has to stay empty/]]) {
    const r = await send({ kind: 'praise', text: 'Typed "this" </textarea><b>', console: 'Nintendo DS', version: '1.2.0', ...fields });
    assert.equal(r.status, 400);
    assert.match(problem(r), why);
    assert.deepEqual(wrongTags(r.text), []);
    if (!fields.text) assert.ok(r.text.includes('Typed &quot;this&quot; &lt;/textarea&gt;&lt;b&gt;</textarea>'));
    if (!('kind' in fields)) assert.match(r.text, /value="praise" required checked>/);
    assert.ok(r.text.includes('<option selected>Nintendo DS</option>') && r.text.includes('value="1.2.0"'));
    assert.ok(once(r.text), 'and it can be sent again');
  }
  assert.equal((await send({ text: 'x'.repeat(50_000) })).status, 413);
  assert.equal(await count(), before);
});

test('private things are taken out, and the address of the sender is not kept', async () => {
  const ip = '203.0.113.177';
  const r = await send({ text: 'Write to me@example.com, router 192.168.1.7, 00:09:bf:12:34:56' }, {}, browser(s, ip));
  assert.equal(r.status, 303);
  assert.equal((await newest()).text, 'Write to (hidden), router (hidden), (hidden)');
  const store = await s.store();
  for (const { name } of await store.all("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE '\\_%' ESCAPE '\\'"))
    if (name !== 'kept') assert.ok(!JSON.stringify(await store.all(`SELECT * FROM "${name}"`)).includes(ip), name);
});

test('nothing in a message is more than text', async () => {
  const evil = '"><script>alert(1)</script><img src=x onerror=alert(1)> =cmd()';
  assert.equal((await send({ text: evil, console: evil, version: evil })).status, 303);
  for (const p of ['/admin', '/admin/feedback', '/admin/feedback?kind=website']) {
    const { text } = await admin.get(p);
    assert.ok(!/<script|<img src=x/.test(text), p);
    assert.deepEqual(wrongTags(text), [], p);
  }
  assert.ok(!/<script/.test((await browser(s).get('/feedback?sent=' + encodeURIComponent(evil))).text));
});

test('the ID of a report in a message leads to that report', async () => {
  const r = await s.ask('upload', report(await deviceId(token())), { ip: '198.51.100.32' });
  await send({ text: `I would like to test: ${r.json.id.toLowerCase()} (not DM-2222-2222)` });
  const { text } = await admin.get('/admin/feedback?kind=website');
  assert.ok(text.includes(`<a href="/admin/reports/${r.json.id}">${r.json.id.toLowerCase()}</a> (not DM-2222-2222)`));
});

test('another website cannot send it, and the old app gets its old answer', async () => {
  const before = await count();
  for (const headers of [{ Origin: 'https://evil.example', 'Sec-Fetch-Site': 'cross-site' }, { Origin: 'https://evil.example', 'Sec-Fetch-Site': '' }, { 'Sec-Fetch-Site': 'same-site' }])
    assert.equal((await send({}, headers)).status, 403);
  const old = await s.mf.dispatchFetch('http://ds.example/feedback', { method: 'POST', body: '{}', headers: { 'Content-Type': 'application/json' } });
  assert.equal(old.status, 426);
  const plain = await s.mf.dispatchFetch('http://ds.example/feedback', { redirect: 'manual' });
  assert.deepEqual([plain.status, plain.headers.get('Location')], [301, 'https://ds.example/feedback']);
  assert.equal((await s.get('/feedback', { method: 'DELETE' })).status, 404);
  assert.equal(await count(), before);
});

test('too many from one place, and a full day', async () => {
  const visitor = browser(s, '198.51.107.2');
  const all = [];
  for (let i = 0; i < 7; i++) all.push(await send({ text: `Message ${i}` }, {}, visitor));
  assert.deepEqual(all.map((r) => r.status), [303, 303, 303, 303, 303, 303, 429]);
  assert.match(problem(all[6]), /in an hour/);
  assert.ok(all[6].text.includes('>Message 6</textarea>'));
  const store = await s.store();
  const today = new Date().toISOString().slice(0, 10);
  const [{ n }] = await store.all("SELECT n FROM counts WHERE what = 'feedback.website' AND day = ?", today);
  await store.count('feedback.website', Date.now(), 200 - n);
  assert.deepEqual([(await send({})).status, problem(await send({}))], [503, 'The server has had enough for today. Try again tomorrow.']);
  assert.equal((await s.ask('feedback', feedback('A console still can'), { ip: '198.51.100.33' })).status, 200);
  await store.count('feedback.website', Date.now(), -200);
});

test('it can be turned off, and cleared', async () => {
  await admin.act({ act: 'switch', name: 'site_feedback', to: '0' });
  assert.match((await admin.get('/admin')).text, /Take feedback from the website\./);
  const visitor = browser(s, '198.51.107.3');
  const page = await visitor.get('/feedback');
  assert.ok(page.text.includes('turned off right now') && !page.text.includes('<textarea'));
  assert.deepEqual(wrongTags(page.text), []);
  assert.equal((await visitor.post('/feedback', { once: 'a'.repeat(32), kind: 'idea', text: 'x' })).status, 503);
  assert.equal((await s.ask('feedback', feedback('Consoles are not affected'), { ip: '198.51.100.34' })).status, 200);
  await admin.act({ act: 'switch', name: 'site_feedback', to: '1' });
  assert.ok((await visitor.get('/feedback')).text.includes('<form'));

  const all = async () => (await (await s.store()).all("SELECT count(*) AS n, count(CASE WHEN json_extract(body, '$.from') = 'website' THEN 1 END) AS site FROM feedback"))[0];
  const { n, site } = await all();
  assert.ok(site > 0 && n > site);
  assert.match(await admin.done(admin.act({ act: 'delete-site-feedback', sure: 'delete' })), /Nothing was deleted/);
  assert.match(await admin.done(admin.act({ act: 'delete-site-feedback', sure: 'DELETE' })), new RegExp(`^Deleted ${site} messages from the website`));
  assert.deepEqual(await all(), { n: n - site, site: 0 });
});
