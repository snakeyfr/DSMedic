// DS Medic server - testers: consoles that get features before everybody else.
//
// Whoever runs the server keeps the list on the admin page. A DSi is on it by
// its serial number. A DS or DS Lite has its serial number on the label only,
// where no program can read it, so it is on the list by its DS Medic ID: the
// device ID of its reports, which DS Medic also shows in its settings.
//
// A console that is online says "hello" (PROTOCOL.md) and is told what it may
// use now. When it was taken off the list, that is less than before. Nothing
// is kept about a console that is not on the list.
// SPDX-License-Identifier: MIT
import { concat, digest, hex, unhex, utf8 } from './bytes.js';
import { DEVICE_ID, Refused, SERIAL, VERSION } from './check.js';
import { DAY } from './limits.js';
import { plain } from './text.js';

// What the server can unlock. DS Medic knows the same names (src/core/online/unlock.h).
export const FEATURES = {
  updates: { name: 'Tester branch', about: 'Updates in the app also shows Tester, with the versions that you push there.', most: 'testers' },
  history: { name: 'Health History', about: 'Keeps the result of each health check on the card and shows what changed.' },
  files: { name: 'File Check', about: 'Shows the checksums of any file on the card, to compare them with the ones of a download.' },
  gamecard: { name: 'Game Card Test', about: 'Finds dirty contacts of a game card in the slot of a DSi that runs DS Medic from its SD card.' },
  signal: { name: 'Signal Meter', about: 'Follows the Wi-Fi signal of one network while you walk around, to find a good place.' },
  readtest: { name: 'Read Test', about: 'Reads the memory card and counts the sectors that it does not give back. It never writes.' },
  space: { name: 'Card Space', about: 'Shows which folders and files take the most room on the memory card.' },
  theme: { name: 'Tester colours', about: 'Two more colour themes in Settings > Colours.' },
};
// Who gets a feature, by branch (pushed.js): a key of STATES.
export const STATES = { off: 'Nobody', testers: 'Tester', beta: 'Beta', all: 'Main' };
export const stateOf = (store, id) => store.meta('feature.' + id) || 'testers';

// ---- who is who --------------------------------------------------------------------------------

// The ID in a console's reports, from the 32-byte token that only this console
// can make. Whoever has the token may delete the reports, so no report has it.
export async function deviceOf(token) {
  const h = hex((await digest('SHA-512', concat(utf8('DSMedic device v2'), token))).subarray(0, 8)).toUpperCase();
  return h.match(/.{4}/g).join('-');
}

// What a console sends in place of its serial number when it says hello. The
// server can only tell whether it belongs to a number on the list.
export const codeOf = async (serial) => hex((await digest('SHA-512', utf8('DSMedic serial v1' + serial))).subarray(0, 16));

// The number on a console's label can have one more digit at the end than the
// one that DS Medic reads, a check digit. So both forms count as the same.
async function codesOf(serial) {
  const near = [serial.slice(0, -1), ...Array.from('0123456789', (d) => serial + d)].filter((s) => SERIAL.test(s));
  return Promise.all([serial, ...near].map(async (s, i) => [await codeOf(s), i ? 0 : 1]));
}

// What a console says about itself, as "name = value" lines.
async function readIdentity(text) {
  const get = (k, like) => new RegExp(`^${k} = (.*)$`, 'm').exec(text)?.[1].match(like)?.[0] ?? null;
  const token = get('token', /^[0-9a-f]{64}$/);
  const version = get('version', VERSION);
  if (!token || !version) throw new Refused(400, 'The message is damaged.');
  return {
    version, edition: get('edition', /^[a-z]{1,16}$/), branch: get('branch', /^(main|beta|tester)$/) || 'main',
    code: get('serial', /^[0-9a-f]{32}$/), device: await deviceOf(unhex(token)),
  };
}

function testerFor(store, { code, device }) {
  return (code && store.one('SELECT t.* FROM codes c JOIN testers t ON t.who = c.who WHERE c.code = ? ORDER BY c.exact DESC LIMIT 1', code))
    || store.one('SELECT * FROM testers WHERE who = ?', device)
    || store.one('SELECT * FROM testers WHERE device = ?', device); // a DSi that runs DS Medic in DS mode has no serial number to show
}

// tester: the console's line on the list, or null. branch: what it chose in the app.
export const mayUse = (store, tester, id, branch = 'main') => {
  const state = stateOf(store, id);
  if (state === 'all' || (state === 'beta' && branch !== 'main')) return true;
  return state !== 'off' && Boolean(tester) && (tester.gets === null || tester.gets.split(' ').includes(id));
};

// ---- what consoles ask -------------------------------------------------------------------------

export async function hello(store, text, address, now) {
  if (!store.limiter.take('hello', address, now)) throw new Refused(429, 'Too many requests. Try again in an hour.');
  const me = await readIdentity(text);
  const t = testerFor(store, me);
  if (t) store.sql.exec('UPDATE testers SET seen = ?, version = ?, edition = ?, device = ? WHERE who = ?', now, me.version, me.edition, me.device, t.who);
  const out = ['[unlocked]', `tester = ${t ? 'yes' : 'no'}`];
  for (const id of Object.keys(FEATURES)) if (mayUse(store, t, id, me.branch)) out.push(`feature = ${id}`);
  // the newest message, for a month. DS Medic shows each one once
  const m = store.one(`SELECT id, title, text FROM news WHERE app IN ('everyone', ?) AND at > ? ORDER BY id DESC LIMIT 1`, t ? 'testers' : 'everyone', now - 30 * DAY);
  if (m) out.push('', '[message]', `id = ${m.id}`, `title = ${plain(m.title).replace(/\n/g, ' ')}`, ...textLines(m.text));
  return out.join('\n') + '\n';
}

// A text as DS Medic reads it (src/core/online/fixes.h): lines that are joined with a
// space, and \n where a new line starts.
export const textLines = (text) => plain(text).split('\n').map((x, i, all) => `text = ${x}${i + 1 < all.length ? '\\n' : ''}`);

// Whether this console may have the versions of the Tester branch. It says who it
// is along with its question for them. DS Medic before 1.4.0 says nothing.
export async function getsTests(store, text) {
  const me = text && (await readIdentity(text).catch(() => null));
  return Boolean(me) && mayUse(store, testerFor(store, me), 'updates');
}

// "Delete my data": what the list has learned from the console itself.
export function forgetSeen(store, device) {
  store.sql.exec('UPDATE testers SET seen = NULL, version = NULL, edition = NULL, device = NULL WHERE device = ? OR who = ?', device, device);
}

// ---- the list ----------------------------------------------------------------------------------

export const isSerial = (who) => !DEVICE_ID.test(who);

// Who is meant: by serial number, by DS Medic ID, or by the ID of a report
// that the console sent. Null when it is none of them.
export function whoIs(store, given) {
  const s = given.toUpperCase().replace(/[^0-9A-Z-]+/g, ''); // some labels have the last digit in brackets
  if (s.startsWith('DM-')) {
    const r = store.one('SELECT serial, device FROM reports WHERE id = ?', s);
    return r && (r.serial || r.device);
  }
  const id = s.replaceAll('-', '');
  if (/^[0-9A-F]{16}$/.test(id)) return id.match(/.{4}/g).join('-');
  return SERIAL.test(id) ? id : null;
}

// The address of a tester's own download page (testpage.js). A new one makes
// the old one stop working.
export function newLink(store, who) {
  const code = hex(crypto.getRandomValues(new Uint8Array(12)));
  store.sql.exec('INSERT INTO links VALUES (?, ?) ON CONFLICT (who) DO UPDATE SET code = excluded.code', code, who);
}
export const linkOf = (store, who) => '/test/' + store.one('SELECT code FROM links WHERE who = ?', who).code;
export const testerAt = (store, code) => store.one('SELECT t.* FROM links l JOIN testers t ON t.who = l.who WHERE l.code = ?', code) || null;

// Puts a console on the list. It gets every feature that is for testers.
export async function putTester(store, who, name, now) {
  const codes = isSerial(who) ? await codesOf(who) : [];
  store.sql.exec('INSERT OR IGNORE INTO testers (who, name, at) VALUES (?, ?, ?)', who, name, now);
  newLink(store, who);
  for (const [code, exact] of codes) store.sql.exec('INSERT OR REPLACE INTO codes VALUES (?, ?, ?)', code, who, exact);
}

// gets: the features it may use while they are for testers, or null for all of
// them. False when it is not on the list.
export function changeTester(store, who, name, gets) {
  const there = store.one('SELECT 1 AS x FROM testers WHERE who = ?', who);
  if (there) store.sql.exec('UPDATE testers SET name = ?, gets = ? WHERE who = ?', name, gets && gets.join(' '), who);
  return Boolean(there);
}

export function removeTester(store, who) {
  for (const table of ['testers', 'codes', 'links']) store.sql.exec(`DELETE FROM ${table} WHERE who = ?`, who);
}
