// DS Medic server - testers: consoles that get features before everybody else.
//
// Whoever runs the server keeps the list on the admin page. consoles.js says
// what a console is known by.
//
// A console that is online says "hello" (PROTOCOL.md) and is told what it may
// use now. When it was taken off the list, that is less than before. The answer
// is signed for this one console (sign.js), and DS Medic keeps it on the memory
// card. Nothing is kept here about a console that is not on the list, unless it
// names the serial number of one that is (cards.js).
// SPDX-License-Identifier: MIT
import { isBlocked, refuseBlocked } from './blocked.js';
import { hex } from './bytes.js';
import { IN, cardOf, letIn, putCard } from './cards.js';
import { Refused } from './check.js';
import { codeOf, isSerial, lineByCode, lineById, putCodes, readIdentity } from './consoles.js';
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

// tester: the console's line on the list, or null. branch: what it chose in the app.
export const mayUse = (store, tester, id, branch = 'main') => {
  const state = stateOf(store, id);
  if (state === 'all' || (state === 'beta' && branch !== 'main')) return true;
  return state !== 'off' && Boolean(tester) && (tester.gets === null || tester.gets.split(' ').includes(id));
};

// ---- what consoles ask -------------------------------------------------------------------------

// The line of this console on the list, or null.
function testerLine(store, me, now) {
  const t = lineByCode(store, 'testers', me.code);
  if (t && letIn(store, t.who, me, now)) return t;
  const card = cardOf(store, me.device); // a DSi in DS mode, where no program can read its serial number
  return lineById(store, 'testers', card ? card.who : me.device);
}

export async function hello(store, text, address, now) {
  if (!store.limiter.take('hello', address, now)) throw new Refused(429, 'Too many requests. Try again in an hour.');
  const me = await readIdentity(text);
  if (isBlocked(store, me, now)) return '[unlocked]\ntester = no\nblocked = yes\n';
  const t = testerLine(store, me, now);
  if (t) store.sql.exec('UPDATE testers SET seen = ?, version = ?, edition = ? WHERE who = ?', now, me.version, me.edition, t.who);
  return (await signedAnswer(store, t, me)) + message(store, t, now);
}

// What this console may use, signed. The DS Medic ID and the code of the serial
// number are in it, so it is worth nothing on another console.
async function signedAnswer(store, t, me) {
  const out = ['[unlocked]', `tester = ${t ? 'yes' : 'no'}`];
  for (const id of Object.keys(FEATURES)) if (mayUse(store, t, id, me.branch)) out.push(`feature = ${id}`);
  out.push(`device = ${me.device}`);
  const code = me.code || cardOf(store, me.device)?.code;
  if (code) out.push(`serial = ${code}`);
  const text = out.join('\n') + '\n';
  return `${text}sign = ${hex(await store.signer.sign(text))}\n`;
}

// The newest message, for a month. DS Medic shows each one once.
function message(store, t, now) {
  const m = store.one(`SELECT id, title, text FROM news WHERE app IN ('everyone', ?) AND at > ? ORDER BY id DESC LIMIT 1`, t ? 'testers' : 'everyone', now - 30 * DAY);
  return m ? ['', '[message]', `id = ${m.id}`, `title = ${plain(m.title).replace(/\n/g, ' ')}`, ...textLines(m.text), ''].join('\n') : '';
}

// A text as DS Medic reads it (src/core/online/fixes.h): lines that are joined with a
// space, and \n where a new line starts.
export const textLines = (text) => plain(text).split('\n').map((x, i, all) => `text = ${x}${i + 1 < all.length ? '\\n' : ''}`);

// Whether this console may have the versions of the Tester branch. It says who it
// is along with its question for them. DS Medic before 1.4.0 says nothing.
export async function getsTests(store, text, now) {
  const me = text && (await readIdentity(text).catch(() => null));
  if (!me) return false;
  refuseBlocked(store, me, now);
  return mayUse(store, testerLine(store, me, now), 'updates');
}

// "Delete my data": what the list has learned from the console itself.
export function forgetSeen(store, device) {
  store.sql.exec(`UPDATE testers SET seen = NULL, version = NULL, edition = NULL
    WHERE who = ? OR who IN (SELECT who FROM cards WHERE device = ? AND state = ?)`, device, device, IN);
  store.sql.exec('DELETE FROM cards WHERE device = ?', device);
}

// ---- the list ----------------------------------------------------------------------------------

// The address of a tester's own download page (testpage.js). A new one makes
// the old one stop working.
export function newLink(store, who) {
  const code = hex(crypto.getRandomValues(new Uint8Array(12)));
  store.sql.exec('INSERT INTO links VALUES (?, ?) ON CONFLICT (who) DO UPDATE SET code = excluded.code', code, who);
}
export const linkOf = (store, who) => '/test/' + store.one('SELECT code FROM links WHERE who = ?', who).code;
export const testerAt = (store, code) => store.one('SELECT t.* FROM links l JOIN testers t ON t.who = l.who WHERE l.code = ?', code) || null;

// Puts a console on the list. It gets every feature that is for testers. device:
// the DS Medic ID that its serial number is locked to, when that is known already.
export async function putTester(store, who, name, now, device) {
  await putCodes(store, who);
  store.sql.exec('INSERT OR IGNORE INTO testers (who, name, at) VALUES (?, ?, ?)', who, name, now);
  newLink(store, who);
  if (device && isSerial(who)) putCard(store, who, device, await codeOf(who), now);
}

// gets: the features it may use while they are for testers, or null for all of
// them. False when it is not on the list.
export function changeTester(store, who, name, gets) {
  const there = store.one('SELECT 1 AS x FROM testers WHERE who = ?', who);
  if (there) store.sql.exec('UPDATE testers SET name = ?, gets = ? WHERE who = ?', name, gets && gets.join(' '), who);
  return Boolean(there);
}

export function removeTester(store, who) {
  for (const table of ['testers', 'codes', 'links', 'cards']) store.sql.exec(`DELETE FROM ${table} WHERE who = ?`, who);
}
