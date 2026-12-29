// DS Medic server, private pages: the diagnostics reports.
//
// What is in them came from strangers' consoles: html`` escapes it all.
// SPDX-License-Identifier: MIT
import { DEVICE_ID, SERIAL, refuse } from '../shared/check.js';
import { html } from '../shared/html.js';
import { IN, cardsOf } from '../store/cards.js';
import { SECTIONS, sectionName, tipSection } from '../store/extras.js';
import { deleteReports } from '../store/inbox.js';
import { PER_PAGE, address, ago, badge, button, facts, found, hidden, many, notHere, num, search, show, table, tabs, when } from './pieces.js';

// ---- pieces that other pages use too -------------------------------------------------------------

// What a console goes by: its serial number, or else its DS Medic ID.
export const whoOf = (r) => r.serial || r.device;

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

export const REPORT_HEAD = ['Console', 'Serial number', 'Found', 'DS Medic', 'Sent', 'Tester'];
const COLUMNS = 'n, id, at, device, serial, model, board, sysver, mode, version, edition, fails, warns';
export const readReports = (store, rest, ...args) => store.db.all(`SELECT ${COLUMNS} FROM reports ${rest}`, ...args);
export function reportRows(c, rows) {
  const testers = new Map(c.store.db.all('SELECT who, name FROM testers').map((t) => [t.who, t]));
  const blocked = new Set(c.store.db.all('SELECT who FROM blocked').map((b) => b.who));
  return rows.map((r) => [
    html`<a href="/admin/reports/${r.id}"><b>${r.model}</b></a> <span class="quiet more">${[r.board, r.sysver].filter(Boolean).join(', ') || r.mode || r.id}</span>`,
    html`<a href="/admin/consoles/${r.device}"><code>${whoOf(r)}</code></a>${!r.serial && html` <span class="quiet more">DS Medic ID</span>`}`,
    found(r), r.version, ago(r.at, c.now), testerCell(c, r, testers, blocked)]);
}

// ---- the list --------------------------------------------------------------------------------------

const ONLY = {
  '': ['All', null],
  problems: ['With problems', 'fails + warns > 0'],
  dsi: ['With a serial number', 'serial IS NOT NULL'],
  ds: ['Without one', 'serial IS NULL'],
  testers: ['From testers', '(serial IN (SELECT who FROM testers) OR device IN (SELECT who FROM testers))'],
};
const HAS = 'EXISTS (SELECT 1 FROM json_each(reports.problems) p WHERE';

// The condition for what was searched: an ID, a serial number, or a word.
function searched(q) {
  const up = q.toUpperCase();
  if (/^DM-/.test(up)) return ['id = ?', up];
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
  const space = problem.indexOf(' '); // "<check> <text>"
  const conditions = [
    q && searched(q),
    problem && [`${HAS} json_extract(p.value, '$[0]') = ? AND json_extract(p.value, '$[2]') = ?)`, problem.slice(0, space), problem.slice(space + 1)],
    check && [`${HAS} json_extract(p.value, '$[0]') = ?)`, check],
    version && ['version = ?', version],
    only && [ONLY[only][1]],
    before > 0 && ['n < ?', before],
  ].filter(Boolean);
  const rows = readReports(store, `${conditions.length ? 'WHERE ' + conditions.map((x) => x[0]).join(' AND ') : ''} ORDER BY n DESC LIMIT ${PER_PAGE + 1}`,
    ...conditions.flatMap((x) => x.slice(1)));
  const more = rows.length > PER_PAGE;
  if (more) rows.pop();
  const to = (change) => address('/admin/reports', { q, problem, version, check, only, ...change });
  const chosen = [problem && `With this problem: ${problem}`, check && `With a problem in ${sectionName(check)}`, version && `From DS Medic ${version}`].filter(Boolean);
  const pick = ([first, ...cells], i) =>
    [html`<div class="pick"><input type="checkbox" form="pick" name="id" value="${rows[i].id}" aria-label="Choose ${rows[i].id}"><div>${first}</div></div>`, ...cells];
  return show('Reports', html`<h1>Reports</h1>
${search(c, '/admin/reports', 'Serial number, DS Medic ID, report ID or a model', only && { only })}
${tabs(Object.entries(ONLY).map(([k, [name]]) => [to({ only: k }), name]), to({}))}
${chosen.length > 0 && html`<p class="note">${chosen.join('. ')}. <a href="/admin/reports">Show all</a></p>`}
${table(REPORT_HEAD, reportRows(c, rows).map(pick), 'Nothing found.')}
${rows.length > 0 && html`<form method="post" action="/admin/do" id="pick" class="under-rows">${hidden({ token: c.token, act: 'delete-chosen' })}<button class="small bad">Delete the chosen ones</button></form>`}
${more && html`<p><a class="button" href="${to({ before: rows[rows.length - 1].n })}">Older reports</a></p>`}
<p class="quiet">A DSi sends its serial number. A DS or DS Lite has one on its label only, where no program can read it: it shows its DS Medic ID.
A click on the number opens everything about that console.</p>`, { ...c, here: '/reports' });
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
<div>Shut this console out of the server: ${button(c, 'block', 'Block', { who: whoOf(r) }, 'small bad')}</div></div>`;
}

function reportPage(c, id) {
  const r = c.store.db.one('SELECT * FROM reports WHERE id = ?', id);
  if (!r) return notHere(c, `There is no report ${id}. It may have been deleted.`);
  const b = JSON.parse(r.body);
  const all = c.store.db.one('SELECT count(*) AS n FROM reports WHERE device = ?', r.device).n;
  return show(id, html`<h1>${r.model} ${found(r)}</h1>
<p class="quiet">Report ${id}. <a href="/admin/consoles/${r.device}">Everything about this console</a> (${many(all, 'report')})</p>
${standing(c, r)}
${facts([...consoleFacts({ ...b.device, id: r.device }), ['DS Medic', `${b.app.version} ${b.app.edition || ''}`], ['Sent', `${when(r.at)} UTC, ${b.upload.trigger || ''}`]])}
${b.errors.length > 0 && html`<h2>Errors</h2><div class="card">${b.errors.map((x) => html`<p>${x}</p>`)}</div>`}
${b.repairs.length > 0 && html`<h2>Repairs</h2><div class="card">${lines(b.repairs)}</div>`}
<h2>Checks</h2>
${b.results.map(checkCard)}
<h2>Delete</h2>
<div class="acts">${button(c, 'delete-report', 'Delete this report', { id }, 'bad')}
${all > 1 && button(c, 'delete-console', `Delete all ${all} from this console`, { device: r.device }, 'bad')}</div>`, { ...c, here: '/reports' });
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
    const ids = all('id').slice(0, 100);
    if (!ids.length) refuse('Tick the reports first that you want to delete.');
    const n = ids.reduce((sum, id) => sum + deleteReports(store, 'id = ?', id), 0);
    store.db.did(`Deleted ${many(n, 'report')}`, now);
    return { to: back('/admin/reports'), text: `Deleted ${many(n, 'report')}.` };
  },
  'delete-console'({ store, get, now }) {
    const n = deleteReports(store, 'device = ?', get('device'));
    store.db.did(`Deleted all ${many(n, 'report')} of a console`, now);
    return { to: '/admin/reports', text: `Deleted ${many(n, 'report')}.` };
  },
};
