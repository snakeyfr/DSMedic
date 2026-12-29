// DS Medic server - the download counter: how often each file was downloaded,
// and never by whom.
//
// The table downloads has a row for each place and file. The places:
//   website   a button of the website, which leads to GitHub
//   site      the same button, for a version that only this server has
//   console   an update that a console installed
//   github    what GitHub says that it handed out
//   server    what this server fetched there, or a visitor it sent there without counting
//   own       another file of the website
//   test      a file of a tester's own page
// SPDX-License-Identifier: MIT
import { LIMITS } from '../shared/limits.js';
import { TESTED, TESTS } from './tests.js';

export class Counter {
  constructor(store) {
    this.db = store.db;
    this.limiter = store.limiter;
  }

  sum(place) {
    return this.db.one('SELECT ifnull(sum(n), 0) AS n FROM downloads WHERE place = ?', place).n;
  }
  // How often one version was downloaded there.
  ofVersion(version, place = 'console') {
    return this.db.one('SELECT ifnull(sum(n), 0) AS n FROM downloads WHERE place = ? AND file LIKE ?', place, version + '/%').n;
  }

  oneMore(place, file) {
    this.db.run('INSERT INTO downloads VALUES (?, ?, 1) ON CONFLICT (place, file) DO UPDATE SET n = n + 1', place, file);
  }

  // False when it does not count: too many from one address or in one day.
  count(place, file, address, now) {
    if (this.db.counted('downloads', now) >= LIMITS.downloadsDay || !this.limiter.take('count', address, now)) return false;
    this.db.count('downloads', now);
    this.db.count('downloads.' + place, now); // for the chart on the admin page
    this.oneMore(place, file);
    return true;
  }

  // GitHub counts this one, but nobody got it there: a file that this server
  // fetched to keep it, or a visitor that it sent there without counting.
  notGitHubs(file) {
    const now = Date.now();
    if (this.db.counted('downloads.server', now) >= LIMITS.downloadsDay) return;
    this.db.count('downloads.server', now);
    this.oneMore('server', file);
  }

  // What GitHub counted: each file, or the sum of all. None ever goes down,
  // also not when an old release is deleted.
  keepGitHubs(found, total = 0) {
    for (const [tag, { files }] of found)
      for (const [name, { count }] of files)
        this.db.run(`INSERT INTO downloads VALUES ('github', ?, ?) ON CONFLICT (place, file)
          DO UPDATE SET n = excluded.n WHERE excluded.n > n`, `${tag.replace(/^v/, '')}/${name}`, count);
    if (total > Number(this.db.meta('github.total'))) this.db.setMeta('github.total', total);
    const { github } = this.numbers();
    if (github !== null) this.db.setMeta('github', `${TESTED}:${github}`);
  }

  // The three numbers that everybody sees.
  //
  // The website's buttons lead to GitHub, so its counts include them, and what
  // this server fetched there. What is left was downloaded on GitHub itself.
  // GitHub counts about ten minutes late, so this can be too low for a while:
  // then what it was before stands, unless the list of tests has changed since.
  // github is null as long as GitHub has not told its counts.
  numbers() {
    const [toGitHub, console] = [this.sum('website'), this.sum('console')];
    const website = toGitHub + this.sum('site');
    const files = this.db.all("SELECT file, n FROM downloads WHERE place = 'github'");
    const total = this.db.meta('github.total');
    if (!files.length && !total) return { github: null, website, console };
    const all = Math.max(files.reduce((sum, { file, n }) => sum + Math.max(0, n - (TESTS[file] || 0)), 0), total - TESTED);
    const [tested, before] = (this.db.meta('github') || '').split(':').map(Number);
    return { github: Math.max(0, all - toGitHub - this.sum('server'), tested === TESTED && before ? before : 0), website, console };
  }
}
