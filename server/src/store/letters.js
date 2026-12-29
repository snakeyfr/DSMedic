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
import { updateMessage } from './outdated.js';

// DS Medic shows a message in a box with 40 characters in 11 lines.
export const MESSAGE = { title: 28, wide: 40, lines: 11 };
export const TEXT_ROOM = MESSAGE.lines * MESSAGE.wide - 80; // about that many characters fit, because words are not split
export const MESSAGE_ROOM = `There is room for a title of ${MESSAGE.title} characters and a text of about ${TEXT_ROOM}.`;
const FOR = 30 * DAY; // how long one is offered
const NEWS_TOO = 7 * DAY; // how long news stand below the words about an update
const lines = (text) => linesOf(plain(text), MESSAGE.wide);
export const fits = (text) => lines(text) <= MESSAGE.lines;

// Refuses what does not fit on the screen of a DS.
export function checkMessage(title, text, longer = 'Make it shorter.') {
  if (!plain(title) || !plain(text)) refuse('A DS can only show plain letters: write the title and the text with them.');
  if (plain(title).length > MESSAGE.title) refuse(`For the app, the title can have ${MESSAGE.title} characters. This one has ${plain(title).length}.`);
  if (!fits(text)) refuse(`For the app, the text can have ${MESSAGE.lines} lines of ${MESSAGE.wide} characters. This one has ${lines(text)}. ${longer}`);
}

// The time in seconds, so that a message is also newer than what old versions were told about an update
// before (outdated.js). They read a number of 32 bits, which is enough until 2106.
export function nextNumber(store, now) {
  const next = Math.max(Number(store.db.meta('news.last') || 0), Math.floor(now / 1000)) + 1;
  store.db.setMeta('news.last', next);
  return next;
}

// ---- letters -----------------------------------------------------------------------------------

// who: a line of the testers' list, or a DS Medic ID.
export function writeLetter(store, who, title, text, now) {
  if (!title || !text) refuse('A message needs a title and a text.');
  checkMessage(title, text);
  store.db.run('INSERT INTO letters (id, who, at, title, text) VALUES (?, ?, ?, ?, ?)', nextNumber(store, now), who, now, title, text);
}
export const lettersTo = (store, ...who) =>
  store.db.all(`SELECT * FROM letters WHERE who IN (${who.map(() => '?').join(', ')}) ORDER BY id DESC`, ...who);
export const letter = (store, id) => store.db.one('SELECT * FROM letters WHERE id = ?', Number(id));
export const removeLetter = (store, id) => store.db.run('DELETE FROM letters WHERE id = ?', Number(id));

// ---- what a console is told --------------------------------------------------------------------

// A text as DS Medic reads it (src/core/online/fixes.h): lines that are joined with a
// space, and \n where a new line starts.
export const textLines = (text) => plain(text).split('\n').map((x, i, all) => `text = ${x}${i + 1 < all.length ? '\\n' : ''}`);

// What an old version is told about the update, with the news of the last days below it. When there is no
// room for both, the news come first, and the update the next day.
function updateAndNews(update, news, now) {
  if (!news || news.at < now - NEWS_TOO) return update;
  const text = `${update.text}\n\n${news.title}\n${news.text}`;
  if (fits(text)) return { id: Math.max(update.id, news.id), title: update.title, text };
  return news.at > now - DAY ? news : update;
}

// The message for a console: a letter that was not sent yet, the oldest one first. Then, for an old version,
// that there is an update, but not on the day of a letter: that one is sent again, in case the answer got
// lost. For the others it is the newest message again, for the same reason.
function pick(store, tester, me, now) {
  const mine = [tester?.who ?? me.device, me.device];
  const letter = (which, since) => store.db.one(`SELECT * FROM letters WHERE who IN (?, ?) AND ${which} LIMIT 1`, ...mine, now - since);
  const waiting = letter('sent IS NULL AND at > ? ORDER BY id', FOR);
  if (waiting) return waiting;
  const news = store.db.one("SELECT * FROM news WHERE app IN ('everyone', ?) AND at > ? ORDER BY id DESC LIMIT 1", tester ? 'testers' : 'everyone', now - FOR);
  const update = updateMessage(store, me.version, me.branch, now);
  if (update) return letter('sent > ? ORDER BY id DESC', DAY) || updateAndNews(update, news, now);
  const last = letter('at > ? ORDER BY id DESC', FOR);
  return !last || news?.id > last.id ? news : last;
}

// Whether it is about a request to be a tester that is still open (applicants.js): then DS Medic has a
// button to answer it.
const isQuestion = (store, m, me) =>
  m.who === me.device && Boolean(store.db.one('SELECT 1 AS x FROM applicants WHERE device = ? AND at <= ?', me.device, m.at));

// The same as a block of the answer, or nothing. me: what the hello said. tester: the console's line on the
// list, or null.
export function messageFor(store, tester, me, now) {
  const m = pick(store, tester, me, now);
  if (!m) return '';
  store.db.run('UPDATE letters SET sent = ? WHERE id = ? AND sent IS NULL', now, m.id);
  return ['', '[message]', `id = ${m.id}`, `title = ${plain(m.title).replace(/\n/g, ' ')}`, ...textLines(m.text),
    ...(isQuestion(store, m, me) ? ['answer = tester'] : []), ''].join('\n');
}
