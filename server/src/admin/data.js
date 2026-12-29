// DS Medic server, private pages: what is stored, copies of it, and deleting.
// SPDX-License-Identifier: MIT
import { refuse } from '../shared/check.js';
import { html } from '../shared/html.js';
import { DAY, LIMITS, day } from '../shared/limits.js';
import { deleteReports } from '../store/inbox.js';
import { backupOf, putBack } from './backup.js';
import { copyOf } from './copies.js';
import { PRIVATE, activity, button, form, many, num, password, show, size, table, upload } from './pieces.js';

export const attachment = (body, name, type) =>
  new Response(body, {
    headers: { 'Content-Type': type, 'Content-Disposition': `attachment; filename="${name}"`, 'X-Content-Type-Options': 'nosniff', ...PRIVATE },
  });

function dataPage(c) {
  const { store } = c;
  const row = (what, name) => {
    const g = store.db.one(`SELECT count(*) AS n, min(at) AS first, max(at) AS last FROM ${name}`);
    const copy = (label, as) => button(c, 'export', label, { what: name, as }, 'small plain');
    return [html`<b>${what}</b>`, num(g.n), g.n ? `${day(g.first)} to ${day(g.last)}` : '-', g.n > 0 && html`${copy('For Excel (CSV)', 'csv')} ${copy('Everything (JSON)', 'json')}`];
  };
  return show('Data', html`<h1>Data</h1>
<h2>What is stored</h2>
${table(['What', 'How many', 'From', 'Download a copy'], [row('Reports', 'reports'), row('Feedback', 'feedback'), row('Testers', 'testers'), row('Blocked consoles', 'blocked')], '')}
<p class="quiet">${size(store.db.size)} of ${size(LIMITS.storage)} used. Copies hold serial numbers: keep them private.</p>
<h2>Backup of what you made</h2>
<div class="card"><p>One file with the testers, the blocked consoles, news, tips and settings. Reports, uploaded files and the server's key are not in it.</p>
${button(c, 'backup', 'Download the backup')}</div>
${upload(c, 'backup', html`<p class="field"><label for="backup">Put a backup back</label><input id="backup" name="files" type="file" required accept=".json">
<small>It adds what is missing here and takes over the settings. It deletes nothing.</small></p>
${password('Needed, because testers and settings change with it.')}
<button>Put it back</button>`)}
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

export const pages = { '/data': dataPage };
export const actions = {
  export({ store, get, now }) {
    const what = get('what');
    const copy = copyOf(store, what, get('as'), now);
    if (copy) store.db.did(`Downloaded a copy of the ${what === 'blocked' ? 'blocked consoles' : what}`, now);
    return copy && attachment(...copy);
  },
  backup({ store, now }) {
    store.db.did('Downloaded the backup', now);
    return attachment(JSON.stringify(backupOf(store, now), null, 1) + '\n', `dsmedic-backup-${day(now)}.json`, 'application/json');
  },
  'delete-old'({ store, get, now }) {
    const days = Number(get('days'));
    if (!Number.isInteger(days) || days < 1 || days > LIMITS.keepDays) refuse('That is not a number of days.');
    const n = deleteReports(store, 'at < ?', now - days * DAY);
    store.db.run('DELETE FROM feedback WHERE at < ?', now - days * DAY);
    store.db.did(`Deleted reports and feedback older than ${days} days`, now);
    return { to: '/admin/data', text: `Deleted ${many(n, 'report')} older than ${days} days, and the feedback from then.` };
  },
  'delete-all'({ store, get, now }) {
    if (get('sure') !== 'DELETE') refuse('Nothing was deleted: type DELETE in capital letters.');
    const n = deleteReports(store, '1 = 1');
    store.db.run('DELETE FROM feedback');
    store.db.did('Deleted all reports and all feedback', now);
    return { to: '/admin/data', text: `Deleted all ${many(n, 'report')} and all feedback.` };
  },
};
export const uploads = {
  async backup({ store, files, now, password: needPassword }) {
    if (!files.length) refuse('Choose the backup first.');
    await needPassword();
    const { testers, blocked, tips, news } = await putBack(store, files[0].bytes, now);
    store.db.did('Put a backup back', now);
    return { to: '/admin/data', text: `The backup is back: ${many(testers, 'tester')}, ${many(blocked, 'blocked console')}, ${many(tips, 'tip')} and ${many(news, 'message')} were missing here.` };
  },
};
