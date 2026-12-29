// DS Medic server, private pages: everything about one console, and the search.
//
// A console goes by its DS Medic ID here, because every console has one.
// SPDX-License-Identifier: MIT
import { DEVICE_ID, refuse } from '../shared/check.js';
import { html } from '../shared/html.js';
import { whoIs } from '../store/consoles.js';
import { sectionName } from '../store/extras.js';
import { MESSAGE, MESSAGE_ROOM, letter, lettersTo, removeLetter, writeLetter } from '../store/letters.js';
import { feedbackCards } from './feedback.js';
import { ago, area, badge, button, facts, field, form, found, hidden, many, notHere, show, table, when } from './pieces.js';
import { REPORT_HEAD, readReports, reportRows, standing, whoOf } from './reports.js';

// ---- messages to one console -----------------------------------------------------------------------

// who: a line of the testers' list, or a DS Medic ID.
export function letterPart(c, who, name) {
  const all = lettersTo(c.store, who);
  return html`<h2 id="letters">Send a message</h2>
${form(c, 'letter', html`${hidden({ to: who })}
${field(c, 'title', 'Title', { maxlength: MESSAGE.title, required: true, autocomplete: 'off' })}
${area(c, 'text', 'Text', { rows: 5, most: 600, hint: `Only ${name} gets it: DS Medic shows it once, the next time it goes online, if Unlocked features is on in its settings. ${MESSAGE_ROOM}` })}
<button>Send</button>`, 'card form')}
${all.map((x) => html`<article class="card"><p><b>${x.title}</b> <span class="quiet">${x.sent ? html`sent to the console ${ago(x.sent, c.now)}` : html`waits since ${ago(x.at, c.now)}`}</span></p>
<p class="said">${x.text}</p>
${button(c, 'letter-delete', 'Delete', { id: x.id }, 'small bad')}</article>`)}`;
}
// The page of the console that a letter is for.
const homeOf = (store, who) =>
  (store.db.one('SELECT 1 AS x FROM testers WHERE who = ?', who) ? '/admin/testers/' : '/admin/consoles/') + who + '#letters';

// ---- what changed from one report to the next ------------------------------------------------------

const problemsIn = (r) => new Set(JSON.parse(r.problems).map((p) => `${sectionName(p[0])}: ${p[2]}`));
function changes(rows) {
  const out = [];
  for (let i = 0; i + 1 < rows.length; i++) { // the newest first
    const [now, before] = [problemsIn(rows[i]), problemsIn(rows[i + 1])];
    const [came, went] = [[...now].filter((x) => !before.has(x)), [...before].filter((x) => !now.has(x))];
    if (came.length + went.length) out.push({ r: rows[i], came, went });
  }
  return out;
}
const changeCard = (c, { r, came, went }) => html`<article class="card"><p><a href="/admin/reports/${r.id}">${r.id}</a> <span class="quiet">${ago(r.at, c.now)}</span></p>
<table class="lines">${came.map((x) => html`<tr><td>${badge('warn', 'New')}</td><td>${x}</td></tr>`)}${
  went.map((x) => html`<tr><td>${badge('pass', 'Gone')}</td><td>${x}</td></tr>`)}</table></article>`;

// ---- the page of a console -------------------------------------------------------------------------

function consolePage(c, id) {
  const { store } = c;
  const device = id.toUpperCase();
  if (!DEVICE_ID.test(device)) return notHere(c, `${id} is no DS Medic ID.`);
  const rows = store.db.all('SELECT * FROM reports WHERE device = ? ORDER BY n DESC LIMIT 30', device);
  const [last] = rows;
  if (!last) {
    const listed = store.db.one('SELECT who FROM testers WHERE who = ? OR who IN (SELECT who FROM cards WHERE device = ?)', device, device);
    return listed ? `/admin/testers/${listed.who}` : notHere(c, `There is no report from ${device}. It may have been deleted.`);
  }
  const all = store.db.one('SELECT count(*) AS n, min(at) AS first FROM reports WHERE device = ?', device);
  const others = last.serial ? store.db.all('SELECT DISTINCT device FROM reports WHERE serial = ? AND device <> ?', last.serial, device) : [];
  const versions = [...new Set(rows.map((r) => r.version))];
  const tester = store.db.one('SELECT who FROM testers WHERE who = ? OR who = ?', last.serial, device);
  const differs = changes(rows);
  return show(whoOf(last), html`<h1>${last.model} ${found(last)}</h1>
<p class="quiet">Everything that this console sent. "Delete my data" in the app deletes all of it.</p>
${standing(c, last)}
${facts([
    ['Serial number', last.serial && html`<code>${last.serial}</code>`], ['DS Medic ID', html`<code>${device}</code>`],
    ['Motherboard', last.board], ['System version', last.sysver], ['Flashcart', last.flashcart],
    ['DS Medic', versions.join(', ')], ['Reports', `${many(all.n, 'report')}, the first one on ${when(all.first)} UTC`],
    ['Also as', others.length > 0 && html`${others.map((x) => html`<a href="/admin/consoles/${x.device}"><code>${x.device}</code></a> `)}<span class="quiet more">The same serial
number with another DS Medic ID: another memory card, or somebody who only types the number.</span>`],
  ])}
<h2>Reports</h2>
${table(REPORT_HEAD, reportRows(c, rows), '')}
${rows.length > 1 && html`<h2>What changed</h2>
${differs.length ? differs.slice(0, 10).map((x) => changeCard(c, x)) : html`<p class="quiet">Nothing: all of them found the same.</p>`}`}
${letterPart(c, tester ? tester.who : device, 'this console')}`, { ...c, here: '/reports' });
}

// ---- the search ------------------------------------------------------------------------------------

function searchPage(c) {
  const { store, url } = c;
  const q = (url.searchParams.get('q') || '').trim().slice(0, 60);
  const who = q && whoIs(store, q);
  const has = (columns) => `instr(lower(${columns.map((x) => `ifnull(${x}, '')`).join(" || ' ' || ")}), lower(?)) > 0`;
  const testers = q ? store.db.all(`SELECT * FROM testers WHERE who = ? OR ${has(['who', 'name'])} LIMIT 20`, who, q) : [];
  const blocked = q ? store.db.all(`SELECT * FROM blocked WHERE who = ? OR ${has(['who', 'why'])} LIMIT 20`, who, q) : [];
  const reports = q ? readReports(store, `WHERE id = ? OR serial = ? OR device = ? OR ${has(['model', 'serial', 'device', 'board', 'sysver', 'flashcart', 'version'])}
    ORDER BY n DESC LIMIT 20`, q.toUpperCase(), who, who, q) : [];
  const feedback = q ? store.db.all(`SELECT * FROM feedback WHERE id = ? OR ${has(['text', 'model', 'note'])} ORDER BY n DESC LIMIT 20`, q.toUpperCase(), q) : [];
  const nothing = !testers.length && !blocked.length && !reports.length && !feedback.length;
  return show('Search', html`<h1>${q ? `Search: ${q}` : 'Search'}</h1>
${nothing && html`<p class="quiet">${q ? 'Nothing found.' : 'Type a serial number, a DS Medic ID, the ID of a report or a message, a name, or a word.'}</p>`}
${testers.length > 0 && html`<h2>Testers</h2>${table(['Name', 'Console', 'Last online'], testers.map((t) => [
    html`<a class="name" href="/admin/testers/${t.who}"><b>${t.name || 'No name yet'}</b></a>`, html`<code>${t.who}</code>`, t.seen ? ago(t.seen, c.now) : 'not yet']), '')}`}
${blocked.length > 0 && html`<h2>Blocked</h2>${table(['Console', 'Why', 'Blocked'], blocked.map((b) => [
    html`<a href="/admin/blocked"><code>${b.who}</code></a>`, b.why || '-', ago(b.at, c.now)]), '')}`}
${reports.length > 0 && html`<h2>Reports</h2>${table(REPORT_HEAD, reportRows(c, reports), '')}`}
${feedback.length > 0 && html`<h2>Feedback</h2>${feedbackCards(c, feedback)}`}`, { ...c, here: null });
}

export const pages = { '/search': searchPage };
export const one = { consoles: consolePage };
export const actions = {
  letter({ store, get, now }) {
    const to = get('to').toUpperCase();
    const t = store.db.one('SELECT name FROM testers WHERE who = ?', to);
    if (!t && !DEVICE_ID.test(to)) refuse(`${to} is not on the list any more.`);
    writeLetter(store, to, get('title'), get('text'), now);
    store.db.did(`Wrote a message to ${t?.name || to}`, now);
    return { to: homeOf(store, to), text: 'The console gets it the next time it goes online.' };
  },
  'letter-delete'({ store, get, now, back }) {
    const x = letter(store, get('id'));
    if (x) {
      removeLetter(store, x.id);
      store.db.did('Deleted a message to a console', now);
    }
    return { to: x ? homeOf(store, x.who) : back('/admin'), text: 'Deleted.' };
  },
};
