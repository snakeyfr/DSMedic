// Testers: which console gets what, how it is asked for, and that nothing is
// kept about the others.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { createHash, createPublicKey, verify } from 'node:crypto';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { after, before, test } from 'node:test';
import { DAY } from '../src/shared/limits.js';
import { FEATURES } from '../src/store/testers.js';
import { asBeforeSteps, browser, deviceId, report, start, token } from './harness.mjs';

let s;
let b;
let ips = 0;
before(async () => {
  s = await start();
  b = browser(s);
  await b.login();
});
after(() => s?.stop());

const ALL = Object.keys(FEATURES);
const code = (serial) => createHash('sha512').update('DSMedic serial v1' + serial).digest('hex').slice(0, 32);
// the token of the console with this serial number, always the same one
const tokenOf = (serial) => createHash('sha256').update('the secret of ' + serial).digest();

// A console says hello: { status, tester, features, message }.
async function hello({ serial, tok = serial ? tokenOf(serial) : token(), version = '1.3.3', edition = 'twl', branch, ip = `198.51.101.${++ips}` } = {}) {
  const r = await s.ask('hello', `version = ${version}\nedition = ${edition}\n${branch ? `branch = ${branch}\n` : ''}token = ${tok.toString('hex')}\n${serial ? `serial = ${code(serial)}\n` : ''}`, { ip });
  const get = (k) => [...r.text.matchAll(new RegExp(`^${k} = (.*)$`, 'gm'))].map((m) => m[1]);
  return {
    status: r.status, said: r.text, tester: get('tester')[0] === 'yes', features: get('feature'),
    message: get('id').length ? { id: Number(get('id')[0]), title: get('title')[0], text: get('text').join('\n') } : null,
  };
}
const add = (who, name = '') => b.done(b.act({ act: 'tester-add', who, name }));

test('a DSi on the list gets its features, and loses them when it is taken off', async () => {
  assert.deepEqual(await hello({ serial: 'TW1000000001' }).then((x) => [x.status, x.tester, x.features]), [200, false, []]);
  assert.match(await add('tw 1000000001', 'Sam'), /^Sam is a tester now\./);
  const now = await hello({ serial: 'TW1000000001' });
  assert.deepEqual([now.tester, now.features], [true, ALL]);
  assert.equal((await hello({ serial: 'TW1000000009' })).tester, false, 'another one does not');
  assert.equal((await hello()).tester, false, 'and one without a serial number does not');
  assert.match(await b.done(b.act({ act: 'tester-remove', who: 'TW1000000001' })), /loses its features the next time/);
  assert.deepEqual(await hello({ serial: 'TW1000000001' }).then((x) => [x.tester, x.features]), [false, []]);
  assert.deepEqual(await (await s.store()).all('SELECT count(*) AS n FROM codes'), [{ n: 0 }]);
});

test('the check digit on the label may be there or not', async () => {
  await add('TW20000000012'); // as on the label
  await add('TW2000000002'); // without it
  assert.equal((await hello({ serial: 'TW2000000001' })).tester, true);
  assert.equal((await hello({ serial: 'TW20000000027' })).tester, true);
  assert.equal((await hello({ serial: 'TW200000000277' })).tester, false, 'but not two digits');
  // where two numbers are that close, each one gets its own
  await b.act({ act: 'tester-save', who: 'TW20000000012', name: 'Long', all: '0' });
  await add('TW2000000001', 'Short');
  assert.deepEqual((await hello({ serial: 'TW2000000001' })).features, ALL);
  assert.deepEqual((await hello({ serial: 'TW20000000012' })).features, []);
  for (const who of ['TW20000000012', 'TW2000000002', 'TW2000000001']) await b.act({ act: 'tester-remove', who });
});

test('a DS or DS Lite is on the list by its DS Medic ID', async () => {
  const tok = token();
  const id = await deviceId(tok);
  assert.match(await add(id.replaceAll('-', '').toLowerCase(), 'My DS Lite'), /is a tester now/);
  assert.deepEqual(await hello({ tok, edition: 'flashcart' }).then((x) => [x.tester, x.features]), [true, ALL]);
  assert.equal((await hello()).tester, false);
  const page = (await b.get('/admin/testers')).text;
  assert.ok(page.indexOf('<h2>DS and DS Lite</h2>') < page.indexOf(id), 'in the list for them');
  await b.act({ act: 'tester-remove', who: id });
  assert.equal((await hello({ tok })).tester, false);
});

test('a DSi that starts DS Medic in DS mode is known by what it said before', async () => {
  await add('TW3000000001');
  const tok = token();
  assert.equal((await hello({ tok })).tester, false);
  assert.equal((await hello({ tok, serial: 'TW3000000001' })).tester, true);
  assert.equal((await hello({ tok })).tester, true);
  await b.act({ act: 'tester-remove', who: 'TW3000000001' });
  assert.equal((await hello({ tok })).tester, false);
});

test('one click in the reports makes a tester', async () => {
  const [dsi, ds] = [await deviceId(token()), await deviceId(token())];
  const ip = '198.51.100.90';
  const a = (await s.ask('upload', report(dsi, { serial: 'TW4000000001' }), { ip })).json.id;
  const c = (await s.ask('upload', report(ds, { serial: null, model: 'Nintendo DS Lite' }), { ip })).json.id;
  const list = (await b.get('/admin/reports')).text;
  assert.deepEqual([...list.matchAll(/value="tester-add"><input type="hidden" name="who" value="([^"]+)"/g)].map((m) => m[1]), [c, a]);
  const r = await b.act({ act: 'tester-add', who: 'TW4000000001' }, { Referer: 'https://ds.example/admin/reports?only=dsi' });
  assert.equal(r.where, '/admin/reports?only=dsi', 'and stays on the list');
  assert.match((await b.get('/admin/reports')).text, /<a class="tester" href="\/admin\/testers\/TW4000000001">Tester<\/a>/);
  assert.equal((await b.act({ act: 'tester-add', who: ds }, { Referer: 'https://evil.example/admin/x' })).where, '/admin/testers', 'only ever a page of this site');
  await b.act({ act: 'tester-remove', who: 'TW4000000001' });
  assert.match(await add(a), /^TW4000000001 is a tester now/, 'the ID of a report means its console');
  assert.match(await add('TW4000000001'), /is on the list already/);
  for (const bad of ['', 'hello', 'DM-2222-2222', '12345', 'TW12', '1234-5678', "TW1' OR 1=1"]) assert.match(await add(bad), /a serial number like/, bad);
  const typed = await b.act({ act: 'tester-add', who: 'nothing', name: 'Kept & <safe>' });
  assert.match((await b.get(typed.where === '/admin' ? '/admin/testers' : typed.where)).text, /value="Kept &amp; &lt;safe&gt;"/, 'what was typed stays');
  for (const who of ['TW4000000001', ds]) await b.act({ act: 'tester-remove', who });
});

test('each feature is for a branch or for nobody, and a tester can get only some', async () => {
  await add('TW5000000001');
  const both = async (branch) => [(await hello({ serial: 'TW5000000001', branch })).features, (await hello({ branch })).features];
  assert.match(await b.done(b.act({ act: 'feature', id: 'history', to: 'all' })), /Health History: everyone gets it/);
  assert.deepEqual(await both(), [ALL, ['history']]);
  await b.act({ act: 'feature', id: 'history', to: 'off' });
  assert.deepEqual(await both(), [ALL.filter((x) => x !== 'history'), []]);
  // Beta: the consoles that follow it, and the testers wherever they are
  assert.match(await b.done(b.act({ act: 'feature', id: 'history', to: 'beta' })), /Health History: testers and everyone on Beta get it/);
  assert.deepEqual([await both(), await both('beta'), await both('main'), await both('nonsense')], [[ALL, []], [ALL, ['history']], [ALL, []], [ALL, []]]);
  await b.act({ act: 'feature', id: 'history', to: 'testers' });
  assert.deepEqual(await both('beta'), [ALL, []]);
  for (const to of ['all', 'beta', 'nonsense']) assert.equal((await b.act({ act: 'feature', id: 'updates', to })).status, 400, 'the Tester branch is for testers only');
  assert.equal((await b.act({ act: 'feature', id: 'constructor', to: 'off' })).status, 400);
  const some = [['token', await b.token()], ['act', 'tester-save'], ['who', 'TW5000000001'], ['name', 'Kim'], ['all', '0'], ['gets', 'files'], ['gets', 'theme'], ['gets', 'nonsense']];
  assert.match(await b.done(b.act(some)), /^Saved\. Kim gets the change/);
  assert.deepEqual(await both(), [['files', 'theme'], []]);
  assert.match((await b.get('/admin/testers')).text, /File Check, Tester colours/);
  await b.act({ act: 'tester-save', who: 'TW5000000001', name: 'Kim', all: '1' });
  assert.deepEqual(await both(), [ALL, []]);
  assert.match(await b.done(b.act({ act: 'tester-save', who: 'TW9', name: 'x', all: '1' })), /not on the list any more/);
  await b.act({ act: 'tester-remove', who: 'TW5000000001' });
});

test('nothing is kept about a console that is not on the list', async () => {
  const store = await s.store();
  const tables = (await store.all("SELECT name FROM sqlite_master WHERE type = 'table' AND name NOT LIKE 'sqlite%' AND name NOT LIKE '\\_cf%' ESCAPE '\\'")).map((t) => t.name);
  const all = async () => {
    let out = '';
    for (const t of tables) out += JSON.stringify(await store.all(`SELECT * FROM ${t}`));
    return out;
  };
  const tok = token();
  await hello({ serial: 'TW6000000001', tok, version: '1.3.99' });
  const text = await all();
  for (const x of [code('TW6000000001'), 'TW6000000001', await deviceId(tok), tok.toString('hex'), '1.3.99']) assert.ok(!text.includes(x), x);
  // about a tester: when, and with which DS Medic, until its owner deletes it
  await add('TW6000000001', 'Alex');
  await hello({ serial: 'TW6000000001', tok, version: '1.3.99' });
  assert.deepEqual(await store.all('SELECT version, edition FROM testers'), [{ version: '1.3.99', edition: 'twl' }]);
  assert.deepEqual(await store.all('SELECT version, edition, device, state FROM cards'), [{ version: '1.3.99', edition: 'twl', device: await deviceId(tok), state: 'in' }]);
  assert.match((await b.get('/admin/testers/TW6000000001')).text, /with DS Medic 1\.3\.99 \(TWiLight Menu\+\+\)/);
  assert.equal((await s.ask('forget', tok.toString('hex'), { ip: '198.51.100.91' })).status, 200);
  assert.deepEqual(await store.all('SELECT seen, version, edition, device FROM testers'), [{ seen: null, version: null, edition: null, device: null }]);
  assert.deepEqual(await store.all('SELECT * FROM cards'), []);
  assert.ok(!(await all()).includes(tok.toString('hex')));
  await b.act({ act: 'tester-remove', who: 'TW6000000001' });
});

// ---- a serial number alone is not enough -------------------------------------------------------

const cards = async (who) => (await (await s.store()).all('SELECT device, state FROM cards WHERE who = ? ORDER BY at', who)).map((x) => [x.device, x.state]);
const move = (act, who, device) => b.done(b.act({ act, who, device }));
// Whether a console gets the list with the test versions, and not the answer that it is no tester.
const mayHaveTests = async (serial, tok) => {
  const r = await s.ask('get tester.txt', `version = 1.4.1\nedition = twl\nbranch = tester\ntoken = ${tok.toString('hex')}\nserial = ${code(serial)}\n`, { ip: `198.51.102.${++ips}` });
  return r.status !== 403;
};

test("somebody who only knows a tester's serial number gets nothing", async () => {
  const [serial, thief] = ['TW8000000001', token()];
  const [mine, its] = [await deviceId(tokenOf(serial)), await deviceId(thief)];
  await add(serial, 'Robin');
  assert.match((await b.get('/admin/testers/' + serial)).text, /The first console that goes online with this serial number is in/);
  assert.equal((await hello({ serial })).tester, true);
  for (let i = 0; i < 2; i++) {
    const got = await hello({ serial, tok: thief });
    assert.deepEqual([got.tester, got.features], [false, []]);
    assert.equal((await hello({ tok: thief })).tester, false, 'also not in DS mode');
    assert.equal(await mayHaveTests(serial, thief), false, 'and no test version');
  }
  assert.deepEqual([(await hello({ serial })).features, await mayHaveTests(serial, tokenOf(serial))], [ALL, true], 'the tester keeps everything');
  assert.deepEqual(await cards(serial), [[mine, 'in'], [its, 'waiting']]);

  // the admin page says so, and decides
  assert.match((await b.get('/admin')).text, /named the serial number of the tester Robin/);
  assert.match((await b.get('/admin/testers')).text, /Another one waits/);
  const page = (await b.get('/admin/testers/' + serial)).text;
  assert.ok(page.includes(its) && /value="card-in"/.test(page) && /value="card-out"/.test(page));
  assert.match(await move('card-out', serial, its), /gets nothing any more/);
  assert.doesNotMatch((await b.get('/admin')).text, /named the serial number/, 'said once');
  assert.equal((await hello({ serial, tok: thief })).tester, false);
  assert.deepEqual(await cards(serial), [[mine, 'in'], [its, 'out']]);
  await b.act({ act: 'tester-remove', who: serial });
  assert.deepEqual(await cards(serial), []);
});

test('a tester made from a report is locked to the console that sent it', async () => {
  const [serial, thief] = ['TW8000000007', token()];
  const mine = await deviceId(tokenOf(serial));
  const { id } = (await s.ask('upload', report(mine, { serial }), { ip: `198.51.102.${++ips}` })).json;
  assert.ok((await b.get('/admin/reports')).text.includes(`<input type="hidden" name="who" value="${id}">`), 'the button names the report');
  assert.match(await add(id), new RegExp(`${serial} is a tester now`));
  assert.deepEqual(await cards(serial), [[mine, 'in']]);
  assert.match((await b.get('/admin/testers/' + serial)).text, /Is in<[^]*?<span class="quiet">not yet</);
  assert.equal((await hello({ serial, tok: thief })).tester, false, 'also when it comes first');
  assert.equal((await hello({ tok: tokenOf(serial) })).tester, true, 'the DSi is known in DS mode, too');
  await b.act({ act: 'tester-remove', who: serial });
});

test('a tester with a second memory card is let in on the admin page', async () => {
  const [serial, second] = ['TW8000000002', token()];
  const its = await deviceId(second);
  await add(serial, 'Kim');
  await hello({ serial });
  assert.equal((await hello({ serial, tok: second })).tester, false);
  assert.match(await move('card-in', serial, its), /is let in/);
  assert.deepEqual([(await hello({ serial, tok: second })).features, (await hello({ serial })).features], [ALL, ALL], 'both cards work');
  assert.equal((await hello({ tok: second })).tester, true, 'also in DS mode');
  // and shut out again
  await move('card-out', serial, its);
  assert.deepEqual([(await hello({ serial, tok: second })).tester, (await hello({ serial })).tester], [false, true]);
  assert.match(await move('card-in', serial, '0000-0000-0000-0000'), /is not on the list any more/);
  await b.act({ act: 'tester-remove', who: serial });
});

test('only a few of those that wait are kept, and not for long', async () => {
  const serial = 'TW8000000003';
  const store = await s.store();
  await add(serial);
  await hello({ serial });
  const all = Array.from({ length: 8 }, () => token());
  for (const tok of all) await hello({ serial, tok });
  const now = await cards(serial);
  assert.deepEqual([now.length, now.filter(([, x]) => x === 'waiting').length], [6, 5]);
  await store.all('UPDATE cards SET seen = seen - ?', 31 * DAY);
  await store.cleanUp(Date.now());
  assert.deepEqual(await cards(serial), [[await deviceId(tokenOf(serial)), 'in']], 'the one that is in stays');
  await b.act({ act: 'tester-remove', who: serial });
});

test('a report from another console that names the number is not taken for one of the tester', async () => {
  const serial = 'TW8000000004';
  await add(serial, 'Lee');
  await hello({ serial });
  const send = async (tok) => (await s.ask('upload', report(await deviceId(tok), { serial }), { ip: `198.51.102.${++ips}` })).json.id;
  const [real, fake] = [await send(tokenOf(serial)), await send(token())];
  assert.match((await b.get('/admin/reports/' + real)).text, /This console is a tester: <a/);
  assert.match((await b.get('/admin/reports/' + fake)).text, /comes from another console or memory card: <a/);
  assert.equal((await b.get('/admin/reports?q=' + serial)).text.split('not its console').length - 1, 1, 'the newest one is not');
  await b.act({ act: 'tester-remove', who: serial });
});

test('the answer is signed for the console that asked', async () => {
  const serial = 'TW8000000005';
  await add(serial);
  const key = (await (await s.get('/sign-key')).text()).trim();
  assert.match(key, /^[0-9a-f]{64}$/);
  const pub = createPublicKey({ key: Buffer.concat([Buffer.from('302a300506032b6570032100', 'hex'), Buffer.from(key, 'hex')]), format: 'der', type: 'spki' });
  const read = (said) => {
    const [, text, sign] = /^(\[unlocked\]\n(?:.+\n)*?)sign = ([0-9a-f]{128})\n(?:\n\[message\]\n(?:.+\n)+)?$/.exec(said);
    assert.ok(verify(null, Buffer.from(text), pub, Buffer.from(sign, 'hex')), 'the signature fits');
    assert.ok(!verify(null, Buffer.from(text.replace('tester = ', 'tester =  ')), pub, Buffer.from(sign, 'hex')), 'and nothing else');
    return Object.fromEntries(text.split('\n').filter((x) => /^(tester|device|serial) = /.test(x)).map((x) => x.split(' = ')));
  };
  const id = await deviceId(tokenOf(serial));
  assert.deepEqual(read((await hello({ serial })).said), { tester: 'yes', device: id, serial: code(serial) });
  assert.deepEqual(read((await hello({ tok: tokenOf(serial) })).said), { tester: 'yes', device: id, serial: code(serial) }, 'in DS mode the server knows the number');
  const other = token();
  assert.deepEqual(read((await hello({ tok: other })).said), { tester: 'no', device: await deviceId(other) });
  await b.act({ act: 'block', who: serial });
  assert.equal((await hello({ serial })).said, '[unlocked]\ntester = no\nblocked = yes\n', 'a blocked one gets nothing signed');
  await b.act({ act: 'unblock', who: serial });
});

test('the consoles of testers from before the lock keep their features', async () => {
  const keep = await mkdtemp(join(tmpdir(), 'dsmedic-kept-'));
  let old = await start({ keep });
  try {
    const mine = await deviceId(tokenOf('TW8000000006'));
    await asBeforeSteps(await old.store()); // as the server before the lock left it
    await (await old.store()).all(`INSERT INTO testers (who, name, at, seen, version, edition, device) VALUES
      ('TW8000000006', 'Old', 5, 9, '1.4.1.1', 'twl', '${mine}'), ('${await deviceId(token())}', 'DS', 5, NULL, NULL, NULL, NULL)`);
    await old.stop();
    old = await start({ keep });
    const store = await old.store();
    assert.deepEqual(await store.all('SELECT who, device, state, at FROM cards'), [{ who: 'TW8000000006', device: mine, state: 'in', at: 9 }]);
    assert.deepEqual(await store.all('SELECT count(device) AS n FROM testers'), [{ n: 0 }]);
  } finally {
    await old.stop();
    await rm(keep, { recursive: true, force: true });
  }
});

test('a message is shown to those it is for, the newest one for a month', async () => {
  await add('TW7000000001');
  const said = async () => [(await hello({ serial: 'TW7000000001' })).message, (await hello()).message];
  assert.deepEqual(await said(), [null, null]);
  const write = (title, text, app, site = '') => b.done(b.act({ act: 'news-save', title, text, app, site }));
  assert.equal(await write('For all', 'Hello', 'everyone'), 'Published.');
  assert.equal(await write('For testers', 'Try 1.4 – it’s new…\r\n\r\nThanks!', 'testers'), 'Published.');
  assert.equal(await write('Website only', 'Nothing for the app', 'nobody', '1'), 'Published.');
  const [t, e] = await said();
  assert.deepEqual([e.title, e.text], ['For all', 'Hello']);
  assert.deepEqual([t.title, t.text], ['For testers', "Try 1.4 - it's new...\\n\n\\n\nThanks!"], 'in letters that a DS can show');
  assert.ok(t.id > e.id);
  assert.match(await write('This title is too long for a DS screen', 'x', 'everyone'), /can have 28 characters/);
  assert.match(await write('Long', 'word '.repeat(120), 'everyone'), /11 lines of 40 characters/);
  assert.match(await write('Nowhere', 'x', 'nobody'), /Choose where it is shown/);
  assert.match(await write('日本語', 'テスト', 'everyone'), /plain letters/);
  const store = await s.store();
  await store.all('UPDATE news SET at = at - ?', 31 * DAY);
  assert.deepEqual(await said(), [null, null]);
  for (const { id } of await store.all('SELECT id FROM news')) await b.act({ act: 'news-delete', id });
  await write('Next', 'x', 'everyone');
  assert.ok((await said())[1].id > t.id + 1, 'no number is used twice');
  await b.act({ act: 'tester-remove', who: 'TW7000000001' });
});

test('a damaged hello is refused, and one address can only ask so often', async () => {
  for (const bad of ['', 'version = 1.3.3', `token = ${'0'.repeat(64)}`, `version = x\ntoken = ${'0'.repeat(64)}`, `version = 1.3.3\ntoken = ${'0'.repeat(63)}`])
    assert.equal((await s.ask('hello', bad, { ip: '198.51.100.92' })).status, 400, bad);
  const got = [];
  for (let i = 0; i < 45; i++) got.push((await hello({ ip: '198.51.100.93' })).status);
  assert.deepEqual([got.indexOf(429), got.filter((x) => x === 200).length], [40, 40]);
});
