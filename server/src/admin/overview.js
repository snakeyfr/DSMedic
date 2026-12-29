// DS Medic server, private pages: the first one, with what is new and what
// needs a look.
// SPDX-License-Identifier: MIT
import { html } from '../shared/html.js';
import { DAY, LIMITS, SWITCHES } from '../shared/limits.js';
import { howManyWait } from '../store/applicants.js';
import { newOnGitHub } from '../store/pushed.js';
import { feedbackCards } from './feedback.js';
import { activity, many, num, show, size, table } from './pieces.js';
import { CONSOLE_HEAD, consoleRows, readConsoles } from './reports.js';
import { whatWentWrong } from './selfcheck.js';
import { waitingFor } from './testers.js';
import { wrongFiles } from './updates.js';

// What somebody should look at, the most important first.
function notes(c) {
  const { store } = c;
  const off = Object.keys(SWITCHES).filter((k) => !store.db.on(k));
  const full = Math.round((100 * store.db.size) / LIMITS.storage);
  return [
    full > 80 && html`<p class="note bad">The storage is ${full}% full. New reports are refused when it is full: delete old ones under <a href="/admin/data">Data</a>.</p>`,
    wrongFiles(store),
    newOnGitHub(store).map(({ tag }) => html`<p class="note">${tag} is on GitHub, but no console gets it yet. <a href="/admin/updates">Push it</a></p>`),
    howManyWait(store) > 0 && html`<p class="note">${many(howManyWait(store), 'person', 'people')} would like to be ${howManyWait(store) === 1 ? 'a tester' : 'testers'}.
<a href="/admin/testers#requests">Answer</a></p>`,
    waitingFor(store).map((t) => html`<p class="note">Another console, or another memory card, named the serial number of the tester ${t.name || t.who}.
<a href="/admin/testers/${t.who}#cards">Let it in or keep it out</a></p>`),
    off.length > 0 && html`<p class="note">Turned off in <a href="/admin/settings">Settings</a>: ${off.map((k) => SWITCHES[k]).join(', ')}.</p>`,
  ];
}

function numbers(c) {
  const { store, now } = c;
  const total = store.db.one('SELECT count(*) AS n FROM reports').n;
  const month = store.db.one('SELECT count(*) AS n, count(DISTINCT device) AS c FROM reports WHERE at >= ?', now - 30 * DAY);
  const words = store.db.one('SELECT count(*) AS n, count(done) AS done FROM feedback');
  const testers = store.db.one('SELECT count(*) AS n, count(CASE WHEN seen >= ? THEN 1 END) AS c FROM testers', now - 7 * DAY);
  const got = store.counter.numbers();
  const tile = (n, text) => html`<div class="card"><b>${n}</b>${text}</div>`;
  return html`<div class="tiles three">
${tile(num(store.db.counted('reports', now)), 'reports today')}
${tile(num(month.c), `${month.c === 1 ? 'console' : 'consoles'} in 30 days, with ${many(month.n, 'report')}`)}
${tile(num(words.n - words.done), html`open <a href="/admin/feedback">feedback</a>, of ${many(words.n, 'message')}`)}
${tile(num(testers.n), `${testers.n === 1 ? 'tester' : 'testers'}, ${num(testers.c)} online this week`)}
${tile(num(got.github + got.website + got.console), `downloads: ${num(got.github)} on GitHub, ${num(got.website)} on the website, ${num(got.console)} updates on a DS`)}
${tile(size(store.db.size), `of ${size(LIMITS.storage)} used, with ${many(total, 'report')}`)}
</div>`;
}

const shortcut = (to, what, more) => html`<a class="card do" href="/admin${to}"><b>${what}</b> <span>${more}</span></a>`;

function overview(c) {
  const { store } = c;
  const [newest, open] = [readConsoles(store, 'ORDER BY n DESC LIMIT 6'), store.db.all('SELECT * FROM feedback WHERE done IS NULL ORDER BY n DESC LIMIT 3')];
  return show('Overview', html`<h1>Overview</h1>
${notes(c)}
<div class="tiles">${shortcut('/updates', 'Push an update', 'Give consoles a new DS Medic')}${shortcut('/testers', 'Add a tester', 'Unlock features for a console')}${
    shortcut('/website', 'Write news', 'For the website and the app')}${shortcut('/insights', 'See what is common', 'Problems, versions and consoles')}</div>
<h2>In numbers</h2>
${numbers(c)}
<h2>Newest reports</h2>
${table(CONSOLE_HEAD, consoleRows(c, newest), 'No reports yet.')}
${newest.length === 6 && html`<p><a href="/admin/reports">All reports</a></p>`}
<h2>Newest feedback</h2>
${open.length ? feedbackCards(c, open, true) : html`<p class="quiet">No open feedback.</p>`}
<p><a href="/admin/feedback">All feedback</a></p>
<h2>The server itself</h2>
${whatWentWrong(c)}
<h2>What you did last</h2>
${activity(c, 6)}`, { ...c, here: '' });
}

export const pages = { '': overview };
