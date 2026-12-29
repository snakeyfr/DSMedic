// DS Medic server - versions that were pushed on the admin page, and the three
// branches that they go to.
//
//   Main     finished versions, for everyone
//   Beta     what comes next, for everyone who chooses it in the app
//   Tester   only for the consoles on the testers' list
//
// content/update.txt lists the versions of this repository, which consoles get
// once they are on the project's releases page. Whoever runs the server can
// also push one without a change here: with its files, or with a new release
// on GitHub. It starts as a draft. Then it goes to one branch after the other,
// and it can be taken back.
//
// A version is { version, date, who, tag, notes, files: [{ edition, name, size,
// sha1, url }] }, as in lists.js. who gets it is a key of WHO. tag is its
// release on GitHub. tag and url are null when only this server has it.
// SPDX-License-Identifier: MIT
import { digest, hex } from '../shared/bytes.js';
import { refuse } from '../shared/check.js';
import { day } from '../shared/limits.js';
import { getRelease, releaseFile, updates } from './lists.js';
import { EDITIONS, buildNames, missingFrom, readRom, unzip } from './rom.js';
import { NOTE, NOTES, compareVersions, isBeta, noteLines, tagOf } from '../shared/text.js';

export const WHO = { nobody: 'Nobody', testers: 'Tester', beta: 'Beta', everyone: 'Main' };

// What each branch is offered: the newest of these. So a console that follows
// Beta gets the finished version too, when that is the newer one.
export const BRANCHES = { main: ['everyone'], beta: ['everyone', 'beta'], tester: ['everyone', 'beta', 'testers'] };

// Where a pushed version is on GitHub, for the column github.
export const NOWHERE = 0;
export const RELEASE = 1; // v1.5.0
export const PRERELEASE = 2; // v1.5.0-beta.2

function fromRow(r) {
  const tag = r.github === NOWHERE ? null : tagOf(r.version, r.github === PRERELEASE);
  const files = JSON.parse(r.files).map((f) => {
    const { file } = EDITIONS[f.edition];
    return { ...f, name: `${r.version}/${file}`, url: tag && releaseFile(tag, file) };
  });
  return { ...r, tag, notes: JSON.parse(r.notes), files, pushed: true };
}

export const pushedVersions = (store) => store.db.all('SELECT * FROM versions').map(fromRow);
export const pushedVersion = (store, version) => store.db.all('SELECT * FROM versions WHERE version = ?', version).map(fromRow)[0] || null;

// The block that a console reads (src/core/online/update.h). The files of a version
// for testers have an address that nobody can guess.
const BRANCH = { testers: ['branch  = tester', 'test    = yes'], beta: ['branch  = beta'], everyone: [] }; // the first 1.4.0 knows only test
export function updateText(u) {
  const test = u.who === 'testers';
  const out = ['[update]', `version = ${u.version}`, `date    = ${u.date}`, ...BRANCH[u.who], ...u.notes.map((x) => `notes   = ${x}`)];
  for (const f of u.files)
    out.push('[file]', `edition = ${f.edition}`, `file    = ${test ? f.name.replace('/', `/${u.secret}/`) : f.name}`, `size    = ${f.size}`, `sha1    = ${f.sha1}`);
  return out.join('\n') + '\n';
}

// ---- adding one --------------------------------------------------------------------------------

// Takes one version's files, [{ name, bytes }], also inside a .zip, and keeps
// them. Which version and builds they are, they say themselves. Returns the
// version's number.
export async function addFiles(store, given, now, { github = NOWHERE, notes = [] } = {}) {
  const files = [];
  for (const f of given) files.push(...(/\.zip$/i.test(f.name) ? await unzip(f.name, f.bytes) : [f]));
  if (!files.length) refuse(`Choose the DS Medic files first: ${Object.values(EDITIONS).map((x) => x.file).join(', ')}, or the .zip that holds them.`);
  const read = new Map(); // by build
  for (const { name, bytes } of files) {
    const [sha1, sha256] = (await Promise.all(['SHA-1', 'SHA-256'].map((x) => digest(x, bytes)))).map(hex);
    const f = { ...readRom(name, bytes, store.publicKey(), store.signKey()), size: bytes.length, sha1, sha256, bytes };
    const other = [...read.values()].find((x) => x.version !== f.version);
    if (other) refuse(`These files are of two versions, ${other.version} and ${f.version}. Push one after the other.`);
    if (read.has(f.edition) && read.get(f.edition).sha1 !== f.sha1) refuse(`There are two different files for ${EDITIONS[f.edition].name}.`);
    read.set(f.edition, f);
  }
  const { version } = [...read.values()][0];
  const old = pushedVersion(store, version);
  const own = updates.find((u) => u.version === version);
  // consoles that have it would never take another one with the same number
  if (own && store.releases.isReleased(own)) refuse(`DS Medic ${version} is out already. A new one needs a higher number: raise DM_BUILD.`);
  if (old?.given && old.files.some((f) => read.has(f.edition) && read.get(f.edition).sha1 !== f.sha1))
    refuse(`Consoles already got another DS Medic ${version}, and would never take this one. A new one needs a higher number: raise DM_BUILD.`);
  for (const f of read.values()) store.files.keep(f, f.bytes);
  const all = Object.keys(EDITIONS).map((k) => read.get(k) || old?.files.find((f) => f.edition === k)).filter(Boolean);
  store.db.run(
    `INSERT INTO versions (version, at, date, notes, who, given, secret, github, files) VALUES (?, ?, ?, ?, 'nobody', 0, ?, ?, ?)
     ON CONFLICT (version) DO UPDATE SET files = excluded.files, github = CASE excluded.github WHEN ${NOWHERE} THEN github ELSE excluded.github END`,
    version, now, day(now), JSON.stringify(own?.notes || notes), hex(crypto.getRandomValues(new Uint8Array(8))), github,
    JSON.stringify(all.map(({ edition, size, sha1, sha256 }) => ({ edition, size, sha1, sha256 }))));
  return version;
}

// The newest releases on the project's releases page that are not on any list
// here: [{ tag, notes }], one for Main and one for Beta at most. store.js finds
// them.
export function newOnGitHub(store) {
  const known = [...updates, ...pushedVersions(store)].map((u) => u.tag);
  return JSON.parse(store.db.meta('github.found') || '[]').filter((x) => !known.includes(x.tag));
}

export async function addFromGitHub(store, tag, now) {
  const found = newOnGitHub(store).find((x) => x.tag === tag);
  if (!found) refuse('There is no new version on GitHub.');
  const files = await Promise.all(Object.values(EDITIONS).map(async ({ file }) => {
    const bytes = await getRelease(tag, file, () => store.counter.notGitHubs(`${tag.slice(1)}/${file}`));
    return bytes ? { name: file, bytes } : refuse(`GitHub did not hand out ${file}. Try again in a few minutes.`);
  }));
  const beta = isBeta(tag);
  const version = await addFiles(store, files, now, { github: beta ? PRERELEASE : RELEASE, notes: found.notes });
  if (tagOf(version, beta) !== tag) refuse(`The files of the release ${tag} are DS Medic ${version}.`);
  return version;
}

// ---- changing one ------------------------------------------------------------------------------

export function setNotes(store, version, text) {
  if (!pushedVersion(store, version)) refuse(`There is no version ${version} here.`); // it may be deleted already
  const notes = noteLines(text);
  if (!notes.length) refuse('Write at least one line about what is new.');
  if (notes.length > NOTES) refuse(`That is ${notes.length} lines. DS Medic shows ${NOTES}.`);
  const long = notes.findIndex((x) => x.length > NOTE);
  if (long >= 0) refuse(`Line ${long + 1} has ${notes[long].length} characters. DS Medic shows ${NOTE}: "${notes[long].slice(0, 40)}..."`);
  store.db.run('UPDATE versions SET notes = ? WHERE version = ?', JSON.stringify(notes), version);
}

// to: a key of WHO. A version of this repository that is out can only be taken
// back, and given to its own branch again.
export function giveTo(store, version, to, now) {
  const u = pushedVersion(store, version);
  const own = updates.find((x) => x.version === version && store.releases.isReleased(x));
  if (!u && !own) refuse(`There is no version ${version} here.`);
  if (own) {
    if (to !== 'nobody' && to !== own.who) refuse(`${version} is on GitHub already, for ${WHO[own.who]}.`);
    store.db.setMeta('held.' + version, to === 'nobody' ? 1 : 0);
  }
  if (!u) return;
  if (to !== 'nobody') {
    if (!u.notes.length) refuse('Write what is new first: consoles show it before they update.');
    const missing = missingFrom(u.files);
    if (to !== 'testers' && missing.length) refuse(`Still missing: ${buildNames(missing)}. The website offers every build, so add it first.`);
    const newest = store.releases.newest();
    if (newest && newest.version !== version && compareVersions(newest.version, version) >= 0)
      refuse(`Main already has ${newest.version}, which is not older than ${version}. No console would take it.`);
  }
  store.db.run('UPDATE versions SET who = ?, given = max(given, ?), date = CASE WHEN who = ? OR ? = 0 THEN date ELSE ? END WHERE version = ?',
    to, to === 'nobody' ? 0 : 1, to, to === 'nobody' ? 0 : 1, day(now), version);
}

export function removeVersion(store, version) {
  const u = pushedVersion(store, version);
  if (!u) refuse(`There is no version ${version} here.`);
  if (u.who !== 'nobody') refuse('Take it back first: consoles are offered it.');
  store.db.run('DELETE FROM versions WHERE version = ?', version);
  store.files.clearOut();
}
