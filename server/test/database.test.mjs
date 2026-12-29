// The tables, and the steps that change them on a server that is full of data.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { DatabaseSync } from 'node:sqlite';
import { test } from 'node:test';
import { Database, STEPS } from '../src/store/database.js';

// A stand-in for the storage of a Durable Object, with the same SQLite behind it.
function storage() {
  const db = new DatabaseSync(':memory:');
  return {
    sql: {
      databaseSize: 4096,
      exec(query, ...args) {
        if (query.includes(';') && !args.length) {
          db.exec(query);
          return { toArray: () => [] };
        }
        const s = db.prepare(query);
        const rows = s.columns().length ? s.all(...args) : (s.run(...args), []);
        return { toArray: () => rows.map((r) => ({ ...r })) };
      },
    },
    transactionSync(work) {
      db.exec('BEGIN');
      try {
        work();
        db.exec('COMMIT');
      } catch (e) {
        db.exec('ROLLBACK');
        throw e;
      }
    },
  };
}

const NOW = Date.UTC(2026, 11, 28, 12);
const tablesOf = (db) => db.all("SELECT name, sql FROM sqlite_master WHERE name NOT LIKE 'sqlite_%' ORDER BY name");

test('a new database gets every step once', () => {
  const s = storage();
  const db = new Database(s);
  db.build();
  assert.equal(db.meta('steps'), String(STEPS.length));
  const tables = tablesOf(db);
  assert.deepEqual(tables.filter((t) => !t.name.includes('_')).map((t) => t.name),
    ['acts', 'applicants', 'blocked', 'cards', 'codes', 'counts', 'downloads', 'feedback', 'kept', 'letters', 'links', 'meta', 'news', 'reports', 'testers', 'tips', 'uploads', 'used', 'versions']);
  new Database(s).build(); // the next start
  assert.deepEqual(tablesOf(db), tables);
});

test('data from before the steps stays as it was', () => {
  const s = storage();
  const db = new Database(s);
  db.run('CREATE TABLE meta (k TEXT PRIMARY KEY, v TEXT NOT NULL) WITHOUT ROWID');
  db.run(STEPS[0]); // as the server from before 29 December 2026 left it
  db.run("INSERT INTO meta VALUES ('seed', 'abc'), ('news.last', '7'), ('on.tools', '0')");
  db.run("INSERT INTO feedback (id, at, digest, kind, rating, model, version, text, body) VALUES ('DM-2222-3333', 5, 'x', 'idea', 5, 'Nintendo DSi', '1.4.0', 'Hello', '{}')");
  db.run("INSERT INTO counts VALUES ('2026-12-27', 'reports', 12)");
  db.run("INSERT INTO downloads VALUES ('console', '1.5.0.1/DSMedic_TWL.nds', 3), ('passed', 'x', 9)");
  db.run("INSERT INTO testers (who, name, at, device) VALUES ('TW1234567890', 'Sam', 5, '1111-2222-3333-4444')");
  db.build();
  assert.deepEqual(db.one('SELECT * FROM feedback'), {
    n: 1, id: 'DM-2222-3333', at: 5, digest: 'x', kind: 'idea', rating: 5, model: 'Nintendo DSi', version: '1.4.0', text: 'Hello', body: '{}', done: null, note: null,
  });
  assert.deepEqual([db.meta('seed'), db.meta('news.last'), db.on('tools'), db.on('reports')], ['abc', '7', false, true]);
  assert.deepEqual(db.all('SELECT * FROM downloads'), [{ place: 'console', file: '1.5.0.1/DSMedic_TWL.nds', n: 3 }]);
  assert.deepEqual(db.all('SELECT who, device, state FROM cards'), [{ who: 'TW1234567890', device: '1111-2222-3333-4444', state: 'in' }]);
  assert.equal(db.counted('reports', NOW - 86_400_000), 12);
});

// In case the server before this one has to come back: it adds rows without
// naming the columns, so these tables must keep the ones that they had.
test('the server from before the steps can still write everything', () => {
  const db = new Database(storage());
  db.build();
  for (const [table, columns] of Object.entries({ news: 6, tips: 6, uploads: 7, codes: 3, links: 2, counts: 3, downloads: 3, kept: 3, used: 2, meta: 2 }))
    assert.equal(db.all(`PRAGMA table_info(${table})`).length, columns, table);
});

test('a step that fails changes nothing and is tried again', () => {
  const s = storage();
  const db = new Database(s);
  const good = STEPS[1];
  STEPS[1] = 'CREATE TABLE half (x); CREATE TABLE nonsense (';
  assert.throws(() => db.build());
  assert.equal(db.meta('steps'), '1');
  assert.equal(db.one("SELECT 1 AS x FROM sqlite_master WHERE name = 'half'"), null);
  STEPS[1] = good;
  db.build();
  assert.equal(db.meta('steps'), String(STEPS.length));
});

test('what happens often is written about once a minute', () => {
  const db = new Database(storage());
  db.build();
  db.countLater('hello', NOW);
  assert.equal(db.counted('hello', NOW), 1, 'the first one at once');
  for (let i = 0; i < 5; i++) db.countLater('hello', NOW + 1000 * i);
  assert.equal(db.counted('hello', NOW), 1);
  db.countLater('hello', NOW + 61_000);
  assert.equal(db.counted('hello', NOW), 7);
});
