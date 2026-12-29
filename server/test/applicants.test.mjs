// People who would like to be testers: how they ask, on a console and on the website, and what the admin
// page does with it.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { after, before, test } from 'node:test';
import { DAY, LIMITS } from '../src/shared/limits.js';
import { FEATURES } from '../src/store/testers.js';
import { browser, deviceId, report, start, token, wrongTags } from './harness.mjs';

let s;
let b;
let ips = 0;
before(async () => {
  s = await start();
  b = browser(s);
  await b.login();
});
after(() => s?.stop());

const ALL = Object.keys(FEATURES).length;
const code = (serial) => createHash('sha512').update('DSMedic serial v1' + serial).digest('hex').slice(0, 32);
const who = ({ tok, serial, version = '2.0.0.1' }) =>
  `version = ${version}\nedition = twl\nbranch = main\ntoken = ${tok.toString('hex')}\n${serial ? `serial = ${code(serial)}\n` : ''}`;
const nextIp = () => `198.51.102.${++ips}`;

// A console asks to be a tester.
const apply = ({ name = 'Kim', text = 'I have two DSi XL and would like to test the Wi-Fi.', model = 'Nintendo DSi XL', number, ip = nextIp(), ...me }) =>
  s.ask('apply', `${who(me)}${me.serial || number ? `number = ${number || me.serial}\n` : ''}model = ${model}\nname = ${name}\ntext = ${text}\n`, { ip });
// It says hello: how many features it gets, and the title of its message.
async function hello(me) {
  const r = await s.ask('hello', who(me), { ip: nextIp() });
  return { features: r.text.split('feature = ').length - 1, title: /^title = (.*)$/m.exec(r.text)?.[1] };
}
// The message that it gets, as DS Medic puts it together, and whether there is a button to answer it.
async function message(me) {
  const { text } = await s.ask('hello', who(me), { ip: nextIp() });
  return { text: [...text.matchAll(/^text = (.*)$/gm)].map((m) => m[1].replace(/\\n$/, '\n')).join(''), button: /^answer = tester$/m.test(text) };
}
const site = (fields, more = {}) => browser(s, more.ip || nextIp()).post('/tester', { name: 'Kim', model: 'Nintendo DS Lite', text: 'A DS Lite with an R4', ...fields }, more.headers);
const rows = async (what = '*') => (await s.store()).all(`SELECT ${what} FROM applicants ORDER BY at, device`);
const answer = (yes, device, words = '') => b.done(b.act({ act: yes ? 'applicant-yes' : 'applicant-no', device, words }));
const writeBack = (device, words) => b.done(b.act({ act: 'applicant-reply', device, words }));

test('a DSi asks, is accepted, and gets its features and a message', async () => {
  const me = { tok: token(), serial: 'TW1100000001' };
  const device = await deviceId(me.tok);
  assert.deepEqual((await apply(me)).json, { ok: true });
  assert.deepEqual(await rows('device, serial, name, model, version, edition, site'),
    [{ device, serial: me.serial, name: 'Kim', model: 'Nintendo DSi XL', version: '2.0.0.1', edition: 'twl', site: 0 }]);
  assert.equal((await hello(me)).features, 0, 'asking alone gives nothing');
  const overview = (await b.get('/admin')).text;
  assert.match(overview, /1 person would like to be a tester\./);
  assert.match(overview, /Testers <span class="open">1<\/span>/);
  const list = (await b.get('/admin/testers')).text;
  assert.deepEqual(wrongTags(list), []);
  assert.match(list, /Requests \(1\)/);
  assert.match(list, /I have two DSi XL and would like to test the Wi-Fi\./);
  assert.match(await answer(true, device), /^Kim is a tester now\./);
  assert.deepEqual(await rows(), []);
  assert.deepEqual(await hello(me), { features: ALL, title: 'You are a tester now' });
  assert.equal((await hello({ tok: token(), serial: me.serial })).features, 0, 'the number is locked to this console');
  const again = await apply(me);
  assert.deepEqual([again.status, again.json.error], [409, "This console is on the testers' list already."]);
});

test('a DS Lite asks, is declined, and is told so', async () => {
  const me = { tok: token() };
  const device = await deviceId(me.tok);
  await apply({ ...me, name: 'Sam', model: 'Nintendo DS Lite' });
  assert.deepEqual(await rows('device, serial'), [{ device, serial: null }]);
  assert.match(await answer(false, device), /^Declined\. The console of Sam gets/);
  assert.deepEqual(await rows(), []);
  assert.deepEqual(await hello(me), { features: 0, title: 'About being a tester' });
  assert.match(await answer(true, device), /not here any more/);
  assert.equal((await apply({ ...me, name: 'Sam' })).status, 200, 'and can ask again');
  await answer(false, device);
});

test('writing back: the request stays, the console gets the question, and its answer goes below', async () => {
  const me = { tok: token(), serial: 'TW1100000031' };
  const device = await deviceId(me.tok);
  await apply({ ...me, name: 'Lee', text: 'I would like to help.' });
  assert.match((await b.get('/admin')).text, /1 person would like to be a tester\./);
  assert.equal(await writeBack(device, ''), 'Please write your message first.');
  assert.match(await writeBack(device, 'Hi Lee! Which flashcart\r\ndo you have?'), /^Sent\. Lee gets it the next time the console goes online\./);
  let list = (await b.get('/admin/testers')).text;
  assert.deepEqual(wrongTags(list), []);
  assert.match(list, /You wrote<\/b>[^]*it waits until their console goes online[^]*Hi Lee! Which flashcart\ndo you have\?/);
  assert.match(list, /Requests \(1\)/);
  assert.doesNotMatch(list, /class="open"/, 'nobody waits for an answer right now');
  assert.doesNotMatch((await b.get('/admin')).text, /person would like to be/);
  assert.deepEqual(await hello(me), { features: 0, title: 'About your request' });
  assert.deepEqual(await message(me), { text: 'Hi Lee! Which flashcart\ndo you have?\n\nTo answer: Settings > Ask to be a tester.', button: true });
  assert.match((await b.get('/admin/testers')).text, /You wrote<\/b>[^]*their console has it/);
  await new Promise((ok) => setTimeout(ok, 5)); // a later millisecond
  await apply({ ...me, name: 'Lee', text: 'An R4 and a DSpico.' });
  list = (await b.get('/admin/testers')).text;
  assert.match(list, /<p class="said">I would like to help\.\n\nYou wrote: Hi Lee! Which flashcart\ndo you have\?\n\nAn R4 and a DSpico\.<\/p>/);
  assert.doesNotMatch(list, /<b>You wrote<\/b>/);
  assert.match(list, /Testers <span class="open">1<\/span>/, 'and now it waits again');
  assert.equal((await message(me)).button, false, 'the question is answered');
  assert.match(await answer(true, device, 'Welcome, Lee!'), /^Lee is a tester now\./);
  assert.deepEqual(await message(me), { text: 'Welcome, Lee!\n\nTest versions: More > Updates > Tester.', button: false });
});

test('an answer that does not fit changes nothing and stays in its box', async () => {
  const [one, two] = [{ tok: token() }, { tok: token() }];
  const [device, other] = [await deviceId(one.tok), await deviceId(two.tok)];
  await apply({ ...one, name: 'Kim' });
  await apply({ ...two, name: 'Sam' });
  const long = 'Please read this. '.repeat(30).trim();
  const r = await b.act({ act: 'applicant-yes', device, words: long }, { Referer: 'https://ds.example/admin/testers' });
  const page = (await b.get(r.where)).text;
  assert.match(page, /the text can have 11 lines of 40 characters/);
  assert.equal(page.split(long).length, 2, 'only in the box where it was typed');
  assert.match(page, new RegExp(`<textarea id="words-${device}"[^>]*>${long}</textarea>`));
  assert.equal((await rows()).length, 2);
  assert.equal((await hello(one)).title, undefined);
  const full = 'Sorry, there are enough testers with a DS Lite. '.repeat(8).trim(); // fits, but nothing more below it
  assert.match(await answer(false, device, full), /^Declined/);
  assert.equal((await message(one)).text, full);
  await site({ id: other, name: 'Sam' }); // the request of the app stays
  assert.match(await writeBack(other, 'Which one?'), /^Sent/);
  assert.match((await message(two)).text, /Settings > Ask to be a tester/);
  await answer(false, other);
  const third = await deviceId(token());
  await site({ id: third, name: 'Ann' });
  assert.match(await writeBack(third, 'Which one?'), /^Sent/);
  assert.match((await (await s.store()).all('SELECT text FROM letters WHERE who = ?', third))[0].text, /send the form on the website again/);
  await answer(false, third);
});

test('a second request takes the place of the first, and only the owner can do that', async () => {
  const me = { tok: token(), serial: 'TW1100000002' };
  const device = await deviceId(me.tok);
  await site({ id: device, name: 'From the web' });
  assert.deepEqual(await rows('name, serial, site'), [{ name: 'From the web', serial: null, site: 1 }]);
  await apply({ ...me, name: 'First' });
  await apply({ ...me, name: 'Second' });
  assert.equal((await site({ id: device, name: 'Somebody else' })).where, '/tester?sent=1', 'it looks the same from outside');
  assert.deepEqual(await rows('name, serial, site'), [{ name: 'Second', serial: me.serial, site: 0 }]);
  // somebody who only knows the serial number is another request, and the number of another console does not count
  await apply({ tok: token(), serial: me.serial, name: 'Knows the label' });
  await apply({ tok: token(), serial: 'TW1100000003', number: 'TW1100000004', name: 'Two numbers' });
  assert.deepEqual((await rows('name, serial')).map((x) => [x.name, x.serial]).sort(), [['Knows the label', me.serial], ['Second', me.serial], ['Two numbers', null]]);
  for (const { device: d } of await rows('device')) await answer(false, d);
});

test("a tester's other memory card asks, and Accept lets it in", async () => {
  const [first, second] = [{ tok: token(), serial: 'TW1100000005' }, { tok: token(), serial: 'TW1100000005' }];
  await apply({ ...first, name: 'Alex' });
  await answer(true, await deviceId(first.tok));
  assert.equal((await hello(second)).features, 0);
  assert.equal((await apply({ ...second, name: 'Alex again' })).status, 200);
  assert.match((await b.get('/admin/testers')).text, /belongs to the tester <a href="\/admin\/testers\/TW1100000005">Alex<\/a> already/);
  assert.match(await answer(true, await deviceId(second.tok)), /^Alex is a tester now/);
  assert.deepEqual([(await hello(first)).features, (await hello(second)).features], [ALL, ALL]);
});

test('the form of the website', async () => {
  const page = await s.get('/tester');
  const text = await page.text();
  assert.deepEqual([page.status, wrongTags(text)], [200, []]);
  assert.match(text, /<form method="post" action="\/tester"/);
  const [tok, sender] = [token(), token()];
  const id = await deviceId(tok);
  assert.equal((await site({ id: id.toLowerCase().replaceAll('-', '') })).where, '/tester?sent=1');
  assert.match(await (await s.get('/tester?sent=1')).text(), /Thank you!/);
  // the ID of a report means the console that sent it, with its serial number
  const { id: sent } = (await s.ask('upload', report(await deviceId(sender), { serial: 'TW1100000006' }), { ip: nextIp() })).json;
  await site({ id: ` ${sent} `, name: 'By report' });
  assert.deepEqual(await rows('device, serial, name, site'), [{ device: id, serial: null, name: 'Kim', site: 1 },
    { device: await deviceId(sender), serial: 'TW1100000006', name: 'By report', site: 1 }]);
  assert.match((await b.get('/admin/consoles/TW1100000006')).text, /Would like to be a tester[^]*By report/);
  await answer(true, await deviceId(sender));
  assert.equal((await hello({ tok: sender, serial: 'TW1100000006' })).features, ALL);
  await answer(true, id);
  assert.equal((await hello({ tok })).features, ALL, 'a DS Lite goes by its ID');
  // a tester is not named to strangers
  assert.equal((await site({ id })).where, '/tester?sent=1');
  assert.deepEqual(await rows(), []);
});

test('what does not fit is refused, and what was typed stays', async () => {
  const id = await deviceId(token());
  for (const [fields, why] of [
    [{ id: 'hello' }, /not a DS Medic ID/], [{ id: 'DM-2222-2222' }, /not a DS Medic ID/], [{ id: 'TW1234567890' }, /That is a serial number/], [{ id, name: ' ' }, /write a name first/],
    [{ id, text: '' }, /write a few words/], [{ id, name: 'x'.repeat(41) }, /name is too long/], [{ id, text: 'x'.repeat(1001) }, /too long: 1000/], [{ id, website: 'x' }, /has to stay empty/],
  ]) {
    const r = await site({ text: 'Kept & <safe>', ...fields });
    assert.equal(r.status, 400);
    assert.match(r.text, why);
    if (!('text' in fields)) assert.match(r.text, /Kept &amp; &lt;safe&gt;<\/textarea>/);
  }
  assert.equal((await site({ id }, { headers: { Origin: 'https://evil.example' } })).status, 403);
  for (const body of ['', 'version = 2.0.0.1\nname = Kim\ntext = x\n']) assert.equal((await s.ask('apply', body, { ip: nextIp() })).status, 400);
  assert.equal((await apply({ tok: token(), name: '' })).status, 400);
  await apply({ tok: token(), text: 'Write to kim@example.com or 192.168.1.20' });
  assert.deepEqual(await rows('text'), [{ text: 'Write to (hidden) or (hidden)' }]);
  await answer(false, (await rows('device'))[0].device);
});

test('it can be turned off, has its limits, and a blocked console cannot ask', async () => {
  await b.act({ act: 'switch', name: 'applicants', to: '0' });
  assert.match(await (await s.get('/tester')).text(), /not looking for testers right now/);
  assert.match((await apply({ tok: token() })).json.error, /not looking for testers right now/);
  assert.equal((await site({ id: await deviceId(token()) })).status, 503);
  await b.act({ act: 'switch', name: 'applicants', to: '1' });
  const ip = nextIp();
  const answers = [];
  for (let i = 0; i < LIMITS.address.apply[0] + 1; i++) answers.push((await apply({ tok: token(), ip })).status);
  assert.deepEqual(answers, [200, 200, 200, 200, 429]);
  const store = await s.store();
  await store.count('applicants', Date.now(), LIMITS.applicantsDay);
  assert.match((await apply({ tok: token() })).json.error, /enough requests for now/);
  await store.all("DELETE FROM counts WHERE what = 'applicants'");
  await store.all('DELETE FROM applicants');
  const me = { tok: token(), serial: 'TW1100000007' };
  await apply(me);
  await b.act({ act: 'block', who: me.serial });
  assert.deepEqual(await rows(), [], 'blocking takes the request away');
  assert.equal((await apply(me)).status, 403);
});

test('it goes with "Delete my data", and after its time', async () => {
  const me = { tok: token() };
  await apply(me);
  await s.ask('forget', me.tok.toString('hex'), { ip: nextIp() });
  assert.deepEqual(await rows(), []);
  await apply(me);
  const store = await s.store();
  await store.cleanUp(Date.now() + (LIMITS.keepDays - 1) * DAY);
  assert.equal((await rows()).length, 1);
  await store.cleanUp(Date.now() + (LIMITS.keepDays + 1) * DAY);
  assert.deepEqual(await rows(), []);
});
