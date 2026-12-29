// DS Medic server - messages in the app: news for many consoles (extras.js),
// and letters for a single one.
//
// DS Medic remembers the highest number that it has shown, and shows a message
// only when its number is higher. So news and letters share one row of numbers,
// and what is older goes out first.
//
// A letter can be private, and a serial number is no secret (cards.js). So it
// goes by the DS Medic ID, or by the testers' list, and never by a serial
// number that a console only names.
// SPDX-License-Identifier: MIT
import { refuse } from '../shared/check.js';
import { DAY } from '../shared/limits.js';
import { linesOf, plain } from '../shared/text.js';

// DS Medic shows a message in a box with 40 characters in 11 lines.
export const MESSAGE = { title: 28, wide: 40, lines: 11 };
export const MESSAGE_ROOM = `There is room for a title of ${MESSAGE.title} characters and a text of about ${MESSAGE.lines * MESSAGE.wide - 80}.`;
const FOR = 30 * DAY; // how long one is offered

// Refuses what does not fit on the screen of a DS.
export function checkMessage(title, text, longer = 'Make it shorter.') {
  if (!plain(title) || !plain(text)) refuse('A DS can only show plain letters: write the title and the text with them.');
  if (plain(title).length > MESSAGE.title) refuse(`For the app, the title can have ${MESSAGE.title} characters. This one has ${plain(title).length}.`);
  const lines = linesOf(plain(text), MESSAGE.wide);
  if (lines > MESSAGE.lines) refuse(`For the app, the text can have ${MESSAGE.lines} lines of ${MESSAGE.wide} characters. This one has ${lines}. ${longer}`);
}

export function nextNumber(store) {
  const next = Number(store.db.meta('news.last') || 0) + 1;
  store.db.setMeta('news.last', next);
  return next;
}

// ---- letters -----------------------------------------------------------------------------------

// who: a line of the testers' list, or a DS Medic ID.
export function writeLetter(store, who, title, text, now) {
  if (!title || !text) refuse('A message needs a title and a text.');
  checkMessage(title, text);
  store.db.run('INSERT INTO letters (id, who, at, title, text) VALUES (?, ?, ?, ?, ?)', nextNumber(store), who, now, title, text);
}
export const lettersTo = (store, ...who) =>
  store.db.all(`SELECT * FROM letters WHERE who IN (${who.map(() => '?').join(', ')}) ORDER BY id DESC`, ...who);
export const letter = (store, id) => store.db.one('SELECT * FROM letters WHERE id = ?', Number(id));
export const removeLetter = (store, id) => store.db.run('DELETE FROM letters WHERE id = ?', Number(id));

// ---- what a console is told --------------------------------------------------------------------

// A text as DS Medic reads it (src/core/online/fixes.h): lines that are joined with a
// space, and \n where a new line starts.
export const textLines = (text) => plain(text).split('\n').map((x, i, all) => `text = ${x}${i + 1 < all.length ? '\\n' : ''}`);

// The block with the message for a console, or nothing. tester: its line on the
// list, or null. A letter that was not sent yet comes first, the oldest one
// first. After that it is the newest message, in case an answer got lost.
export function messageFor(store, tester, device, now) {
  const mine = [tester?.who ?? device, device];
  const m = store.db.one('SELECT id, title, text FROM letters WHERE who IN (?, ?) AND sent IS NULL AND at > ? ORDER BY id LIMIT 1', ...mine, now - FOR)
    || store.db.one(
      `SELECT id, title, text FROM (
         SELECT id, title, text FROM news WHERE app IN ('everyone', ?) AND at > ? UNION ALL
         SELECT id, title, text FROM letters WHERE who IN (?, ?) AND at > ?) ORDER BY id DESC LIMIT 1`,
      tester ? 'testers' : 'everyone', now - FOR, ...mine, now - FOR);
  if (!m) return '';
  store.db.run('UPDATE letters SET sent = ? WHERE id = ? AND sent IS NULL', now, m.id);
  return ['', '[message]', `id = ${m.id}`, `title = ${plain(m.title).replace(/\n/g, ' ')}`, ...textLines(m.text), ''].join('\n');
}
