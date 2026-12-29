// DS Medic server, private pages: the feedback, as an inbox. What is dealt with
// goes out of it, and each message can have a note that only these pages show.
// SPDX-License-Identifier: MIT
import { KINDS, refuse } from '../shared/check.js';
import { html } from '../shared/html.js';
import { LIMITS } from '../shared/limits.js';
import { nameOf, withoutNote } from '../shared/text.js';
import { PER_PAGE, address, ago, area, badge, button, form, hidden, many, notHere, search, show, tabs } from './pieces.js';

// what came from the form of the website, and not from a console
const FROM_SITE = "json_extract(body, '$.from') = 'website'";

// What somebody wrote. An ID of a report in it becomes a link to that report:
// people give it to become a tester, for example.
const withReports = (store, text) =>
  text.split(/(DM-[2-9A-Z]{4}-[2-9A-Z]{4})/i).map((x, i) =>
    (i % 2 && store.db.one('SELECT 1 AS x FROM reports WHERE id = ?', x.toUpperCase()) ? html`<a href="/admin/reports/${x.toUpperCase()}">${x}</a>` : x));

const stars = (n) => html` <span class="stars" aria-label="${n} of 5 stars">${'★'.repeat(n)}${'☆'.repeat(5 - n)}</span>`;

// buttons: also show what can be done with each one.
export function feedbackCards(c, rows, buttons) {
  return rows.map((f) => {
    const b = JSON.parse(f.body);
    const bad = (b.results || []).filter((r) => r.status === 'WARN' || r.status === 'FAIL');
    const from = [b.device.model, b.device.system_version, b.device.flashcart, f.version && `DS Medic ${nameOf(f.version, f.version.split('.').length > 3 && b.from)} ${b.app.edition || ''}`];
    return html`<article class="card${f.done ? ' dealt-with' : ''}">
<p><b>${f.kind}</b>${f.rating > 0 && stars(f.rating)}${f.done && html` ${badge('pass', 'Done')}`}
<span class="quiet">${ago(f.at, c.now)}, <a href="/admin/feedback/${f.id}">${f.id}</a>${b.from && `, from the ${b.from}`}</span></p>
<p class="said">${f.text ? withReports(c.store, f.text) : '(no message)'}</p>
<p class="quiet">${from.filter(Boolean).join(', ')}
${bad.length > 0 && html`<br>Problems: ${bad.map((r) => `${r.id} ${r.status}`).join(', ')}`}</p>
${f.note && html`<p class="own-note"><b>Your note:</b> <span class="said">${f.note}</span></p>`}
${buttons && html`<div class="choices">${f.done ? button(c, 'feedback-open', 'Open again', { id: f.id }, 'small plain') : button(c, 'feedback-done', 'Done', { id: f.id }, 'small')}
<a class="button small plain" href="/admin/feedback/${f.id}">${f.note ? 'Change the note' : 'Add a note'}</a>
${button(c, 'delete-feedback', 'Delete', { id: f.id }, 'small bad')}</div>`}</article>`;
  });
}

// ---- the pages -------------------------------------------------------------------------------------

function listPage(c) {
  const { store, url } = c;
  const q = (url.searchParams.get('q') || '').trim().slice(0, 60);
  const kind = [...KINDS, 'website'].find((k) => k === url.searchParams.get('kind')) || '';
  const box = ['done', 'all'].find((x) => x === url.searchParams.get('box')) || (q ? 'all' : ''); // a search looks everywhere
  const conditions = [
    ['n < ?', Number(url.searchParams.get('before')) || Number.MAX_SAFE_INTEGER],
    box !== 'all' && [box === 'done' ? 'done IS NOT NULL' : 'done IS NULL'],
    kind && (kind === 'website' ? [FROM_SITE] : ['kind = ?', kind]),
    q && ["(id = ? OR instr(lower(ifnull(text, '') || ' ' || ifnull(model, '') || ' ' || ifnull(note, '')), lower(?)) > 0)", withoutNote(q).toUpperCase(), q],
  ].filter(Boolean);
  const rows = store.db.all(`SELECT * FROM feedback WHERE ${conditions.map((x) => x[0]).join(' AND ')} ORDER BY n DESC LIMIT ${PER_PAGE + 1}`,
    ...conditions.flatMap((x) => x.slice(1)));
  const more = rows.length > PER_PAGE;
  if (more) rows.pop();
  const to = (change) => address('/admin/feedback', { q, kind, box, ...change });
  const count = store.db.one('SELECT count(*) AS n, count(done) AS done FROM feedback');
  return show('Feedback', html`<h1>Feedback</h1>
${search(c, '/admin/feedback', 'Feedback ID, or a word', kind && { kind })}
${tabs([[to({ box: '' }), `Open (${count.n - count.done})`], [to({ box: 'done' }), `Done (${count.done})`], [to({ box: 'all' }), 'All']], to({}))}
${tabs(['', ...KINDS, 'website'].map((k) => [to({ kind: k }), k === 'website' ? 'From the website' : k || 'Every kind']), to({}))}
${rows.length ? feedbackCards(c, rows, true) : html`<p class="quiet">${q ? 'Nothing found.' : count.n && !box ? 'Everything is dealt with.' : 'Nothing here yet.'}</p>`}
${more && html`<p><a class="button" href="${to({ before: rows[rows.length - 1].n })}">Older</a></p>`}
${kind === 'website' && html`<div class="card"><p>Is this mostly junk? <a href="/admin/settings">Settings</a> can turn the form off for a while.</p>
${rows.length > 0 && form(c, 'delete-site-feedback', html`<label for="sure">To delete everything that came from the website, type DELETE</label>
<input id="sure" name="sure" autocomplete="off" maxlength="10" required>
<button class="bad">Delete</button>`, 'row')}</div>`}`,
  { ...c, here: '/feedback' });
}

function onePage(c, id) {
  const f = c.store.db.one('SELECT * FROM feedback WHERE id = ?', id.toUpperCase());
  if (!f) return notHere(c, `There is no message ${id}. It may have been deleted.`);
  return show(f.id, html`<h1>Feedback ${f.id}</h1>
${feedbackCards(c, [f])}
${form(c, 'feedback-note', html`${hidden({ id: f.id })}
${area(c, 'note', 'Your note', { or: f.note || '', rows: 4, most: 1000, hint: `Only you see it. It is deleted with the message, after ${LIMITS.keepDays} days at the latest.` })}
<button>Save</button>`, 'card form')}
<div class="acts">${f.done ? button(c, 'feedback-open', 'Open again', { id: f.id }, 'plain') : button(c, 'feedback-done', 'Done', { id: f.id })}
${button(c, 'delete-feedback', 'Delete', { id: f.id }, 'bad')}</div>
<p><a href="/admin/feedback">All feedback</a></p>`, { ...c, here: '/feedback' });
}

const there = (store, id) => store.db.one('SELECT id FROM feedback WHERE id = ?', id) || refuse(`There is no message ${id} any more.`);
// The list again, where the message was. On its own page: to the list.
const listAgain = (back) => (/^\/admin\/feedback\//.test(back('')) ? '/admin/feedback' : back('/admin/feedback'));

export const pages = { '/feedback': listPage };
export const one = { feedback: onePage };
export const actions = {
  'feedback-done'({ store, get, now, back }) {
    there(store, get('id'));
    store.db.run('UPDATE feedback SET done = ? WHERE id = ?', now, get('id'));
    return { to: listAgain(back), text: `${get('id')} is done.` };
  },
  'feedback-open'({ store, get, back }) {
    there(store, get('id'));
    store.db.run('UPDATE feedback SET done = NULL WHERE id = ?', get('id'));
    return { to: listAgain(back), text: `${get('id')} is open again.` };
  },
  'feedback-note'({ store, get }) {
    there(store, get('id'));
    store.db.run('UPDATE feedback SET note = ? WHERE id = ?', get('note').slice(0, 1000) || null, get('id'));
    return { to: '/admin/feedback/' + get('id'), text: 'Saved.' };
  },
  'delete-feedback'({ store, get, now, back }) {
    store.db.run('DELETE FROM feedback WHERE id = ?', get('id'));
    store.db.did('Deleted a feedback message', now);
    return { to: listAgain(back), text: `Deleted ${get('id')}.` };
  },
  'delete-site-feedback'({ store, get, now }) {
    if (get('sure') !== 'DELETE') refuse('Nothing was deleted: type DELETE in capital letters.');
    const { n } = store.db.one(`SELECT count(*) AS n FROM feedback WHERE ${FROM_SITE}`);
    store.db.run(`DELETE FROM feedback WHERE ${FROM_SITE}`);
    store.db.did(`Deleted ${many(n, 'message')} from the website`, now);
    return { to: '/admin/feedback', text: `Deleted ${many(n, 'message')} from the website.` };
  },
};
