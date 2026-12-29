// DS Medic server, private pages: what the reports and the counts say all
// together. This is only for whoever runs the server: DS Medic promises that
// what consoles send is not shared.
// SPDX-License-Identifier: MIT
import { html } from '../shared/html.js';
import { DAY, day } from '../shared/limits.js';
import { compareVersions } from '../shared/text.js';
import { fixesFor, readTips, sectionName, tipFor, wordsOf } from '../store/extras.js';
import { columns, meter, shares } from './charts.js';
import { address, badge, num, show, table, tabs } from './pieces.js';
import { commonProblems, problemLink, sectionOfTip } from './reports.js';

// ---- numbers over time -----------------------------------------------------------------------------

// What the store counts for each day (store/database.js, count).
const CHARTS = [
  ['Diagnostics reports', 'reports taken', ['reports']],
  ['Updates on a DS', 'updates that a console installed', ['downloads.console']],
  ['Downloads on the website', 'files, without the ones on GitHub itself', ['downloads.website', 'downloads.site']],
  ['Consoles that went online', 'times that a console asked what is unlocked', ['hello']],
  ['Questions for updates', 'times that a console asked for the newest version', ['get.update']],
  ['Feedback', 'messages from consoles and the website', ['feedback', 'feedback.website']],
];

// The numbers of some rows of counts, as [{ label, n }]: the last 30 days, or
// the last 26 weeks. Weeks end today, so that the last one is a whole one.
function overTime(store, what, now, weeks) {
  const [span, many] = weeks ? [7, 26] : [1, 30];
  const first = day(now - (span * many - 1) * DAY);
  const rows = store.db.all(`SELECT day, sum(n) AS n FROM counts WHERE what IN (${what.map(() => '?').join(', ')}) AND day >= ? GROUP BY day`, ...what, first);
  const byDay = new Map(rows.map((r) => [r.day, r.n]));
  return Array.from({ length: many }, (_, i) => {
    const end = now - (many - 1 - i) * span * DAY;
    const days = Array.from({ length: span }, (_, j) => day(end - j * DAY));
    return { label: weeks ? `week to ${days[0].slice(5)}` : days[0].slice(5), n: days.reduce((sum, d) => sum + (byDay.get(d) || 0), 0) };
  });
}

// ---- how often each check finds something, by version ----------------------------------------------

const NEWEST = 1000; // reports to look at. This page may not take long
const VERSIONS = 4; // columns

// A check that finds something on many consoles in one version, and on few in
// the one before, is likely to be wrong itself.
function byVersion(store, since) {
  const rows = store.db.all(
    `SELECT version, json_extract(r.value, '$.id') AS sec, count(DISTINCT device) AS n,
       count(DISTINCT CASE WHEN json_extract(r.value, '$.status') IN ('WARN', 'FAIL') THEN device END) AS bad
     FROM (SELECT version, device, body FROM reports WHERE at >= ? ORDER BY n DESC LIMIT ${NEWEST}) x, json_each(x.body, '$.results') r
     WHERE json_extract(r.value, '$.status') IN ('PASS', 'INFO', 'WARN', 'FAIL') GROUP BY version, sec`, since);
  const versions = [...new Set(rows.map((r) => r.version))].sort((a, b) => compareVersions(b, a)).slice(0, VERSIONS);
  const checks = [...new Set(rows.filter((r) => versions.includes(r.version)).map((r) => r.sec))];
  const cell = (version, sec) => {
    const r = rows.find((x) => x.version === version && x.sec === sec);
    if (!r) return html`<span class="quiet">-</span>`;
    if (!r.bad) return html`<span class="quiet">none of ${num(r.n)}</span>`;
    return html`<a href="${address('/admin/reports', { check: sec, version })}">${num(r.bad)} of ${num(r.n)}</a>${meter(r.bad / r.n, 'warn')}`;
  };
  const worst = (sec) => Math.max(...versions.map((v) => rows.find((x) => x.version === v && x.sec === sec)).map((r) => (r ? r.bad / r.n : 0)));
  const lines = checks.map((sec) => ({ sec, worst: worst(sec) })).sort((a, b) => b.worst - a.worst || sectionName(a.sec).localeCompare(sectionName(b.sec)));
  return table(['Check', ...versions], lines.map(({ sec }) => [html`<b>${sectionName(sec)}</b>`, ...versions.map((v) => cell(v, sec))]), 'No reports yet.');
}

// ---- the page --------------------------------------------------------------------------------------

function problemsPart(store, since) {
  const tips = readTips(fixesFor(store));
  const tipCell = (p) => {
    const tip = tipFor(tips, p.sec, p.st, p.line);
    return tip ? html`<span class="quiet">${tip}</span>`
      : html`<a href="${address('/admin/website/tips', { section: sectionOfTip(p.sec), words: wordsOf(p.line) })}">Write one</a>`;
  };
  return html`<h2 id="problems">Most common problems</h2>
<p class="quiet">In the last 30 days, by the number of consoles that have it. Numbers are shown as #. The tip is what Repair Mode says about it.</p>
${table(['Consoles', 'Check', 'Problem', 'Tip'], commonProblems(store, since, 25).map((p) => [
    num(p.c), html`${badge(p.st)} ${sectionName(p.sec)}`, problemLink(p), tipCell(p)]), 'No problems reported yet.')}`;
}

function insights(c) {
  const { store, now, url } = c;
  const since = now - 30 * DAY;
  const weeks = url.searchParams.get('by') === 'weeks';
  const counted = store.db.one("SELECT min(day) AS first FROM counts WHERE what LIKE 'downloads.%' AND what <> 'downloads.server'").first;
  const by = (column) => store.db.all(`SELECT ${column} AS name, count(DISTINCT device) AS c FROM reports WHERE at >= ? AND ${column} IS NOT NULL
    GROUP BY name ORDER BY c DESC, name LIMIT 8`, since);
  return show('Insights', html`<h1>Insights</h1>
<p>Only you see this page. The app promises that what consoles send is not shared, so please do not publish numbers from their reports.</p>
<h2>Over time</h2>
${tabs([['/admin/insights', '30 days'], ['/admin/insights?by=weeks', '26 weeks']], weeks ? '/admin/insights?by=weeks' : '/admin/insights')}
<div class="charts">${CHARTS.map(([title, what, rows]) => columns(title, what, overTime(store, rows, now, weeks)))}</div>
<p class="quiet">${counted ? `Downloads and updates have been counted for each day since ${counted}.` : 'No downloads or updates have been counted by day yet.'}
All of them together are on the <a href="/admin">overview</a>.</p>
${problemsPart(store, since)}
<h2>What each check finds, by version</h2>
<p class="quiet">How many consoles have a warning or a failure, of the ones that ran the check: the newest ${num(NEWEST)} reports of the last 30 days. When a check finds much
more in one version than in the version before, the check itself may be wrong.</p>
${byVersion(store, since)}
<h2>Consoles</h2>
<p class="quiet">In the last 30 days.</p>
<div class="tiles">${shares('Models', by('model'))}${shares('Motherboards', by('board'))}${shares('System versions', by('sysver'))}${
    shares('Flashcarts', by('flashcart'))}${shares('DS Medic versions', by('version'))}${shares('Editions', by('edition'))}</div>`, { ...c, here: '/insights' });
}

export const pages = { '/insights': insights };
