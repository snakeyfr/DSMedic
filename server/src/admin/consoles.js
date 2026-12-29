// DS Medic server, private pages: everything about one console with all of its reports, and the search.
// SPDX-License-Identifier: MIT
import { DEVICE_ID, SERIAL, refuse } from '../shared/check.js';
import { html } from '../shared/html.js';
import { withoutNote } from '../shared/text.js';
import { applicant } from '../store/applicants.js';
import { isSerial, ownerOf, whoIs } from '../store/consoles.js';
import { sectionName } from '../store/extras.js';
import { MESSAGE, MESSAGE_ROOM, letter, lettersTo, removeLetter, writeLetter } from '../store/letters.js';
import { applicantCard } from './applicants.js';
import { feedbackCards } from './feedback.js';
import { PER_PAGE, address, ago, area, badge, button, facts, field, form, found, hidden, many, notHere, show, table, when } from './pieces.js';
import { CONSOLE_HEAD, consoleRows, countOf, deleteChosen, devicesOf, readConsoles, reportId, reportsOf, standing, withPicks } from './reports.js';

// ---- messages to one console -----------------------------------------------------------------------

// who: a line of the testers' list, or a DS Medic ID. cards: other DS Medic IDs of the same console, to show their letters.
export function letterPart(c, who, name, cards = []) {
  const all = lettersTo(c.store, who, ...cards);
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

// The first problem of a report as the console wrote it, a failure before a warning, and how many more there are.
function problemWords(r) {
  const lines = JSON.parse(r.body).results.flatMap((x) => x.lines.map(([status, text]) => ({ status, text: `${sectionName(x.id)}: ${text}` })));
  const all = ['FAIL', 'WARN'].flatMap((status) => lines.filter((x) => x.status === status));
  return all.length > 0 && html` <span class="quiet more">${all[0].text}${all.length > 1 && ` and ${all.length - 1} more`}</span>`;
}
function reportRows(c, rows, cards) {
  return rows.map((r) => [
    html`<a class="name" href="/admin/reports/${r.id}"><b>${when(r.at)}</b></a> <span class="quiet more">${r.id}${r.mode && `, ${r.mode}`}</span>`,
    html`${found(r)}${problemWords(r)}`, r.version, ago(r.at, c.now), ...(cards ? [html`<code>${r.device}</code>`] : [])]);
}

// id: a serial number or a DS Medic ID. Both show the same page when they belong together.
function consolePage(c, id) {
  const { store, url } = c;
  const given = id.toUpperCase();
  if (!DEVICE_ID.test(given) && !SERIAL.test(given)) return notHere(c, `${id} is no serial number and no DS Medic ID.`);
  const who = ownerOf(store, given);
  const [last] = reportsOf(store, who, 'ORDER BY n DESC LIMIT 1');
  if (!last) {
    const listed = store.db.one('SELECT who FROM testers WHERE who = ? OR who IN (SELECT who FROM cards WHERE device = ?)', given, given);
    return listed ? `/admin/testers/${listed.who}` : notHere(c, `There is no report from ${given}. It may have been deleted.`);
  }
  const before = Number(url.searchParams.get('before')) || Number.MAX_SAFE_INTEGER;
  const rows = reportsOf(store, who, `AND n < ? ORDER BY n DESC LIMIT ${PER_PAGE + 1}`, before);
  const [more, all] = [rows.length > PER_PAGE, countOf(store, who)];
  const cards = devicesOf(store, who);
  const versions = [...new Set(rows.map((r) => r.version))];
  const tester = store.db.one('SELECT who FROM testers WHERE who = ? OR who = ?', who, last.device);
  const asks = cards.map((x) => applicant(store, x)).filter(Boolean);
  const differs = changes(rows);
  if (more) rows.pop();
  return show(who, html`<h1><code>${who}</code> ${found(last)}</h1>
<p class="quiet">${last.model}. Everything that this console sent. "Delete my data" in the app deletes all of it.</p>
${standing(c, { ...last, serial: isSerial(who) ? who : null })}
${asks.length > 0 && html`<h2>Would like to be a tester</h2>${asks.map((a) => applicantCard(c, a))}`}
<h2>${many(all, 'report')}</h2>
${table(['Report', 'Found', 'DS Medic', 'Sent', ...(cards.length > 1 ? ['DS Medic ID'] : [])],
    withPicks(reportRows(c, rows, cards.length > 1), 'id', rows.map((r) => r.id)), '')}
<div class="choices">${deleteChosen(c, 'delete-chosen', 'Delete the chosen ones')}
${button(c, 'delete-consoles', `Delete all ${all}`, { who }, 'small bad')}</div>
${more && html`<p><a class="button" href="${address(`/admin/consoles/${who}`, { before: rows[rows.length - 1].n })}">Older reports</a></p>`}
${facts([
    ['Serial number', isSerial(who) && html`<code>${who}</code>`],
    ['DS Medic ID', html`${cards.map((x) => html`<div><code>${x}</code></div>`)}${cards.length > 1 && html`<span class="quiet">More than one: other memory cards of this
console, or somebody who only types its number.</span>`}`],
    ['Console', last.model], ['Motherboard', last.board], ['System version', last.sysver], ['Flashcart', last.flashcart], ['DS Medic', versions.join(', ')],
  ])}
${rows.length > 1 && html`<h2>What changed</h2>
${differs.length ? differs.slice(0, 10).map((x) => changeCard(c, x)) : html`<p class="quiet">Nothing: all of them found the same.</p>`}`}
${letterPart(c, tester ? tester.who : last.device, cards.length > 1 ? `the DS Medic ID ${tester ? tester.who : last.device}` : 'this console', cards)}`, { ...c, here: '/reports' });
}

// ---- the search ------------------------------------------------------------------------------------

function searchPage(c) {
  const { store, url } = c;
  const q = (url.searchParams.get('q') || '').trim().slice(0, 60);
  const who = q && whoIs(store, q);
  const has = (columns) => `instr(lower(${columns.map((x) => `ifnull(${x}, '')`).join(" || ' ' || ")}), lower(?)) > 0`;
  const testers = q ? store.db.all(`SELECT * FROM testers WHERE who = ? OR ${has(['who', 'name'])} LIMIT 20`, who, q) : [];
  const blocked = q ? store.db.all(`SELECT * FROM blocked WHERE who = ? OR ${has(['who', 'why'])} LIMIT 20`, who, q) : [];
  const report = reportId(q);
  const consoles = q ? readConsoles(store, `WHERE who IN (SELECT who FROM sent WHERE n IN (SELECT n FROM reports
    WHERE id = ? OR serial = ? OR device = ? OR ${has(['model', 'serial', 'device', 'board', 'sysver', 'flashcart', 'version'])})) ORDER BY n DESC LIMIT 20`, report, who, who, q) : [];
  const feedback = q ? store.db.all(`SELECT * FROM feedback WHERE id = ? OR ${has(['text', 'model', 'note'])} ORDER BY n DESC LIMIT 20`, withoutNote(q).toUpperCase(), q) : [];
  const nothing = !testers.length && !blocked.length && !consoles.length && !feedback.length;
  return show('Search', html`<h1>${q ? `Search: ${q}` : 'Search'}</h1>
${nothing && html`<p class="quiet">${q ? 'Nothing found.' : 'Type a serial number, a DS Medic ID, the ID of a report or a message, a name, or a word.'}</p>`}
${testers.length > 0 && html`<h2>Testers</h2>${table(['Name', 'Console', 'Last online'], testers.map((t) => [
    html`<a class="name" href="/admin/testers/${t.who}"><b>${t.name || 'No name yet'}</b></a>`, html`<code>${t.who}</code>`, t.seen ? ago(t.seen, c.now) : 'not yet']), '')}`}
${blocked.length > 0 && html`<h2>Blocked</h2>${table(['Console', 'Why', 'Blocked'], blocked.map((b) => [
    html`<a href="/admin/blocked"><code>${b.who}</code></a>`, b.why || '-', ago(b.at, c.now)]), '')}`}
${consoles.length > 0 && html`<h2>Consoles with reports</h2>
${report && html`<p>This is the report <a href="/admin/reports/${report}">${report}</a>.</p>`}
${table(CONSOLE_HEAD, consoleRows(c, consoles), '')}`}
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
