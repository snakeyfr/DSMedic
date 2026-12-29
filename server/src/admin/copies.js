// DS Medic server - copies of the data for whoever runs the server: one line
// for each report, message, tester or blocked console. As CSV for a spreadsheet, with what the
// lists show, or as JSON with everything.
// SPDX-License-Identifier: MIT
import { utf8 } from '../shared/bytes.js';
import { day } from '../shared/limits.js';

const time = (ms) => (ms ? new Date(ms).toISOString() : null);

// What a cell of a table is: [title, value of a row].
const CSV = {
  reports: [['Report', 'id'], ['Received', (r) => time(r.at)], ['Console', 'model'], ['Serial number', 'serial'], ['DS Medic ID', 'device'], ['Motherboard', 'board'],
    ['System version', 'sysver'], ['Mode', 'mode'], ['Flashcart', 'flashcart'], ['DS Medic', 'version'], ['Edition', 'edition'],
    ['Failed', 'fails'], ['Warnings', 'warns'], ['Problems', (r) => JSON.parse(r.problems).map((p) => p.join(' ')).join('; ')]],
  feedback: [['Feedback', 'id'], ['Received', (r) => time(r.at)], ['From', (r) => JSON.parse(r.body).from || 'console'], ['Kind', 'kind'], ['Stars', 'rating'], ['Text', 'text'], ['Console', 'model'], ['DS Medic', 'version'],
    ['Done', (r) => time(r.done)], ['Your note', 'note']],
  testers: [['Serial number or DS Medic ID', 'who'], ['Name', 'name'], ['Gets', (t) => t.gets ?? 'everything'], ['Added', (t) => time(t.at)],
    ['Last online', (t) => time(t.seen)], ['DS Medic', 'version'], ['Edition', 'edition'], ['Locked to the DS Medic ID', 'cards']],
  blocked: [['Serial number or DS Medic ID', 'who'], ['Why', 'why'], ['Blocked', (t) => time(t.at)], ['Last tried', (t) => time(t.tried)], ['DS Medic', 'version']],
};
// What a console sent stays as it is, letter by letter, behind what the server knows about it.
const withBody = (more, body) => `${JSON.stringify(more).slice(0, -1)},${body.slice(1)}`;
const JSONL = {
  reports: (r) => withBody({ id: r.id, received: time(r.at) }, r.body),
  feedback: (r) => withBody({ id: r.id, received: time(r.at), done: time(r.done), note: r.note }, r.body),
  testers: (t) => JSON.stringify({ ...t, gets: t.gets?.split(' ') ?? null, at: time(t.at), seen: time(t.seen), cards: t.cards?.split(' ') ?? [] }),
  blocked: (t) => JSON.stringify({ ...t, at: time(t.at), tried: time(t.tried) }),
};

// The lists that whoever runs the server made. They are short.
const LISTS = {
  testers: `SELECT who, name, gets, at, seen, version, edition,
    (SELECT group_concat(device, ' ') FROM cards c WHERE c.who = t.who AND c.state = 'in') AS cards FROM testers t ORDER BY at`,
  blocked: 'SELECT * FROM blocked ORDER BY at',
};

// A cell. Text from a console must not become a formula in the spreadsheet of
// whoever opens the copy.
function cell(v) {
  if (v === null || v === undefined) return '';
  const s = typeof v === 'string' && /^[=+\-@\t\r]/.test(v) ? "'" + v : String(v);
  return /[",\r\n]/.test(s) ? `"${s.replaceAll('"', '""')}"` : s;
}

// [body, file name, type], or null when there is no such copy.
export function copyOf(store, what, as, now) {
  if (!Object.hasOwn(CSV, what)) return null;
  const csv = as === 'csv';
  const line = csv ? (r) => CSV[what].map(([, from]) => cell(typeof from === 'string' ? r[from] : from(r))).join(',') + '\r\n' : (r) => JSONL[what](r) + '\n';
  // bit by bit: there can be a lot
  const next = LISTS[what] ? (at) => (at ? [] : store.db.all(LISTS[what]))
    : (at) => store.db.all(`SELECT * FROM ${what} WHERE n > ? ORDER BY n LIMIT 100`, at);
  let at = 0;
  const body = new ReadableStream({
    start(c) {
      if (csv) c.enqueue(utf8('\ufeff' + CSV[what].map(([title]) => cell(title)).join(',') + '\r\n')); // the mark tells Excel that it is UTF-8
    },
    pull(c) {
      const rows = next(at);
      if (!rows.length) return c.close();
      at = rows[rows.length - 1].n || 1;
      c.enqueue(utf8(rows.map(line).join('')));
    },
  });
  return [body, `dsmedic-${what}-${day(now)}.${csv ? 'csv' : 'jsonl'}`, csv ? 'text/csv; charset=utf-8' : 'application/x-ndjson'];
}
