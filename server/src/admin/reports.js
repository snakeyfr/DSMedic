// DS Medic server, private pages: the diagnostics reports.
//
// What is in them came from strangers' consoles: html`` escapes it all.
// SPDX-License-Identifier: MIT
import { DEVICE_ID, SERIAL, refuse } from '../shared/check.js';
import { html } from '../shared/html.js';
import { withoutNote } from '../shared/text.js';
import { IN, cardsOf } from '../store/cards.js';
import { BY_CONSOLE, isSerial, ownerOf } from '../store/consoles.js';
import { SECTIONS, sectionName, tipSection } from '../store/extras.js';
import { deleteReports } from '../store/inbox.js';
import { PER_PAGE, address, ago, badge, button, facts, found, hidden, many, notHere, num, search, show, table, tabs, when } from './pieces.js';

// ---- pieces that other pages use too -------------------------------------------------------------

export const testerLink = (t) => html`<a class="tester" href="/admin/testers/${t.who}">${t.name || 'Tester'}</a>`;

// Whether a report names a tester's serial number, but comes from another
// console, or another memory card, than the one that is in (store/cards.js).
export function isStranger(store, t, r) {
  const cards = t.who === r.device ? [] : cardsOf(store, t.who);
  return cards.length > 0 && !cards.some((x) => x.device === r.device && x.state === IN);
}

function testerCell(c, r, testers, blocked) {
  const t = testers.get(r.serial) || testers.get(r.device);
  if (blocked.has(r.serial) || blocked.has(r.device)) return html`<a href="/admin/blocked">Blocked</a>`;
  if (!t) return button(c, 'tester-add', 'Make tester', { who: r.id }, 'small plain');
  return html`${testerLink(t)}${isStranger(c.store, t, r) && html` <span class="quiet more">not its console</span>`}`;
}

// One line for each console, however many reports it sent. (store/consoles.js has the columns.)
// rest: what follows FROM consoles.
export const readConsoles = (store, rest, ...args) => store.db.all(`${BY_CONSOLE} SELECT * FROM consoles ${rest}`, ...args);
export const CONSOLE_HEAD = ['Console', 'Reports', 'The newest one', 'DS Medic', 'Sent', 'Tester'];
export function consoleRows(c, rows) {
  const testers = new Map(c.store.db.all('SELECT who, name FROM testers').map((t) => [t.who, t]));
  const blocked = new Set(c.store.db.all('SELECT who FROM blocked').map((b) => b.who));
  return rows.map((r) => [
    html`<a class="name" href="/admin/consoles/${r.who}"><b><code>${r.who}</code></b></a> <span class="quiet more">${[r.model, r.board, r.sysver].filter(Boolean).join(', ')}</span>`,
    html`<a href="/admin/consoles/${r.who}">${many(r.reports, 'report')}</a>`,
    html`<a class="plain" href="/admin/reports/${r.id}">${found(r)}</a>`, r.version, ago(r.at, c.now),
    testerCell(c, { ...r, serial: isSerial(r.who) ? r.who : null }, testers, blocked)]);
}

// All reports of one console. Its number is the argument.
const OF_CONSOLE = `n IN (${BY_CONSOLE} SELECT n FROM sent WHERE who = ?)`;
export const reportsOf = (store, who, rest, ...args) => store.db.all(`SELECT * FROM reports WHERE ${OF_CONSOLE} ${rest}`, who, ...args);
// The DS Medic IDs that they came with: one for each memory card.
export const devicesOf = (store, who) =>
  store.db.all(`${BY_CONSOLE} SELECT device, max(n) FROM sent WHERE who = ? GROUP BY device ORDER BY 2 DESC`, who).map((r) => r.device);
export const countOf = (store, who) => store.db.one(`SELECT count(*) AS n FROM reports WHERE ${OF_CONSOLE}`, who).n;

// What was typed, when it is the ID of a report. Else null.
export function reportId(typed) {
  const id = withoutNote(typed).trim().toUpperCase();
  return /^DM-[2-9A-Z]{4}-[2-9A-Z]{4}$/.test(id) ? id : null;
}

// Rows with a box to tick, and the button for the ticked ones.
export const withPicks = (rows, name, values) => rows.map(([first, ...cells], i) =>
  [html`<div class="pick"><input type="checkbox" form="pick" name="${name}" value="${values[i]}" aria-label="Choose ${values[i]}"><div>${first}</div></div>`, ...cells]);
export const deleteChosen = (c, act, text) =>
  html`<form method="post" action="/admin/do" id="pick" class="under-rows">${hidden({ token: c.token, act })}<button class="small bad">${text}</button></form>`;

// ---- the list --------------------------------------------------------------------------------------

// Which consoles: a condition for the columns of "consoles".
const ONLY = {
  '': ['All', null],
  problems: ['With problems', 'fails + warns > 0'], // in the newest one: what was repaired is gone
  dsi: ['With a serial number', "instr(who, '-') = 0"],
  ds: ['Without one', "instr(who, '-') > 0"],
  testers: ['Testers', '(who IN (SELECT who FROM testers) OR device IN (SELECT who FROM testers))'],
};
const HAS = 'EXISTS (SELECT 1 FROM json_each(reports.problems) p WHERE';
const all = (conditions) => conditions.map((x) => x[0]).join(' AND ');

// The condition for the reports that were searched: with an ID, a serial number, or a word.
function searched(q) {
  const up = q.toUpperCase();
  if (DEVICE_ID.test(up)) return ['device = ?', up];
  if (SERIAL.test(up)) return ['serial = ?', up];
  return [`instr(lower(model || ' ' || ifnull(serial, '') || ' ' || ifnull(board, '') || ' ' || ifnull(sysver, '') || ' ' || ifnull(flashcart, '')
      || ' ' || version || ' ' || ifnull(edition, '')), lower(?)) > 0`, q];
}

function listPage(c) {
  const { store, url } = c;
  const ask = (k, most) => (url.searchParams.get(k) || '').trim().slice(0, most);
  const [q, problem, version, check] = [ask('q', 60), ask('problem', 300), ask('version', 20), ask('check', 12)];
  const only = Object.hasOwn(ONLY, ask('only', 12)) ? ask('only', 12) : '';
  const before = Number(ask('before', 15)) || 0;
  const report = reportId(q);
  if (report && store.db.one('SELECT 1 AS x FROM reports WHERE id = ?', report)) return `/admin/reports/${report}`;
  const space = problem.indexOf(' '); // "<check> <text>"
  const inReport = [
    q && searched(q),
    problem && [`${HAS} json_extract(p.value, '$[0]') = ? AND json_extract(p.value, '$[2]') = ?)`, problem.slice(0, space), problem.slice(space + 1)],
    check && [`${HAS} json_extract(p.value, '$[0]') = ?)`, check],
    version && ['version = ?', version],
  ].filter(Boolean);
  const conditions = [
    inReport.length > 0 && [`who IN (SELECT who FROM sent WHERE n IN (SELECT n FROM reports WHERE ${all(inReport)}))`, ...inReport.flatMap((x) => x.slice(1))],
    only && [ONLY[only][1]],
    before > 0 && ['n < ?', before],
  ].filter(Boolean);
  const rows = readConsoles(store, `${conditions.length ? 'WHERE ' + all(conditions) : ''} ORDER BY n DESC LIMIT ${PER_PAGE + 1}`,
    ...conditions.flatMap((x) => x.slice(1)));
  const more = rows.length > PER_PAGE;
  if (more) rows.pop();
  const to = (change) => address('/admin/reports', { q, problem, version, check, only, ...change });
  const chosen = [problem && `With this problem: ${problem}`, check && `With a problem in ${sectionName(check)}`, version && `From DS Medic ${version}`].filter(Boolean);
  return show('Reports', html`<h1>Reports</h1>
<p>One line for each console. A click on its number shows all of its reports.</p>
${search(c, '/admin/reports', 'Serial number, DS Medic ID, report ID or a model', only && { only })}
${tabs(Object.entries(ONLY).map(([k, [name]]) => [to({ only: k }), name]), to({}))}
${chosen.length > 0 && html`<p class="note">${chosen.join('. ')}. <a href="/admin/reports">Show all</a></p>`}
${table(CONSOLE_HEAD, withPicks(consoleRows(c, rows), 'who', rows.map((r) => r.who)), 'Nothing found.')}
${rows.length > 0 && deleteChosen(c, 'delete-consoles', 'Delete all reports of the chosen ones')}
${more && html`<p><a class="button" href="${to({ before: rows[rows.length - 1].n })}">Older ones</a></p>`}
<p class="quiet">A DSi goes by its serial number. A DS or DS Lite has one on its label only, where no program can read it, so it goes by its DS Medic ID.</p>`,
  { ...c, here: '/reports' });
}

// ---- one report ------------------------------------------------------------------------------------

// The gauge does not know the level of a DSi's battery while it charges.
function batteryOf(d) {
  const level = d.battery ?? (d.battery_pct == null ? null : `${d.battery_pct}%`); // battery_pct: stored before 1.4.0
  if (!d.charging || level?.includes('charging')) return level;
  return level ? `${level}, charging` : 'charging';
}

const both = (a, b) => [a, b && `(${b})`].filter(Boolean).join(' ');
const consoleFacts = (d) => [
  ['Console', both(d.model, d.model_no)], ['Serial number', d.serial && html`<code>${d.serial}</code>`],
  ['DS Medic ID', html`<a href="/admin/consoles/${d.id}"><code>${d.id}</code></a>`],
  ['Motherboard', both(d.board, d.board_sure)], ['System version', d.system_version], ['Region', d.region], ['Language', d.language],
  ['Mode', d.mode], ['Firmware', both(d.firmware, d.console_type)], ['Unit', d.unit], ['Emulator', d.emulator], ['Card', d.storage], ['Flashcart', d.flashcart],
  ['Battery', batteryOf(d)], ['Memory', d.ram_mb === null ? null : `${d.ram_mb} MB, ${num(d.heap_free_kb)} KB free`],
];

const lines = (list) => html`<table class="lines">${list.map(([s, t]) => html`<tr><td>${badge(s)}</td><td>${t}</td></tr>`)}</table>`;
const checkCard = (x) => html`<details class="card"${x.warn || x.fail ? html` open` : ''}><summary>${badge(x.status)} <b>${x.title || x.id}</b>
<span class="quiet">${x.summary}</span></summary>
${lines(x.lines)}
${x.cut ? html`<p class="quiet">${x.cut} more lines were left out by the console.</p>` : ''}</details>`;

// Whether the console is a tester or blocked, with the buttons to change it.
export function standing(c, r, id = r.id) {
  const { store } = c;
  const [tester, blocked] = ['testers', 'blocked'].map((list) => store.db.one(`SELECT * FROM ${list} WHERE who = ? OR who = ?`, r.serial, r.device));
  if (blocked) return html`<div class="card acts">This console is blocked. ${button(c, 'unblock', 'Unblock', { who: blocked.who }, 'small')}</div>`;
  const names = tester && isStranger(store, tester, r) ? 'It names the serial number of a tester, but comes from another console or memory card' : 'This console is a tester';
  return html`<div class="card acts"><div>${tester ? html`${names}: ${testerLink(tester)}`
    : html`Let this console try features before everybody else: ${button(c, 'tester-add', 'Make tester', { who: id }, 'small')}`}</div>
<div>Shut this console out of the server: ${button(c, 'block', 'Block', { who: r.serial || r.device }, 'small bad')}</div></div>`;
}

function reportPage(c, id) {
  const r = c.store.db.one('SELECT * FROM reports WHERE id = ?', id);
  if (!r) return notHere(c, `There is no report ${id}. It may have been deleted.`);
  const b = JSON.parse(r.body);
  const who = ownerOf(c.store, r.device);
  const sent = countOf(c.store, who);
  return show(id, html`<h1>${r.model} ${found(r)}</h1>
<p class="quiet">Report ${id}. <a href="/admin/consoles/${who}">Everything about this console</a> (${many(sent, 'report')})</p>
${standing(c, r)}
${facts([...consoleFacts({ ...b.device, id: r.device }), ['DS Medic', `${b.app.version} ${b.app.edition || ''}`], ['Sent', `${when(r.at)} UTC, ${b.upload.trigger || ''}`]])}
${b.errors.length > 0 && html`<h2>Errors</h2><div class="card">${b.errors.map((x) => html`<p>${x}</p>`)}</div>`}
${b.repairs.length > 0 && html`<h2>Repairs</h2><div class="card">${lines(b.repairs)}</div>`}
<h2>Checks</h2>
${b.results.map(checkCard)}
<h2>Delete</h2>
<div class="acts">${button(c, 'delete-report', 'Delete this report', { id }, 'bad')}
${sent > 1 && button(c, 'delete-consoles', `Delete all ${sent} from this console`, { who }, 'bad')}</div>`, { ...c, here: '/reports' });
}

// ---- the most common problems ----------------------------------------------------------------------

// [{ sec, st, line, c }] since then, by the number of consoles that have them.
export const commonProblems = (store, since, most) => store.db.all(
  `SELECT json_extract(p.value, '$[0]') AS sec, json_extract(p.value, '$[1]') AS st, json_extract(p.value, '$[2]') AS line,
     count(DISTINCT r.device) AS c
   FROM reports r, json_each(r.problems) p WHERE r.at >= ? GROUP BY sec, st, line ORDER BY c DESC, line LIMIT ${most}`, since);
export const problemLink = (p) => html`<a class="long" href="${address('/admin/reports', { problem: `${p.sec} ${p.line}` })}">${p.line}</a>`;
export const sectionOfTip = (sec) => (Object.hasOwn(SECTIONS, tipSection(sec)) ? tipSection(sec) : '*');

export const pages = { '/reports': listPage };
export const one = { reports: reportPage };
export const actions = {
  'delete-report'({ store, get, now }) {
    deleteReports(store, 'id = ?', get('id'));
    store.db.did('Deleted a report', now);
    return { to: '/admin/reports', text: `Deleted ${get('id')}.` };
  },
  'delete-chosen'({ store, all, now, back }) {
    const ids = all('id').slice(0, PER_PAGE);
    if (!ids.length) refuse('Tick the reports first that you want to delete.');
    const n = ids.reduce((sum, id) => sum + deleteReports(store, 'id = ?', id), 0);
    store.db.did(`Deleted ${many(n, 'report')}`, now);
    return { to: back('/admin/reports'), text: `Deleted ${many(n, 'report')}.` };
  },
  'delete-consoles'({ store, all, now }) {
    const list = all('who').slice(0, PER_PAGE);
    if (!list.length) refuse('Tick the consoles first whose reports you want to delete.');
    const n = list.reduce((sum, who) => sum + deleteReports(store, OF_CONSOLE, who), 0);
    store.db.did(`Deleted all ${many(n, 'report')} of ${list.length === 1 ? 'a console' : many(list.length, 'console')}`, now);
    return { to: '/admin/reports', text: `Deleted ${many(n, 'report')}.` };
  },
};
