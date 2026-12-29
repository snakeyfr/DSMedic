// DS Medic server - the database: its tables, and short ways to ask it.
//
// What is never stored: IP addresses, the console's console ID, MAC address
// or Wi-Fi names, and anything else that shared/check.js does not know.
// SPDX-License-Identifier: MIT
import { LIMITS, MINUTE, day } from '../shared/limits.js';

// Everything that there was when the steps below began, on 29 December 2026.
// It also changes tables from before that, so it can meet a database of any age.
const BEGINNING = `
CREATE TABLE IF NOT EXISTS reports (
  n INTEGER PRIMARY KEY,
  id TEXT NOT NULL UNIQUE,
  at INTEGER NOT NULL,
  digest TEXT NOT NULL UNIQUE,
  device TEXT NOT NULL,
  serial TEXT,
  model TEXT NOT NULL,
  board TEXT,
  sysver TEXT,
  mode TEXT,
  flashcart TEXT,
  version TEXT NOT NULL,
  edition TEXT,
  fails INTEGER NOT NULL,
  warns INTEGER NOT NULL,
  problems TEXT NOT NULL,
  size INTEGER NOT NULL,
  body TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS reports_at ON reports (at);
CREATE INDEX IF NOT EXISTS reports_device ON reports (device, at);
CREATE INDEX IF NOT EXISTS reports_serial ON reports (serial) WHERE serial IS NOT NULL;
CREATE TABLE IF NOT EXISTS feedback (
  n INTEGER PRIMARY KEY,
  id TEXT NOT NULL UNIQUE,
  at INTEGER NOT NULL,
  digest TEXT NOT NULL UNIQUE,
  kind TEXT NOT NULL,
  rating INTEGER,
  model TEXT,
  version TEXT NOT NULL,
  text TEXT,
  body TEXT NOT NULL
);
CREATE INDEX IF NOT EXISTS feedback_at ON feedback (at);
CREATE TABLE IF NOT EXISTS counts (day TEXT NOT NULL, what TEXT NOT NULL, n INTEGER NOT NULL,
  PRIMARY KEY (day, what)) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS used (e TEXT PRIMARY KEY, at INTEGER NOT NULL) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS downloads (place TEXT NOT NULL, file TEXT NOT NULL, n INTEGER NOT NULL,
  PRIMARY KEY (place, file)) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS kept (sha1 TEXT NOT NULL, part INTEGER NOT NULL, data BLOB NOT NULL,
  PRIMARY KEY (sha1, part));
-- what is made on the admin page
CREATE TABLE IF NOT EXISTS testers (who TEXT PRIMARY KEY, name TEXT NOT NULL, gets TEXT, at INTEGER NOT NULL,
  seen INTEGER, version TEXT, edition TEXT, device TEXT) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS codes (code TEXT NOT NULL, who TEXT NOT NULL, exact INTEGER NOT NULL,
  PRIMARY KEY (code, who)) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS cards (who TEXT NOT NULL, device TEXT NOT NULL, code TEXT, state TEXT NOT NULL, at INTEGER NOT NULL,
  seen INTEGER, version TEXT, edition TEXT, PRIMARY KEY (who, device)) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS blocked (who TEXT PRIMARY KEY, why TEXT NOT NULL, at INTEGER NOT NULL,
  tried INTEGER, version TEXT, device TEXT) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS links (code TEXT PRIMARY KEY, who TEXT NOT NULL UNIQUE) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS versions (version TEXT PRIMARY KEY, at INTEGER NOT NULL, date TEXT NOT NULL, notes TEXT NOT NULL,
  who TEXT NOT NULL, given INTEGER NOT NULL, secret TEXT NOT NULL, github INTEGER NOT NULL, files TEXT NOT NULL) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS news (id INTEGER PRIMARY KEY, at INTEGER NOT NULL, title TEXT NOT NULL, text TEXT NOT NULL,
  site INTEGER NOT NULL, app TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS tips (id INTEGER PRIMARY KEY, at INTEGER NOT NULL, section TEXT NOT NULL, words TEXT NOT NULL,
  title TEXT NOT NULL, text TEXT NOT NULL);
CREATE TABLE IF NOT EXISTS uploads (name TEXT PRIMARY KEY, at INTEGER NOT NULL, about TEXT NOT NULL, size INTEGER NOT NULL,
  sha1 TEXT NOT NULL, site INTEGER NOT NULL, tool TEXT) WITHOUT ROWID;
CREATE TABLE IF NOT EXISTS acts (n INTEGER PRIMARY KEY, at INTEGER NOT NULL, what TEXT NOT NULL);
-- until 22 December 2026: this was higher than what GitHub had counted,
DELETE FROM downloads WHERE place = 'passed';
-- and this held whole files, of updates only
DROP TABLE IF EXISTS files;
-- until 28 December 2026 the last console that named a tester's serial number stood on the testers' list
INSERT OR IGNORE INTO cards SELECT who, device, NULL, 'in', ifnull(seen, at), ifnull(seen, at), version, edition FROM testers
  WHERE device IS NOT NULL AND device <> who;
UPDATE testers SET device = NULL WHERE device IS NOT NULL;
`;

// Each step runs once, in this order, also on a server that is full of data. How
// many have run is kept. So a step that was online never changes: what comes
// next is a new one at the end. And whatever a step adds, the server before it
// must be able to live with, in case that one has to come back.
export const STEPS = [
  BEGINNING,
  // the inbox: feedback that is dealt with, and a private note about it. Letters: messages to one console
  `ALTER TABLE feedback ADD COLUMN done INTEGER;
   ALTER TABLE feedback ADD COLUMN note TEXT;
   CREATE TABLE letters (id INTEGER PRIMARY KEY, who TEXT NOT NULL, at INTEGER NOT NULL, title TEXT NOT NULL, text TEXT NOT NULL,
     sent INTEGER);
   CREATE INDEX letters_who ON letters (who);`,
  // people who would like to be testers. site: 1 when the request came from the website
  `CREATE TABLE applicants (device TEXT PRIMARY KEY, at INTEGER NOT NULL, serial TEXT, name TEXT NOT NULL, text TEXT NOT NULL,
     model TEXT, version TEXT, edition TEXT, site INTEGER NOT NULL) WITHOUT ROWID;`,
];

export class Database {
  constructor(storage) {
    this.storage = storage;
    this.sql = storage.sql;
    this.tally = new Map(); // counts that are not written yet
    this.tallyAt = 0;
  }

  // Builds the tables, or adds what is new since the last time.
  build() {
    this.run('CREATE TABLE IF NOT EXISTS meta (k TEXT PRIMARY KEY, v TEXT NOT NULL) WITHOUT ROWID');
    for (let step = Number(this.meta('steps') || 0); step < STEPS.length; step++)
      this.storage.transactionSync(() => {
        this.run(STEPS[step]);
        this.setMeta('steps', step + 1);
      });
  }

  // ---- asking --------------------------------------------------------------------------------------------

  run(query, ...args) {
    return this.sql.exec(query, ...args);
  }
  all(query, ...args) {
    return this.run(query, ...args).toArray();
  }
  one(query, ...args) {
    return this.all(query, ...args)[0] || null;
  }
  get size() {
    return this.sql.databaseSize; // bytes
  }

  // ---- single values -------------------------------------------------------------------------------------

  meta(k) {
    return this.one('SELECT v FROM meta WHERE k = ?', k)?.v ?? null;
  }
  setMeta(k, v) {
    this.run('INSERT INTO meta VALUES (?, ?) ON CONFLICT (k) DO UPDATE SET v = excluded.v', k, String(v));
  }
  // The switches of the admin page: on until they are turned off.
  on(name) {
    return this.meta('on.' + name) !== '0';
  }

  // ---- numbers for each day ------------------------------------------------------------------------------

  counted(what, now) {
    return this.one('SELECT n FROM counts WHERE day = ? AND what = ?', day(now), what)?.n || 0;
  }
  count(what, now, n = 1) {
    this.run('INSERT INTO counts VALUES (?, ?, ?) ON CONFLICT (day, what) DO UPDATE SET n = n + excluded.n', day(now), what, n);
  }
  // For what happens often and matters little: written about once a minute.
  countLater(what, now) {
    this.tally.set(what, (this.tally.get(what) || 0) + 1);
    if (now - this.tallyAt >= MINUTE) this.writeTally(now);
  }
  writeTally(now) {
    this.tallyAt = now;
    for (const [what, n] of this.tally) this.count(what, now, n);
    this.tally.clear();
  }
  // Something went wrong on the server. The admin page says how often: nothing
  // else is kept, because this server keeps no logs.
  wrong(what) {
    try {
      this.count('wrong ' + what, Date.now());
    } catch {
      // the storage itself
    }
  }

  // One line for the list of what was done on the admin page.
  did(what, now) {
    this.run('INSERT INTO acts (at, what) VALUES (?, ?)', now, what);
    this.run('DELETE FROM acts WHERE n <= (SELECT max(n) FROM acts) - ?', LIMITS.acts);
  }
}
