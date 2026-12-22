// DS Medic server - the one place where anything is stored (a Durable Object
// with its own SQLite database). It holds the server's private key, opens
// the sealed requests, and keeps the reports and the feedback.
//
// What is never stored: IP addresses, the console's console ID, MAC address
// or Wi-Fi names, and anything else check.js does not know.
// SPDX-License-Identifier: MIT
import { DurableObject } from 'cloudflare:workers';
import { admin } from './admin.js';
import { concat, digest, fromUtf8, hex, readBytes, unhex, utf8 } from './bytes.js';
import { Refused, checkFeedback, checkReport, problemsOf } from './check.js';
import { DAY, LIMITS, MINUTE, RateLimiter, addressKey, day } from './limits.js';
import { AGENT, BUTTONS, filesOnPage, fixesList, readReleases, readTotal, toolFile, toolsList, updateFile, updates } from './lists.js';
import { keysFromSeed, openBox, sealAnswer } from './seal.js';
import { TESTED, TESTS } from './tests.js';

const SCHEMA = `
CREATE TABLE IF NOT EXISTS meta (k TEXT PRIMARY KEY, v TEXT NOT NULL) WITHOUT ROWID;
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
  score INTEGER,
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
CREATE TABLE IF NOT EXISTS files (sha1 TEXT PRIMARY KEY, data BLOB NOT NULL);
-- until 22 December 2026, and higher than what GitHub had counted:
DELETE FROM downloads WHERE place = 'passed';
`;

const LETTERS = '23456789ABCDEFGHJKLMNPQRSTUVWXYZ'; // none that look alike

function newId() {
  const b = crypto.getRandomValues(new Uint8Array(8));
  const s = Array.from(b, (x) => LETTERS[x & 31]).join('');
  return `DM-${s.slice(0, 4)}-${s.slice(4)}`;
}

// The ID in a console's reports, from the 32-byte token only that console
// can make. Whoever has the token may delete the reports; the reports do not
// hold it.
export async function deviceOf(token) {
  const h = hex((await digest('SHA-512', concat(utf8('DSMedic device v2'), token))).subarray(0, 8)).toUpperCase();
  return h.match(/.{4}/g).join('-');
}

export class Store extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.sql = ctx.storage.sql;
    this.limiter = new RateLimiter();
    this.unpackedFiles = new Map();
    this.coming = new Map(); // releases' files on their way from GitHub
    this.looking = null; // while GitHub is being asked
    this.tally = new Map(); // counts not written yet
    this.tallyAt = 0;
    ctx.blockConcurrencyWhile(() => this.start());
  }

  async start() {
    this.sql.exec(SCHEMA);
    const { seed, from } = this.seed();
    this.seedFrom = from;
    this.keys = await keysFromSeed(seed);
    if ((await this.ctx.storage.getAlarm()) === null) await this.ctx.storage.setAlarm(this.nextCleanup(Date.now()));
  }

  // The 32 secret bytes behind the server's key pair: from the Cloudflare
  // secret SERVER_SEED (a backup put back), else made here once and kept.
  seed() {
    const given = String(this.env.SERVER_SEED || '').trim();
    if (/^[0-9a-f]{64}$/i.test(given)) return { seed: unhex(given), from: 'secret' };
    let kept = this.meta('seed');
    if (!kept) {
      kept = hex(crypto.getRandomValues(new Uint8Array(32)));
      this.setMeta('seed', kept);
    }
    return { seed: unhex(kept), from: given ? 'bad-secret' : 'storage' };
  }

  // ---- database helpers --------------------------------------------------------------------------

  all(query, ...args) {
    return this.sql.exec(query, ...args).toArray();
  }
  one(query, ...args) {
    return this.all(query, ...args)[0] || null;
  }
  meta(k) {
    return this.one('SELECT v FROM meta WHERE k = ?', k)?.v ?? null;
  }
  setMeta(k, v) {
    this.sql.exec('INSERT INTO meta VALUES (?, ?) ON CONFLICT (k) DO UPDATE SET v = excluded.v', k, String(v));
  }
  on(name) {
    return this.meta('on.' + name) !== '0';
  }
  counted(what, now) {
    return this.one('SELECT n FROM counts WHERE day = ? AND what = ?', day(now), what)?.n || 0;
  }
  count(what, now, n = 1) {
    this.sql.exec(
      'INSERT INTO counts VALUES (?, ?, ?) ON CONFLICT (day, what) DO UPDATE SET n = n + excluded.n',
      day(now), what, n);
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

  // ---- called by the Worker ------------------------------------------------------------------------

  publicKey() {
    return hex(this.keys.pub);
  }

  // One sealed request: { sealed } or, when it cannot be opened, a plain
  // { status, text }.
  async box(bytes, ip) {
    const now = Date.now();
    const address = addressKey(ip);
    if (!this.limiter.take('box', address, now)) return { status: 429, text: 'Too many requests. Wait a few minutes.' };
    if (bytes.length > LIMITS.box) return { status: 413, text: 'Too large.' };
    const got = await openBox(this.keys, bytes);
    if (!got) return { status: 421, text: 'This was not sealed for this server.' };
    let status = 200;
    let body;
    try {
      body = await this.run(got, address, now);
    } catch (e) {
      status = e instanceof Refused ? e.status : 503;
      body = { ok: false, error: e instanceof Refused ? e.message : 'The server has a problem. Try again later.' };
    }
    return { sealed: sealAnswer(got.answer, status, utf8(typeof body === 'string' ? body : JSON.stringify(body))) };
  }

  // Whether an address may download now, and whether that is offered.
  allowFile(kind, name, ip) {
    const now = Date.now();
    if (!this.on(kind)) return { status: 503, text: 'Not offered right now.' };
    if (kind === 'updates' && this.meta('released.' + name.split('/')[0]) !== '1') return { status: 404, text: 'No such file.' };
    if (!this.limiter.take('file', addressKey(ip), now)) return { status: 429, text: 'Too many downloads. Wait a few minutes.' };
    this.countLater('file.' + kind, now);
    return { status: 200 };
  }

  // A tool that its project only publishes inside a zip, taken out of it and
  // checked. Kept in memory for the next console.
  async unpacked(name) {
    const t = toolFile(name);
    if (!t?.zip) return null;
    const kept = this.unpackedFiles.get(name);
    if (kept) return kept;
    const { at, packed } = t.zip;
    const r = await fetch(t.url, { headers: { ...AGENT, Range: `bytes=${at}-${at + packed - 1}` } });
    if (r.status !== 206) {
      await r.body?.cancel();
      return null;
    }
    const raw = await r.arrayBuffer();
    if (raw.byteLength !== packed) return null;
    let out;
    try {
      const unpacking = new Blob([raw]).stream().pipeThrough(new DecompressionStream('deflate-raw'));
      out = new Uint8Array(await new Response(unpacking).arrayBuffer());
    } catch {
      return null;
    }
    if (out.length !== t.size || hex(await digest('SHA-1', out)) !== t.sha1) return null;
    this.unpackedFiles.set(name, out);
    return out;
  }

  // An update's file. GitHub counts a download each time it hands one out. So
  // this server gets each file there only once, checks it, and keeps it for
  // all consoles.
  async release(name) {
    const f = updateFile(name);
    const kept = this.one('SELECT data FROM files WHERE sha1 = ?', f.sha1);
    if (kept) return new Uint8Array(kept.data);
    if (!this.coming.has(name)) {
      const coming = this.fromGitHub(f).catch(() => null).finally(() => this.coming.delete(name));
      this.coming.set(name, coming);
      this.ctx.waitUntil(coming);
    }
    return this.coming.get(name);
  }

  async fromGitHub(f) {
    const r = await fetch(f.url, { headers: AGENT, signal: AbortSignal.timeout(30000) });
    if (r.status === 200) this.notGitHubs(f.file);
    const data = r.status === 200 ? await readBytes(r, f.size) : null;
    if (!data) await r.body?.cancel().catch(() => {});
    if (data?.length !== f.size || hex(await digest('SHA-1', data)) !== f.sha1) return null;
    if (data.length < 2e6) this.sql.exec('INSERT OR REPLACE INTO files VALUES (?, ?)', f.sha1, data); // a row takes no more
    return data;
  }

  // The admin pages.
  fetch(request) {
    return admin(this, request);
  }

  // ---- sealed requests -------------------------------------------------------------------------------

  async run({ op, body, e }, address, now) {
    switch (op) {
      case 'upload':
        return this.upload(fromUtf8(body), address, now);
      case 'feedback':
        return this.feedback(fromUtf8(body), e, address, now);
      case 'forget':
        return this.forget(fromUtf8(body), e, address, now);
      case 'get fixes.txt':
        this.countLater('get.fixes', now);
        return fixesList();
      case 'get tools.txt':
        if (!this.on('tools')) throw new Refused(404, 'The server offers no tools right now.');
        this.countLater('get.tools', now);
        return toolsList();
      case 'get update.txt':
        this.countLater('get.update', now);
        return this.updateList(now);
      case 'updated':
        return this.updated(fromUtf8(body), e, address, now);
      default:
        throw new Refused(404, 'This server does not know that. Is there a newer DS Medic?');
    }
  }

  room(what, most, now) {
    if (this.counted(what, now) >= most) throw new Refused(503, 'The server has had enough for today. Try again tomorrow.');
    if (this.sql.databaseSize >= LIMITS.storage) throw new Refused(507, 'The server is full. Try again another day.');
  }

  async upload(json, address, now) {
    if (!this.on('reports')) throw new Refused(503, 'The server is not taking reports right now.');
    if (!this.limiter.take('upload', address, now)) throw new Refused(429, 'Too many reports. Try again in an hour.');
    const report = checkReport(json);
    const body = JSON.stringify(report);
    if (body.length > LIMITS.report) throw new Refused(413, 'The report is too large.');
    const sum = hex(await digest('SHA-256', utf8(body)));
    // no waiting from here on, so that nothing comes in between
    const had = this.one('SELECT id FROM reports WHERE digest = ?', sum);
    if (had) return { ok: true, id: had.id }; // sent again after a lost answer
    this.room('reports', LIMITS.reportsDay, now);
    this.room('bytes', LIMITS.bytesDay, now);
    const { device: d, app, overall } = report;
    const recent = this.one('SELECT count(*) AS n FROM reports WHERE device = ? AND at > ?', d.id, now - DAY).n;
    if (recent >= LIMITS.perConsoleDay) throw new Refused(429, 'Enough reports from this console for today.');
    const problems = problemsOf(report);
    const id = this.freeId('reports');
    this.sql.exec(
      `INSERT INTO reports (id, at, digest, device, serial, model, board, sysver, mode, flashcart, version, edition,
         score, fails, warns, problems, size, body) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
      id, now, sum, d.id, d.serial, d.model, d.board, d.system_version, d.mode, d.flashcart, app.version, app.edition,
      overall.score, problems.filter((p) => p[1] === 'FAIL').length, problems.filter((p) => p[1] === 'WARN').length,
      JSON.stringify(problems), body.length, body);
    this.count('reports', now);
    this.count('bytes', now, body.length);
    return { ok: true, id };
  }

  async feedback(json, e, address, now) {
    if (!this.on('feedback')) throw new Refused(503, 'The server is not taking feedback right now.');
    if (!this.limiter.take('feedback', address, now)) throw new Refused(429, 'Too much feedback at once. Try again in an hour.');
    const f = checkFeedback(json);
    const sum = hex(e); // the same words may come from two people: only a copy of one request counts as one
    const had = this.one('SELECT id FROM feedback WHERE digest = ?', sum);
    if (had) return { ok: true, id: had.id };
    this.room('feedback', LIMITS.feedbackDay, now);
    const id = this.freeId('feedback');
    this.sql.exec(
      'INSERT INTO feedback (id, at, digest, kind, rating, model, version, text, body) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)',
      id, now, sum, f.feedback.kind, f.feedback.rating, f.device.model, f.app.version, f.feedback.text, JSON.stringify(f));
    this.count('feedback', now);
    return { ok: true, id };
  }

  // "Delete my data": the console sends its token, the server works out the
  // ID its reports have and deletes them.
  async forget(text, e, address, now) {
    if (!this.limiter.take('forget', address, now)) throw new Refused(429, 'Too many requests. Try again in an hour.');
    const token = text.trim();
    if (!/^[0-9a-f]{64}$/.test(token)) throw new Refused(400, 'The message is damaged.');
    const device = await deviceOf(unhex(token));
    // a copy that somebody sends again later must not delete the reports of that time
    if (!this.firstTime(e, now)) return { ok: true, deleted: 0 };
    const deleted = this.deleteReports('device = ?', device);
    this.count('forget', now);
    return { ok: true, deleted };
  }

  // Whether this message was not here before. For what must work only once.
  firstTime(e, now) {
    if (this.one('SELECT 1 AS x FROM used WHERE e = ?', hex(e))) return false;
    this.sql.exec('INSERT INTO used VALUES (?, ?)', hex(e), now);
    return true;
  }

  // A console has installed an update. It says which version and edition it
  // has now, and nothing about itself.
  updated(text, e, address, now) {
    const [version, edition] = text.split(' ');
    const u = updates.find((x) => x.version === version && this.isReleased(x));
    const f = u?.files.find((x) => x.edition === edition);
    if (!f) throw new Refused(400, 'There is no such version.');
    if (this.firstTime(e, now)) this.countDownload('console', f.file, address, now);
    return { ok: true };
  }

  freeId(table) {
    for (;;) {
      const id = newId();
      if (!this.one(`SELECT 1 AS x FROM ${table} WHERE id = ?`, id)) return id;
    }
  }

  // where is one of this file's or admin.js's own conditions, never input
  deleteReports(where, ...args) {
    const { n } = this.one(`SELECT count(*) AS n FROM reports WHERE ${where}`, ...args);
    this.sql.exec(`DELETE FROM reports WHERE ${where}`, ...args);
    return n;
  }

  // ---- updates -------------------------------------------------------------------------------------------

  isReleased(u) {
    return this.meta('released.' + u.version) === '1';
  }

  // The newest version whose files are on the project's releases page.
  async newest(now) {
    await this.look(now);
    return updates.find((u) => this.isReleased(u)) || null;
  }

  async updateList(now) {
    const u = this.on('updates') ? await this.newest(now) : null;
    if (!u) throw new Refused(404, 'The server has no update to offer.');
    return u.text;
  }

  // Looks at the releases page, at most every 10 minutes: which versions are
  // out, and how often GitHub handed out each file.
  async look(now) {
    if (now < Number(this.meta('releases.next'))) return;
    this.looking ??= this.askGitHub(now).finally(() => {
      this.looking = null;
    });
    await this.looking;
  }

  async askGitHub(now) {
    const found = await readReleases();
    if (found) {
      for (const u of updates) {
        const there = found.get('v' + u.version);
        this.setReleased(u, u.files.every((f) => there?.get(f.file.split('/')[1])?.size === f.size));
      }
      this.keepGitHubsCount(found);
    } else {
      const [total] = await Promise.all([readTotal(), this.lookAtPages(now)]);
      if (total !== null) this.keepGitHubsCount(new Map(), total);
    }
    this.setMeta('releases.next', now + 10 * MINUTE);
  }

  // GitHub's list is not to be had, so this looks at the pages of the
  // versions: new ones each time, all of them once a day.
  async lookAtPages(now) {
    const all = now >= Number(this.meta('releases.all'));
    if (all) this.setMeta('releases.all', now + DAY);
    for (const u of updates) {
      if (!all && this.isReleased(u)) continue;
      const names = await filesOnPage(u.version);
      if (names) this.setReleased(u, u.files.every((f) => names.includes(f.file.split('/')[1]))); // else: as it was
    }
  }

  setReleased(u, ok) {
    if (ok !== this.isReleased(u)) this.setMeta('released.' + u.version, ok ? '1' : '0');
  }

  // Looks at the releases page again the next time somebody asks.
  forgetReleases() {
    this.setMeta('releases.next', 0);
    this.setMeta('releases.all', 0);
  }

  // ---- the download counter ---------------------------------------------------------------------------------
  //
  // Numbers only: how often each file was downloaded, never by whom.

  sum(place) {
    return this.one('SELECT ifnull(sum(n), 0) AS n FROM downloads WHERE place = ?', place).n;
  }

  oneMore(place, file) {
    this.sql.exec('INSERT INTO downloads VALUES (?, ?, 1) ON CONFLICT (place, file) DO UPDATE SET n = n + 1', place, file);
  }

  // place: 'website' for its download buttons, 'console' for an update that a
  // console installed. False when it does not count: too many from one address
  // or in one day.
  countDownload(place, file, address, now) {
    if (this.counted('downloads', now) >= LIMITS.downloadsDay || !this.limiter.take('count', address, now)) return false;
    this.count('downloads', now);
    this.oneMore(place, file);
    return true;
  }

  // GitHub counts this one, but nobody got it there: a file that this server
  // fetched to keep it, or a visitor that it sent there without counting.
  notGitHubs(file) {
    const now = Date.now();
    if (this.counted('downloads.server', now) >= LIMITS.downloadsDay) return;
    this.count('downloads.server', now);
    this.oneMore('server', file);
  }

  // Each file's count, or the sum of all. None ever goes down, also not when an
  // old release is deleted.
  keepGitHubsCount(found, total = 0) {
    for (const [tag, files] of found)
      for (const [name, { count }] of files)
        this.sql.exec(`INSERT INTO downloads VALUES ('github', ?, ?) ON CONFLICT (place, file)
          DO UPDATE SET n = excluded.n WHERE excluded.n > n`, `${tag.replace(/^v/, '')}/${name}`, count);
    if (total > Number(this.meta('github.total'))) this.setMeta('github.total', total);
    const { github } = this.downloads();
    if (github !== null) this.setMeta('github', `${TESTED}:${github}`);
  }

  // The website's buttons lead to GitHub, so its counts include them, and what
  // this server fetched there. What is left was downloaded on GitHub itself.
  // GitHub counts about ten minutes late, so this can be too low for a while:
  // then what it was before stands, unless the list of tests has changed since.
  // github is null as long as GitHub has not told its counts.
  downloads() {
    const [website, console] = [this.sum('website'), this.sum('console')];
    const files = this.all("SELECT file, n FROM downloads WHERE place = 'github'");
    const total = this.meta('github.total');
    if (!files.length && !total) return { github: null, website, console };
    const all = Math.max(files.reduce((sum, { file, n }) => sum + Math.max(0, n - (TESTS[file] || 0)), 0), total - TESTED);
    const [tested, before] = (this.meta('github') || '').split(':').map(Number);
    return { github: Math.max(0, all - website - this.sum('server'), tested === TESTED && before ? before : 0), website, console };
  }

  // For the home page and the picture of the counter. When GitHub is slow,
  // people see what it said the last time.
  async front() {
    const looking = this.look(Date.now());
    this.ctx.waitUntil(looking);
    await Promise.race([looking, new Promise((done) => setTimeout(done, 1200))]);
    const u = updates.find((x) => this.isReleased(x));
    return { version: u?.version || null, downloads: this.downloads() };
  }

  // A download button of the website: counts it, and says where the file is.
  // person: whether it is somebody's download. goes: whether GitHub counts it.
  button(name, ip, person, goes) {
    const u = updates.find((x) => this.isReleased(x));
    const f = u?.files.find((x) => x.edition === BUTTONS[name]);
    const file = f ? f.file : 'latest/' + name;
    if (goes && !(person && this.countDownload('website', file, addressKey(ip), Date.now()))) this.notGitHubs(file);
    return f?.url || null;
  }

  // ---- once a day ---------------------------------------------------------------------------------------------

  nextCleanup(now) {
    const at = Math.floor(now / DAY) * DAY + 4 * 60 * MINUTE; // 04:00 UTC
    return at > now ? at : at + DAY;
  }

  async alarm() {
    const now = Date.now();
    await this.ctx.storage.setAlarm(this.nextCleanup(now));
    this.cleanUp(now);
  }

  cleanUp(now) {
    this.writeTally(now);
    const old = now - LIMITS.keepDays * DAY;
    this.deleteReports('at < ?', old);
    this.sql.exec('DELETE FROM feedback WHERE at < ?', old);
    this.sql.exec('DELETE FROM counts WHERE day < ?', day(now - 2 * 365 * DAY));
    const over = this.one('SELECT count(*) AS n FROM used').n - LIMITS.usedForgets;
    if (over > 0) this.sql.exec('DELETE FROM used WHERE e IN (SELECT e FROM used ORDER BY at LIMIT ?)', over);
  }
}
