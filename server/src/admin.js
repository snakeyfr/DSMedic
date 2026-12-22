// DS Medic server - the private pages: what consoles reported, and what users
// wrote. Only for whoever knows ADMIN_PASSWORD, which is a secret in the
// Cloudflare dashboard and is not known to this code or the repository.
//
// Everything shown here came from strangers' consoles: html`` escapes it all,
// and the pages run no scripts. Every change needs a POST with the form's
// token, from this site itself.
// SPDX-License-Identifier: MIT
import { concat, digest, fromUtf8, hex, readBytes, same, utf8 } from './bytes.js';
import { DEVICE_ID, SERIAL, passwordProblem } from './check.js';
import { html, page } from './html.js';
import { DAY, HOUR, LIMITS, SWITCHES, addressKey, day } from './limits.js';
import { updates } from './lists.js';

const COOKIE = '__Host-dsmedic';
const SESSION = 12 * HOUR;
const PER_PAGE = 50;
const PRIVATE = { 'Cache-Control': 'no-store', 'X-Robots-Tag': 'noindex, nofollow' };
const DOC = 'https://github.com/snakeyfr/DSMedic/blob/main/server/README.md';

// ---- signing in ----------------------------------------------------------------------------------

async function hmac(key, text) {
  const k = await crypto.subtle.importKey('raw', key, { name: 'HMAC', hash: 'SHA-256' }, false, ['sign']);
  return hex(new Uint8Array(await crypto.subtle.sign('HMAC', k, utf8(text))));
}

// A key that changes with the password: a new one signs everybody out.
const adminKey = (store) =>
  digest('SHA-256', concat(utf8('DSMedic admin v1'), store.seed().seed, utf8(store.env.ADMIN_PASSWORD)));

async function makeSession(store, now) {
  const start = `${now}.${hex(crypto.getRandomValues(new Uint8Array(16)))}`;
  return `${start}.${await hmac(await adminKey(store), 'session ' + start)}`;
}

// The session's own form token, or null when nobody is signed in.
async function checkSession(store, request, now) {
  const m = new RegExp(`(?:^|;\\s*)${COOKIE}=(\\d{13})\\.([0-9a-f]{32})\\.([0-9a-f]{64})(?:;|$)`).exec(
    request.headers.get('Cookie') || '');
  if (!m) return null;
  const at = Number(m[1]);
  if (at > now || now - at > SESSION || at < Number(store.meta('signed_out_before') || 0)) return null;
  const key = await adminKey(store);
  if (!same(utf8(m[3]), utf8(await hmac(key, `session ${m[1]}.${m[2]}`)))) return null;
  return hmac(key, `form ${m[1]}.${m[2]}`);
}

const cookie = (value, age) => `${COOKIE}=${value}; Path=/; Max-Age=${age}; Secure; HttpOnly; SameSite=Strict`;

// A form on this site sent it, not another one.
function fromHere(request, url) {
  const site = request.headers.get('Sec-Fetch-Site');
  const origin = request.headers.get('Origin');
  return (!site || site === 'same-origin') && (!origin || origin === url.origin);
}

// A form's fields, or null when it is too big to be from here.
async function fields(request) {
  const bytes = await readBytes(request, 4096);
  return bytes && new URLSearchParams(fromUtf8(bytes));
}

async function samePassword(given, wanted) {
  return same(await digest('SHA-256', utf8(given)), await digest('SHA-256', utf8(wanted)));
}

const go = (where, headers = {}) => new Response(null, { status: 303, headers: { Location: where, ...PRIVATE, ...headers } });
const tooBig = () => new Response(null, { status: 413, headers: PRIVATE });

// ---- pieces of pages -------------------------------------------------------------------------------

const when = (ms) => new Date(ms).toISOString().slice(0, 16).replace('T', ' ');
const num = (n) => Number(n || 0).toLocaleString('en-US');
const mb = (n) => (n / 1024 / 1024).toFixed(1) + ' MB';
const badge = (status) => html`<span class="badge ${String(status || 'none').toLowerCase()}">${status || '-'}</span>`;
const mark = (score) =>
  score === null ? html`<span class="badge none">-</span>`
    : html`<span class="badge ${score >= 80 ? 'pass' : score >= 60 ? 'warn' : 'fail'}">${score}</span>`;

function show(title, body, { token, status = 200, here = '' } = {}) {
  const link = (to, name) => html`<a href="${to}"${here === to ? html` aria-current="page"` : ''}>${name}</a>`;
  const nav = token && html`<nav>${link('/admin', 'Overview')}${link('/admin/reports', 'Reports')}${
    link('/admin/feedback', 'Feedback')}${link('/admin/settings', 'Settings')}</nav>`;
  return page(title + ' - DS Medic admin', body, { status, headers: PRIVATE, nav: nav || '' });
}

const button = (token, act, label, fields = {}, look = '') => html`<form method="post" action="/admin/do" class="inline">
<input type="hidden" name="token" value="${token}"><input type="hidden" name="act" value="${act}">${
  Object.entries(fields).map(([k, v]) => html`<input type="hidden" name="${k}" value="${v}">`)}
<button class="${look}">${label}</button></form>`;

const table = (head, rows, empty) =>
  rows.length
    ? html`<div class="wide"><table><thead><tr>${head.map((h) => html`<th>${h}</th>`)}</tr></thead><tbody>${rows}</tbody></table></div>`
    : html`<p class="quiet">${empty}</p>`;

// ---- the pages ----------------------------------------------------------------------------------------

function loginPage(message, status = 200) {
  return show('Sign in', html`<h1>Admin</h1>
${message && html`<p class="note bad">${message}</p>`}
<form method="post" action="/admin/login" class="card login">
<label for="pw">Password</label>
<input id="pw" name="password" type="password" autocomplete="current-password" maxlength="200" required autofocus>
<button>Sign in</button>
</form>`, { status });
}

function setupPage(problem) {
  return show('Set up', html`<h1>The admin page is off</h1>
<p>${problem}</p>
<ol>
<li>In the Cloudflare dashboard open <b>Workers &amp; Pages</b>, then this Worker, then <b>Settings</b>.</li>
<li>Under <b>Variables and Secrets</b> choose <b>Add</b>, type <b>Secret</b>, name <code>ADMIN_PASSWORD</code>.</li>
<li>Use a long password that you use nowhere else (12 characters or more), then deploy.</li>
</ol>
<p>Everything else on this server works without it. More in the <a href="${DOC}">setup guide</a>.</p>`, { status: 503 });
}

function reportRows(rows) {
  return rows.map((r) => html`<tr><td><a href="/admin/reports/${r.id}">${r.id}</a></td><td>${when(r.at)}</td>
<td>${r.model}</td><td>${r.board || '-'}</td><td>${r.sysver || r.mode || '-'}</td><td>${r.version}</td><td>${mark(r.score)}</td>
<td>${r.fails ? html`<span class="badge fail">${r.fails}</span>` : ''}${r.warns ? html`<span class="badge warn">${r.warns}</span>` : ''}</td></tr>`);
}
const REPORT_HEAD = ['Report', 'When (UTC)', 'Console', 'Board', 'System', 'App', 'Health', 'Problems'];
const REPORT_COLUMNS = 'n, id, at, model, board, sysver, mode, version, score, fails, warns';

function feedbackCards(rows, token) {
  return rows.map((f) => {
    const b = JSON.parse(f.body);
    const bad = (b.results || []).filter((r) => r.status === 'WARN' || r.status === 'FAIL');
    return html`<article class="card">
<p><b>${f.kind}</b>${f.rating ? html` <span class="stars">${'★'.repeat(f.rating)}${'☆'.repeat(5 - f.rating)}</span>` : ''}
<span class="quiet">${f.id}, ${when(f.at)}</span></p>
<p>${f.text || '(no message)'}</p>
<p class="quiet">${[b.device.model, b.device.system_version, b.device.flashcart, `DS Medic ${f.version} ${b.app.edition || ''}`].filter(Boolean).join(', ')}
${bad.length ? html`<br>Problems: ${bad.map((r) => `${r.id} ${r.status}`).join(', ')}` : ''}</p>
${token && button(token, 'delete-feedback', 'Delete', { id: f.id }, 'small bad')}</article>`;
  });
}

// What went wrong on the server itself, as store.js counts it.
const WRONG = {
  box: 'A message from a console could not be handled',
  look: 'The look for new versions failed',
  github: 'Neither GitHub nor Shields.io told the number of downloads',
};
const wrongText = (what) => WRONG[what] || `${what.replace(/^file /, '')} could not be fetched from its project, or was not the right file`;

function overview(store, token, now) {
  const since = now - 30 * DAY;
  const total = store.one('SELECT count(*) AS n, count(DISTINCT device) AS c FROM reports');
  const month = store.one('SELECT count(*) AS n, count(DISTINCT device) AS c FROM reports WHERE at >= ?', since);
  const words = store.one('SELECT count(*) AS n FROM feedback').n;
  const used = store.sql.databaseSize;
  const got = store.downloads();
  const wrong = store.all(
    `SELECT substr(what, 7) AS what, sum(n) AS n, max(day) AS last FROM counts WHERE what LIKE 'wrong %' AND day >= ?
     GROUP BY what ORDER BY last DESC, what LIMIT 25`, day(since));
  const problems = store.all(
    `SELECT json_extract(p.value, '$[0]') AS sec, json_extract(p.value, '$[1]') AS st, json_extract(p.value, '$[2]') AS line,
       count(DISTINCT r.device) AS c
     FROM reports r, json_each(r.problems) p WHERE r.at >= ? GROUP BY sec, st, line ORDER BY c DESC, line LIMIT 25`, since);
  const by = (column) =>
    store.all(`SELECT ${column} AS name, count(DISTINCT device) AS c FROM reports WHERE at >= ? AND ${column} IS NOT NULL
      GROUP BY name ORDER BY c DESC, name LIMIT 12`, since);
  const share = (title, rows) => html`<section class="card"><h3>${title}</h3>${
    rows.length ? html`<table class="share">${rows.map((r) => html`<tr><td>${r.name}</td><td>${num(r.c)}</td></tr>`)}</table>`
      : html`<p class="quiet">None yet</p>`}</section>`;
  const off = Object.keys(SWITCHES).filter((k) => !store.on(k));
  return show('Overview', html`<h1>Overview</h1>
${off.length ? html`<p class="note">Turned off in Settings: ${off.map((k) => SWITCHES[k]).join(', ')}.</p>` : ''}
${used > LIMITS.storage * 0.8 ? html`<p class="note bad">The storage is ${Math.round((100 * used) / LIMITS.storage)}% full.
New reports are refused when it is full: delete old ones in Settings.</p>` : ''}
<div class="tiles">
<div class="card"><b>${num(store.counted('reports', now))}</b>reports today</div>
<div class="card"><b>${num(month.n)}</b>in 30 days, from ${num(month.c)} console${month.c === 1 ? '' : 's'}</div>
<div class="card"><b>${num(total.n)}</b>stored, from ${num(total.c)} console${total.c === 1 ? '' : 's'}</div>
<div class="card"><b>${num(words)}</b>feedback messages</div>
<div class="card"><b>${num(got.github + got.website + got.console)}</b>downloads: ${num(got.github)} on GitHub, ${num(got.website)} on the
website, ${num(got.console)} updates on a DS</div>
<div class="card"><b>${mb(used)}</b>of ${mb(LIMITS.storage)} used</div>
</div>
<h2>Most common problems</h2>
<p class="quiet">In the last 30 days, by the number of consoles that have it. Numbers are shown as #.</p>
${table(['Consoles', 'Check', '', 'Problem'], problems.map((p) => html`<tr><td>${num(p.c)}</td><td>${p.sec}</td><td>${badge(p.st)}</td>
<td><a href="/admin/reports?problem=${encodeURIComponent(p.sec + ' ' + p.line)}">${p.line}</a></td></tr>`), 'No problems reported yet.')}
<h2>Consoles</h2>
<div class="tiles">${share('Models', by('model'))}${share('Motherboards', by('board'))}${share('System versions', by('sysver'))}${
    share('Flashcarts', by('flashcart'))}${share('DS Medic versions', by('version'))}</div>
<h2>The server itself</h2>
${table(['What went wrong', 'Times', 'Last'], wrong.map((w) => html`<tr><td>${wrongText(w.what)}</td><td>${num(w.n)}</td><td>${w.last}</td></tr>`),
    'Nothing went wrong in the last 30 days.')}
<h2>Newest reports</h2>
${table(REPORT_HEAD, reportRows(store.all(`SELECT ${REPORT_COLUMNS} FROM reports ORDER BY n DESC LIMIT 10`)), 'No reports yet.')}
<h2>Newest feedback</h2>
${words ? feedbackCards(store.all('SELECT * FROM feedback ORDER BY n DESC LIMIT 3')) : html`<p class="quiet">No feedback yet.</p>`}`,
  { token, here: '/admin' });
}

function reportList(store, token, url) {
  const q = (url.searchParams.get('q') || '').trim().slice(0, 60);
  const problem = (url.searchParams.get('problem') || '').slice(0, 300);
  const only = url.searchParams.get('only') === 'problems';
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
    add(`instr(lower(model || ' ' || ifnull(board, '') || ' ' || ifnull(sysver, '') || ' ' || ifnull(flashcart, '') || ' '
      || version || ' ' || ifnull(edition, '')), lower(?)) > 0`, q);
  if (problem) {
    const cut = problem.indexOf(' ');
    add(`EXISTS (SELECT 1 FROM json_each(reports.problems) p WHERE json_extract(p.value, '$[0]') = ?
      AND json_extract(p.value, '$[2]') = ?)`, problem.slice(0, cut), problem.slice(cut + 1));
  }
  if (only) add('fails + warns > 0');
  if (before > 0) add('n < ?', before);
  const rows = store.all(`SELECT ${REPORT_COLUMNS} FROM reports ${where.length ? 'WHERE ' + where.join(' AND ') : ''}
    ORDER BY n DESC LIMIT ${PER_PAGE + 1}`, ...args);
  const more = rows.length > PER_PAGE;
  if (more) rows.pop();
  const next = new URLSearchParams();
  if (q) next.set('q', q);
  if (problem) next.set('problem', problem);
  if (only) next.set('only', 'problems');
  if (more) next.set('before', rows[rows.length - 1].n);
  return show('Reports', html`<h1>Reports</h1>
<form class="card search" action="/admin/reports">
<label for="q">Report ID, device ID, serial number, or words such as a model</label>
<input id="q" name="q" value="${q}" maxlength="60">
<label class="check"><input type="checkbox" name="only" value="problems"${only ? html` checked` : ''}> Only with problems</label>
<button>Search</button></form>
${problem ? html`<p class="note">With this problem: ${problem} <a href="/admin/reports">Show all</a></p>` : ''}
${table(REPORT_HEAD, reportRows(rows), 'Nothing found.')}
${more ? html`<p><a class="button" href="/admin/reports?${next.toString()}">Older reports</a></p>` : ''}`,
  { token, here: '/admin/reports' });
}

function reportPage(store, token, id) {
  const r = store.one('SELECT * FROM reports WHERE id = ?', id);
  if (!r) return show('Not found', html`<h1>Not found</h1><p>There is no report ${id}. It may have been deleted.</p>`, { token, status: 404 });
  const b = JSON.parse(r.body);
  const d = b.device;
  const others = store.one('SELECT count(*) AS n FROM reports WHERE device = ?', r.device).n;
  const facts = [
    ['Console', [d.model, d.model_no && `(${d.model_no})`].filter(Boolean).join(' ')],
    ['Motherboard', [d.board, d.board_sure && `(${d.board_sure})`].filter(Boolean).join(' ')],
    ['Serial number', d.serial], ['System version', d.system_version], ['Region', d.region], ['Language', d.language],
    ['Mode', d.mode], ['Firmware', [d.firmware, d.console_type && `(${d.console_type})`].filter(Boolean).join(' ')],
    ['Unit', d.unit], ['Emulator', d.emulator], ['Card', d.storage], ['Flashcart', d.flashcart],
    ['Battery', d.battery_pct === null ? null : `${d.battery_pct}%${d.charging ? ', charging' : ''}`],
    ['Memory', d.ram_mb === null ? null : `${d.ram_mb} MB, ${num(d.heap_free_kb)} KB free`],
    ['DS Medic', `${b.app.version} ${b.app.edition || ''}`], ['Sent', `${when(r.at)} UTC, ${b.upload.trigger || ''}`],
    ['Device ID', html`<a href="/admin/reports?q=${r.device}">${r.device}</a> (${others} report${others === 1 ? '' : 's'})`],
  ].filter(([, v]) => v);
  return show(id, html`<h1>${id} ${mark(r.score)}</h1>
<div class="card"><table class="facts">${facts.map(([k, v]) => html`<tr><th>${k}</th><td>${v}</td></tr>`)}</table></div>
${b.errors.length ? html`<h2>Errors</h2><div class="card">${b.errors.map((x) => html`<p>${x}</p>`)}</div>` : ''}
${b.repairs.length ? html`<h2>Repairs</h2><div class="card"><table class="lines">${b.repairs.map(([s, t]) => html`<tr><td>${badge(s)}</td><td>${t}</td></tr>`)}</table></div>` : ''}
<h2>Checks</h2>
${b.results.map((x) => html`<details class="card"${x.warn || x.fail ? html` open` : ''}><summary>${badge(x.status)} <b>${x.title || x.id}</b>
<span class="quiet">${x.summary}</span></summary>
<table class="lines">${x.lines.map(([s, t]) => html`<tr><td>${badge(s)}</td><td>${t}</td></tr>`)}</table>
${x.cut ? html`<p class="quiet">${x.cut} more lines were left out by the console.</p>` : ''}</details>`)}
<h2>Delete</h2>
<p>${button(token, 'delete-report', 'Delete this report', { id }, 'bad')}
${others > 1 ? button(token, 'delete-console', `Delete all ${others} from this console`, { device: r.device }, 'bad') : ''}</p>`, { token });
}

const KINDS = ['problem', 'idea', 'confusing', 'praise'];

function feedbackPage(store, token, url) {
  const q = (url.searchParams.get('q') || '').trim().slice(0, 60);
  const kind = KINDS.find((k) => k === url.searchParams.get('kind')) || '';
  const before = Number(url.searchParams.get('before')) || Number.MAX_SAFE_INTEGER;
  const where = ['n < ?'];
  const args = [before];
  if (kind) {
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
<form class="card search" action="/admin/feedback">
<label for="q">Feedback ID, or a word</label>
<input id="q" name="q" value="${q}" maxlength="60">${kind && html`<input type="hidden" name="kind" value="${kind}">`}
<button>Search</button></form>
<p class="tabs">${['', ...KINDS].map((k) => html`<a href="${to({ q, kind: k })}"${k === kind ? html` aria-current="true"` : ''}>${k || 'All'}</a>`)}</p>
${rows.length ? feedbackCards(rows, token) : html`<p class="quiet">${q ? 'Nothing found.' : 'Nothing here yet.'}</p>`}
${more ? html`<p><a class="button" href="${to({ q, kind, before: rows[rows.length - 1].n })}">Older</a></p>` : ''}`,
  { token, here: '/admin/feedback' });
}

function settingsPage(store, token, message = null) {
  const field = html`<input type="hidden" name="token" value="${token}">`;
  const version = store.offered()?.version;
  const out = updates.find((u) => store.isReleased(u))?.version;
  return show('Settings', html`<h1>Settings</h1>
${message && html`<p class="note">${message}</p>`}
<h2>What the server does</h2>
<div class="card switches">${Object.entries(SWITCHES).map(([k, name]) => html`<p><span class="badge ${store.on(k) ? 'pass' : 'none'}">${
    store.on(k) ? 'ON' : 'OFF'}</span> ${name} ${button(token, 'switch', store.on(k) ? 'Turn off' : 'Turn on', { name: k, to: store.on(k) ? '0' : '1' }, 'small')}</p>`)}
<p class="quiet">Newest version offered to consoles: ${version || 'none yet'}.${
    out && out !== version ? ` ${out} is out, but the server does not have its files yet.` : ''} While reports are off they wait on
the consoles' cards.</p></div>
<h2>Old data</h2>
<div class="card"><p>Reports and feedback are deleted by themselves after ${LIMITS.keepDays} days.</p>
<form method="post" action="/admin/do" class="row">${field}<input type="hidden" name="act" value="delete-old">
<label for="days">Delete reports and feedback older than</label>
<input id="days" name="days" type="number" min="1" max="${LIMITS.keepDays}" value="90" required> days
<button class="bad">Delete</button></form>
<form method="post" action="/admin/do" class="row">${field}<input type="hidden" name="act" value="delete-all">
<label for="sure">To delete everything, type DELETE</label>
<input id="sure" name="sure" autocomplete="off" maxlength="10" required>
<button class="bad">Delete everything</button></form></div>
<h2>Copies</h2>
<div class="card"><p>One report or message on each line (JSON). They hold serial numbers: keep them private.</p>
<p>${button(token, 'export', 'Download reports', { what: 'reports' })} ${button(token, 'export', 'Download feedback', { what: 'feedback' })}</p></div>
<h2>The server's key</h2>
<div class="card"><p>DS Medic encrypts for this server's key, which is built into the app. If the server is ever deleted, the app
needs the same key again: keep a copy somewhere safe, and show it to nobody. With it, somebody could read what consoles send.</p>
<p class="quiet">Public key (not secret): <code>${store.publicKey()}</code><br>${
    store.seedFrom === 'secret' ? 'The key comes from the secret SERVER_SEED.'
      : store.seedFrom === 'bad-secret' ? 'SERVER_SEED is set but is not 64 hex digits, so it is not used.'
        : 'The server made the key itself and keeps it in its storage.'}</p>
<form method="post" action="/admin/do" class="row">${field}<input type="hidden" name="act" value="key">
<label for="again">Password again</label>
<input id="again" name="password" type="password" autocomplete="current-password" maxlength="200" required>
<button>Download the key</button></form></div>
<h2>Sign out</h2>
<p>${button(token, 'sign-out', 'Sign out')} ${button(token, 'sign-out-all', 'Sign out everywhere')}</p>`,
  { token, here: '/admin/settings' });
}

// ---- downloads and changes ---------------------------------------------------------------------------

const attachment = (body, name, type) =>
  new Response(body, {
    headers: {
      'Content-Type': type, 'Content-Disposition': `attachment; filename="${name}"`, 'X-Content-Type-Options': 'nosniff', ...PRIVATE,
    },
  });

// One line for each row, read bit by bit.
function exportRows(store, name, now) {
  let last = 0;
  const stream = new ReadableStream({
    pull(c) {
      const rows = store.all(`SELECT n, id, at, body FROM ${name} WHERE n > ? ORDER BY n LIMIT 100`, last);
      if (!rows.length) return c.close();
      last = rows[rows.length - 1].n;
      c.enqueue(utf8(rows.map((r) => `{"id":${JSON.stringify(r.id)},"received":"${new Date(r.at).toISOString()}",${r.body.slice(1)}\n`).join('')));
    },
  });
  return attachment(stream, `dsmedic-${name}-${day(now)}.jsonl`, 'application/x-ndjson');
}

async function act(store, form, token, address, now) {
  const get = (k) => String(form.get(k) || '');
  const settings = (message) => settingsPage(store, token, message);
  switch (get('act')) {
    case 'sign-out':
      return go('/admin/login', { 'Set-Cookie': cookie('', 0) });
    case 'sign-out-all':
      store.setMeta('signed_out_before', now + 1);
      return go('/admin/login', { 'Set-Cookie': cookie('', 0) });
    case 'switch':
      if (!Object.hasOwn(SWITCHES, get('name'))) break;
      store.setMeta('on.' + get('name'), get('to') === '1' ? '1' : '0');
      store.stocked = false; // files are only fetched for what is on
      return go('/admin/settings');
    case 'delete-report':
      store.deleteReports('id = ?', get('id'));
      return go('/admin/reports');
    case 'delete-console':
      store.deleteReports('device = ?', get('device'));
      return go('/admin/reports');
    case 'delete-feedback':
      store.sql.exec('DELETE FROM feedback WHERE id = ?', get('id'));
      return go('/admin/feedback');
    case 'delete-old': {
      const days = Number(get('days'));
      if (!Number.isInteger(days) || days < 1 || days > LIMITS.keepDays) return settings('That is not a number of days.');
      const n = store.deleteReports('at < ?', now - days * DAY);
      store.sql.exec('DELETE FROM feedback WHERE at < ?', now - days * DAY);
      return settings(`Deleted ${num(n)} report(s) older than ${days} days, and the feedback from then.`);
    }
    case 'delete-all': {
      if (get('sure') !== 'DELETE') return settings('Nothing was deleted: type DELETE in capital letters.');
      const n = store.deleteReports('1 = 1');
      store.sql.exec('DELETE FROM feedback');
      return settings(`Deleted all ${num(n)} report(s) and all feedback.`);
    }
    case 'export':
      if (get('what') !== 'reports' && get('what') !== 'feedback') break;
      return exportRows(store, get('what'), now);
    case 'key':
      if (!store.limiter.take('login', address, now)) return settings('Too many tries. Wait 15 minutes.');
      if (!(await samePassword(get('password'), store.env.ADMIN_PASSWORD))) return settings('That is not the password.');
      return attachment(`DS Medic server key - keep this private.

To put it back on a new server, add this as a secret named SERVER_SEED
(Cloudflare dashboard, this Worker, Settings, Variables and Secrets):

${hex(store.seed().seed)}

Its public key, which is built into the app:

${store.publicKey()}
`, 'dsmedic-server-key.txt', 'text/plain; charset=utf-8');
  }
  return show('Not done', html`<h1>That did not work</h1><p>The server does not know this action.</p>`, { token, status: 400 });
}

// ---- requests ----------------------------------------------------------------------------------------------

export async function admin(store, request) {
  const url = new URL(request.url);
  const path = url.pathname.replace(/\/+$/, '');
  const now = Date.now();
  const address = addressKey(request.headers.get('CF-Connecting-IP'));
  const problem = passwordProblem(store.env.ADMIN_PASSWORD);
  if (problem) return setupPage(problem);
  const post = request.method === 'POST';
  if (!post && request.method !== 'GET') return new Response(null, { status: 405, headers: { Allow: 'GET, POST', ...PRIVATE } });
  if (post && !fromHere(request, url)) return show('Refused', html`<h1>Refused</h1><p>This came from another site.</p>`, { status: 403 });

  if (path === '/admin/login' && post) {
    if (!store.limiter.take('login', address, now)) return loginPage('Too many tries. Wait 15 minutes.', 429);
    const form = await fields(request);
    if (!form) return tooBig();
    if (!(await samePassword(String(form.get('password') || ''), store.env.ADMIN_PASSWORD))) return loginPage('That is not the password.', 403);
    return go('/admin', { 'Set-Cookie': cookie(await makeSession(store, now), SESSION / 1000) });
  }
  const token = await checkSession(store, request, now);
  if (path === '/admin/login') return token ? go('/admin') : loginPage();
  if (!token) return post ? loginPage('Sign in again: that took too long.', 403) : go('/admin/login');

  if (post) {
    if (path !== '/admin/do') return new Response(null, { status: 405, headers: PRIVATE });
    const form = await fields(request);
    if (!form) return tooBig();
    if (!same(utf8(String(form.get('token') || '')), utf8(token))) return show('Refused', html`<h1>Refused</h1><p>Open the page again and retry.</p>`, { token, status: 403 });
    return act(store, form, token, address, now);
  }
  store.writeTally(now);
  if (path === '/admin') return overview(store, token, now);
  if (path === '/admin/reports') return reportList(store, token, url);
  if (path.startsWith('/admin/reports/')) return reportPage(store, token, path.slice('/admin/reports/'.length));
  if (path === '/admin/feedback') return feedbackPage(store, token, url);
  if (path === '/admin/settings') return settingsPage(store, token);
  return show('Not found', html`<h1>Not found</h1>`, { token, status: 404 });
}
