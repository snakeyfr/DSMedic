// DS Medic server - the lock on a tester's serial number.
//
// A serial number is no secret: it stands on the label of the console, and in
// every photo of it. So it is not enough to name one from the testers' list.
// What nobody else can send is the token (PROTOCOL.md). DS Medic makes it from
// a random number on the memory card and the console's MAC address, and the
// DS Medic ID belongs to it.
//
// So only one DS Medic ID is in for each number. When the tester was made from
// a report, it is the one of the report, and otherwise the first console that
// names the number. Any other one waits until whoever runs the server lets it
// in or keeps it out. It can be the tester with another memory card, or
// somebody who only knows the number.
//
// A DS or DS Lite is on the list with its DS Medic ID, so it needs no lock.
// SPDX-License-Identifier: MIT
import { DAY } from '../shared/limits.js';

export const IN = 'in';
export const WAITING = 'waiting';
export const OUT = 'out';
const MOST = 5; // waiting for each number, the newest ones
const KEEP = 30 * DAY; // since one that is not in was last here

// Whether this console may use the number who. me: what it says about itself (consoles.js).
export function letIn(store, who, me, now) {
  const known = store.db.one('SELECT state FROM cards WHERE who = ? AND device = ?', who, me.device);
  const state = known ? known.state : store.db.one('SELECT 1 AS x FROM cards WHERE who = ?', who) ? WAITING : IN;
  store.db.run(
    `INSERT INTO cards (who, device, code, state, at, seen, version, edition) VALUES (?, ?, ?, ?, ?, ?, ?, ?)
     ON CONFLICT (who, device) DO UPDATE SET code = excluded.code, seen = excluded.seen, version = excluded.version, edition = excluded.edition`,
    who, me.device, me.code, state, now, now, me.version, me.edition);
  store.db.run(
    `DELETE FROM cards WHERE who = ? AND state = ? AND device NOT IN
     (SELECT device FROM cards WHERE who = ? AND state = ? ORDER BY seen DESC, device LIMIT ${MOST})`, who, WAITING, who, WAITING);
  return state === IN;
}

// Lets a console in that was not online yet: the one whose report made it a tester.
export const putCard = (store, who, device, code, now) =>
  store.db.run('INSERT OR IGNORE INTO cards (who, device, code, state, at) VALUES (?, ?, ?, ?, ?)', who, device, code, IN, now);

// The one that is in with this DS Medic ID, or null.
export const cardOf = (store, device) => store.db.one('SELECT * FROM cards WHERE device = ? AND state = ?', device, IN);
export const cardsOf = (store, who) => store.db.all('SELECT * FROM cards WHERE who = ? ORDER BY state, at', who);

// False when it is not there any more.
export function setCard(store, who, device, state) {
  const there = store.db.one('SELECT 1 AS x FROM cards WHERE who = ? AND device = ?', who, device);
  if (there) store.db.run('UPDATE cards SET state = ? WHERE who = ? AND device = ?', state, who, device);
  return Boolean(there);
}

export function forgetStrangers(store, now) {
  store.db.run('DELETE FROM cards WHERE state <> ? AND ifnull(seen, at) < ?', IN, now - KEEP);
}
