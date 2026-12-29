// DS Medic server - blocked consoles: whoever runs the server can shut out
// single ones on the admin page.
//
// The server can only refuse a message that says which console it is from: a
// report, a hello, or a question for test versions. The hello is answered with
// "blocked = yes", and then DS Medic itself asks this server for nothing more
// (src/app/online/server.c, from 1.4.1 on). "Delete my data" always works.
// SPDX-License-Identifier: MIT
import { Refused } from '../shared/check.js';
import { lineByCode, lineById, putCodes } from './consoles.js';

const BLOCKED = 'This console is blocked from the DS Medic server. If you think that is a mistake, open an issue on the GitHub page.';

// me: what the console says about itself, { code, device, version }.
export function isBlocked(store, me, now) {
  const line = lineByCode(store, 'blocked', me.code) || lineById(store, 'blocked', me.device)
    || store.db.one('SELECT * FROM blocked WHERE device = ?', me.device); // a DSi in DS mode, where no program can read its serial number
  if (line) store.db.run('UPDATE blocked SET tried = ?, version = ?, device = ? WHERE who = ?', now, me.version, me.device, line.who);
  return Boolean(line);
}

export function refuseBlocked(store, me, now) {
  if (isBlocked(store, me, now)) throw new Refused(403, BLOCKED);
}

// Puts a console on the list. It cannot be a tester at the same time.
export async function block(store, who, why, now) {
  await putCodes(store, who);
  for (const table of ['testers', 'links', 'cards', 'letters']) store.db.run(`DELETE FROM ${table} WHERE who = ?`, who);
  store.db.run('DELETE FROM applicants WHERE device = ? OR serial = ?', who, who);
  store.db.run('INSERT INTO blocked (who, why, at) VALUES (?, ?, ?)', who, why, now);
}

export function unblock(store, who) {
  for (const table of ['blocked', 'codes']) store.db.run(`DELETE FROM ${table} WHERE who = ?`, who);
}

export const blockedLine = (store, who) => store.db.one('SELECT * FROM blocked WHERE who = ?', who);

// "Delete my data": what the list has learned from the console itself.
export function forgetTries(store, device) {
  store.db.run('UPDATE blocked SET tried = NULL, version = NULL, device = NULL WHERE device = ? OR who = ?', device, device);
}
