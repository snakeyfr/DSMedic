// DS Medic server - a backup of everything that was made on the private pages,
// as one file, and putting it back.
//
// It has no reports, no files and no key: reports are other people's, files
// can be uploaded again, and the key has its own backup under Settings.
// Putting it back never deletes anything. It goes through the same functions as
// the forms, so a file that was changed by hand cannot bring in anything else.
// SPDX-License-Identifier: MIT
import { fromUtf8 } from '../shared/bytes.js';
import { DEVICE_ID, Refused, refuse } from '../shared/check.js';
import { SWITCHES } from '../shared/limits.js';
import { block, blockedLine } from '../store/blocked.js';
import { cardsOf } from '../store/cards.js';
import { whoIs } from '../store/consoles.js';
import { APP, saveNews, saveTip } from '../store/extras.js';
import { FEATURES, STATES, changeTester, putTester } from '../store/testers.js';

const KIND = 'DS Medic server backup';

export function backupOf(store, now) {
  const metas = (names) => Object.fromEntries(names.map((k) => [k, store.db.meta(k)]).filter(([, v]) => v !== null));
  return {
    kind: KIND, version: 1, made: new Date(now).toISOString(),
    testers: store.db.all('SELECT who, name, gets, at FROM testers ORDER BY at').map((t) =>
      ({ ...t, gets: t.gets?.split(' ').filter(Boolean) ?? null, cards: cardsOf(store, t.who).filter((x) => x.state === 'in').map((x) => x.device) })),
    blocked: store.db.all('SELECT who, why, at FROM blocked ORDER BY at'),
    tips: store.db.all('SELECT section, words, title, text, at FROM tips ORDER BY id'),
    news: store.db.all('SELECT id, title, text, site, app, at FROM news ORDER BY id'),
    settings: metas([...Object.keys(SWITCHES).map((k) => 'on.' + k), ...Object.keys(FEATURES).map((k) => 'feature.' + k)]),
    lastMessage: Number(store.db.meta('news.last') || 0),
  };
}

// ---- putting it back -------------------------------------------------------------------------------

const text = (v, most) => (typeof v === 'string' ? v.slice(0, most) : '');
const list = (v) => (Array.isArray(v) ? v.filter((x) => x && typeof x === 'object').slice(0, 1000) : []);
const time = (v, now) => (Number.isInteger(v) && v > 0 && v <= now ? v : now);

function read(bytes) {
  let b = null;
  try {
    b = JSON.parse(fromUtf8(bytes));
  } catch {
    // not JSON at all
  }
  return b?.kind === KIND && b.version === 1 ? b : refuse('That is not a backup from this page.');
}

async function putTesters(store, from, now) {
  let n = 0;
  for (const t of list(from)) {
    const who = whoIs(store, text(t.who, 40));
    if (!who || blockedLine(store, who)) continue;
    const old = store.db.one('SELECT 1 AS x FROM testers WHERE who = ?', who);
    const [card] = Array.isArray(t.cards) ? t.cards.filter((x) => DEVICE_ID.test(x)) : [];
    if (!old) await putTester(store, who, text(t.name, 60), time(t.at, now), card);
    changeTester(store, who, text(t.name, 60), Array.isArray(t.gets) ? t.gets.filter((x) => Object.hasOwn(FEATURES, x)) : null);
    n += old ? 0 : 1;
  }
  return n;
}

async function putBlocked(store, from, now) {
  let n = 0;
  for (const b of list(from)) {
    const who = whoIs(store, text(b.who, 40));
    if (!who || blockedLine(store, who)) continue;
    await block(store, who, text(b.why, 200), time(b.at, now));
    n++;
  }
  return n;
}

// Tips and news that are not here yet. One that does not fit any more is left out.
function putTexts(store, table, from, save, now) {
  let n = 0;
  for (const x of list(from)) {
    const [title, body] = [text(x.title, 80), text(x.text, 2000)];
    if (store.db.one(`SELECT 1 AS x FROM ${table} WHERE title = ? AND text = ?`, title, body)) continue;
    try {
      save({ ...x, title, text: body }, time(x.at, now));
      n++;
    } catch (e) {
      if (!(e instanceof Refused)) throw e;
    }
  }
  return n;
}
const putTips = (store, from, now) => putTexts(store, 'tips', from, (t, at) =>
  saveTip(store, { section: text(t.section, 12), words: text(t.words, 120), title: t.title, text: t.text }, at), now);
const putNews = (store, from, now) => putTexts(store, 'news', from, (x, at) =>
  saveNews(store, { title: x.title, text: x.text, site: x.site === 1, app: Object.hasOwn(APP, x.app) ? x.app : 'nobody' }, at), now);

function putSettings(store, from) {
  for (const k of Object.keys(SWITCHES)) if (['0', '1'].includes(from?.['on.' + k])) store.db.setMeta('on.' + k, from['on.' + k]);
  for (const k of Object.keys(FEATURES)) if (Object.hasOwn(STATES, from?.['feature.' + k] ?? '')) store.db.setMeta('feature.' + k, from['feature.' + k]);
}

// What it put back: { testers, blocked, tips, news }, how many of each were not here.
export async function putBack(store, bytes, now) {
  const b = read(bytes);
  // consoles remember the highest number that they showed, so the numbers go on above it
  const last = Number.isInteger(b.lastMessage) && b.lastMessage > 0 && b.lastMessage < 2 ** 32 ? b.lastMessage : 0;
  store.db.setMeta('news.last', Math.max(last, Number(store.db.meta('news.last') || 0)));
  const blocked = await putBlocked(store, b.blocked, now);
  const testers = await putTesters(store, b.testers, now);
  const done = { testers, blocked, tips: putTips(store, b.tips, now), news: putNews(store, b.news, now) };
  putSettings(store, b.settings);
  return done;
}
