// Blocked consoles: what the server refuses them, and that it lets them back in.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { after, before, test } from 'node:test';
import { browser, deviceId, report, start, token } from './harness.mjs';

let s;
let b;
let ips = 0;
before(async () => {
  s = await start();
  b = browser(s);
  await b.login();
});
after(() => s?.stop());

const address = () => ({ ip: `198.51.103.${++ips}` });
const code = (serial) => createHash('sha512').update('DSMedic serial v1' + serial).digest('hex').slice(0, 32);
const identity = (tok, serial, branch = 'main') =>
  `version = 1.4.1.1\nedition = twl\nbranch = ${branch}\ntoken = ${tok.toString('hex')}\n${serial ? `serial = ${code(serial)}\n` : ''}`;
const hello = async (tok, serial) => (await s.ask('hello', identity(tok, serial), address())).text;
const send = async (tok, serial) => {
  const r = await s.ask('upload', report(await deviceId(tok), { serial }), address());
  return [r.status, r.json.error];
};
const block = (who, why = '') => b.done(b.act({ act: 'block', who, why }));
const unblock = (who) => b.done(b.act({ act: 'unblock', who }));
const listed = async () => (await s.store()).all('SELECT who, why, tried, version, device FROM blocked');

const REFUSED = [403, 'This console is blocked from the DS Medic server. If you think that is a mistake, open an issue on the GitHub page.'];
const BLOCKED = '[unlocked]\ntester = no\nblocked = yes\n';

test('a blocked DSi can send nothing and unlock nothing, until it is unblocked', async () => {
  const [me, other] = [token(), token()];
  const serial = 'TW3000000001';
  await b.act({ act: 'tester-add', who: serial, name: 'Sam' });
  assert.match(await hello(me, serial), /tester = yes/);
  assert.equal(await block('tw 3000000001', 'Sends junk'), `${serial} is blocked from now on.`);
  assert.equal(await hello(me, serial), BLOCKED);
  assert.deepEqual(await send(me, serial), REFUSED);
  for (const list of ['get update.txt', 'get tester.txt'])
    assert.equal((await s.ask(list, identity(me, serial, 'tester'), address())).status, 403, list);
  assert.deepEqual(await (await s.store()).all('SELECT count(*) AS n FROM testers'), [{ n: 0 }], 'it is no tester any more');
  const page = (await b.get('/admin/blocked')).text;
  assert.match(page, /<code>TW3000000001<\/code>.*Sends junk.*just now.*1\.\d\.\d/s);
  assert.deepEqual(await send(other, 'TW3000000009'), [200, undefined], 'others are not');
  assert.equal(await unblock(serial), `${serial} can use the server again.`);
  assert.match(await hello(me, serial), /tester = no\n(?!blocked)/);
  assert.deepEqual(await send(me, serial), [200, undefined]);
  assert.deepEqual(await (await s.store()).all('SELECT count(*) AS n FROM codes'), [{ n: 0 }]);
});

test('the check digit on the label may be there, and DS mode is no way around', async () => {
  const me = token();
  await block('TW30000000022'); // as on the label
  assert.equal(await hello(me, 'TW3000000002'), BLOCKED);
  assert.equal(await hello(me), BLOCKED, 'without a serial number, it is known by its ID');
  assert.deepEqual(await send(me, null), REFUSED);
  await unblock('TW30000000022');
  assert.doesNotMatch(await hello(me), /blocked/);
});

test('a DS goes by its DS Medic ID, and one click in a report blocks it', async () => {
  const me = token();
  const id = await deviceId(me);
  const { id: sent } = (await s.ask('upload', report(id, { serial: null, model: 'Nintendo DS Lite' }), address())).json;
  const path = '/admin/reports/' + sent;
  assert.match((await b.get(path)).text, new RegExp(`value="block"><input type="hidden" name="who" value="${id}"`));
  await block(sent);
  assert.deepEqual((await listed()).map((x) => x.who), [id]);
  assert.match((await b.get(path)).text, /This console is blocked\..*value="unblock"/s);
  assert.match((await b.get('/admin/reports')).text, /<a href="\/admin\/blocked">Blocked<\/a>/);
  assert.deepEqual(await send(me, null), REFUSED);
  assert.equal((await b.act({ act: 'unblock', who: id }, { Referer: 'https://ds.example' + path })).where, path);
});

test('a blocked console can still have its data deleted, and stays blocked', async () => {
  const me = token();
  const serial = 'TW3000000003';
  await send(me, serial);
  await block(serial);
  await hello(me, serial);
  assert.deepEqual((await listed()).map((x) => [Boolean(x.tried), x.version, x.device]), [[true, '1.4.1.1', await deviceId(me)]]);
  const r = await s.ask('forget', me.toString('hex'), address());
  assert.deepEqual([r.status, r.json.deleted], [200, 1]);
  assert.deepEqual(await listed(), [{ who: serial, why: '', tried: null, version: null, device: null }], 'what it said about itself is gone');
  assert.equal(await hello(me, serial), BLOCKED);
  await unblock(serial);
});

test('the block list takes only consoles, each once, and no testers', async () => {
  for (const bad of ['', 'hello', 'DM-2222-2222', "TW1' OR 1=1"]) assert.match(await block(bad), /a serial number like/, bad);
  await block('TW3000000004', '<b>why</b>');
  assert.equal(await block('TW3000000004'), 'TW3000000004 is blocked already.');
  assert.match((await b.get('/admin/blocked')).text, /&lt;b&gt;why&lt;\/b&gt;/);
  assert.match(await b.done(b.act({ act: 'tester-add', who: 'TW3000000004' })), /is blocked\. Unblock it first/);
  const copy = (await b.act({ act: 'export', what: 'blocked', as: 'csv' })).text;
  assert.match(copy, /^\ufeff?Serial number or DS Medic ID,Why,Blocked,Last tried,DS Medic\r\nTW3000000004,<b>why<\/b>,\d{4}-[^,]+Z,,\r\n$/);
  await unblock('TW3000000004');
  assert.match(await unblock('TW3000000004'), /is not blocked any more/);
  assert.match((await b.get('/admin/blocked')).text, /Nobody is blocked\./);
});
