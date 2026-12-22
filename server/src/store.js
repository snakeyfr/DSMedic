// DS Medic server - the one place where anything is stored (a Durable Object
// with its own SQLite database). It holds the server's private key, opens
// the sealed requests, and keeps the reports, the feedback and the files that
// consoles download.
//
// What is never stored: IP addresses, the console's console ID, MAC address
// or Wi-Fi names, and anything else check.js does not know.
// SPDX-License-Identifier: MIT
import { DurableObject } from 'cloudflare:workers';
import { admin } from './admin.js';
import { concat, digest, fromUtf8, hex, unhex, utf8 } from './bytes.js';
import { Refused, checkFeedback, checkReport, problemsOf } from './check.js';
import { DAY, LIMITS, MINUTE, RateLimiter, addressKey, day } from './limits.js';
import { BUTTONS, filesOnPage, fixesList, getFile, readReleases, readTotal, toolFile, tools, toolsList, updateFile, updates } from './lists.js';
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
CREATE TABLE IF NOT EXISTS kept (sha1 TEXT NOT NULL, part INTEGER NOT NULL, data BLOB NOT NULL,
  PRIMARY KEY (sha1, part));
-- until 22 December 2026: this was higher than what GitHub had counted,
DELETE FROM downloads WHERE place = 'passed';
-- and this held whole files, of updates only
DROP TABLE IF EXISTS files;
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
    this.coming = new Map(); // files on their way from GitHub
    this.looking = null; // while GitHub is being asked
    this.stocked = false; // whether it was checked that all files are here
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
  // Something went wrong here. The admin page says how often: nothing else is
  // kept, because this server keeps no logs.
  wrong(what) {
    try {
      this.count('wrong ' + what, Date.now());
    } catch {
      // the storage itself
    }
  }

  // ---- called by the Worker ------------------------------------------------------------------------
  //
  // In the first minute after a new version of this server went online, the
  // Worker of one version can talk to the store of the other. So keep these
  // names and what they take, and only add to them.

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
      if (!(e instanceof Refused)) this.wrong('box');
      status = e instanceof Refused ? e.status : 503;
      body = { ok: false, error: e instanceof Refused ? e.message : 'The server has a problem. Try again later.' };
    }
    return { sealed: sealAnswer(got.answer, status, utf8(typeof body === 'string' ? body : JSON.stringify(body))) };
  }

  // A tool or an update for a console: { bytes }, or { status, text }.
  async download(kind, name, ip) {
    const now = Date.now();
    const f = kind === 'tools' ? toolFile(name) : updateFile(name);
    if (!this.on(kind)) return { status: 503, text: 'Not offered right now.' };
    if (!f || (kind === 'updates' && !this.isReleased({ version: name.split('/')[0] }))) return { status: 404, text: 'No such file.' };
    if (!this.limiter.take('file', addressKey(ip), now)) return { status: 429, text: 'Too many downloads. Wait a few minutes.' };
    this.countLater('file.' + kind, now);
    const bytes = this.kept(f) || (await within(this.fetchFile(f), WAIT_NEW));
    return bytes ? { bytes } : { status: 502, text: "The project's download page did not answer. Try again later." };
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
        this.countLater('get.tools', now);
        return this.toolsList(now);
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
    const newest = this.on('updates') && updates.find((u) => this.isReleased(u));
    const files = [...(newest ? newest.files : []), ...(this.on('tools') ? tools : [])];
    await Promise.all(files.filter((f) => !this.has(f)).map((f) => this.fetchFile(f)));
  }

  // Forgets files that are on no list any more.
  clearOut() {
    const listed = new Set([...tools, ...updates.flatMap((u) => u.files)].map((f) => f.sha1));
    for (const { sha1 } of this.all('SELECT DISTINCT sha1 FROM kept'))
      if (!listed.has(sha1)) this.sql.exec('DELETE FROM kept WHERE sha1 = ?', sha1);
  }

  // ---- what consoles are offered ---------------------------------------------------------------------------

  isReleased(u) {
    return this.meta('released.' + u.version) === '1';
  }

  // The newest version that a console can have: it is out, and its files are
  // here.
  offered() {
    return updates.find((u) => this.isReleased(u) && u.files.every((f) => this.has(f))) || null;
  }

  // Before a list for a console: new versions and files. There may be none, so
  // with something to answer already, the console waits for that only a moment.
  async freshen(now, there) {
    await within(this.look(now), there ? WAIT_KNOWN : WAIT_NEW);
  }

  async updateList(now) {
    if (this.on('updates')) {
      await this.freshen(now, this.offered());
      const u = this.offered();
      if (u) return u.text;
      if (this.looking || updates.some((x) => this.isReleased(x))) throw new Refused(503, NOT_YET);
    }
    throw new Refused(404, 'The server has no update to offer.');
  }

  async toolsList(now) {
    if (!this.on('tools')) throw new Refused(404, 'The server offers no tools right now.');
    const some = () => tools.some((f) => this.has(f));
    await this.freshen(now, some());
    if (!some()) throw new Refused(503, NOT_YET);
    return toolsList((f) => this.has(f));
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
      for (const u of updates) {
        const there = found.get('v' + u.version);
        this.setReleased(u, u.files.every((f) => there?.get(f.name.split('/')[1])?.size === f.size));
      }
      this.keepGitHubsCount(found);
    } else {
      const [total] = await Promise.all([readTotal(), this.lookAtPages(now)]);
      if (total !== null) this.keepGitHubsCount(new Map(), total);
      else this.wrong('github');
    }
  }

  // GitHub's list is not to be had, so this looks at the pages of the
  // versions: new ones each time, all of them once a day.
  async lookAtPages(now) {
    const all = now >= Number(this.meta('releases.all'));
    if (all) this.setMeta('releases.all', now + DAY);
    await Promise.all(updates.filter((u) => all || !this.isReleased(u)).map(async (u) => {
      const names = await filesOnPage(u.version);
      if (names) this.setReleased(u, u.files.every((f) => names.includes(f.name.split('/')[1]))); // else: as it was
    }));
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
    await within(this.look(Date.now()), WAIT_KNOWN);
    const u = updates.find((x) => this.isReleased(x));
    return { version: u?.version || null, downloads: this.downloads() };
  }

  // A download button of the website: counts it, and says where the file is.
  // person: whether it is somebody's download. goes: whether GitHub counts it.
  button(name, ip, person, goes) {
    const u = updates.find((x) => this.isReleased(x));
    const f = u?.files.find((x) => x.edition === BUTTONS[name]);
    const file = f ? f.name : 'latest/' + name;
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
    this.clearOut();
  }
}
