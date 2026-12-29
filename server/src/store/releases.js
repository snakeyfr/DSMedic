// DS Medic server - which versions are out, and which one each branch gets.
//
// The server looks at the project's releases page, at most every 10 minutes.
// A version is only offered once its files are there and here (files.js).
// SPDX-License-Identifier: MIT
import { DAY, MINUTE } from '../shared/limits.js';
import { compareVersions, isBeta, notesFrom, sortTags, tagOf } from '../shared/text.js';
import { BUTTONS, allIn, filesOnPage, newestTags, readReleases, readTotal, updates } from './lists.js';
import { BRANCHES, NOWHERE, PRERELEASE, RELEASE, pushedVersions } from './pushed.js';
import { mayUse, testerAt } from './testers.js';
import { WAIT_KNOWN, WAIT_NEW, within } from './wait.js';

// The names of the three files that every version has.
const isWhole = (names) => Object.keys(BUTTONS).every((name) => names.includes(name));

export class Releases {
  constructor(store) {
    this.store = store;
    this.db = store.db;
    this.files = store.files;
    this.looking = null; // while GitHub is being asked
  }

  // ---- what is given out ---------------------------------------------------------------------------------

  isReleased(u) {
    return this.db.meta('released.' + u.version) === '1';
  }

  // On the releases page, and not taken back on the admin page.
  isOut(u) {
    return this.isReleased(u) && this.db.meta('held.' + u.version) !== '1';
  }

  // Every version that is given out, the newest first. Its who says to whom (pushed.js).
  versions() {
    const own = updates.filter((u) => this.isOut(u));
    const pushed = pushedVersions(this.store).filter((p) => p.who !== 'nobody' && !own.some((u) => u.version === p.version));
    return [...own, ...pushed].sort((a, b) => compareVersions(b.version, a.version));
  }

  // The newest one of a branch: 'main', 'beta' or 'tester' (pushed.js).
  newest(branch = 'main') {
    return this.versions().find((u) => BRANCHES[branch].includes(u.who)) || null;
  }

  // The one that the website shows. While updates are turned off, this server
  // hands out none of the files that are not on GitHub.
  onSite(branch = 'main') {
    const there = (u) => this.db.on('updates') || u.files.every((f) => f.url);
    return this.versions().find((u) => BRANCHES[branch].includes(u.who) && there(u)) || null;
  }

  // The newest one that a console can have: its files are here.
  offered(branch = 'main') {
    return this.versions().find((u) => BRANCHES[branch].includes(u.who) && u.files.every((f) => this.files.has(f))) || null;
  }

  // The file of an update, by the name on the list that a console got.
  fileOf(name) {
    const [, version, secret, file] = /^([\d.]+)\/(?:([0-9a-f]{16})\/)?([\w.-]+)$/.exec(name) || [];
    const u = version && this.versions().find((x) => x.version === version);
    if (!u || (secret || u.who === 'testers' ? secret !== u.secret : false)) return null;
    return u.files.find((f) => f.name === `${version}/${file}`) || null;
  }

  // A tester's own page: the newest version for this tester, by the page's
  // code. Null when there is no such page.
  forTester(code) {
    const t = testerAt(this.store, code);
    if (!t) return null;
    const branch = mayUse(this.store, t, 'updates') ? 'tester' : 'main';
    return { release: this.db.on('updates') ? this.offered(branch) : null };
  }
  testFile(name) {
    const [code, file] = name.split('/');
    return this.forTester(code)?.release?.files.find((f) => f.name.endsWith('/' + file)) || null;
  }

  // ---- looking at the releases page ------------------------------------------------------------------------

  // Before a list for a console: new versions and files. There may be none, so
  // with something to answer already, the console waits for that only a moment.
  async freshen(now, there) {
    await within(this.look(now), there ? WAIT_KNOWN : WAIT_NEW);
  }

  // Which versions are out, and how often GitHub handed out each file. Then it
  // gets the files that are not here yet. (The lists of files change with a new
  // version of this server, so it also does that each time the server starts.)
  // GitHub can take long, so nobody has to wait for this: what it returns ends
  // with the look and never fails, and is null when there is nothing to do now.
  look(now) {
    const due = now >= Number(this.db.meta('releases.next'));
    if (!this.looking && (due || !this.files.stocked)) {
      this.looking = Promise.resolve(due && this.askGitHub(now))
        .then(() => this.files.stock())
        .catch(() => this.db.wrong('look'))
        .finally(() => {
          this.looking = null;
        });
      this.store.ctx.waitUntil(this.looking);
    }
    return this.looking;
  }

  // Looks again the next time somebody asks.
  async forget() {
    await this.looking;
    this.db.setMeta('releases.next', 0);
    this.db.setMeta('releases.all', 0);
  }

  async askGitHub(now) {
    this.db.setMeta('releases.next', now + 10 * MINUTE); // first, so that a mistake here cannot make it ask all the time
    const found = await readReleases();
    if (found) {
      this.readList(found);
      this.db.setMeta('github.answered', now);
      return;
    }
    const [total, pages] = await Promise.all([readTotal(), this.lookAtPages(now)]);
    if (total !== null) this.store.counter.keepGitHubs(new Map(), total);
    else this.db.wrong('github');
    if (pages) this.db.setMeta('github.answered', now);
  }

  readList(found) {
    for (const u of updates) this.setReleased(u, allIn(found.get(u.tag), u));
    const other = updates.filter((u) => found.has(u.tag) && !this.isReleased(u)).map((u) => u.tag);
    this.db.setMeta('github.other', JSON.stringify(other));
    for (const u of pushedVersions(this.store)) { // first where it was
      const at = [u.github || RELEASE, RELEASE, PRERELEASE].find((x) => allIn(found.get(tagOf(u.version, x === PRERELEASE)), u));
      this.setOnGitHub(u, at || NOWHERE);
    }
    const whole = [...found].filter(([, r]) => isWhole([...r.files.keys()])).map(([tag]) => tag);
    this.setNew(whole, (tag) => notesFrom(found.get(tag).text));
    this.store.counter.keepGitHubs(found);
  }

  // GitHub's list is not to be had, so this looks at the pages of the
  // versions: new ones each time, all of them once a day. They have the names
  // of the files only, so a pushed version is not found there, only missed.
  // Whether GitHub answered at all.
  async lookAtPages(now) {
    const all = now >= Number(this.db.meta('releases.all'));
    if (all) this.db.setMeta('releases.all', now + DAY);
    const there = (u, names) => u.files.every((f) => names.includes(f.name.split('/')[1]));
    const [answered] = await Promise.all([
      this.lookForNew(),
      ...updates.filter((u) => all || !this.isReleased(u)).map(async (u) => {
        const names = await filesOnPage(u.tag);
        if (names) this.setReleased(u, there(u, names)); // else: as it was
      }),
      ...pushedVersions(this.store).filter((u) => all && u.tag).map(async (u) => {
        const names = await filesOnPage(u.tag);
        if (names && !there(u, names)) this.setOnGitHub(u, NOWHERE);
      }),
    ]);
    return answered;
  }

  async lookForNew() {
    const tags = (await newestTags()).slice(0, 4);
    if (!tags.length) return false; // no answer
    const whole = await Promise.all(tags.map(async (tag) => {
      const names = updates.some((u) => u.tag === tag) ? null : await filesOnPage(tag);
      return names && isWhole(names) ? tag : null;
    }));
    this.setNew(whole.filter(Boolean), () => []);
    return true;
  }

  // The newest release there and the newest beta, for the admin page. notes(tag):
  // what is new in it. The pages do not say, so then the ones that are known stay.
  setNew(tags, notes) {
    const before = JSON.parse(this.db.meta('github.found') || '[]');
    const sorted = sortTags(tags);
    const newest = [sorted.find((x) => !isBeta(x)), isBeta(sorted[0] || '') && sorted[0]].filter(Boolean);
    const all = newest.map((tag) => ({ tag, notes: notes(tag) }));
    this.db.setMeta('github.found', JSON.stringify(all.map((x) => (x.notes.length ? x : before.find((b) => b.tag === x.tag) || x))));
  }

  setOnGitHub(u, where) {
    if (where !== u.github) this.db.run('UPDATE versions SET github = ? WHERE version = ?', where, u.version);
  }

  setReleased(u, ok) {
    if (ok !== this.isReleased(u)) this.db.setMeta('released.' + u.version, ok ? '1' : '0');
  }
}
