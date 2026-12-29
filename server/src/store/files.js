// DS Medic server - the files that consoles download: the tools, and the
// updates of DS Medic. The server gets each one from its project once, checks
// it, and keeps it for all consoles. Consoles are only told about files that
// are here, so what they are offered is there for them, also when GitHub is
// slow or down.
//
// A file is { name, size, sha1, url }, and url is null when only this server has it.
// SPDX-License-Identifier: MIT
import { concat, digest, hex } from '../shared/bytes.js';
import { getFile, tools, updateFile, updates } from './lists.js';
import { pushedVersions } from './pushed.js';

const PART = 1_000_000; // bytes of a file in one row, which can hold 2 MB at most

export class Files {
  constructor(store) {
    this.store = store;
    this.db = store.db;
    this.coming = new Map(); // on their way from GitHub
    this.stocked = false; // whether it was checked that all of them are here
  }

  has(f) {
    return this.db.one('SELECT sum(length(data)) AS n FROM kept WHERE sha1 = ?', f.sha1).n === f.size;
  }

  // The bytes, or null when the file is not here.
  kept(f) {
    if (!this.has(f)) return null;
    return concat(...this.db.all('SELECT data FROM kept WHERE sha1 = ? ORDER BY part', f.sha1).map((x) => new Uint8Array(x.data)));
  }

  keep(f, data) {
    this.db.run('DELETE FROM kept WHERE sha1 = ?', f.sha1);
    for (let i = 0; i * PART < data.length; i++)
      this.db.run('INSERT INTO kept VALUES (?, ?, ?)', f.sha1, i, data.slice(i * PART, (i + 1) * PART));
  }

  // Whether the bytes that are kept are still the right ones, for the admin
  // page's check of the server.
  async sound(f) {
    const data = this.kept(f);
    return data !== null && hex(await digest('SHA-1', data)) === f.sha1;
  }

  // Gets a file from its project: once, however many ask for it meanwhile. Its
  // bytes, or null when that did not work.
  fetch(f) {
    if (!f.url) return Promise.resolve(null);
    if (!this.coming.has(f.sha1)) {
      const coming = this.get(f);
      this.coming.set(f.sha1, coming);
      this.store.ctx.waitUntil(coming);
    }
    return this.coming.get(f.sha1);
  }

  async get(f) {
    const own = updateFile(f.name) === f; // GitHub's number of downloads is shown for DS Medic's own files only
    let data = null;
    try {
      data = await getFile(f, own ? () => this.store.counter.notGitHubs(f.name) : undefined);
      if (data) this.keep(f, data);
    } catch {
      data = null;
    }
    this.coming.delete(f.sha1);
    if (!data) this.db.wrong('file ' + f.name);
    return data;
  }

  // Gets what consoles may ask for and what is not here yet.
  async stock() {
    this.stocked = true;
    const newest = this.db.on('updates')
      ? ['everyone', 'beta'].map((who) => updates.find((u) => u.who === who && this.store.releases.isOut(u))) : [];
    const wanted = [...newest.flatMap((u) => u?.files || []), ...(this.db.on('tools') ? tools : [])];
    await Promise.all(wanted.filter((f) => !this.has(f)).map((f) => this.fetch(f)));
  }

  // Forgets files that are on no list any more.
  clearOut() {
    const own = this.db.all('SELECT sha1 FROM uploads');
    const versions = [...updates, ...pushedVersions(this.store)];
    const listed = new Set([...tools, ...own, ...versions.flatMap((u) => u.files)].map((f) => f.sha1));
    for (const { sha1 } of this.db.all('SELECT DISTINCT sha1 FROM kept'))
      if (!listed.has(sha1)) this.db.run('DELETE FROM kept WHERE sha1 = ?', sha1);
  }
}
