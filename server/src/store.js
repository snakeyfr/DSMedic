// DS Medic server - the one place where anything is stored (a Durable Object
// with its own SQLite database). It holds the server's private key, opens
// the sealed requests, and keeps the reports, the feedback and the files that
// consoles download. It also keeps what whoever runs the server made on the
// admin page: the testers, the pushed versions, news, tips and files.
//
// What is never stored: IP addresses, the console's console ID, MAC address
// or Wi-Fi names, and anything else check.js does not know.
// SPDX-License-Identifier: MIT
import { DurableObject } from 'cloudflare:workers';
import { admin } from './admin.js';
import { forgetTries, refuseBlocked } from './blocked.js';
import { concat, digest, fromUtf8, hex, unhex, utf8 } from './bytes.js';
import { forgetStrangers } from './cards.js';
import { Refused, checkFeedback, checkReport, checkSiteFeedback, problemsOf } from './check.js';
import { codeOf, deviceOf } from './consoles.js';
import { fixesFor, ownFile, ownTool, siteFiles, siteNews, someTools, toolsFor } from './extras.js';
import { DAY, LIMITS, MINUTE, RateLimiter, addressKey, day } from './limits.js';
import { BUTTONS, allIn, filesOnPage, getFile, newestTags, readReleases, readTotal, toolFile, tools, updateFile, updates } from './lists.js';
import { BRANCHES, NOWHERE, PRERELEASE, RELEASE, pushedVersions, updateText } from './pushed.js';
import { keysFromSeed, openBox, sealAnswer } from './seal.js';
import { signerFromSeed } from './sign.js';
import { forgetSeen, getsTests, hello, mayUse, newLink, testerAt } from './testers.js';
import { TESTED, TESTS } from './tests.js';
import { compareVersions, isBeta, notesFrom, sortTags, tagOf, withoutBuild } from './text.js';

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

const PART = 1_000_000; // bytes of a file in one row, which can hold 2 MB at most

// How long the answer to a console may wait for GitHub, in ms. The console
// gives up when it hears nothing for 20 seconds.
const WAIT_KNOWN = 1000; // when there is something to answer already
const WAIT_NEW = 12_000; // when there is not
const NOT_YET = 'The server is still getting its files. Try again in a few minutes.';

// Waits until the work is done, but not longer than ms.
function within(work, ms) {
  let timer;
  const late = new Promise((done) => {
    timer = setTimeout(done, ms, null);
  });
  return Promise.race([work, late]).finally(() => clearTimeout(timer));
}

const LETTERS = '23456789ABCDEFGHJKLMNPQRSTUVWXYZ'; // none that look alike

function newId() {
  const b = crypto.getRandomValues(new Uint8Array(8));
  const s = Array.from(b, (x) => LETTERS[x & 31]).join('');
  return `DM-${s.slice(0, 4)}-${s.slice(4)}`;
}

export class Store extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.sql = ctx.storage.sql;
    this.limiter = new RateLimiter();
    this.coming = new Map(); // files on their way from GitHub
    this.looking = null; // while GitHub is being asked
    this.stocked = false; // whether it was checked that all files are here
    this.tally = new Map(); // counts not written yet
    this.tallyAt = 0;
    this.said = new Map(); // what the admin page says after an action, for the next page
    ctx.blockConcurrencyWhile(() => this.start());
  }

  async start() {
    this.sql.exec(SCHEMA);
    // testers from before they had a page of their own
    for (const { who } of this.all('SELECT who FROM testers WHERE who NOT IN (SELECT who FROM links)')) newLink(this, who);
    const { seed, from } = this.seed();
    this.seedFrom = from;
    this.keys = await keysFromSeed(seed);
    this.signer = await signerFromSeed(seed);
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
  // Something went wrong here. The admin page says how often: nothing else is
  // kept, because this server keeps no logs.
  wrong(what) {
    try {
      this.count('wrong ' + what, Date.now());
    } catch {
      // the storage itself
    }
  }

  // One line for the list of what was done on the admin page.
  did(what, now) {
    this.sql.exec('INSERT INTO acts (at, what) VALUES (?, ?)', now, what);
    this.sql.exec('DELETE FROM acts WHERE n <= (SELECT max(n) FROM acts) - ?', LIMITS.acts);
  }

  // ---- called by the Worker ------------------------------------------------------------------------
  //
  // In the first minute after a new version of this server went online, the
  // Worker of one version can talk to the store of the other. So keep these
  // names and what they take, and only add to them.

  publicKey() {
    return hex(this.keys.pub);
  }
  signKey() {
    return hex(this.signer.pub);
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
      if (!(e instanceof Refused)) this.wrong('box');
      status = e instanceof Refused ? e.status : 503;
      body = { ok: false, error: e instanceof Refused ? e.message : 'The server has a problem. Try again later.' };
    }
    return { sealed: sealAnswer(got.answer, status, utf8(typeof body === 'string' ? body : JSON.stringify(body))) };
  }

  // A file, { bytes, size }, or { status, text }. kind: 'tools' or 'updates' for
  // a console, 'files' for a download of the website, 'test' for one of a
  // tester's own page. head: only its size.
  async download(kind, name, ip, head = false) {
    const now = Date.now();
    const f = kind === 'files' ? ownFile(this, name) : kind === 'tools' ? toolFile(name) || ownTool(this, name)
      : kind === 'test' ? this.testFile(name) : this.fileOf(name);
    if (!this.on(kind === 'test' ? 'updates' : kind)) return { status: 503, text: 'Not offered right now.' };
    if (!f || (kind === 'files' && !f.site)) return { status: 404, text: 'No such file.' };
    if (head) return { size: f.size };
    if (!this.limiter.take('file', addressKey(ip), now)) return { status: 429, text: 'Too many downloads. Wait a few minutes.' };
    if (kind === 'files') this.countDownload('own', name, addressKey(ip), now);
    else if (kind === 'test') this.countDownload('test', f.name, addressKey(ip), now); // not in the public counter
    else this.countLater('file.' + kind, now);
    const bytes = this.kept(f) || (await within(this.fetchFile(f), WAIT_NEW));
    return bytes ? { bytes, size: f.size } : { status: 502, text: "The project's download page did not answer. Try again later." };
  }

  // The website's feedback form (feedback.js): whether it is on, and a message
  // from it, { id }, or { status, text } that says why it was not taken.
  takesFeedback() {
    return this.on('site_feedback');
  }
  siteFeedback(form, ip) {
    const now = Date.now();
    try {
      if (!this.takesFeedback()) throw new Refused(503, 'The form is turned off right now.');
      const f = checkSiteFeedback(form);
      if (!this.limiter.take('feedback', addressKey(ip), now)) throw new Refused(429, 'Too many messages at once. Please try again in an hour.');
      return { id: this.keepFeedback(f, 'website ' + form.once, 'feedback.website', LIMITS.siteFeedbackDay, now) };
    } catch (e) {
      if (!(e instanceof Refused)) throw e;
      return { status: e.status, text: e.message };
    }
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
        return fixesFor(this);
      case 'get tools.txt':
        this.countLater('get.tools', now);
        return this.toolsList(now);
      case 'get update.txt': // Main. The first 1.4.0 knows no branches: a tester's says who it is, and gets test versions here
        this.countLater('get.update', now);
        return this.updateList(now, (await getsTests(this, fromUtf8(body), now)) ? 'tester' : 'main');
      case 'get beta.txt':
        this.countLater('get.update', now);
        return this.updateList(now, 'beta');
      case 'get tester.txt':
        this.countLater('get.update', now);
        if (!(await getsTests(this, fromUtf8(body), now))) throw new Refused(403, "This console is not on the testers' list.");
        return this.updateList(now, 'tester');
      case 'updated':
        return this.updated(fromUtf8(body), e, address, now);
      case 'hello':
        this.countLater('hello', now);
        return hello(this, fromUtf8(body), address, now);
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
    const { device: d, app } = report;
    const code = d.serial && (await codeOf(d.serial));
    // no waiting from here on, so that nothing comes in between
    refuseBlocked(this, { code, device: d.id, version: app.version }, now);
    const had = this.one('SELECT id FROM reports WHERE digest = ?', sum);
    if (had) return { ok: true, id: had.id }; // sent again after a lost answer
    this.room('reports', LIMITS.reportsDay, now);
    this.room('bytes', LIMITS.bytesDay, now);
    const recent = this.one('SELECT count(*) AS n FROM reports WHERE device = ? AND at > ?', d.id, now - DAY).n;
    if (recent >= LIMITS.perConsoleDay) throw new Refused(429, 'Enough reports from this console for today.');
    const problems = problemsOf(report);
    const id = this.freeId('reports');
    this.sql.exec(
      `INSERT INTO reports (id, at, digest, device, serial, model, board, sysver, mode, flashcart, version, edition,
         fails, warns, problems, size, body) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
      id, now, sum, d.id, d.serial, d.model, d.board, d.system_version, d.mode, d.flashcart, app.version, app.edition,
      problems.filter((p) => p[1] === 'FAIL').length, problems.filter((p) => p[1] === 'WARN').length,
      JSON.stringify(problems), body.length, body);
    this.count('reports', now);
    this.count('bytes', now, body.length);
    return { ok: true, id };
  }

  async feedback(json, e, address, now) {
    if (!this.on('feedback')) throw new Refused(503, 'The server is not taking feedback right now.');
    if (!this.limiter.take('feedback', address, now)) throw new Refused(429, 'Too much feedback at once. Try again in an hour.');
    return { ok: true, id: this.keepFeedback(checkFeedback(json), hex(e), 'feedback', LIMITS.feedbackDay, now) };
  }

  // once: the same words may come from two people, so only a copy of one
  // message counts as one. what, most: how many there may be in a day.
  keepFeedback(f, once, what, most, now) {
    const had = this.one('SELECT id FROM feedback WHERE digest = ?', once);
    if (had) return had.id;
    this.room(what, most, now);
    const id = this.freeId('feedback');
    this.sql.exec(
      'INSERT INTO feedback (id, at, digest, kind, rating, model, version, text, body) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)',
      id, now, once, f.feedback.kind, f.feedback.rating, f.device.model, f.app.version || '', f.feedback.text, JSON.stringify(f));
    this.count(what, now);
    return id;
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
    forgetSeen(this, device);
    forgetTries(this, device);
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
    const f = this.versions().find((x) => x.version === version)?.files.find((x) => x.edition === edition);
    if (!f) throw new Refused(400, 'There is no such version.');
    if (this.firstTime(e, now)) this.countDownload('console', f.name, address, now);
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

  // ---- files -----------------------------------------------------------------------------------------------
  //
  // The tools, and the updates of DS Medic. This server gets each file from its
  // project once, checks it, and keeps it for all consoles. Consoles are only
  // told about files that are here, so what they are offered is there for them,
  // also when GitHub is slow or down.

  has(f) {
    return this.one('SELECT sum(length(data)) AS n FROM kept WHERE sha1 = ?', f.sha1).n === f.size;
  }

  kept(f) {
    return this.has(f)
      ? concat(...this.all('SELECT data FROM kept WHERE sha1 = ? ORDER BY part', f.sha1).map((x) => new Uint8Array(x.data)))
      : null;
  }

  keep(f, data) {
    this.sql.exec('DELETE FROM kept WHERE sha1 = ?', f.sha1);
    for (let i = 0; i * PART < data.length; i++)
      this.sql.exec('INSERT INTO kept VALUES (?, ?, ?)', f.sha1, i, data.slice(i * PART, (i + 1) * PART));
  }

  // Gets a file from its project: once, however many ask for it meanwhile. Its
  // bytes, or null when that did not work.
  fetchFile(f) {
    if (!f.url) return Promise.resolve(null); // only this server has it
    if (!this.coming.has(f.sha1)) {
      const own = updateFile(f.name) === f; // GitHub's number of downloads is shown for DS Medic's own files only
      const coming = getFile(f, own ? () => this.notGitHubs(f.name) : undefined)
        .then((data) => {
          if (data) this.keep(f, data);
          return data;
        })
        .catch(() => null)
        .then((data) => {
          this.coming.delete(f.sha1);
          if (!data) this.wrong('file ' + f.name);
          return data;
        });
      this.coming.set(f.sha1, coming);
      this.ctx.waitUntil(coming);
    }
    return this.coming.get(f.sha1);
  }

  // Gets what consoles may ask for and what is not here yet.
  async stock() {
    this.stocked = true;
    const newest = this.on('updates') ? ['everyone', 'beta'].map((who) => updates.find((u) => u.who === who && this.isOut(u))) : [];
    const files = [...newest.flatMap((u) => u?.files || []), ...(this.on('tools') ? tools : [])];
    await Promise.all(files.filter((f) => !this.has(f)).map((f) => this.fetchFile(f)));
  }

  // Forgets files that are on no list any more.
  clearOut() {
    const own = this.all('SELECT sha1 FROM uploads');
    const listed = new Set([...tools, ...own, ...[...updates, ...pushedVersions(this)].flatMap((u) => u.files)].map((f) => f.sha1));
    for (const { sha1 } of this.all('SELECT DISTINCT sha1 FROM kept'))
      if (!listed.has(sha1)) this.sql.exec('DELETE FROM kept WHERE sha1 = ?', sha1);
  }

  // ---- what consoles are offered ---------------------------------------------------------------------------

  isReleased(u) {
    return this.meta('released.' + u.version) === '1';
  }

  // On the releases page, and not taken back on the admin page.
  isOut(u) {
    return this.isReleased(u) && this.meta('held.' + u.version) !== '1';
  }

  // Every version that is given out, the newest first. Its who says to whom (pushed.js).
  versions() {
    const own = updates.filter((u) => this.isOut(u));
    const pushed = pushedVersions(this).filter((p) => p.who !== 'nobody' && !own.some((u) => u.version === p.version));
    return [...own, ...pushed].sort((a, b) => compareVersions(b.version, a.version));
  }

  // The newest one of a branch: 'main', 'beta' or 'tester' (pushed.js).
  newest(branch = 'main') {
    return this.versions().find((u) => BRANCHES[branch].includes(u.who)) || null;
  }

  // The one that the website shows. While updates are turned off, this server
  // hands out none of the files that are not on GitHub.
  onSite(branch = 'main') {
    return this.versions().find((u) => BRANCHES[branch].includes(u.who) && (this.on('updates') || u.files.every((f) => f.url))) || null;
  }

  // The newest one that a console can have: its files are here.
  offered(branch = 'main') {
    return this.versions().find((u) => BRANCHES[branch].includes(u.who) && u.files.every((f) => this.has(f))) || null;
  }

  // The file of an update, by the name on the list that a console got.
  fileOf(name) {
    const [, version, secret, file] = /^([\d.]+)\/(?:([0-9a-f]{16})\/)?([\w.-]+)$/.exec(name) || [];
    const u = version && this.versions().find((x) => x.version === version);
    if (!u || (secret || u.who === 'testers' ? secret !== u.secret : false)) return null;
    return u.files.find((f) => f.name === `${version}/${file}`) || null;
  }

  // A tester's own page: the newest version for this tester, by the page's code.
  forTester(code) {
    const t = testerAt(this, code);
    return t && { release: this.on('updates') ? this.offered(mayUse(this, t, 'updates') ? 'tester' : 'main') : null };
  }
  testFile(name) {
    const [code, file] = name.split('/');
    return this.forTester(code)?.release?.files.find((f) => f.name.endsWith('/' + file)) || null;
  }

  // Before a list for a console: new versions and files. There may be none, so
  // with something to answer already, the console waits for that only a moment.
  async freshen(now, there) {
    await within(this.look(now), there ? WAIT_KNOWN : WAIT_NEW);
  }

  async updateList(now, branch) {
    if (this.on('updates')) {
      await this.freshen(now, this.offered(branch));
      const u = this.offered(branch);
      if (u) return updateText(u);
      if (this.looking || this.newest(branch)) throw new Refused(503, NOT_YET);
    }
    throw new Refused(404, 'The server has no update to offer.');
  }

  async toolsList(now) {
    if (!this.on('tools')) throw new Refused(404, 'The server offers no tools right now.');
    await this.freshen(now, someTools(this));
    if (!someTools(this)) throw new Refused(503, NOT_YET);
    return toolsFor(this);
  }

  // ---- looking for releases ----------------------------------------------------------------------------------

  // Looks at the releases page, at most every 10 minutes: which versions are
  // out, and how often GitHub handed out each file. Then it gets the files
  // that are not here yet. (The lists of files change with a new version of
  // this server, so it also does that each time the server starts.) GitHub can
  // take long, so nobody has to wait for this: what it returns ends with the
  // look and never fails, and is null when there is nothing to do now.
  look(now) {
    const due = now >= Number(this.meta('releases.next'));
    if (!this.looking && (due || !this.stocked)) {
      this.looking = Promise.resolve(due && this.askGitHub(now))
        .then(() => this.stock())
        .catch(() => this.wrong('look'))
        .finally(() => {
          this.looking = null;
        });
      this.ctx.waitUntil(this.looking);
    }
    return this.looking;
  }

  async askGitHub(now) {
    this.setMeta('releases.next', now + 10 * MINUTE); // first, so that a mistake here cannot make it ask all the time
    const found = await readReleases();
    if (found) {
      for (const u of updates) this.setReleased(u, allIn(found.get(u.tag), u));
      this.setMeta('github.other', JSON.stringify(updates.filter((u) => found.has(u.tag) && !this.isReleased(u)).map((u) => u.tag)));
      for (const u of pushedVersions(this)) { // first where it was
        const at = [u.github || RELEASE, RELEASE, PRERELEASE].find((x) => allIn(found.get(tagOf(u.version, x === PRERELEASE)), u));
        this.setOnGitHub(u, at || NOWHERE);
      }
      const whole = [...found].filter(([, r]) => Object.keys(BUTTONS).every((name) => r.files.has(name))).map(([tag]) => tag);
      this.setNewOnGitHub(whole, (tag) => notesFrom(found.get(tag).text));
      this.keepGitHubsCount(found);
    } else {
      const [total] = await Promise.all([readTotal(), this.lookAtPages(now)]);
      if (total !== null) this.keepGitHubsCount(new Map(), total);
      else this.wrong('github');
    }
  }

  // GitHub's list is not to be had, so this looks at the pages of the
  // versions: new ones each time, all of them once a day. They have the names
  // of the files only, so a pushed version is not found there, only missed.
  async lookAtPages(now) {
    const all = now >= Number(this.meta('releases.all'));
    if (all) this.setMeta('releases.all', now + DAY);
    const there = (u, names) => u.files.every((f) => names.includes(f.name.split('/')[1]));
    await Promise.all([
      ...updates.filter((u) => all || !this.isReleased(u)).map(async (u) => {
        const names = await filesOnPage(u.tag);
        if (names) this.setReleased(u, there(u, names)); // else: as it was
      }),
      ...pushedVersions(this).filter((u) => all && u.tag).map(async (u) => {
        const names = await filesOnPage(u.tag);
        if (names && !there(u, names)) this.setOnGitHub(u, NOWHERE);
      }),
      this.lookForNew(),
    ]);
  }

  async lookForNew() {
    const tags = (await newestTags()).slice(0, 4);
    if (!tags.length) return; // no answer
    const whole = await Promise.all(tags.map(async (tag) => {
      const names = updates.some((u) => u.tag === tag) ? null : await filesOnPage(tag);
      return names && Object.keys(BUTTONS).every((name) => names.includes(name)) ? tag : null;
    }));
    this.setNewOnGitHub(whole.filter(Boolean), () => []);
  }

  // The newest release there and the newest beta, for the admin page. notes(tag):
  // what is new in it. The pages do not say, so then the ones that are known stay.
  setNewOnGitHub(tags, notes) {
    const before = JSON.parse(this.meta('github.found') || '[]');
    const sorted = sortTags(tags);
    const newest = [sorted.find((x) => !isBeta(x)), isBeta(sorted[0] || '') && sorted[0]].filter(Boolean);
    const all = newest.map((tag) => ({ tag, notes: notes(tag) }));
    this.setMeta('github.found', JSON.stringify(all.map((x) => (x.notes.length ? x : before.find((b) => b.tag === x.tag) || x))));
  }

  setOnGitHub(u, where) {
    if (where !== u.github) this.sql.exec('UPDATE versions SET github = ? WHERE version = ?', where, u.version);
  }

  setReleased(u, ok) {
    if (ok !== this.isReleased(u)) this.setMeta('released.' + u.version, ok ? '1' : '0');
  }

  // Looks at the releases page again the next time somebody asks.
  async forgetReleases() {
    await this.looking;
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

  // place: 'website' for its download buttons, or 'site' when this server has
  // the file itself. 'console' for an update that a console installed, 'own'
  // for another file of the website. False when it does not count: too many from one address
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
    for (const [tag, { files }] of found)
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
    const [toGitHub, console] = [this.sum('website'), this.sum('console')];
    const website = toGitHub + this.sum('site');
    const files = this.all("SELECT file, n FROM downloads WHERE place = 'github'");
    const total = this.meta('github.total');
    if (!files.length && !total) return { github: null, website, console };
    const all = Math.max(files.reduce((sum, { file, n }) => sum + Math.max(0, n - (TESTS[file] || 0)), 0), total - TESTED);
    const [tested, before] = (this.meta('github') || '').split(':').map(Number);
    return { github: Math.max(0, all - toGitHub - this.sum('server'), tested === TESTED && before ? before : 0), website, console };
  }

  // For the home page and the picture of the counter. When GitHub is slow,
  // people see what it said the last time.
  async front() {
    await within(this.look(Date.now()), WAIT_KNOWN);
    const [u, beta] = [this.onSite(), this.onSite('beta')];
    const show = (x, version) => ({ version, tag: x.tag, date: x.date, notes: x.notes, files: x.files.map(({ edition, name, size }) => ({ edition, name, size })) });
    return {
      release: u && show(u, withoutBuild(u.version)),
      beta: beta?.who === 'beta' ? show(beta, beta.version) : null, // only when it is newer than Main
      downloads: this.downloads(), news: siteNews(this), files: this.on('files') ? siteFiles(this) : [],
    };
  }

  // What a tester's own page shows, or null when there is no such page.
  async testPage(code) {
    if (!this.forTester(code)) return null;
    await this.freshen(Date.now(), this.forTester(code).release);
    const u = this.forTester(code).release;
    return { release: u && { version: u.version, date: u.date, notes: u.notes, who: u.who, files: u.files.map(({ edition, size }) => ({ edition, size })) } };
  }

  // A download button of the website: counts it, and says where the file is.
  // person: whether it is somebody's download. goes: whether GitHub counts it.
  button(name, ip, person, goes, branch = 'main') {
    const files = this.onSite(branch)?.files || [];
    const f = files.find((x) => x.edition === BUTTONS[name]) ||
      // until 1.3.2 the file for flashcarts was the one for a DSpico too
      (BUTTONS[name] === 'dspico' && files.find((x) => x.edition === 'flashcart')) || null;
    const file = f ? f.name : 'latest/' + name;
    const here = f && !f.url; // a pushed version that is not on GitHub
    if (goes && !(person && this.countDownload(here ? 'site' : 'website', file, addressKey(ip), Date.now())) && !here) this.notGitHubs(file);
    return f ? f.url || '/update/' + file : null;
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
    this.sql.exec('DELETE FROM acts WHERE at < ?', old);
    forgetStrangers(this, now);
    this.sql.exec('DELETE FROM counts WHERE day < ?', day(now - 2 * 365 * DAY));
    const over = this.one('SELECT count(*) AS n FROM used').n - LIMITS.usedForgets;
    if (over > 0) this.sql.exec('DELETE FROM used WHERE e IN (SELECT e FROM used ORDER BY at LIMIT ?)', over);
    this.clearOut();
  }
}
