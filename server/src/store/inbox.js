// DS Medic server - what people send: the diagnostics reports, and the
// feedback from consoles and from the website.
//
// shared/check.js builds each one anew from the fields that DS Medic is known
// to send, before it gets here.
// SPDX-License-Identifier: MIT
import { digest, hex, utf8 } from '../shared/bytes.js';
import { Refused, checkReport, problemsOf } from '../shared/check.js';
import { DAY, LIMITS } from '../shared/limits.js';
import { refuseBlocked } from './blocked.js';
import { codeOf } from './consoles.js';

const LETTERS = '23456789ABCDEFGHJKLMNPQRSTUVWXYZ'; // none that look alike

// An ID like DM-7K3F-9QXC that the table does not have yet.
function freeId(store, table) {
  for (;;) {
    const s = Array.from(crypto.getRandomValues(new Uint8Array(8)), (x) => LETTERS[x & 31]).join('');
    const id = `DM-${s.slice(0, 4)}-${s.slice(4)}`;
    if (!store.db.one(`SELECT 1 AS x FROM ${table} WHERE id = ?`, id)) return id;
  }
}

// Refuses when there was enough of this today, or when the storage is full.
function needRoom(store, what, most, now) {
  if (store.db.counted(what, now) >= most) throw new Refused(503, 'The server has had enough for today. Try again tomorrow.');
  if (store.db.size >= LIMITS.storage) throw new Refused(507, 'The server is full. Try again another day.');
}

// Keeps a report and returns its ID.
export async function keepReport(store, json, now) {
  const report = checkReport(json);
  const body = JSON.stringify(report);
  if (body.length > LIMITS.report) throw new Refused(413, 'The report is too large.');
  const sum = hex(await digest('SHA-256', utf8(body)));
  const { device: d, app } = report;
  const code = d.serial && (await codeOf(d.serial));
  // no waiting from here on, so that nothing comes in between
  refuseBlocked(store, { code, device: d.id, version: app.version }, now);
  const had = store.db.one('SELECT id FROM reports WHERE digest = ?', sum);
  if (had) return had.id; // sent again after a lost answer
  needRoom(store, 'reports', LIMITS.reportsDay, now);
  needRoom(store, 'bytes', LIMITS.bytesDay, now);
  const recent = store.db.one('SELECT count(*) AS n FROM reports WHERE device = ? AND at > ?', d.id, now - DAY).n;
  if (recent >= LIMITS.perConsoleDay) throw new Refused(429, 'Enough reports from this console for today.');
  const problems = problemsOf(report);
  const id = freeId(store, 'reports');
  const row = {
    id, at: now, digest: sum, device: d.id, serial: d.serial, model: d.model, board: d.board, sysver: d.system_version, mode: d.mode,
    flashcart: d.flashcart, version: app.version, edition: app.edition,
    fails: problems.filter((p) => p[1] === 'FAIL').length, warns: problems.filter((p) => p[1] === 'WARN').length,
    problems: JSON.stringify(problems), size: body.length, body,
  };
  store.db.run(`INSERT INTO reports (${Object.keys(row).join(', ')}) VALUES (${Object.keys(row).map(() => '?').join(', ')})`, ...Object.values(row));
  store.db.count('reports', now);
  store.db.count('bytes', now, body.length);
  return id;
}

// Keeps a feedback message and returns its ID. once: the same words may come
// from two people, so only a copy of one message counts as one. what, most: how
// many there may be in a day.
export function keepFeedback(store, f, once, what, most, now) {
  const had = store.db.one('SELECT id FROM feedback WHERE digest = ?', once);
  if (had) return had.id;
  needRoom(store, what, most, now);
  const id = freeId(store, 'feedback');
  store.db.run(
    'INSERT INTO feedback (id, at, digest, kind, rating, model, version, text, body) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)',
    id, now, once, f.feedback.kind, f.feedback.rating, f.device.model, f.app.version || '', f.feedback.text, JSON.stringify(f));
  store.db.count(what, now);
  return id;
}

// How many reports it deleted. where is a condition of the server's own, never input.
export function deleteReports(store, where, ...args) {
  const { n } = store.db.one(`SELECT count(*) AS n FROM reports WHERE ${where}`, ...args);
  store.db.run(`DELETE FROM reports WHERE ${where}`, ...args);
  return n;
}
