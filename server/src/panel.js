// DS Medic server - the private pages, as admin.js shows them after signing in.
//
// Much of what they show came from strangers' consoles: html`` escapes it all,
// and the pages run no scripts. Every button is a small form with the
// session's token (admin.js).
//
// c is what every page gets: { store, token, url, now, said }. said is what
// the last action has to say, with what was typed when it did not work.
// SPDX-License-Identifier: MIT
import { IN, OUT, WAITING, cardsOf } from './cards.js';
import { DEVICE_ID, KINDS, SERIAL } from './check.js';
import { isSerial } from './consoles.js';
import { APP, CONSOLES, MESSAGE, SECTIONS, fixesFor, readTips, tipFor, wordsOf } from './extras.js';
import { html, page } from './html.js';
import { DAY, HOUR, LIMITS, MINUTE, SWITCHES, day } from './limits.js';
import { updates } from './lists.js';
import { PROJECT } from './pages.js';
import { WHO, newOnGitHub, pushedVersion, pushedVersions } from './pushed.js';
import { EDITIONS, missingFrom } from './rom.js';
import { FEATURES, STATES, linkOf, stateOf } from './testers.js';
import { NOTE, NOTES, compareVersions, isBeta } from './text.js';

const PER_PAGE = 50;
const GUIDE = `${PROJECT}/blob/main/server/README.md`;
export const PRIVATE = { 'Cache-Control': 'no-store', 'X-Robots-Tag': 'noindex, nofollow' };

// ---- pieces of pages ---------------------------------------------------------------------------

const when = (ms) => new Date(ms).toISOString().slice(0, 16).replace('T', ' ');
const num = (n) => Number(n || 0).toLocaleString('en-US');
const many = (n, one, more = one + 's') => `${num(n)} ${n === 1 ? one : more}`;
const size = (n) => (n < 1024 * 1024 ? `${num(Math.ceil(n / 1024))} KB` : `${(n / 1024 / 1024).toFixed(1)} MB`);

function ago(ms, now) {
  const t = now - ms;
  const text = t < 2 * MINUTE ? 'just now' : t < HOUR ? `${Math.floor(t / MINUTE)} min ago` : t < DAY ? `${Math.floor(t / HOUR)} h ago`
    : t < 30 * DAY ? many(Math.floor(t / DAY), 'day') + ' ago' : day(ms);
  return html`<time title="${when(ms)} UTC">${text}</time>`;
}

const badge = (status) => html`<span class="badge ${String(status || 'none').toLowerCase()}">${status || '-'}</span>`;
// How many lines of a report failed or are a warning.
const found = (r) => (!r.fails && !r.warns ? html`<span class="badge pass">fine</span>`
  : [r.fails > 0 && html`<span class="badge fail">${r.fails} failed</span> `, r.warns > 0 && html`<span class="badge warn">${many(r.warns, 'warning')}</span>`]);

// The gauge does not know the level of a DSi's battery while it charges.
const batteryOf = (d) => {
  const level = d.battery ?? (d.battery_pct == null ? null : `${d.battery_pct}%`); // battery_pct: stored before 1.4.0
  return !d.charging || level?.includes('charging') ? level : level ? `${level}, charging` : 'charging';
};

const NAV = [['', 'Overview'], ['/reports', 'Reports'], ['/feedback', 'Feedback'], ['/testers', 'Testers'], ['/blocked', 'Blocked'], ['/updates', 'Updates'],
  ['/website', 'Website'], ['/data', 'Data'], ['/settings', 'Settings']];

export function show(title, body, { token, said, status = 200, here } = {}) {
  const nav = token && html`<nav class="admin" aria-label="Admin">${NAV.map(([to, name]) =>
    html`<a href="/admin${to}"${here === to ? html` aria-current="page"` : ''}>${name}</a>`)}</nav>`;
  const note = said && html`<p class="note ${said.bad ? 'bad' : 'good'}" role="status">${said.text}</p>`;
  return page(title + ' - DS Medic admin', [note, body], { status, headers: PRIVATE, nav: nav || '' });
}

const hidden = (fields) => Object.entries(fields).map(([k, v]) => html`<input type="hidden" name="${k}" value="${v}">`);
const form = (c, act, body, look = '') => html`<form method="post" action="/admin/do" class="${look}">${hidden({ token: c.token, act })}${body}</form>`;
const upload = (c, what, body) => html`<form method="post" action="/admin/upload" enctype="multipart/form-data" class="card form">${
  hidden({ token: c.token, what })}${body}</form>`;
const button = (c, act, label, fields = {}, look = '') => form(c, act, html`${hidden(fields)}<button class="${look}">${label}</button>`, 'inline');

// One field of a form: what was typed comes back when it did not work.
const typed = (c, name, or = '') => c.said?.values?.[name] ?? or;
const field = (c, name, label, { hint, or, ...more } = {}) => html`<p class="field"><label for="${name}">${label}</label>
<input id="${name}" name="${name}" value="${typed(c, name, or)}"${Object.entries(more).map(([k, v]) => (v === true ? html` ${k}` : html` ${k}="${v}"`))}>${
  hint && html`<small>${hint}</small>`}</p>`;
const area = (c, name, label, { hint, or, rows = 4, most = 2000 } = {}) => html`<p class="field"><label for="${name}">${label}</label>
<textarea id="${name}" name="${name}" rows="${rows}" maxlength="${most}">${typed(c, name, or)}</textarea>${hint && html`<small>${hint}</small>`}</p>`;
const choice = (c, name, label, options, or, hint) => html`<p class="field"><label for="${name}">${label}</label>
<select id="${name}" name="${name}">${Object.entries(options).map(([k, v]) =>
    html`<option value="${k}"${typed(c, name, or) === k ? html` selected` : ''}>${v}</option>`)}</select>${hint && html`<small>${hint}</small>`}</p>`;
const tick = (c, name, label, or = false) => html`<label class="check"><input type="checkbox" name="${name}" value="1"${
  (c.said?.values ? typed(c, name) : or) ? html` checked` : ''}> ${label}</label>`;
const password = (why) => html`<p class="field"><label for="again">Your password again</label>
<input id="again" name="password" type="password" autocomplete="current-password" maxlength="200">${why && html`<small>${why}</small>`}</p>`;

// A table that becomes a list of cards on a phone, with the first cell as the
// title. rows: arrays of cells, as many as the heads.
const table = (heads, rows, empty) =>
  rows.length
    ? html`<table class="rows"><thead><tr>${heads.map((h) => (h ? html`<th>${h}</th>` : html`<td></td>`))}</tr></thead><tbody>${rows.map((cells) =>
      html`<tr>${cells.map((x, i) => html`<td data-th="${i ? heads[i] : ''}"><div>${x}</div></td>`)}</tr>`)}</tbody></table>`
    : html`<p class="quiet">${empty}</p>`;

const tabs = (list, here) => html`<p class="tabs">${list.map(([to, name]) =>
  html`<a href="${to}"${to === here ? html` aria-current="true"` : ''}>${name}</a>`)}</p>`;

// ---- signing in --------------------------------------------------------------------------------

export function loginPage(message, status = 200) {
  return show('Sign in', html`<h1>Admin</h1>
${message && html`<p class="note bad">${message}</p>`}
<form method="post" action="/admin/login" class="card login">
<label for="pw">Password</label>
<input id="pw" name="password" type="password" autocomplete="current-password" maxlength="200" required autofocus>
<button>Sign in</button>
</form>
<p class="quiet">For the people who run DS Medic. Looking for the app? It is on the <a href="/">home page</a>.</p>`, { status });
}

export function setupPage(problem) {
  return show('Set up', html`<h1>The admin page is off</h1>
<p>${problem}</p>
<ol>
<li>In the Cloudflare dashboard open <b>Workers &amp; Pages</b>, then this Worker, then <b>Settings</b>.</li>
<li>Under <b>Variables and Secrets</b> choose <b>Add</b>, type <b>Secret</b>, name <code>ADMIN_PASSWORD</code>.</li>
<li>Use a long password that you use nowhere else (12 characters or more), then deploy.</li>
</ol>
<p>Everything else on this server works without it. More in the <a href="${GUIDE}">setup guide</a>.</p>`, { status: 503 });
}

export const notHere = (c) => show('Not found', html`<h1>Not found</h1><p><a href="/admin">Go to the overview</a></p>`, { ...c, status: 404 });

// ---- reports -----------------------------------------------------------------------------------

// The testers, by what they are on the list with.
const testersByWho = (store) => new Map(store.all('SELECT who, name FROM testers').map((t) => [t.who, t]));
const whoOf = (r) => r.serial || r.device;

const testerLink = (t) => html`<a class="tester" href="/admin/testers/${t.who}">${t.name || 'Tester'}</a>`;
const testerCell = (c, r, testers, blocked) => {
  const t = testers.get(r.serial) || testers.get(r.device);
  if (blocked.has(r.serial) || blocked.has(r.device)) return html`<a href="/admin/blocked">Blocked</a>`;
  if (!t) return button(c, 'tester-add', 'Make tester', { who: r.id }, 'small plain');
  return html`${testerLink(t)}${isStranger(c.store, t, r) && html` <span class="quiet more">not its console</span>`}`;
};
// Whether a report names a tester's serial number, but comes from another
// console, or another memory card, than the one that is in (cards.js).
function isStranger(store, t, r) {
  const cards = t.who === r.device ? [] : cardsOf(store, t.who);
  return cards.length > 0 && !cards.some((x) => x.device === r.device && x.state === IN);
}

const REPORT_HEAD = ['Console', 'Serial number', 'Found', 'DS Medic', 'Sent', 'Tester'];
const REPORT_COLUMNS = 'n, id, at, device, serial, model, board, sysver, mode, version, edition, fails, warns';
function reportRows(c, rows) {
  const testers = testersByWho(c.store);
  const blocked = new Set(c.store.all('SELECT who FROM blocked').map((b) => b.who));
  return rows.map((r) => [
    html`<a href="/admin/reports/${r.id}"><b>${r.model}</b></a> <span class="quiet more">${[r.board, r.sysver].filter(Boolean).join(', ') || r.mode || r.id}</span>`,
    html`<a href="/admin/reports?q=${whoOf(r)}"><code>${whoOf(r)}</code></a>${!r.serial && html` <span class="quiet more">DS Medic ID</span>`}`,
    found(r), r.version, ago(r.at, c.now), testerCell(c, r, testers, blocked)]);
}

export function reportList(c) {
  const { store, url } = c;
  const q = (url.searchParams.get('q') || '').trim().slice(0, 60);
  const problem = (url.searchParams.get('problem') || '').slice(0, 300);
  const only = url.searchParams.get('only') || '';
  const before = Number(url.searchParams.get('before')) || 0;
  const where = [];
  const args = [];
  const add = (cond, ...a) => {
    where.push(cond);
    args.push(...a);
  };
  const up = q.toUpperCase();
  if (/^DM-/.test(up)) add('id = ?', up);
  else if (DEVICE_ID.test(up)) add('device = ?', up);
  else if (SERIAL.test(up)) add('serial = ?', up);
  else if (q)
    add(`instr(lower(model || ' ' || ifnull(serial, '') || ' ' || ifnull(board, '') || ' ' || ifnull(sysver, '') || ' ' || ifnull(flashcart, '')
      || ' ' || version || ' ' || ifnull(edition, '')), lower(?)) > 0`, q);
  if (problem) {
    const at = problem.indexOf(' ');
    add(`EXISTS (SELECT 1 FROM json_each(reports.problems) p WHERE json_extract(p.value, '$[0]') = ?
      AND json_extract(p.value, '$[2]') = ?)`, problem.slice(0, at), problem.slice(at + 1));
  }
  if (only === 'problems') add('fails + warns > 0');
  if (only === 'testers') add('(serial IN (SELECT who FROM testers) OR device IN (SELECT who FROM testers))');
  if (only === 'dsi') add('serial IS NOT NULL');
  if (only === 'ds') add('serial IS NULL');
  if (before > 0) add('n < ?', before);
  const rows = store.all(`SELECT ${REPORT_COLUMNS} FROM reports ${where.length ? 'WHERE ' + where.join(' AND ') : ''}
    ORDER BY n DESC LIMIT ${PER_PAGE + 1}`, ...args);
  const more = rows.length > PER_PAGE;
  if (more) rows.pop();
  const to = (fields) => {
    const p = new URLSearchParams(Object.entries({ q, problem, only, ...fields }).filter(([, v]) => v)).toString();
    return '/admin/reports' + (p && '?' + p);
  };
  return show('Reports', html`<h1>Reports</h1>
<form class="search" action="/admin/reports">
<input id="q" name="q" value="${q}" maxlength="60" type="search" aria-label="Search" placeholder="Serial number, DS Medic ID, report ID or a model">${only && hidden({ only })}
<button>Search</button></form>
${tabs([['', 'All'], ['problems', 'With problems'], ['dsi', 'With a serial number'], ['ds', 'Without one'], ['testers', 'From testers']]
    .map(([k, name]) => [to({ only: k, before: 0 }), name]), to({ before: 0 }))}
${problem && html`<p class="note">With this problem: ${problem} <a href="/admin/reports">Show all</a></p>`}
${table(REPORT_HEAD, reportRows(c, rows).map(([first, ...cells], i) =>
    [html`<div class="pick"><input type="checkbox" form="pick" name="id" value="${rows[i].id}" aria-label="Choose ${rows[i].id}"><div>${first}</div></div>`, ...cells]), 'Nothing found.')}
${rows.length > 0 && html`<form method="post" action="/admin/do" id="pick" class="under-rows">${hidden({ token: c.token, act: 'delete-chosen' })}<button class="small bad">Delete the chosen ones</button></form>`}
${more && html`<p><a class="button" href="${to({ before: rows[rows.length - 1].n })}">Older reports</a></p>`}
<p class="quiet">A DSi sends its serial number. A DS or DS Lite has one on its label only, where no program can read it: it shows its DS Medic ID.</p>`,
  { ...c, here: '/reports' });
}

export function reportPage(c, id) {
  const { store } = c;
  const r = store.one('SELECT * FROM reports WHERE id = ?', id);
  if (!r) return show('Not found', html`<h1>Not found</h1><p>There is no report ${id}. It may have been deleted.</p>`, { ...c, status: 404 });
  const b = JSON.parse(r.body);
  const d = b.device;
  const others = store.one('SELECT count(*) AS n FROM reports WHERE device = ?', r.device).n;
  const tester = store.one('SELECT * FROM testers WHERE who = ? OR who = ?', r.serial, r.device);
  const blocked = store.one('SELECT * FROM blocked WHERE who = ? OR who = ?', r.serial, r.device);
  const facts = [
    ['Console', [d.model, d.model_no && `(${d.model_no})`].filter(Boolean).join(' ')],
    ['Serial number', d.serial && html`<code>${d.serial}</code>`],
    ['DS Medic ID', html`<a href="/admin/reports?q=${r.device}"><code>${r.device}</code></a> (${many(others, 'report')})`],
    ['Motherboard', [d.board, d.board_sure && `(${d.board_sure})`].filter(Boolean).join(' ')],
    ['System version', d.system_version], ['Region', d.region], ['Language', d.language],
    ['Mode', d.mode], ['Firmware', [d.firmware, d.console_type && `(${d.console_type})`].filter(Boolean).join(' ')],
    ['Unit', d.unit], ['Emulator', d.emulator], ['Card', d.storage], ['Flashcart', d.flashcart],
    ['Battery', batteryOf(d)],
    ['Memory', d.ram_mb === null ? null : `${d.ram_mb} MB, ${num(d.heap_free_kb)} KB free`],
    ['DS Medic', `${b.app.version} ${b.app.edition || ''}`], ['Sent', `${when(r.at)} UTC, ${b.upload.trigger || ''}`],
  ].filter(([, v]) => v);
  return show(id, html`<h1>${d.model} ${found(r)}</h1>
<p class="quiet">Report ${id}</p>
<div class="card acts">${blocked
    ? html`This console is blocked. ${button(c, 'unblock', 'Unblock', { who: blocked.who }, 'small')}`
    : html`<div>${tester
      ? html`${isStranger(store, tester, r) ? 'It names the serial number of a tester, but comes from another console or memory card' : 'This console is a tester'}: ${testerLink(tester)}`
      : html`Let this console try features before everybody else: ${button(c, 'tester-add', 'Make tester', { who: r.id }, 'small')}`}</div>
<div>Shut this console out of the server: ${button(c, 'block', 'Block', { who: whoOf(r) }, 'small bad')}</div>`}</div>
<div class="card"><table class="facts">${facts.map(([k, v]) => html`<tr><th>${k}</th><td>${v}</td></tr>`)}</table></div>
${b.errors.length ? html`<h2>Errors</h2><div class="card">${b.errors.map((x) => html`<p>${x}</p>`)}</div>` : ''}
${b.repairs.length ? html`<h2>Repairs</h2><div class="card"><table class="lines">${b.repairs.map(([s, t]) => html`<tr><td>${badge(s)}</td><td>${t}</td></tr>`)}</table></div>` : ''}
<h2>Checks</h2>
${b.results.map((x) => html`<details class="card"${x.warn || x.fail ? html` open` : ''}><summary>${badge(x.status)} <b>${x.title || x.id}</b>
<span class="quiet">${x.summary}</span></summary>
<table class="lines">${x.lines.map(([s, t]) => html`<tr><td>${badge(s)}</td><td>${t}</td></tr>`)}</table>
${x.cut ? html`<p class="quiet">${x.cut} more lines were left out by the console.</p>` : ''}</details>`)}
<h2>Delete</h2>
<div class="acts">${button(c, 'delete-report', 'Delete this report', { id }, 'bad')}
${others > 1 ? button(c, 'delete-console', `Delete all ${others} from this console`, { device: r.device }, 'bad') : ''}</div>`, { ...c, here: '/reports' });
}

// ---- feedback ----------------------------------------------------------------------------------

// what came from the form of the website, and not from a console
export const FROM_SITE = "json_extract(body, '$.from') = 'website'";

// What somebody wrote. An ID of a report in it becomes a link to that report:
// people give it to become a tester, for example.
const withReports = (store, text) =>
  text.split(/(DM-[2-9A-Z]{4}-[2-9A-Z]{4})/i).map((x, i) =>
    (i % 2 && store.one('SELECT 1 AS x FROM reports WHERE id = ?', x.toUpperCase()) ? html`<a href="/admin/reports/${x.toUpperCase()}">${x}</a>` : x));

function feedbackCards(c, rows, remove) {
  return rows.map((f) => {
    const b = JSON.parse(f.body);
    const bad = (b.results || []).filter((r) => r.status === 'WARN' || r.status === 'FAIL');
    return html`<article class="card">
<p><b>${f.kind}</b>${f.rating ? html` <span class="stars" aria-label="${f.rating} of 5 stars">${'★'.repeat(f.rating)}${'☆'.repeat(5 - f.rating)}</span>` : ''}
<span class="quiet">${ago(f.at, c.now)}, ${f.id}${b.from && `, from the ${b.from}`}</span></p>
<p class="said">${f.text ? withReports(c.store, f.text) : '(no message)'}</p>
<p class="quiet">${[b.device.model, b.device.system_version, b.device.flashcart, f.version && `DS Medic ${f.version} ${b.app.edition || ''}`].filter(Boolean).join(', ')}
${bad.length ? html`<br>Problems: ${bad.map((r) => `${r.id} ${r.status}`).join(', ')}` : ''}</p>
${remove && button(c, 'delete-feedback', 'Delete', { id: f.id }, 'small bad')}</article>`;
  });
}

export function feedbackPage(c) {
  const { store, url } = c;
  const q = (url.searchParams.get('q') || '').trim().slice(0, 60);
  const kind = [...KINDS, 'website'].find((k) => k === url.searchParams.get('kind')) || '';
  const before = Number(url.searchParams.get('before')) || Number.MAX_SAFE_INTEGER;
  const where = ['n < ?'];
  const args = [before];
  if (kind === 'website') where.push(FROM_SITE);
  else if (kind) {
    where.push('kind = ?');
    args.push(kind);
  }
  if (q) {
    where.push("(id = ? OR instr(lower(ifnull(text, '') || ' ' || ifnull(model, '')), lower(?)) > 0)");
    args.push(q.toUpperCase(), q);
  }
  const rows = store.all(`SELECT * FROM feedback WHERE ${where.join(' AND ')} ORDER BY n DESC LIMIT ${PER_PAGE + 1}`, ...args);
  const more = rows.length > PER_PAGE;
  if (more) rows.pop();
  const to = (fields) => {
    const p = new URLSearchParams(Object.entries(fields).filter(([, v]) => v)).toString();
    return '/admin/feedback' + (p && '?' + p);
  };
  return show('Feedback', html`<h1>Feedback</h1>
<form class="search" action="/admin/feedback">
<input id="q" name="q" value="${q}" maxlength="60" type="search" aria-label="Search" placeholder="Feedback ID, or a word">${kind && hidden({ kind })}
<button>Search</button></form>
${tabs(['', ...KINDS, 'website'].map((k) => [to({ q, kind: k }), k === 'website' ? 'From the website' : k || 'All']), to({ q, kind }))}
${rows.length ? feedbackCards(c, rows, true) : html`<p class="quiet">${q ? 'Nothing found.' : 'Nothing here yet.'}</p>`}
${more && html`<p><a class="button" href="${to({ q, kind, before: rows[rows.length - 1].n })}">Older</a></p>`}
${kind === 'website' && html`<div class="card"><p>Is this mostly junk? <a href="/admin/settings">Settings</a> can turn the form off for a while.</p>
${rows.length > 0 && form(c, 'delete-site-feedback', html`<label for="sure">To delete everything that came from the website, type DELETE</label>
<input id="sure" name="sure" autocomplete="off" maxlength="10" required>
<button class="bad">Delete</button>`, 'row')}</div>`}`,
  { ...c, here: '/feedback' });
}

// ---- testers -----------------------------------------------------------------------------------

// The testers whose serial number another console named as well.
const waitingFor = (store) => store.all('SELECT DISTINCT t.who, t.name FROM cards c JOIN testers t ON t.who = c.who WHERE c.state = ? ORDER BY t.who', WAITING);

// The states that a feature can have: the Tester branch is for testers only.
export const statesOf = (f) => (f.most === 'testers' ? ['off', 'testers'] : Object.keys(STATES));

const givenTo = (t) => (t.gets === null ? 'Everything' : t.gets.split(' ').filter(Boolean).map((id) => FEATURES[id]?.name || id).join(', ') || 'Nothing');

export function testersPage(c) {
  const { store } = c;
  const all = store.all('SELECT * FROM testers ORDER BY at DESC, who');
  const waiting = new Set(waitingFor(store).map((x) => x.who));
  const rows = (list) => list.map((t) => [
    html`<a class="name" href="/admin/testers/${t.who}"><b>${t.name || 'No name yet'}</b></a>`, html`<code>${t.who}</code>`, givenTo(t),
    html`${t.seen ? html`${ago(t.seen, c.now)} <span class="quiet more">${t.version}</span>` : html`<span class="quiet">not yet</span> <a class="more" href="/admin/testers/${t.who}#page">Download page</a>`}${
      waiting.has(t.who) && html` <a class="more" href="/admin/testers/${t.who}#cards">Another one waits</a>`}`,
    button(c, 'tester-remove', 'Revoke', { who: t.who }, 'small bad')]);
  const head = (kind) => ['Name', kind, 'Gets', 'Last online', ''];
  const [dsi, ds] = [all.filter((t) => isSerial(t.who)), all.filter((t) => !isSerial(t.who))];
  return show('Testers', html`<h1>Testers</h1>
<p>Consoles on this list get features and versions before everybody else. DS Medic asks each time it goes online, so what you change here
reaches a console the next time it connects.</p>
<h2>Add a tester</h2>
${form(c, 'tester-add', html`
${field(c, 'who', 'Serial number, DS Medic ID or report ID', { maxlength: 40, required: true, autocomplete: 'off', autocapitalize: 'characters', spellcheck: 'false', placeholder: 'TW1234567890' })}
${field(c, 'name', 'Name', { maxlength: 60, autocomplete: 'off', hint: 'Only you see it.' })}
<button>Add tester</button>
<p class="quiet"><b>DSi and DSi XL:</b> the serial number on the label of the console. <b>DS and DS Lite:</b> no program can read their serial number,
so take the DS Medic ID. Both are in the app under <b>Settings &gt; Unlocked features</b>. If the console sent a report, choose
<b>Make tester</b> in <a href="/admin/reports">Reports</a>.</p>`, 'card form')}
<h2>DSi and DSi XL</h2>
${table(head('Serial number'), rows(dsi), 'No DSi on the list yet.')}
<h2>DS and DS Lite</h2>
${table(head('DS Medic ID'), rows(ds), 'No DS on the list yet.')}
<h2 id="features">Push a feature</h2>
<p>These are in the app already, but hidden. Choose who gets each one: <b>Tester</b> is this list, <b>Beta</b> is everyone who chose the Beta branch
under Updates in the app, and the testers, and <b>Main</b> is everyone.</p>
<div class="card">${Object.entries(FEATURES).map(([id, f]) => html`<div class="feature"><p><b>${f.name}</b><br><span class="quiet">${f.about}</span></p>
${form(c, 'feature', html`${hidden({ id })}${statesOf(f).map((k) =>
    html`<button name="to" value="${k}" class="small ${stateOf(store, id) === k ? 'chosen' : 'plain'}"${stateOf(store, id) === k ? html` aria-pressed="true"` : ''}>${STATES[k]}</button>`)}`, 'choices')}</div>`)}
</div>
<p class="quiet">In the app, <b>Settings &gt; Unlocked features</b> turns them off for people who do not want them.</p>`, { ...c, here: '/testers' });
}

const CARD = { [IN]: ['pass', 'Is in'], [WAITING]: ['warn', 'Waits'], [OUT]: ['none', 'Kept out'] };

// The consoles that named a tester's serial number.
function cardsPart(c, who) {
  const move = (x, act, text, look) => button(c, act, text, { who, device: x.device }, 'small ' + look);
  const rows = cardsOf(c.store, who).map((x) => [
    html`<a href="/admin/reports?q=${x.device}"><code>${x.device}</code></a>`, html`<span class="badge ${CARD[x.state][0]}">${CARD[x.state][1]}</span>`,
    x.seen ? html`${ago(x.seen, c.now)} <span class="quiet more">${x.version}</span>` : html`<span class="quiet">not yet</span>`,
    html`<div class="choices">${x.state !== IN && move(x, 'card-in', 'Let in', 'plain')}${x.state !== OUT && move(x, 'card-out', 'Keep out', 'bad')}</div>`]);
  return html`<h2 id="cards">Locked to its console</h2>
<p>A serial number is no secret, because it is on the label. So it only works for one console, and any other one that uses it gets nothing until you let
it in here.</p>
${table(['DS Medic ID', '', 'Last online', ''], rows, 'None yet. The first console that goes online with this serial number is in.')}
<p class="quiet">The DS Medic ID belongs to a console and its memory card, so a tester with a new or formatted card has a new one. Before you let one in, ask
the tester which ID is on their screen, under <b>Settings &gt; Unlocked features &gt; Serial number and ID</b>.</p>`;
}

export function testerPage(c, who) {
  const { store } = c;
  const t = store.one('SELECT * FROM testers WHERE who = ?', who);
  if (!t) return show('Not found', html`<h1>Not found</h1><p>${who} is not on the list. <a href="/admin/testers">All testers</a></p>`, { ...c, status: 404 });
  const reports = store.one('SELECT count(*) AS n, max(at) AS at FROM reports WHERE serial = ? OR device = ?', who, who);
  const model = store.one('SELECT model FROM reports WHERE serial = ? OR device = ? ORDER BY n DESC LIMIT 1', who, who)?.model;
  const gets = (id) => t.gets === null || t.gets.split(' ').includes(id);
  const facts = [
    [isSerial(who) ? 'Serial number' : 'DS Medic ID', html`<code>${who}</code>`], ['Console', model],
    ['Added', `${day(t.at)}`], ['Last online', t.seen ? html`${ago(t.seen, c.now)}, with DS Medic ${t.version} ${t.edition && `(${EDITIONS[t.edition]?.name || t.edition})`}` : 'Not yet. It gets its features the next time it goes online.'],
    ['Reports', reports.n ? html`<a href="/admin/reports?q=${who}">${many(reports.n, 'report')}</a>, the last one ${ago(reports.at, c.now)}` : 'None yet'],
  ].filter(([, v]) => v);
  return show(t.name || who, html`<h1>${t.name || 'Tester'}</h1>
<div class="card"><table class="facts">${facts.map(([k, v]) => html`<tr><th>${k}</th><td>${v}</td></tr>`)}</table></div>
${form(c, 'tester-save', html`${hidden({ who })}
${field(c, 'name', 'Name', { or: t.name, maxlength: 60, autocomplete: 'off', hint: 'Only you see it.' })}
<fieldset><legend>What this console gets</legend>
<label class="check"><input type="radio" name="all" value="1"${t.gets === null ? html` checked` : ''}> Everything that testers get, also what comes later</label>
<label class="check"><input type="radio" name="all" value="0"${t.gets === null ? '' : html` checked`}> Only what is chosen here:</label>
${Object.entries(FEATURES).map(([id, f]) => html`<label class="check deeper"><input type="checkbox" name="gets" value="${id}"${gets(id) ? html` checked` : ''}> ${f.name}</label>`)}
</fieldset>
<button>Save</button>`, 'card form')}
${isSerial(who) && cardsPart(c, who)}
<h2 id="page">Download page for this tester</h2>
<div class="card"><p>Send this address to the owner of the console. The page always has the newest version that this tester gets. DS Medic 1.3.2 and older
need it once, because they cannot get test versions by themselves. It is also for consoles without Wi-Fi.</p>
<p><code class="pick">${c.url.origin + linkOf(store, who)}</code></p>
<p class="quiet">A click on the address selects all of it. Nobody can guess it. If others got it, make a new one, and the old one stops working.</p>
<div class="choices"><a class="button small plain" href="${linkOf(store, who)}">Open it</a>${button(c, 'tester-link', 'New address', { who }, 'small plain')}</div></div>
<h2>Revoke</h2>
<div class="acts">The console loses its features the next time it goes online, and the download page stops working at once.
${button(c, 'tester-remove', 'Take it off the list', { who }, 'bad')}</div>
<p><a href="/admin/testers">All testers</a></p>`, { ...c, here: '/testers' });
}

// ---- blocked consoles --------------------------------------------------------------------------

export function blockedPage(c) {
  const rows = c.store.all('SELECT * FROM blocked ORDER BY at DESC, who').map((x) => [
    html`<a href="/admin/reports?q=${x.who}"><code>${x.who}</code></a>`, html`<span class="said">${x.why || '-'}</span>`, ago(x.at, c.now),
    x.tried ? html`${ago(x.tried, c.now)} <span class="quiet more">${x.version}</span>` : html`<span class="quiet">not yet</span>`,
    button(c, 'unblock', 'Unblock', { who: x.who }, 'small plain')]);
  return show('Blocked', html`<h1>Blocked consoles</h1>
<p>A console on this list cannot use the server. It takes no reports from it, and unlocks no features and test versions.</p>
<ul>
<li><b>DS Medic 1.4.1 and newer</b> also stops asking the server for updates, tips and tools, and sends no feedback. It learns that it is
blocked the first time it goes online, if <b>Unlocked features</b> is on in its settings.</li>
<li><b>DS Medic 1.4.0 and older</b> does not say which console asks for those, so they still work there.</li>
<li>The checks and repairs work without the server, and nobody can block them.</li>
</ul>
<h2>Block a console</h2>
${form(c, 'block', html`
${field(c, 'who', 'Serial number, DS Medic ID or report ID', { maxlength: 40, required: true, autocomplete: 'off', autocapitalize: 'characters', spellcheck: 'false', placeholder: 'TW1234567890' })}
${field(c, 'why', 'Why', { maxlength: 200, autocomplete: 'off', hint: 'Only you see it.' })}
<button class="bad">Block</button>
<p class="quiet"><b>DSi and DSi XL:</b> the serial number on the label. <b>DS and DS Lite:</b> the DS Medic ID, which is in their reports. It belongs
to a console and its memory card, so with another card the same console is a new one. Each report has a <b>Block</b> button, too.</p>`, 'card form')}
<h2>On the list</h2>
${table(['Console', 'Why', 'Blocked', 'Last tried', ''], rows, 'Nobody is blocked.')}`, { ...c, here: '/blocked' });
}

// ---- updates -----------------------------------------------------------------------------------

const LOOK = { nobody: 'none', testers: 'info', beta: 'warn', everyone: 'pass' };
const installed = (store, version, place = 'console') => store.one('SELECT ifnull(sum(n), 0) AS n FROM downloads WHERE place = ? AND file LIKE ?', place, version + '/%').n;

// How a version stands, in one word.
function stateOfVersion(store, u) {
  const own = updates.find((x) => x.version === u.version && store.isOut(x));
  return own ? own.who : u.pushed ? u.who : 'nobody';
}
const stateBadge = (store, u) => {
  const s = stateOfVersion(store, u);
  const before = u.pushed ? u.given : store.isReleased(u);
  const now = store.offered()?.version;
  if (s === 'everyone' && now && now !== u.version)
    return html`<span class="badge none">${compareVersions(u.version, now) < 0 ? 'Older' : 'Getting its files'}</span>`;
  return html`<span class="badge ${LOOK[s]}">${s === 'nobody' ? (before ? 'Taken back' : u.pushed ? 'Draft' : 'Not on GitHub yet') : WHO[s]}</span>`;
};

function allVersions(store) {
  const pushed = pushedVersions(store);
  return [...pushed, ...updates.filter((u) => !pushed.some((p) => p.version === u.version))].sort((a, b) => compareVersions(b.version, a.version));
}

// Releases on GitHub with other files than the ones on this server's list. No
// console gets those, so whoever published them should know.
const wrongFiles = (store) => JSON.parse(store.meta('github.other') || '[]').map((tag) => html`<p class="note bad">${tag} is on GitHub, but its files are not
the ones that this server knows, or not all of them. No console gets it before the right files are there.</p>`);

// What a branch is offered now. below: the branch that it gets its versions from as well.
function branchCard(store, branch, name, who, below) {
  const [now, newest] = [store.offered(branch), store.newest(branch)];
  const same = below && now?.version === store.offered(below)?.version;
  return html`<section class="card"><h2>${name}</h2><p class="big">${now?.version || 'nothing yet'}</p>
<p class="quiet">${who} ${same ? 'There is nothing newer for them right now.' : now ? `Since ${now.date}. ${many(installed(store, now.version), 'console')} updated to it.` : 'No version is out.'}${
    newest && newest.version !== now?.version && ` ${newest.version} is out, but the server does not have its files yet.`}</p></section>`;
}

export function updatesPage(c) {
  const { store } = c;
  const found = newOnGitHub(store);
  return show('Updates', html`<h1>Updates</h1>
<div class="two three">
${branchCard(store, 'main', 'Main', 'For everyone.')}
${branchCard(store, 'beta', 'Beta', 'For everyone who chooses it in the app.', 'main')}
${branchCard(store, 'tester', 'Tester', "For the consoles on the testers' list.", 'beta')}
</div>
${!store.on('updates') && html`<p class="note bad">Updates are turned off in <a href="/admin/settings">Settings</a>, so no console gets any.</p>`}
${wrongFiles(store)}
<h2>Push an update</h2>
${found.map(({ tag }) => html`<div class="card"><p><b>${tag} is on GitHub</b>${isBeta(tag) ? ', as a beta' : ''}, and no console gets it yet.</p>
${button(c, 'version-github', `Take ${tag} from GitHub`, { tag })}</div>`)}
${upload(c, 'version', html`<p class="field"><label for="files">The three DS Medic files, or the .zip of a release</label>
<input id="files" name="files" type="file" multiple required accept=".nds,.zip">
<small>Choose ${Object.values(EDITIONS).map((x) => x.file).join(', ')} together. They say themselves which version they are.</small></p>
<button>Upload</button>
<p class="quiet">Nothing goes to a console yet: next you write what is new and choose the branch. A release that you publish on GitHub shows
up here by itself within ten minutes, also a pre-release for Beta (<code>v1.5.0-beta.1</code>).</p>`)}
<h2>All versions</h2>
${table(['Version', 'Branch', 'Date', 'Updated on a DS', ''], allVersions(store).map((u) => [
    html`<a href="/admin/updates/${u.version}"><b>${u.version}</b></a>`, stateBadge(store, u), u.date, num(installed(store, u.version)),
    html`<a class="button small plain" href="/admin/updates/${u.version}">Open</a>`]), 'None yet.')}
${button(c, 'look', 'Look on GitHub for new versions', {}, 'small plain')}`, { ...c, here: '/updates' });
}

export const versionOf = (store, version) => pushedVersion(store, version) || updates.find((u) => u.version === version) || null;

export function versionPage(c, version) {
  const { store } = c;
  const u = versionOf(store, version);
  if (!u) return show('Not found', html`<h1>Not found</h1><p>There is no version ${version} here. <a href="/admin/updates">All versions</a></p>`, { ...c, status: 404 });
  const state = stateOfVersion(store, u);
  const own = updates.find((x) => x.version === version);
  const missing = u.pushed ? missingFrom(u.files) : [];
  const takeBack = state !== 'nobody' && html`<h2>Take it back</h2>
<div class="acts">Consoles are not offered it any more${state === 'everyone' ? ', and the website goes back to the version before' : ''}. Those that have it already keep it, until
their owner goes back under Updates in the app.
${button(c, 'version-back', 'Take it back', { version }, 'bad')}</div>`;
  const files = html`<div class="card"><table class="facts">${u.files.map((f) => html`<tr><th>${EDITIONS[f.edition].name}</th><td>${size(f.size)}, ${
    store.has(f) ? 'here and checked' : 'not here yet'} <span class="quiet more">SHA-1 <code>${f.sha1}</code></span></td></tr>`)}${
    missing.map((k) => html`<tr><th>${EDITIONS[k].name}</th><td>Missing. <a href="/admin/updates">Upload it</a> as well.</td></tr>`)}
<tr><th>Updated on a DS</th><td>${num(installed(store, version))}</td></tr>
${u.pushed && html`<tr><th>From testers' pages</th><td>${many(installed(store, version, 'test'), 'download')}</td></tr>`}</table></div>`;
  if (!u.pushed)
    return show(`DS Medic ${version}`, html`<h1>DS Medic ${version} ${stateBadge(store, u)}</h1>
<p>This version is in the project's own list, for ${WHO[u.who]}. Consoles get it once ${u.tag} is on GitHub.</p>
${files}
<h2>What is new</h2>
<div class="card"><ul>${u.notes.map((x) => html`<li>${x}</li>`)}</ul></div>
${takeBack}
${state === 'nobody' && store.isReleased(u) ? html`<h2>Give it out again</h2>${form(c, 'version-again', html`${hidden({ version })}
${password('Needed, because consoles install it.')}<button>Push to ${WHO[u.who]}</button>`, 'card form')}` : ''}
<p><a href="/admin/updates">All versions</a></p>`, { ...c, here: '/updates' });
  return show(`DS Medic ${version}`, html`<h1>DS Medic ${version} ${stateBadge(store, u)}</h1>
${files}
<h2>${state === 'nobody' ? 'Push it' : 'Change it'}</h2>
${own && store.isReleased(own) ? '' : form(c, 'version', html`${hidden({ version })}
${area(c, 'notes', 'What is new', { or: u.notes.join('\n'), rows: 8, most: 1200, hint: `One line for each thing, up to ${NOTES} lines with ${NOTE} characters. DS Medic shows them before it updates, and the website lists them.` })}
${password('Needed to push, because consoles install what you push. Not to save.')}
<p class="choices">${['testers', 'beta', 'everyone'].map((who) => (state === who ? html`<span class="badge ${LOOK[who]}">On ${WHO[who]}</span>
` : html`<button name="to" value="${who}">Push to ${WHO[who]}</button>
`))}<button name="to" value="save" class="plain">Only save</button></p>
<p class="quiet"><b>Tester:</b> only the consoles on the <a href="/admin/testers">testers' list</a>. <b>Beta:</b> everyone who chooses Beta in the app or on the website,
and the testers. <b>Main:</b> everyone. Testers with DS Medic 1.3.2 or older, or without Wi-Fi, get it from their own download page: open a tester to see
its address.${u.tag ? '' : ' It is not on GitHub: the website gives out the files that you uploaded here.'}</p>`, 'card form')}
${takeBack}
${state === 'nobody' && html`<h2>Delete</h2>${button(c, 'version-delete', 'Delete this version', { version }, 'bad')}`}
<p><a href="/admin/updates">All versions</a></p>`, { ...c, here: '/updates' });
}

// ---- the website: news, files and tips ---------------------------------------------------------

const WEBSITE = [['/admin/website', 'News'], ['/admin/website/files', 'Files'], ['/admin/website/tips', 'Tips for Repair Mode']];

// The one to change, when the address has ?edit=
const toEdit = (c, table, key) => c.store.one(`SELECT * FROM ${table} WHERE ${key} = ?`, c.url.searchParams.get('edit') ?? '');

export function newsPage(c) {
  const { store } = c;
  const all = store.all('SELECT * FROM news ORDER BY id DESC');
  const old = toEdit(c, 'news', 'id');
  return show('News', html`<h1>Website and app</h1>
${tabs(WEBSITE, '/admin/website')}
<h2>${old ? 'Change news' : 'Write news'}</h2>
${form(c, 'news-save', html`${old && hidden({ id: old.id })}
${field(c, 'title', 'Title', { or: old?.title, maxlength: 80, required: true, autocomplete: 'off' })}
${area(c, 'text', 'Text', { or: old?.text, rows: 5, hint: 'Links that start with https:// work on the website.' })}
${tick(c, 'site', 'Show it on the home page', old ? old.site === 1 : true)}
${choice(c, 'app', 'Show it in DS Medic to', APP, old?.app || 'nobody', `Each console shows it once, the next time it goes online. There is room for a title of ${MESSAGE.title} characters and a text of about ${MESSAGE.lines * MESSAGE.wide - 80}.`)}
<button>${old ? 'Save' : 'Publish'}</button>${old && html` <a class="button plain" href="/admin/website">Do not change it</a>`}`, 'card form')}
<h2>All news</h2>
${all.length ? all.map((x) => html`<article class="card"><p><b>${x.title}</b> <span class="quiet">${ago(x.at, c.now)}</span></p>
<p class="said">${x.text}</p>
<p class="quiet">${[x.site && 'On the home page', x.app !== 'nobody' && `In the app: ${APP[x.app].toLowerCase()}`].filter(Boolean).join('. ')}.</p>
<a class="button small plain" href="/admin/website?edit=${x.id}">Change</a> ${button(c, 'news-delete', 'Delete', { id: x.id }, 'small bad')}</article>`) : html`<p class="quiet">None yet.</p>`}`, { ...c, here: '/website' });
}

export function filesPage(c) {
  const { store } = c;
  const all = store.all('SELECT * FROM uploads ORDER BY at DESC').map((f) => ({ ...f, tool: f.tool && JSON.parse(f.tool) }));
  const got = (name) => store.one("SELECT n FROM downloads WHERE place = 'own' AND file = ?", name)?.n || 0;
  const old = all.find((f) => f.name === c.url.searchParams.get('edit'));
  return show('Files', html`<h1>Website and app</h1>
${tabs(WEBSITE, '/admin/website/files')}
<h2>${old ? `Change ${old.name}` : 'Add a file'}</h2>
${upload(c, 'file', html`${old && hidden({ old: old.name })}
<p class="field"><label for="file">${old ? 'New file, if it changed' : 'File'}</label><input id="file" name="files" type="file"${old ? '' : html` required`}>
<small>Up to ${LIMITS.ownFile / 1024 / 1024} MB. Only add what you may give away. A file with the same name is replaced.</small></p>
${field(c, 'about', 'What it is', { or: old?.about, maxlength: 190, autocomplete: 'off', required: true })}
${tick(c, 'site', 'Offer it on the home page', old ? old.site === 1 : true)}
<fieldset><legend>In DS Medic</legend>
${tick(c, 'tool', 'Also offer it under Install Tools', Boolean(old?.tool))}
${field(c, 'title', 'Name in the app', { or: old?.tool?.title, maxlength: 38, autocomplete: 'off' })}
${field(c, 'install', 'Where it goes on the card', { or: old?.tool?.install, maxlength: 95, autocomplete: 'off', placeholder: '/roms/nds/MyApp.nds' })}
${choice(c, 'console', 'For', CONSOLES, old?.tool?.console || 'any')}
${tick(c, 'nand', "It changes the DSi's NAND when it runs: DS Medic warns about that first", Boolean(old?.tool?.nand))}
${password('Only needed for Install Tools, because consoles install it.')}
</fieldset>
<button>${old ? 'Save' : 'Upload'}</button>${old && html` <a class="button plain" href="/admin/website/files">Do not change it</a>`}`)}
<h2>All files</h2>
${table(['File', 'What it is', 'Offered', 'Downloads', 'Added', ''], all.map((f) => [
    html`${f.site ? html`<a class="name" href="/files/${f.name}"><b>${f.name}</b></a>` : html`<b class="name">${f.name}</b>`} <span class="quiet more">${size(f.size)}</span>`,
    html`<span class="long">${f.about}</span>`,
    [f.site && 'Home page', f.tool && `Install Tools: ${f.tool.install}`].filter(Boolean).join(', '), num(got(f.name)), ago(f.at, c.now),
    html`<a class="button small plain" href="/admin/website/files?edit=${f.name}">Change</a> ${button(c, 'file-delete', 'Delete', { name: f.name }, 'small bad')}`]), 'None yet.')}`,
  { ...c, here: '/website' });
}

export function tipsPage(c) {
  const { store, url } = c;
  const old = toEdit(c, 'tips', 'id');
  const from = (k) => old?.[k] ?? (url.searchParams.get(k) || '').slice(0, 120);
  const all = store.all('SELECT * FROM tips ORDER BY id DESC');
  return show('Tips', html`<h1>Website and app</h1>
${tabs(WEBSITE, '/admin/website/tips')}
<p>Repair Mode shows a tip for each problem that it cannot fix by itself. The app has ${num(readTips(fixesFor(store)).length - all.length)} of them.
Yours come first, and consoles get them with <b>Check online for fixes</b>.</p>
<h2>${old ? 'Change a tip' : 'Write a tip'}</h2>
${form(c, 'tip-save', html`${old && hidden({ id: old.id })}
${choice(c, 'section', 'For problems of', SECTIONS, from('section') || 'storage')}
${field(c, 'words', 'With these words in the result', { or: from('words'), maxlength: 120, autocomplete: 'off', hint: 'Put | between alternatives. Leave it empty for every problem of this check.' })}
${field(c, 'title', 'Title', { or: old?.title, maxlength: 36, autocomplete: 'off', required: true, hint: 'Up to 36 characters, for example: Use 32 KB clusters' })}
${area(c, 'text', 'What to do', { or: old?.text, rows: 6, most: 400, hint: 'Up to 300 characters.' })}
<button>${old ? 'Save' : 'Add tip'}</button>${old && html` <a class="button plain" href="/admin/website/tips">Do not change it</a>`}`, 'card form')}
<h2>Your tips</h2>
${all.length ? all.map((t) => html`<article class="card"><p><b>${t.title}</b> <span class="quiet">${SECTIONS[t.section]}${t.words && `: ${t.words}`}</span></p>
<p class="said">${t.text}</p>
<a class="button small plain" href="/admin/website/tips?edit=${t.id}">Change</a> ${button(c, 'tip-delete', 'Delete', { id: t.id }, 'small bad')}</article>`) : html`<p class="quiet">None yet. <a href="/admin#problems">The most common problems</a> on the overview say which ones have no tip.</p>`}`,
  { ...c, here: '/website' });
}

// ---- overview ----------------------------------------------------------------------------------

// What went wrong on the server itself, as store.js counts it.
const WRONG = {
  box: 'A message from a console could not be handled',
  look: 'The look for new versions failed',
  github: 'Neither GitHub nor Shields.io told the number of downloads',
  password: 'Somebody tried a wrong password for this page',
};
const wrongText = (what) => WRONG[what] || `${what.replace(/^file /, '')} could not be fetched from its project, or was not the right file`;

const activity = (c, most) => {
  const rows = c.store.all(`SELECT at, what FROM acts ORDER BY n DESC LIMIT ${most}`);
  return rows.length ? html`<ul class="acts">${rows.map((a) => html`<li>${a.what} <span class="quiet">${ago(a.at, c.now)}</span></li>`)}</ul>` : html`<p class="quiet">Nothing yet.</p>`;
};

export function overview(c) {
  const { store, now } = c;
  const since = now - 30 * DAY;
  const total = store.one('SELECT count(*) AS n, count(DISTINCT device) AS c FROM reports');
  const month = store.one('SELECT count(*) AS n, count(DISTINCT device) AS c FROM reports WHERE at >= ?', since);
  const words = store.one('SELECT count(*) AS n FROM feedback').n;
  const testers = store.one('SELECT count(*) AS n, count(CASE WHEN seen >= ? THEN 1 END) AS c FROM testers', now - 7 * DAY);
  const used = store.sql.databaseSize;
  const got = store.downloads();
  const found = newOnGitHub(store);
  const wrong = store.all(
    `SELECT substr(what, 7) AS what, sum(n) AS n, max(day) AS last FROM counts WHERE what LIKE 'wrong %' AND day >= ?
     GROUP BY what ORDER BY last DESC, what LIMIT 25`, day(since));
  const problems = store.all(
    `SELECT json_extract(p.value, '$[0]') AS sec, json_extract(p.value, '$[1]') AS st, json_extract(p.value, '$[2]') AS line,
       count(DISTINCT r.device) AS c
     FROM reports r, json_each(r.problems) p WHERE r.at >= ? GROUP BY sec, st, line ORDER BY c DESC, line LIMIT 15`, since);
  const tips = readTips(fixesFor(store));
  const tipCell = (p) => {
    const tip = tipFor(tips, p.sec, p.st, p.line);
    const to = new URLSearchParams({ section: Object.hasOwn(SECTIONS, p.sec) ? p.sec : '*', words: wordsOf(p.line) });
    return tip ? html`<span class="quiet">${tip}</span>` : html`<a href="/admin/website/tips?${to.toString()}">Write one</a>`;
  };
  const by = (column) =>
    store.all(`SELECT ${column} AS name, count(DISTINCT device) AS c FROM reports WHERE at >= ? AND ${column} IS NOT NULL
      GROUP BY name ORDER BY c DESC, name LIMIT 8`, since);
  const share = (title, rows) => html`<section class="card"><h3>${title}</h3>${
    rows.length ? html`<table class="share">${rows.map((r) => html`<tr><td>${r.name}</td><td>${num(r.c)}</td></tr>`)}</table>`
      : html`<p class="quiet">None yet</p>`}</section>`;
  const off = Object.keys(SWITCHES).filter((k) => !store.on(k));
  const doIt = (to, what, more) => html`<a class="card do" href="/admin${to}"><b>${what}</b> <span>${more}</span></a>`;
  return show('Overview', html`<h1>Overview</h1>
${off.length ? html`<p class="note">Turned off in <a href="/admin/settings">Settings</a>: ${off.map((k) => SWITCHES[k]).join(', ')}.</p>` : ''}
${used > LIMITS.storage * 0.8 ? html`<p class="note bad">The storage is ${Math.round((100 * used) / LIMITS.storage)}% full.
New reports are refused when it is full: delete old ones under <a href="/admin/data">Data</a>.</p>` : ''}
${wrongFiles(store)}${found.map(({ tag }) => html`<p class="note">${tag} is on GitHub, but no console gets it yet. <a href="/admin/updates">Push it</a></p>`)}
${waitingFor(store).map((t) => html`<p class="note">Another console, or another memory card, named the serial number of the tester ${t.name || t.who}.
<a href="/admin/testers/${t.who}#cards">Let it in or keep it out</a></p>`)}
<div class="tiles">${doIt('/updates', 'Push an update', 'Give consoles a new DS Medic')}${doIt('/testers', 'Add a tester', 'Unlock features for a console')}${
    doIt('/website', 'Write news', 'For the website and the app')}${doIt('/website/files', 'Add a file', 'For the website and Install Tools')}</div>
<h2>In numbers</h2>
<div class="tiles three">
<div class="card"><b>${num(store.counted('reports', now))}</b>reports today</div>
<div class="card"><b>${num(month.c)}</b>${month.c === 1 ? 'console' : 'consoles'} in 30 days, with ${many(month.n, 'report')}</div>
<div class="card"><b>${num(words)}</b>feedback messages</div>
<div class="card"><b>${num(testers.n)}</b>${testers.n === 1 ? 'tester' : 'testers'}, ${num(testers.c)} online this week</div>
<div class="card"><b>${num(got.github + got.website + got.console)}</b>downloads: ${num(got.github)} on GitHub, ${num(got.website)} on the
website, ${num(got.console)} updates on a DS</div>
<div class="card"><b>${size(used)}</b>of ${size(LIMITS.storage)} used, with ${many(total.n, 'report')}</div>
</div>
<h2>Newest reports</h2>
${table(REPORT_HEAD, reportRows(c, store.all(`SELECT ${REPORT_COLUMNS} FROM reports ORDER BY n DESC LIMIT 6`)), 'No reports yet.')}
${total.n > 6 && html`<p><a href="/admin/reports">All reports</a></p>`}
<h2>Newest feedback</h2>
${words ? feedbackCards(c, store.all('SELECT * FROM feedback ORDER BY n DESC LIMIT 3')) : html`<p class="quiet">No feedback yet.</p>`}
${words > 3 && html`<p><a href="/admin/feedback">All feedback</a></p>`}
<h2 id="problems">Most common problems</h2>
<p class="quiet">In the last 30 days, by the number of consoles that have it. Numbers are shown as #. The tip is what Repair Mode says about it.</p>
${table(['Consoles', 'Check', 'Problem', 'Tip'], problems.map((p) => [num(p.c), html`${badge(p.st)} ${SECTIONS[p.sec] || p.sec}`,
    html`<a class="long" href="/admin/reports?problem=${encodeURIComponent(p.sec + ' ' + p.line)}">${p.line}</a>`, tipCell(p)]), 'No problems reported yet.')}
<h2>Consoles</h2>
<div class="tiles">${share('Models', by('model'))}${share('Motherboards', by('board'))}${share('System versions', by('sysver'))}${
    share('Flashcarts', by('flashcart'))}${share('DS Medic versions', by('version'))}</div>
<h2>The server itself</h2>
${table(['What went wrong', 'Times', 'Last'], wrong.map((w) => [wrongText(w.what), num(w.n), w.last]), 'Nothing went wrong in the last 30 days.')}
<h2>What you did last</h2>
${activity(c, 6)}`, { ...c, here: '' });
}

// ---- data and settings -------------------------------------------------------------------------

export function dataPage(c) {
  const { store } = c;
  const got = (name, time) => store.one(`SELECT count(*) AS n, min(${time}) AS first, max(${time}) AS last FROM ${name}`);
  const row = (what, name, time) => {
    const g = got(name, time);
    return [html`<b>${what}</b>`, num(g.n), g.n ? `${day(g.first)} to ${day(g.last)}` : '-',
      g.n ? html`${button(c, 'export', 'For Excel (CSV)', { what: name, as: 'csv' }, 'small plain')} ${button(c, 'export', 'Everything (JSON)', { what: name, as: 'json' }, 'small plain')}` : ''];
  };
  return show('Data', html`<h1>Data</h1>
<h2>What is stored</h2>
${table(['What', 'How many', 'From', 'Download a copy'], [row('Reports', 'reports', 'at'), row('Feedback', 'feedback', 'at'), row('Testers', 'testers', 'at'), row('Blocked consoles', 'blocked', 'at')], '')}
<p class="quiet">${size(store.sql.databaseSize)} of ${size(LIMITS.storage)} used. Copies hold serial numbers: keep them private.</p>
<h2>Delete</h2>
<div class="card"><p>Reports and feedback are deleted by themselves after ${LIMITS.keepDays} days. To delete single ones, choose them in
<a href="/admin/reports">Reports</a> or <a href="/admin/feedback">Feedback</a>.</p>
${form(c, 'delete-old', html`<label for="days">Delete reports and feedback older than</label>
<input id="days" name="days" type="number" min="1" max="${LIMITS.keepDays}" value="90" required> days
<button class="bad">Delete</button>`, 'row')}
${form(c, 'delete-all', html`<label for="sure">To delete all reports and all feedback, type DELETE</label>
<input id="sure" name="sure" autocomplete="off" maxlength="10" required>
<button class="bad">Delete everything</button>`, 'row')}</div>
<h2>What was done on these pages</h2>
<div class="card">${activity(c, 60)}</div>`, { ...c, here: '/data' });
}

export function settingsPage(c) {
  const { store } = c;
  return show('Settings', html`<h1>Settings</h1>
<h2>What the server does</h2>
<div class="card switches">${Object.entries(SWITCHES).map(([k, name]) => html`<div><span class="badge ${store.on(k) ? 'pass' : 'none'}">${
    store.on(k) ? 'ON' : 'OFF'}</span> ${name} ${button(c, 'switch', store.on(k) ? 'Turn off' : 'Turn on', { name: k, to: store.on(k) ? '0' : '1' }, 'small plain')}</div>`)}
<p class="quiet">While reports are off they wait on the consoles' cards. What testers can use is under <a href="/admin/testers#features">Testers</a>.</p></div>
<h2>The server's key</h2>
<div class="card"><p>DS Medic encrypts for this server's key, which is built into the app. If the server is ever deleted, the app
needs the same key again: keep a copy somewhere safe, and show it to nobody. With it, somebody could read what consoles send.</p>
<p class="quiet">Public key (not secret): <code>${store.publicKey()}</code><br>And the one for signatures: <code>${store.signKey()}</code><br>${
    store.seedFrom === 'secret' ? 'The key comes from the secret SERVER_SEED.'
      : store.seedFrom === 'bad-secret' ? 'SERVER_SEED is set but is not 64 hex digits, so it is not used.'
        : 'The server made the key itself and keeps it in its storage.'}</p>
${form(c, 'key', html`<label for="again">Password again</label>
<input id="again" name="password" type="password" autocomplete="current-password" maxlength="200" required>
<button>Download the key</button>`, 'row')}</div>
<h2>Password and signing out</h2>
<div class="card"><p>You are signed in for 12 hours. The password is the secret <code>ADMIN_PASSWORD</code> of this Worker in the Cloudflare dashboard:
change it there, and everybody is signed out.</p>
${button(c, 'sign-out', 'Sign out')} ${button(c, 'sign-out-all', 'Sign out everywhere', {}, 'plain')}</div>
<p class="quiet">More in the <a href="${GUIDE}">guide</a>.</p>`, { ...c, here: '/settings' });
}
