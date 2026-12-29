// DS Medic server - the pieces that the private pages are made of.
//
// c is what every page gets: { store, token, url, now, said }. said is what
// the last action has to say, with what was typed when it did not work.
// Every button is a small form with the session's token, because the pages run
// no scripts.
// SPDX-License-Identifier: MIT
import { html, page } from '../shared/html.js';
import { DAY, HOUR, MINUTE, day } from '../shared/limits.js';
import { icon } from '../site/icons.js';
import { PROJECT } from '../site/pages.js';
import { howManyWait } from '../store/applicants.js';

export const PER_PAGE = 50;
export const GUIDE = `${PROJECT}/blob/main/server/README.md`;
export const PRIVATE = { 'Cache-Control': 'no-store', 'X-Robots-Tag': 'noindex, nofollow' };

// ---- words and numbers -------------------------------------------------------------------------

export const when = (ms) => new Date(ms).toISOString().slice(0, 16).replace('T', ' ');
export const num = (n) => Number(n || 0).toLocaleString('en-US');
export const many = (n, one, more = one + 's') => `${num(n)} ${n === 1 ? one : more}`;
export const size = (n) => (n < 1024 * 1024 ? `${num(Math.ceil(n / 1024))} KB` : `${(n / 1024 / 1024).toFixed(1)} MB`);

export function ago(ms, now) {
  const t = now - ms;
  const text = t < 2 * MINUTE ? 'just now' : t < HOUR ? `${Math.floor(t / MINUTE)} min ago` : t < DAY ? `${Math.floor(t / HOUR)} h ago`
    : t < 30 * DAY ? many(Math.floor(t / DAY), 'day') + ' ago' : day(ms);
  return html`<time title="${when(ms)} UTC">${text}</time>`;
}

export const badge = (status, text = status || '-') => html`<span class="badge ${String(status || 'none').toLowerCase()}">${text}</span>`;
// How many lines of a report failed or are a warning.
export const found = (r) => (!r.fails && !r.warns ? badge('pass', 'fine')
  : [r.fails > 0 && html`${badge('fail', `${r.fails} failed`)} `, r.warns > 0 && badge('warn', many(r.warns, 'warning'))]);

// ---- a whole page ------------------------------------------------------------------------------

const NAV = [['', 'Overview', 'squares-four'], ['/reports', 'Reports', 'file-text'], ['/feedback', 'Feedback', 'chat-circle-dots'], ['/testers', 'Testers', 'flask'],
  ['/blocked', 'Blocked', 'prohibit'], ['/updates', 'Updates', 'arrows-clockwise'], ['/website', 'Website', 'globe'], ['/insights', 'Insights', 'chart-bar'],
  ['/data', 'Data', 'database'], ['/settings', 'Settings', 'gear-six']];

const menu = (store, here) => {
  const open = { // what waits for an answer
    '/feedback': store.db.one('SELECT count(*) AS n FROM feedback WHERE done IS NULL').n,
    '/testers': howManyWait(store),
  };
  return html`<nav class="side" aria-label="Admin">${NAV.map(([to, name, sign]) => html`<a href="/admin${to}"${here === to ? html` aria-current="page"` : ''}>${icon(sign)}${name}${
    open[to] > 0 && html` <span class="open">${num(open[to])}</span>`}</a>`)}</nav>`;
};
const finder = (url) => html`<form class="find" action="/admin/search" role="search"><input name="q" type="search" maxlength="60" aria-label="Search everything"
placeholder="Serial number, ID, name or word" value="${url?.pathname === '/admin/search' ? url.searchParams.get('q') : ''}"></form>`;

// here: which part of the menu it belongs to.
export function show(title, body, { store, token, url, said, status = 200, here } = {}) {
  const note = said && html`<p class="note ${said.bad ? 'bad' : 'good'}" role="status">${said.text}</p>`;
  return page(title + ' - DS Medic admin', [note, body],
    { status, headers: PRIVATE, look: 'private', nav: token ? finder(url) : '', side: token ? menu(store, here) : '' });
}
export const notHere = (c, text) => show('Not found', html`<h1>Not found</h1><p>${text || html`<a href="/admin">Go to the overview</a>`}</p>`, { ...c, status: 404 });

// ---- forms -------------------------------------------------------------------------------------

export const hidden = (fields) => Object.entries(fields).map(([k, v]) => html`<input type="hidden" name="${k}" value="${v}">`);
export const form = (c, act, body, look = '') =>
  html`<form method="post" action="/admin/do" class="${look}">${hidden({ token: c.token, act })}${body}</form>`;
export const upload = (c, what, body) => html`<form method="post" action="/admin/upload" enctype="multipart/form-data" class="card form">${
  hidden({ token: c.token, what })}${body}</form>`;
export const button = (c, act, label, fields = {}, look = '') =>
  form(c, act, html`${hidden(fields)}<button class="${look}">${label}</button>`, 'inline');

// One field of a form: what was typed comes back when it did not work.
const typed = (c, name, or = '') => c.said?.values?.[name] ?? or;
const attributes = (more) => Object.entries(more).map(([k, v]) => (v === true ? html` ${k}` : html` ${k}="${v}"`));
export const field = (c, name, label, { hint, or, ...more } = {}) => html`<p class="field"><label for="${name}">${label}</label>
<input id="${name}" name="${name}" value="${typed(c, name, or)}"${attributes(more)}>${hint && html`<small>${hint}</small>`}</p>`;
export const area = (c, name, label, { hint, or, rows = 4, most = 2000 } = {}) => html`<p class="field"><label for="${name}">${label}</label>
<textarea id="${name}" name="${name}" rows="${rows}" maxlength="${most}">${typed(c, name, or)}</textarea>${hint && html`<small>${hint}</small>`}</p>`;
export const choice = (c, name, label, options, or, hint) => html`<p class="field"><label for="${name}">${label}</label>
<select id="${name}" name="${name}">${Object.entries(options).map(([k, v]) =>
    html`<option value="${k}"${typed(c, name, or) === k ? html` selected` : ''}>${v}</option>`)}</select>${hint && html`<small>${hint}</small>`}</p>`;
export const tick = (c, name, label, or = false) => html`<label class="check"><input type="checkbox" name="${name}" value="1"${
  (c.said?.values ? typed(c, name) : or) ? html` checked` : ''}> ${label}</label>`;
export const password = (why, id = 'again') => html`<p class="field"><label for="${id}">Your password again</label>
<input id="${id}" name="password" type="password" autocomplete="current-password" maxlength="200">${why && html`<small>${why}</small>`}</p>`;
// Where a console is typed: by its serial number, its DS Medic ID, or a report that it sent.
export const whoField = (c) => field(c, 'who', 'Serial number, DS Medic ID or report ID',
  { maxlength: 40, required: true, autocomplete: 'off', autocapitalize: 'characters', spellcheck: 'false', placeholder: 'TW1234567890' });

export const search = (c, action, placeholder, fields = {}) => html`<form class="search" action="${action}">
<input id="q" name="q" value="${(c.url.searchParams.get('q') || '').slice(0, 60)}" maxlength="60" type="search" aria-label="Search" placeholder="${placeholder}">${hidden(fields)}
<button>Search</button></form>`;

// ---- lists -------------------------------------------------------------------------------------

// A table that becomes a list of cards on a phone, with the first cell as the
// title. rows: arrays of cells, as many as the heads.
export const table = (heads, rows, empty) =>
  (rows.length
    ? html`<table class="rows"><thead><tr>${heads.map((h) => (h ? html`<th>${h}</th>` : html`<td></td>`))}</tr></thead><tbody>${rows.map((cells) =>
      html`<tr>${cells.map((x, i) => html`<td data-th="${i ? heads[i] : ''}"><div>${x}</div></td>`)}</tr>`)}</tbody></table>`
    : html`<p class="quiet">${empty}</p>`);

export const facts = (rows) => html`<div class="card"><table class="facts">${rows.filter(([, v]) => v).map(([k, v]) => html`<tr><th>${k}</th><td>${v}</td></tr>`)}</table></div>`;

export const tabs = (list, here) => html`<p class="tabs">${list.map(([to, name]) =>
  html`<a href="${to}"${to === here ? html` aria-current="true"` : ''}>${name}</a>`)}</p>`;

// An address with these fields, without the empty ones.
export const address = (path, fields) => {
  const p = new URLSearchParams(Object.entries(fields).filter(([, v]) => v)).toString();
  return path + (p && '?' + p);
};

// What was done on these pages, the newest first.
export const activity = (c, most) => {
  const rows = c.store.db.all(`SELECT at, what FROM acts ORDER BY n DESC LIMIT ${most}`);
  return rows.length ? html`<ul class="done">${rows.map((a) => html`<li>${a.what} <span class="quiet">${ago(a.at, c.now)}</span></li>`)}</ul>`
    : html`<p class="quiet">Nothing yet.</p>`;
};
