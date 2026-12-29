// The private pages: who gets in, and what a hostile report can do (nothing).
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { after, before, test } from 'node:test';
import { DAY } from '../src/shared/limits.js';
import { passwordProblem } from '../src/shared/check.js';
import { PASSWORD, browser, deviceId, feedback, give, madeUp, report, start, token } from './harness.mjs';

const EVIL = `<script>alert(1)</script><img src=x onerror=alert(2)>"'&`;
let s;

before(async () => {
  let files;
  s = await start({
    changeTools: (doc) => ((files = madeUp(doc)), doc),
    github: (url, request) => (files.has(url) ? give(files.get(url), request) : new Response('no', { status: 404 })),
  });
});
after(() => s?.stop());

test('nobody gets in without the password', async () => {
  const b = browser(s, '203.0.113.1');
  for (const p of ['/admin', '/admin/reports', '/admin/feedback', '/admin/testers', '/admin/blocked', '/admin/updates', '/admin/updates/1.3.2', '/admin/website', '/admin/website/files',
    '/admin/website/tips', '/admin/data', '/admin/settings', '/admin/reports/DM-2222-2222', '/admin/anything']) {
    const r = await b.get(p);
    assert.deepEqual([r.status, r.where], [303, '/admin/login'], p);
  }
  assert.equal((await b.post('/admin/do', { act: 'delete-all', sure: 'DELETE' })).status, 403);
  assert.equal((await b.post('/admin/do', { act: 'key', password: PASSWORD })).status, 403);
  assert.equal((await b.post('/admin/upload', { what: 'version', password: PASSWORD })).status, 403);
  const wrong = await b.login('correct horse battery staple');
  assert.equal(wrong.status, 403);
  assert.equal(b.cookie, '');
  for (const c of ['__Host-dsmedic=1', `__Host-dsmedic=${Date.now()}.${'0'.repeat(32)}.${'0'.repeat(64)}`]) {
    b.cookie = c;
    assert.equal((await b.get('/admin')).status, 303, c);
  }
});

test('guessing the password stops after a few tries', async () => {
  const b = browser(s, '203.0.113.2');
  const got = [];
  for (let i = 0; i < 10; i++) got.push((await b.login('guess number ' + i)).status);
  assert.deepEqual(got.slice(0, 2), [403, 403]);
  assert.deepEqual(got.slice(-2), [429, 429]);
  assert.equal((await b.login()).status, 429, 'not even the right one, for a while');
  const other = browser(s, '203.0.113.3');
  assert.equal((await other.login()).status, 303, 'but from elsewhere');
  assert.match((await other.get('/admin')).text, /Somebody tried a wrong password for this page<\/div><\/td><td data-th="Times"><div>\d+</);
  for (let i = 0; i < 12; i++) assert.equal((await browser(s, '203.0.113.4').login()).status, 303, 'the right one never runs out');
});

test('a report shows the battery, also when a charging DSi cannot say how full it is', async () => {
  const b = browser(s, '203.0.113.9');
  await b.login();
  for (const [said, charging, shown] of [['3 of 4 bars', false, '3 of 4 bars'], ['OK', true, 'OK, charging'],
    ['not known while charging', true, 'not known while charging'], [undefined, false, null],
    [75, false, '75%'], [50, true, '50%, charging'], [null, true, 'charging'], [null, false, null]]) { // these four: 1.3.2 and older
    const doc = report(await deviceId(token()), { lines: [['PASS', 'Fine']] });
    delete doc.device.battery;
    Object.assign(doc.device, { [typeof said === 'string' ? 'battery' : 'battery_pct']: said, charging });
    const { id } = (await s.ask('upload', doc, { ip: '203.0.113.9' })).json;
    const { text } = await b.get('/admin/reports/' + id);
    const line = text.match(/<dt>Battery<\/dt><dd>([^<]*)<|Battery<[^>]*>(?:<[^>]*>)*([^<]*)</);
    assert.equal(line && (line[1] ?? line[2]), shown, `${said} ${charging}`);
  }
});

test('the cookie is kept from scripts, other sites and plain http', async () => {
  const b = browser(s);
  const r = await b.login();
  assert.deepEqual([r.status, r.where], [303, '/admin']);
  assert.match(r.set, /^__Host-dsmedic=/);
  for (const flag of ['Secure', 'HttpOnly', 'SameSite=Strict', 'Path=/;', 'Max-Age=43200']) assert.ok(r.set.includes(flag), flag);
  const page = await b.get('/admin');
  assert.equal(page.status, 200);
  assert.equal(page.headers.get('Cache-Control'), 'no-store');
  assert.match(page.headers.get('Content-Security-Policy'), /default-src 'none'.*frame-ancestors 'none'/);
  assert.match(page.headers.get('X-Robots-Tag'), /noindex/);
  assert.equal(page.headers.get('Referrer-Policy'), 'same-origin', 'or browsers send Origin: null with the forms');
});

test('another site cannot act for you', async () => {
  const b = browser(s);
  await b.login();
  const t = await b.token();
  const fields = { token: t, act: 'switch', name: 'reports', to: '0' };
  assert.equal((await b.post('/admin/do', fields, { Origin: 'https://evil.example' })).status, 403);
  assert.equal((await b.post('/admin/do', fields, { 'Sec-Fetch-Site': 'cross-site' })).status, 403);
  assert.equal((await b.post('/admin/do', { ...fields, token: '0'.repeat(64) })).status, 403);
  assert.equal((await b.post('/admin/do', { ...fields, token: '' })).status, 403);
  assert.equal((await b.get('/admin/do?act=delete-all&sure=DELETE&token=' + t)).status, 404, 'nor with a link');
  const other = browser(s);
  await other.login();
  assert.equal((await other.post('/admin/do', fields)).status, 403, "another session's token");
  assert.match((await b.get('/admin/settings')).text, /ON<\/span> Take diagnostics reports/);
});

test('a hostile report is shown as text, wherever it shows up', async () => {
  const doc = report(await deviceId(token()), {
    model: EVIL.slice(0, 40), errors: [EVIL], repairs: [['FAIL', EVIL]],
    results: [{ id: 'nand', title: EVIL, status: 'FAIL', warn: 0, fail: 1, summary: EVIL, lines: [['FAIL', EVIL]] }],
  });
  Object.assign(doc.device, { board: EVIL, flashcart: EVIL, firmware: EVIL, region: EVIL, storage: EVIL, unit: EVIL });
  const r = await s.ask('upload', doc);
  assert.equal(r.status, 200, r.text);
  assert.equal((await s.ask('feedback', feedback(EVIL))).status, 200);
  const b = browser(s);
  await b.login();
  const list = await b.get('/admin/reports');
  const problem = /href="(\/admin\/reports\?problem=[^"]+)"/.exec((await b.get('/admin/insights')).text)[1]
    .replaceAll('&#39;', "'").replaceAll('&amp;', '&'); // as a browser reads it
  for (const p of ['/admin', '/admin/insights', '/admin/reports', `/admin/reports/${r.json.id}`, `/admin/consoles/${doc.device.id}`, '/admin/feedback', problem,
    `/admin/search?q=${encodeURIComponent(EVIL)}`, '/admin/search?q=script',
    `/admin/reports?q=${encodeURIComponent(EVIL)}`, `/admin/reports?problem=${encodeURIComponent('x ' + EVIL)}`,
    `/admin/reports/${encodeURIComponent(EVIL)}`, `/admin/feedback?kind=${encodeURIComponent(EVIL)}`,
    `/admin/feedback?q=${encodeURIComponent(EVIL)}`, `/admin/website/tips?section=${encodeURIComponent(EVIL)}&words=${encodeURIComponent(EVIL)}`]) {
    const { text } = await b.get(p);
    assert.ok(!/<script|<img src=x|onerror=alert\(2\)>/.test(text), p);
  }
  assert.ok(list.text.includes('&lt;script&gt;'));
  assert.ok((await b.get(problem)).text.includes(`"/admin/consoles/${doc.device.serial}"`), 'a common problem leads to the consoles that have it');
});

test('reports can be found and deleted', async () => {
  const id = await deviceId(token());
  const ip = '198.51.100.40';
  const a = (await s.ask('upload', report(id, { serial: 'TW7654321098', lines: [['FAIL', 'Card has 12 bad sectors']] }), { ip })).json.id;
  const c = (await s.ask('upload', report(id, { serial: 'TW7654321098', lines: [['FAIL', 'Card has 99 bad sectors']] }), { ip })).json.id;
  const lite = await deviceId(token());
  const other = (await s.ask('upload', report(lite, { serial: null, model: 'Nintendo DS Lite', lines: [['PASS', 'Fine']] }), { ip })).json.id;
  const b = browser(s);
  await b.login();
  // the list has one line for each console
  const found = async (q) => {
    const { text } = await b.get('/admin/reports?' + q);
    return ['TW7654321098', lite].map((x) => text.split(`<a class="name" href="/admin/consoles/${x}"`).length - 1);
  };
  for (const x of [a.toLowerCase(), a + '_UPDATE-9-9-9-IS-OUT']) assert.equal((await b.get('/admin/reports?q=' + x)).where, '/admin/reports/' + a, 'an ID leads to the report');
  assert.deepEqual(await found(''), [1, 1]);
  assert.deepEqual(await found('q=' + id), [1, 0]);
  assert.deepEqual(await found('q=tw7654321098'), [1, 0]);
  assert.deepEqual(await found('q=ds+lite'), [0, 1]);
  assert.deepEqual(await found('q=100%25'), [0, 0]);
  assert.deepEqual(await found('only=problems'), [1, 0]);
  assert.deepEqual(await found('problem=' + encodeURIComponent('storage Card has # bad sectors')), [1, 0]);
  assert.match((await b.get('/admin/insights')).text, /<div>1<\/div><\/td><td data-th="Check"><div><span class="badge fail">FAIL<\/span> SD card<\/div><\/td><td data-th="Problem"><div><a [^>]+>Card has # bad sectors/,
    'one console counts once');
  assert.deepEqual(await found('only=dsi'), [1, 0], 'a DS cannot say its serial number');
  assert.deepEqual(await found('only=ds'), [0, 1]);
  assert.match((await b.get('/admin/reports')).text, /TW7654321098">2 reports</, 'and says how many there are');
  // a click on the number: all of its reports
  const on = async (who) => {
    const { text } = await b.get('/admin/consoles/' + who);
    return [a, c, other].map((x) => text.includes(`<a class="name" href="/admin/reports/${x}"`));
  };
  assert.deepEqual([await on('TW7654321098'), await on('tw7654321098'), await on(id)], Array(3).fill([true, true, false]), 'by its number or its DS Medic ID');
  assert.deepEqual(await on(lite), [false, false, true]);
  const page = await b.get('/admin/reports/' + a);
  assert.match(page.text, /TW7654321098/);
  assert.match(page.text, /Card has 12 bad sectors/);
  await b.act({ act: 'delete-report', id: a });
  assert.deepEqual(await on(id), [false, true, false]);
  await b.act({ act: 'delete-consoles', who: 'TW7654321098' });
  assert.deepEqual(await found(''), [0, 1]);
  assert.equal((await b.get('/admin/reports/' + a)).status, 404);
  // several at once
  const more = [];
  for (let i = 0; i < 3; i++) more.push((await s.ask('upload', report(id, { serial: 'TW7654321098', lines: [['PASS', 'Fine ' + i]] }), { ip })).json.id);
  assert.equal(await b.done(b.act([['token', await b.token()], ['act', 'delete-chosen'], ['id', more[0]], ['id', more[2]]])), 'Deleted 2 reports.');
  const left = (await b.get('/admin/consoles/' + id)).text;
  assert.deepEqual(more.map((x) => left.includes(`<a class="name" href="/admin/reports/${x}"`)), [false, true, false]);
  assert.match(await b.done(b.act({ act: 'delete-chosen' })), /Tick the reports first/);
  assert.match(await b.done(b.act({ act: 'delete-consoles' })), /Tick the consoles first/);
  assert.equal(await b.done(b.act([['token', await b.token()], ['act', 'delete-consoles'], ['who', 'TW7654321098'], ['who', lite]])), 'Deleted 2 reports.');
  assert.deepEqual(await found(''), [0, 0]);
});

test('reports of one console stand together, from every card and also from DS mode', async () => {
  const [serial, first, second, ds] = ['TW7654321111', await deviceId(token()), await deviceId(token()), await deviceId(token())];
  const ip = '198.51.100.41';
  const send = async (id, number, lines, model) => (await s.ask('upload', report(id, { serial: number, lines, ...(model && { model }) }), { ip })).json.id;
  const sent = [
    await send(first, serial, [['FAIL', 'Card has 12 bad sectors'], ['WARN', 'Slow card']]),
    await send(second, serial, [['PASS', 'Another card']]),
    await send(first, null, [['PASS', 'Fine now, in DS mode']]),
  ];
  const lite = await send(ds, null, [['PASS', 'Fine']], 'Nintendo DS Lite');
  const b = browser(s);
  await b.login();
  for (const page of ['/admin/reports', '/admin', '/admin/search?q=' + first]) {
    const { text } = await b.get(page);
    assert.match(text, new RegExp(`/admin/consoles/${serial}">3 reports<`), page);
    for (const id of [first, second]) assert.ok(!text.includes(`/admin/consoles/${id}"`), `${page}: no line of its own`);
  }
  assert.ok((await b.get('/admin/reports?only=problems')).text.indexOf(serial) < 0, 'the newest report counts, and it is fine');
  for (const who of [serial, first, second]) {
    const { text } = await b.get('/admin/consoles/' + who);
    assert.deepEqual([...text.matchAll(/<a class="name" href="\/admin\/reports\/([^"]+)"/g)].map((m) => m[1]), [sent[2], sent[1], sent[0]], who);
    assert.match(text, /SD card: Card has 12 bad sectors and 1 more</, 'the first problem in the words of the console');
    assert.ok(!text.includes(lite));
  }
  assert.match(await b.done(b.act({ act: 'block', who: sent[2] })), new RegExp(serial), 'the one from DS mode is known by its number, too');
  await b.act({ act: 'unblock', who: serial });
  assert.equal(await b.done(b.act({ act: 'delete-consoles', who: serial })), 'Deleted 3 reports.');
  assert.equal((await b.get('/admin/reports/' + lite)).status, 200, 'others stay');
  await b.act({ act: 'delete-consoles', who: ds });
});

test('feedback can be found and deleted', async () => {
  const ip = '198.51.100.45';
  const send = async (text, more) => (await s.ask('feedback', feedback(text, more), { ip })).json.id;
  const a = await send('The clock is 100% wrong');
  const c = await send('More colours please', { feedback: { kind: 'praise', rating: 4, text: 'More COLOURS please' } });
  const b = browser(s);
  await b.login();
  const found = async (q) => {
    const { text } = await b.get('/admin/feedback?' + q);
    return [a, c].map((x) => text.includes(`/admin/feedback/${x}">${x}</a>`));
  };
  assert.deepEqual(await found(''), [true, true]);
  assert.deepEqual(await found('q=' + a.toLowerCase()), [true, false]);
  assert.deepEqual(await found('q=colours'), [false, true]);
  assert.deepEqual(await found('q=100%25'), [true, false]);
  assert.deepEqual(await found('q=colours&kind=idea'), [false, false]);
  assert.deepEqual(await found('q=colours&kind=praise'), [false, true]);
  assert.match((await b.get('/admin/feedback?q=no+such+thing')).text, /Nothing found/);
  await b.act({ act: 'delete-feedback', id: a });
  assert.deepEqual(await found(''), [false, true]);
});

test('the switches do what they say', async () => {
  const b = browser(s);
  await b.login();
  const ip = '198.51.100.50';
  const ask = async () => [
    (await s.ask('upload', report(await deviceId(token())), { ip })).status,
    (await s.ask('feedback', feedback('x'), { ip })).status,
    (await s.ask('get tools.txt', '', { ip })).status,
  ];
  assert.deepEqual(await ask(), [200, 200, 200]);
  for (const name of ['reports', 'feedback', 'tools', 'updates']) await b.act({ act: 'switch', name, to: '0' });
  assert.deepEqual(await ask(), [503, 503, 404]);
  assert.equal((await s.get('/tools/SafeNANDManager-1.1.1.nds', { headers: { 'CF-Connecting-IP': ip } })).status, 503);
  assert.match((await b.get('/admin')).text, /Turned off in <a href="\/admin\/settings">Settings<\/a>: Take diagnostics reports, Take feedback from consoles, Offer updates, Offer tools\./);
  assert.equal((await b.act({ act: 'switch', name: 'constructor', to: '1' })).status, 400);
  for (const name of ['reports', 'feedback', 'tools', 'updates']) await b.act({ act: 'switch', name, to: '1' });
  assert.deepEqual(await ask(), [200, 200, 200]);
});

test('a form that is too big is not read', async () => {
  const b = browser(s);
  await b.login();
  const big = 'x'.repeat(5000);
  assert.equal((await b.post('/admin/login', { password: big })).status, 413);
  assert.equal((await b.act({ act: big.repeat(7) })).status, 413);
  assert.equal((await b.act({ act: big })).status, 400, 'news can be that long');
  // without saying how much it is
  const stream = () => new ReadableStream({ start: (c) => (c.enqueue(new TextEncoder().encode('password=' + big)), c.close()) });
  const r = await s.get('/admin/login', { method: 'POST', duplex: 'half', body: stream(),
    headers: { 'CF-Connecting-IP': '203.0.113.77', 'Content-Type': 'application/x-www-form-urlencoded', Origin: 'https://ds.example' } });
  assert.equal(r.status, 413);
  await r.arrayBuffer();
  // what is no form at all is just a wrong password
  const odd = await s.get('/admin/login', { method: 'POST', body: '{"password":7}', headers: { 'CF-Connecting-IP': '203.0.113.78', 'Content-Type': 'application/json' } });
  assert.equal(odd.status, 403);
  await odd.arrayBuffer();
});

test('the overview tells when something went wrong on the server', async () => {
  const b = browser(s);
  await b.login();
  const store = await s.store();
  await store.all("DELETE FROM counts WHERE what LIKE 'wrong %'"); // of the tests before this one
  assert.match((await b.get('/admin')).text, /Nothing went wrong in the last 30 days\./);
  await store.count('wrong box', Date.now() - 2 * DAY, 3);
  await store.count('wrong box', Date.now());
  await store.count('wrong file <b>.nds', Date.now());
  await store.count('wrong look', Date.now() - 40 * DAY);
  const page = (await b.get('/admin')).text;
  assert.match(page, new RegExp(`<div>A message from a console could not be handled</div></td><td data-th="Times"><div>4</div></td><td data-th="Last"><div>${new Date().toISOString().slice(0, 10)}</div>`));
  assert.match(page, /<div>&lt;b&gt;\.nds could not be fetched from its project, or was not the right file<\/div><\/td><td data-th="Times"><div>1<\/div>/);
  assert.ok(!page.includes('The look for new versions failed'), 'that is too long ago');
});

test('copies hold everything, one on each line', async () => {
  const b = browser(s);
  await b.login();
  const store = await s.store();
  await b.act({ act: 'tester-add', who: 'TW1111111111', name: '=cmd|"x"' });
  const testers = (await b.act({ act: 'export', what: 'testers', as: 'json' })).text.trim().split('\n').map((x) => JSON.parse(x));
  assert.deepEqual(testers.map((t) => [t.who, t.name, t.gets, t.seen, t.cards]), [['TW1111111111', '=cmd|"x"', null, null, []]]);
  const table = await b.act({ act: 'export', what: 'testers', as: 'csv' });
  assert.match(table.headers.get('Content-Disposition'), /filename="dsmedic-testers-\d{4}-\d\d-\d\d\.csv"$/);
  assert.match(table.text, /^\ufeff?Serial number or DS Medic ID,Name,Gets,[^\r]*\r\nTW1111111111,"'=cmd\|"{2}x"{3},everything,\d{4}-[^,]+Z,,,,\r\n$/, 'no name becomes a formula');
  await b.act({ act: 'tester-remove', who: 'TW1111111111' });
  for (const what of ['reports', 'feedback']) {
    const lines = (await b.act({ act: 'export', what, as: 'csv' })).text.trim().split('\r\n');
    assert.equal(lines.length, 1 + (await store.all(`SELECT count(*) AS n FROM ${what}`))[0].n);
    const r = await b.act({ act: 'export', what });
    assert.match(r.headers.get('Content-Disposition'), new RegExp(`^attachment; filename="dsmedic-${what}-\\d{4}-\\d\\d-\\d\\d\\.jsonl"$`));
    const rows = r.text.trim().split('\n').map((x) => JSON.parse(x));
    assert.equal(rows.length, (await store.all(`SELECT count(*) AS n FROM ${what}`))[0].n);
    assert.match(rows[0].id, /^DM-/);
    assert.match(rows[0].schema, /^dsmedic-/);
  }
  assert.equal((await b.act({ act: 'export', what: 'meta' })).status, 400, 'nothing else, such as the key');
});

test('the key is only given out for the password, and brings the same server back', async () => {
  const b = browser(s, '203.0.113.60');
  await b.login();
  assert.match(await b.done(b.act({ act: 'key', password: 'something else' })), /not the password/);
  const pages = (await Promise.all(['/admin', '/admin/settings', '/admin/reports'].map((p) => b.get(p)))).map((r) => r.text).join();
  const yes = await b.act({ act: 'key', password: PASSWORD });
  assert.match(yes.headers.get('Content-Disposition'), /attachment/);
  const seed = /^([0-9a-f]{64})$/m.exec(yes.text)[1];
  assert.ok(!pages.includes(seed), 'no page shows it');
  const { keysFromSeed } = await import('../src/shared/seal.js');
  assert.equal(Buffer.from((await keysFromSeed(Buffer.from(seed, 'hex'))).pub).toString('hex'), Buffer.from(s.key).toString('hex'));
});

test('old data and everything can be deleted', async () => {
  const b = browser(s);
  await b.login();
  const store = await s.store();
  const count = async () => (await store.all('SELECT (SELECT count(*) FROM reports) AS r, (SELECT count(*) FROM feedback) AS f'))[0];
  const ip = '198.51.100.60';
  const old = (await s.ask('upload', report(await deviceId(token())), { ip })).json.id;
  await store.all('UPDATE reports SET at = at - ? WHERE id = ?', 40 * DAY, old);
  const all = await count();
  assert.match(await b.done(b.act({ act: 'delete-old', days: '0' })), /not a number of days/);
  assert.match(await b.done(b.act({ act: 'delete-old', days: '30' })), /Deleted 1 report /);
  assert.equal((await count()).r, all.r - 1);
  assert.match(await b.done(b.act({ act: 'delete-all', sure: 'delete' })), /Nothing was deleted/);
  assert.equal((await count()).r, all.r - 1);
  await b.act({ act: 'delete-all', sure: 'DELETE' });
  assert.deepEqual(await count(), { r: 0, f: 0 });
  assert.match((await b.get('/admin/data')).text, /Deleted all reports and all feedback <span class="quiet"><time title="[^"]+ UTC">just now</, 'and the list of what was done says it');
  assert.equal(await store.publicKey(), Buffer.from(s.key).toString('hex'), 'the key stays');
});

test('signing out, here and everywhere', async () => {
  const [a, b] = [browser(s), browser(s)];
  await a.login();
  await b.login();
  const kept = a.cookie;
  await a.act({ act: 'sign-out' });
  assert.equal(a.cookie, '');
  assert.equal((await b.get('/admin')).status, 200);
  a.cookie = kept;
  assert.equal((await a.get('/admin')).status, 200, 'a copied cookie still works after "Sign out"');
  await b.act({ act: 'sign-out-all' });
  a.cookie = kept;
  assert.equal((await a.get('/admin')).status, 303, 'but not after "Sign out everywhere"');
});

test('without a good password the admin page stays off', async () => {
  assert.match(passwordProblem(undefined), /no ADMIN_PASSWORD/);
  assert.match(passwordProblem('short'), /too short/);
  for (const bad of ['aaaaaaaaaaaaaaaa', 'password123456', 'DSMedic2026!!', 'qwertyuiop[]']) assert.match(passwordProblem(bad), /easy/, bad);
  assert.equal(passwordProblem(PASSWORD), null);
  const off = await start({ vars: { ADMIN_PASSWORD: 'short' } });
  try {
    for (const p of ['/admin', '/admin/login', '/admin/settings']) {
      const r = await off.get(p);
      assert.equal(r.status, 503);
      assert.match(await r.text(), /ADMIN_PASSWORD/);
    }
    const r = await off.get('/admin/login', { method: 'POST', body: new URLSearchParams({ password: 'short' }) });
    assert.equal(r.status, 503);
    assert.equal(r.headers.get('Set-Cookie'), null);
    assert.equal((await off.ask('upload', report(await deviceId(token())))).status, 200, 'consoles do not notice');
  } finally {
    await off.stop();
  }
});
