// DS Medic server - the store: the one place where anything is kept (a Durable
// Object with its own SQLite database). It has the server's private key, opens
// the sealed requests and keeps what comes in them.
//
// This file is what the Worker (index.js) can ask for. The work is done in the
// files next to it:
//
//   database.js   the tables                 messages.js   what consoles send and ask
//   inbox.js      reports and feedback       releases.js   which version each branch gets
//   files.js      the files for consoles     counter.js    the download counter
//   testers.js    who gets new features      extras.js     news, tips and files of the admin page
//   letters.js    messages in the app        outdated.js   what older versions are told about the newest one
//   applicants.js people who would like to be testers
// SPDX-License-Identifier: MIT
import { DurableObject } from 'cloudflare:workers';
import { admin } from '../admin/admin.js';
import { fromUtf8, hex, unhex, utf8 } from '../shared/bytes.js';
import { Refused, checkSiteFeedback, checkSiteForm } from '../shared/check.js';
import { DAY, HOUR, LIMITS, RateLimiter, addressKey, day } from '../shared/limits.js';
import { keysFromSeed, openBox, sealAnswer } from '../shared/seal.js';
import { signerFromSeed } from '../shared/sign.js';
import { nameOf, withoutBuild } from '../shared/text.js';
import { applyFromSite } from './applicants.js';
import { forgetStrangers } from './cards.js';
import { Counter } from './counter.js';
import { Database } from './database.js';
import { ownFile, ownTool, siteFiles, siteNews } from './extras.js';
import { Files } from './files.js';
import { deleteReports, keepFeedback } from './inbox.js';
import { BUTTONS, toolFile } from './lists.js';
import { handle } from './messages.js';
import { Releases } from './releases.js';
import { newLink } from './testers.js';
import { WAIT_KNOWN, WAIT_NEW, within } from './wait.js';

export class Store extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.db = new Database(ctx.storage);
    this.limiter = new RateLimiter();
    this.counter = new Counter(this);
    this.files = new Files(this);
    this.releases = new Releases(this);
    this.said = new Map(); // what the admin page says after an action, for the next page
    ctx.blockConcurrencyWhile(() => this.start());
  }

  async start() {
    this.db.build();
    // testers from before they had a page of their own
    for (const { who } of this.db.all('SELECT who FROM testers WHERE who NOT IN (SELECT who FROM links)')) newLink(this, who);
    const { seed, from } = this.seed();
    this.seedFrom = from;
    this.keys = await keysFromSeed(seed);
    this.signer = await signerFromSeed(seed);
    if ((await this.ctx.storage.getAlarm()) === null) await this.ctx.storage.setAlarm(this.nextCleanup(Date.now()));
  }

  // The 32 secret bytes behind the server's key pairs: from the Cloudflare
  // secret SERVER_SEED (a backup put back), else made here once and kept.
  seed() {
    const given = String(this.env.SERVER_SEED || '').trim();
    if (/^[0-9a-f]{64}$/i.test(given)) return { seed: unhex(given), from: 'secret' };
    let kept = this.db.meta('seed');
    if (!kept) {
      kept = hex(crypto.getRandomValues(new Uint8Array(32)));
      this.db.setMeta('seed', kept);
    }
    return { seed: unhex(kept), from: given ? 'bad-secret' : 'storage' };
  }

  // ---- called by the Worker --------------------------------------------------------------------------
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
  // version: of the DS Medic that asks, or null.
  async box(bytes, ip, version = null) {
    const now = Date.now();
    const address = addressKey(ip);
    if (!this.limiter.take('box', address, now)) return { status: 429, text: 'Too many requests. Wait a few minutes.' };
    if (bytes.length > LIMITS.box) return { status: 413, text: 'Too large.' };
    const got = await openBox(this.keys, bytes);
    if (!got) return { status: 421, text: 'This was not sealed for this server.' };
    let status = 200;
    let body;
    try {
      body = await handle(this, got.op, fromUtf8(got.body), { e: got.e, address, now, version });
    } catch (e) {
      if (!(e instanceof Refused)) this.db.wrong('box');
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
    const address = addressKey(ip);
    const f = this.findFile(kind, name);
    if (!this.db.on(kind === 'test' ? 'updates' : kind)) return { status: 503, text: 'Not offered right now.' };
    if (!f || (kind === 'files' && !f.site)) return { status: 404, text: 'No such file.' };
    if (head) return { size: f.size };
    if (!this.limiter.take('file', address, now)) return { status: 429, text: 'Too many downloads. Wait a few minutes.' };
    if (kind === 'files') this.counter.count('own', name, address, now);
    else if (kind === 'test') this.counter.count('test', f.name, address, now); // not in the public counter
    else this.db.countLater('file.' + kind, now);
    const bytes = this.files.kept(f) || (await within(this.files.fetch(f), WAIT_NEW));
    return bytes ? { bytes, size: f.size } : { status: 502, text: "The project's download page did not answer. Try again later." };
  }
  findFile(kind, name) {
    if (kind === 'files') return ownFile(this, name);
    if (kind === 'tools') return toolFile(name) || ownTool(this, name);
    return kind === 'test' ? this.releases.testFile(name) : this.releases.fileOf(name);
  }

  // The website's feedback form (site/feedback.js): whether it is on, and a
  // message from it, { id }, or { status, text } that says why it was not taken.
  takesFeedback() {
    return this.db.on('site_feedback');
  }
  siteFeedback(form, ip) {
    const now = Date.now();
    try {
      if (!this.takesFeedback()) throw new Refused(503, 'The form is turned off right now.');
      const f = checkSiteFeedback(form);
      if (!this.limiter.take('feedback', addressKey(ip), now)) throw new Refused(429, 'Too many messages at once. Please try again in an hour.');
      return { id: keepFeedback(this, f, 'website ' + form.once, 'feedback.website', LIMITS.siteFeedbackDay, now) };
    } catch (e) {
      if (!(e instanceof Refused)) throw e;
      return { status: e.status, text: e.message };
    }
  }

  // The same for the form that asks to be a tester (site/apply.js): {} when it was taken.
  takesApplications() {
    return this.db.on('applicants');
  }
  application(form, ip) {
    const now = Date.now();
    try {
      checkSiteForm(form);
      if (!this.limiter.take('apply', addressKey(ip), now)) throw new Refused(429, 'Too many requests at once. Please try again in an hour.');
      applyFromSite(this, form, now);
      return {};
    } catch (e) {
      if (!(e instanceof Refused)) throw e;
      return { status: e.status, text: e.message };
    }
  }

  // For the home page and the picture of the counter. When GitHub is slow,
  // people see what it said the last time.
  async front() {
    await within(this.releases.look(Date.now()), WAIT_KNOWN);
    const [u, beta] = [this.releases.onSite(), this.releases.onSite('beta')];
    const show = (x, version) => ({
      version, name: nameOf(x.version, x.who === 'beta'), tag: x.tag, date: x.date, notes: x.notes,
      files: x.files.map(({ edition, name, size }) => ({ edition, name, size })),
    });
    return {
      release: u && show(u, withoutBuild(u.version)),
      beta: beta?.who === 'beta' ? show(beta, beta.version) : null, // only when it is newer than Main
      downloads: this.counter.numbers(), news: siteNews(this), files: this.db.on('files') ? siteFiles(this) : [],
    };
  }

  // What a tester's own page shows, or null when there is no such page.
  async testPage(code) {
    const { releases } = this;
    if (!releases.forTester(code)) return null;
    await releases.freshen(Date.now(), releases.forTester(code).release);
    const u = releases.forTester(code).release;
    return { release: u && { version: u.version, date: u.date, notes: u.notes, who: u.who, files: u.files.map(({ edition, size }) => ({ edition, size })) } };
  }

  // A download button of the website: counts it, and says where the file is.
  // person: whether it is somebody's download. goes: whether GitHub counts it.
  button(name, ip, person, goes, branch = 'main') {
    const files = this.releases.onSite(branch)?.files || [];
    const f = files.find((x) => x.edition === BUTTONS[name]) ||
      // until 1.3.2 the file for flashcarts was the one for a DSpico too
      (BUTTONS[name] === 'dspico' && files.find((x) => x.edition === 'flashcart')) || null;
    const file = f ? f.name : 'latest/' + name;
    const here = f && !f.url; // a pushed version that is not on GitHub
    const counted = goes && person && this.counter.count(here ? 'site' : 'website', file, addressKey(ip), Date.now());
    if (goes && !counted && !here) this.counter.notGitHubs(file);
    return f ? f.url || '/update/' + file : null;
  }

  // What the server does right now, for the page /status.
  status() {
    const [main, beta] = [this.releases.offered(), this.releases.offered('beta')];
    const on = (k) => this.db.on(k);
    return {
      updates: on('updates'), tools: on('tools'), reports: on('reports') && this.db.size < LIMITS.storage, feedback: on('feedback'), site_feedback: on('site_feedback'),
      applicants: on('applicants'),
      main: main && nameOf(main.version), beta: beta?.who === 'beta' ? nameOf(beta.version, true) : null,
      github: Number(this.db.meta('github.answered')) || null,
    };
  }

  // The admin pages.
  fetch(request) {
    return admin(this, request);
  }

  // ---- once a day --------------------------------------------------------------------------------------

  nextCleanup(now) {
    const at = Math.floor(now / DAY) * DAY + 4 * HOUR; // 04:00 UTC
    return at > now ? at : at + DAY;
  }

  async alarm() {
    const now = Date.now();
    await this.ctx.storage.setAlarm(this.nextCleanup(now));
    this.cleanUp(now);
  }

  // Deletes what has been here long enough.
  cleanUp(now) {
    const { db } = this;
    const old = now - LIMITS.keepDays * DAY;
    db.writeTally(now);
    deleteReports(this, 'at < ?', old);
    db.run('DELETE FROM feedback WHERE at < ?', old);
    db.run('DELETE FROM letters WHERE at < ?', old);
    db.run('DELETE FROM applicants WHERE at < ?', old);
    db.run('DELETE FROM acts WHERE at < ?', old);
    forgetStrangers(this, now);
    db.run('DELETE FROM counts WHERE day < ?', day(now - 2 * 365 * DAY));
    const over = db.one('SELECT count(*) AS n FROM used').n - LIMITS.usedForgets;
    if (over > 0) db.run('DELETE FROM used WHERE e IN (SELECT e FROM used ORDER BY at LIMIT ?)', over);
    this.files.clearOut();
  }

  // ---- for the tests -------------------------------------------------------------------------------------

  all(query, ...args) {
    return this.db.all(query, ...args);
  }
  count(what, now, n) {
    this.db.count(what, now, n);
  }
  setMeta(k, v) {
    this.db.setMeta(k, v);
  }
  downloads() {
    return this.counter.numbers();
  }
  forgetReleases() {
    return this.releases.forget();
  }
}
