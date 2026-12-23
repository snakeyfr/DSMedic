// DS Medic server - what whoever runs the server adds on the admin page: news
// for the website and for DS Medic, tips for Repair Mode, and files. A file can
// be a download on the website, and also be offered in DS Medic under Install
// Tools.
// SPDX-License-Identifier: MIT
import { digest, hex } from './bytes.js';
import { Refused } from './check.js';
import { LIMITS, day } from './limits.js';
import { fixesList, toolFile, tools, toolsList } from './lists.js';
import { textLines } from './testers.js';
import { linesOf, plain } from './text.js';

const refuse = (why) => {
  throw new Refused(400, why);
};
const count = (store, table) => store.one(`SELECT count(*) AS n FROM ${table}`).n;

// ---- news --------------------------------------------------------------------------------------

export const APP = { nobody: 'Not in the app', testers: 'Testers', everyone: 'Everyone' };

// DS Medic shows a message in a box with 40 characters in 11 lines.
export const MESSAGE = { title: 28, wide: 40, lines: 11 };

export const siteNews = (store) => store.all('SELECT id, at, title, text FROM news WHERE site = 1 ORDER BY id DESC LIMIT 3');

// id: of the ones to change, or empty for new ones.
export function saveNews(store, { id, title, text, site, app }, now) {
  if (!title || !text) refuse('News need a title and a text.');
  if (!Object.hasOwn(APP, app)) refuse('Choose who gets it in the app.');
  if (!site && app === 'nobody') refuse('Choose where it is shown: on the website, in the app, or both.');
  if (app !== 'nobody') {
    if (!plain(title) || !plain(text)) refuse('A DS can only show plain letters: write the title and the text with them.');
    if (plain(title).length > MESSAGE.title) refuse(`For the app, the title can have ${MESSAGE.title} characters. This one has ${plain(title).length}.`);
    const lines = linesOf(plain(text), MESSAGE.wide);
    if (lines > MESSAGE.lines) refuse(`For the app, the text can have ${MESSAGE.lines} lines of ${MESSAGE.wide} characters. This one has ${lines}. Make it shorter, or put it on the website only.`);
  }
  if (id) {
    store.sql.exec('UPDATE news SET title = ?, text = ?, site = ?, app = ? WHERE id = ?', title, text, site ? 1 : 0, app, Number(id));
    return;
  }
  const next = Number(store.meta('news.last') || 0) + 1; // consoles remember which one they showed, so none is used twice
  store.setMeta('news.last', next);
  store.sql.exec('INSERT INTO news VALUES (?, ?, ?, ?, ?, ?)', next, now, title, text, site ? 1 : 0, app);
}

export const removeNews = (store, id) => store.sql.exec('DELETE FROM news WHERE id = ?', Number(id));

// ---- tips for Repair Mode ----------------------------------------------------------------------

// The checks a tip can be for (src/core/online/fixes.h).
export const SECTIONS = {
  '*': 'Any check', nand: 'NAND', storage: 'SD card', speed: 'Storage speed', firmware: 'Firmware', power: 'Battery and power', clock: 'Clock',
  memory: 'Memory', touch: 'Touch screen', input: 'Buttons', display: 'Screens', audio: 'Sound', camera: 'Cameras', wifi: 'Wi-Fi',
  network: 'Network', setup: 'Homebrew setup', slots: 'Game slots', extra: 'More Tests',
};

export function saveTip(store, { id, section, words, title, text }, now) {
  [words, title, text] = [words, title, text].map((x) => plain(x));
  if (!Object.hasOwn(SECTIONS, section)) refuse('Choose the check that this tip is for.');
  if (!title || !text) refuse('A tip needs a title and a text.');
  if (section === '*' && !words) refuse('A tip for any check needs words from the result, or it would be shown for everything.');
  if (words.length > 120) refuse('These are too many words from the result.');
  if (title.length > 36) refuse(`The title can have 36 characters. This one has ${title.length}.`);
  if (text.length > 300 || linesOf(text, 40) > 9) refuse(`The text can have 9 lines of 40 characters. This one has ${linesOf(text, 40)}.`);
  if (!id && count(store, 'tips') >= LIMITS.ownTips) refuse(`There is room for ${LIMITS.ownTips} tips. Delete one first.`);
  store.sql.exec('INSERT OR REPLACE INTO tips VALUES (?, ?, ?, ?, ?, ?)', id ? Number(id) : null, now, section, words.replace(/\n/g, ' '), title.replace(/\n/g, ' '), text);
}

export const removeTip = (store, id) => store.sql.exec('DELETE FROM tips WHERE id = ?', Number(id));

// The fixes list for consoles: own tips come first, because the first one that
// fits wins.
export function fixesFor(store) {
  const list = fixesList();
  const own = store.all('SELECT * FROM tips ORDER BY id DESC');
  if (!own.length) return list;
  const at = list.indexOf('\n[fix]\n') + 1;
  const newest = day(Math.max(...own.map((t) => t.at)));
  const blocks = own.map((t) => ['[fix]', `section = ${t.section}`, ...(t.words ? [`contains = ${t.words}`] : []), `title = ${t.title}`, ...textLines(t.text), '', ''].join('\n'));
  return list.slice(0, at).replace(/^(updated = )(\S+)/m, (_, k, date) => k + (newest > date ? newest : date)) + blocks.join('') + list.slice(at);
}

// The title of the tip that Repair Mode shows for a problem of store.js, or
// null (as dm_fixes_find in src/core/online/fixes.c does it).
export function tipFor(list, section, status, line) {
  let best = null;
  for (const t of list) {
    if (!t.status.includes(status) || (t.section !== '*' && t.section !== section)) continue;
    if (t.words.length && !t.words.some((w) => line.toLowerCase().includes(w))) continue;
    const score = (t.words.length ? 2 : 0) + (t.section === '*' ? 0 : 1);
    if (!best || score > best.score) best = { score, title: t.title };
  }
  return best?.title ?? null;
}
export const readTips = (text) =>
  text.split(/^\[fix\]$/m).slice(1).map((b) => {
    const get = (k) => new RegExp(`^${k}\\s*=\\s*(.*)$`, 'm').exec(b)?.[1].trim() || '';
    return {
      section: get('section').toLowerCase() || '*', title: get('title'),
      status: /any|\*/i.test(get('status')) ? ['WARN', 'FAIL'] : get('status').toUpperCase().split(/[ ,|]+/).filter(Boolean).concat(get('status') ? [] : ['WARN', 'FAIL']),
      words: get('contains').toLowerCase().split('|').map((w) => w.trim().replace(/\d+(?:[.,:]\d+)*/g, '#')).filter(Boolean),
    };
  });

// Words of a problem that a tip can look for: its longest part without a
// number, because the numbers differ from console to console.
export const wordsOf = (line) => line.split('#').map((x) => x.replace(/^[^\w]+|[^\w)]+$/g, '')).sort((a, b) => b.length - a.length)[0].slice(0, 60);

// ---- files -------------------------------------------------------------------------------------

export const ownFile = (store, name) => store.one('SELECT * FROM uploads WHERE name = ?', name);
export const siteFiles = (store) => store.all('SELECT name, at, about, size FROM uploads WHERE site = 1 ORDER BY at DESC');

// The consoles that a tool can be for (src/core/online/tools.h).
export const CONSOLES = { any: 'Every console', dsi: 'DSi and DSi XL only', ds: 'DS and DS Lite only' };

// A place on the card that DS Medic installs to (dm_tool_path_ok in src/core/online/tools.c).
export const pathOk = (p) =>
  p.length < 96 && /^(\/[A-Za-z0-9_+-][A-Za-z0-9._+-]*)+$/.test(p) && !/^\/(dsmedic|sys|title|ticket|shared1|shared2|import|tmp|progress)(\/|$)/i.test(p);

// old: the name of the one to change. It keeps its file when there are no bytes.
export async function addFile(store, { name = '', bytes, old, about, site, tool }, now) {
  const before = old ? ownFile(store, old) : null;
  name = bytes ? plain(name).split(/[\\/]/).pop().replace(/[^A-Za-z0-9._+-]+/g, '_').replace(/^[._]+/, '').slice(-60) : before?.name;
  if (!name) refuse('Choose a file first.');
  if (!about) refuse('Say in a few words what it is.');
  if (toolFile(name)) refuse(`${name} is the name of a file that DS Medic already offers. Give yours another name.`);
  if (!before && !ownFile(store, name) && count(store, 'uploads') >= LIMITS.ownFiles) refuse(`There is room for ${LIMITS.ownFiles} files. Delete one first.`);
  if (bytes && store.sql.databaseSize + bytes.length >= LIMITS.storage) refuse('The storage is full.');
  if (tool) {
    if (!tool.title) refuse('Give it a name for the app.');
    // as a DS can show it, each in one line
    const [title, words] = [tool.title, tool.about].map((x) => plain(x).replace(/\n/g, ' '));
    if (!title || !words) refuse('A DS can only show plain letters: write the name in the app, and what it is, with them.');
    tool = { ...tool, title, about: words };
    if (!Object.hasOwn(CONSOLES, tool.console)) refuse('Choose which consoles it is for.');
    if (!pathOk(tool.install)) refuse('Say where on the card it goes, for example /roms/nds/MyApp.nds. DS Medic keeps out of its own folder and the system folders.');
    if (title.length > 38) refuse(`The name in the app can have 38 characters. This one has ${title.length}.`);
    // the box in the app has 6 lines: for this, the size, and what it does to the NAND
    if (words.length > 190 || linesOf(words, 39) > 4) refuse('What it is can have 4 lines of 39 characters in the app. Make it shorter.');
    const others = store.one('SELECT count(*) AS n FROM uploads WHERE tool IS NOT NULL AND name <> ?', name).n;
    if (others >= LIMITS.ownTools) refuse(`Install Tools has room for ${LIMITS.ownTools} of your files.`);
  } else if (!site) refuse('Choose where it is offered: on the website, in the app, or both.');
  const f = bytes ? { size: bytes.length, sha1: hex(await digest('SHA-1', bytes)) } : before;
  if (bytes) store.keep(f, bytes);
  if (before) store.sql.exec('DELETE FROM uploads WHERE name = ?', old);
  store.sql.exec('INSERT OR REPLACE INTO uploads VALUES (?, ?, ?, ?, ?, ?, ?)', name, now, about, f.size, f.sha1, site ? 1 : 0, tool ? JSON.stringify(tool) : null);
  store.clearOut();
  return name;
}

export function removeFile(store, name) {
  store.sql.exec('DELETE FROM uploads WHERE name = ?', name);
  store.clearOut();
}

const ownTools = (store) => store.all('SELECT * FROM uploads WHERE tool IS NOT NULL ORDER BY at').map((f) => ({ ...f, tool: JSON.parse(f.tool) }));
export const someTools = (store) => tools.some((f) => store.has(f)) || ownTools(store).length > 0;
export const ownTool = (store, name) => ownTools(store).find((f) => f.name === name) || null;

// The tools list for consoles, with the own ones at the end.
export function toolsFor(store) {
  const own = ownTools(store).map(({ name, size, sha1, tool: t }) => ['', '[tool]',
    `id = own-${sha1.slice(0, 8)}`, `name = ${t.title}`, `file = ${name}`, `size = ${size}`, `sha1 = ${sha1}`,
    `install = ${t.install}`, `console = ${t.console}`, `nand = ${t.nand ? 'yes' : 'no'}`, `about = ${t.about}`, ''].join('\n'));
  return toolsList((f) => store.has(f)) + own.join('');
}
