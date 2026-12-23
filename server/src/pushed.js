// DS Medic server - versions that were pushed on the admin page.
//
// content/update.txt lists the versions of this repository, which consoles get
// once they are on the project's releases page. Whoever runs the server can
// also push one without a change here: with its files, or with the newest
// release on GitHub. It starts as a draft. Then testers can get it first, and
// everyone later, and it can be taken back.
//
// A version is { version, date, notes, files: [{ edition, name, size, sha1,
// url }] }, as in lists.js. url is null for a file that only this server has.
// SPDX-License-Identifier: MIT
import { digest, hex } from './bytes.js';
import { Refused } from './check.js';
import { day } from './limits.js';
import { getRelease, releaseFile, updates } from './lists.js';
import { EDITIONS, buildNames, missingFrom, readRom, unzip } from './rom.js';
import { NOTE, NOTES, compareVersions, noteLines } from './text.js';

export const WHO = { nobody: 'Nobody', testers: 'Testers', everyone: 'Everyone' };

const refuse = (why) => {
  throw new Refused(400, why);
};

function fromRow(r) {
  const files = JSON.parse(r.files).map((f) => {
    const name = `${r.version}/${EDITIONS[f.edition].file}`;
    return { ...f, name, url: r.github ? releaseFile(name) : null };
  });
  return { ...r, notes: JSON.parse(r.notes), files, pushed: true };
}

export const pushedVersions = (store) => store.all('SELECT * FROM versions').map(fromRow);
export const pushedVersion = (store, version) => store.all('SELECT * FROM versions WHERE version = ?', version).map(fromRow)[0] || null;

// The block that a console reads (src/core/online/update.h). The files of a version
// for testers have an address that nobody can guess.
export function updateText(u) {
  const test = u.who === 'testers';
  const out = ['[update]', `version = ${u.version}`, `date    = ${u.date}`, ...(test ? ['test    = yes'] : []), ...u.notes.map((x) => `notes   = ${x}`)];
  for (const f of u.files)
    out.push('[file]', `edition = ${f.edition}`, `file    = ${test ? f.name.replace('/', `/${u.secret}/`) : f.name}`, `size    = ${f.size}`, `sha1    = ${f.sha1}`);
  return out.join('\n') + '\n';
}

// ---- adding one --------------------------------------------------------------------------------

// Takes one version's files, [{ name, bytes }], also inside a .zip, and keeps
// them. Which version and builds they are, they say themselves. Returns the
// version's number.
export async function addFiles(store, given, now, { github = false, notes = [] } = {}) {
  const files = [];
  for (const f of given) files.push(...(/\.zip$/i.test(f.name) ? await unzip(f.name, f.bytes) : [f]));
  if (!files.length) refuse(`Choose the DS Medic files first: ${Object.values(EDITIONS).map((x) => x.file).join(', ')}, or the .zip that holds them.`);
  const read = new Map(); // by build
  for (const { name, bytes } of files) {
    const f = { ...readRom(name, bytes, store.publicKey()), size: bytes.length, sha1: hex(await digest('SHA-1', bytes)), bytes };
    const other = [...read.values()].find((x) => x.version !== f.version);
    if (other) refuse(`These files are of two versions, ${other.version} and ${f.version}. Push one after the other.`);
    if (read.has(f.edition) && read.get(f.edition).sha1 !== f.sha1) refuse(`There are two different files for ${EDITIONS[f.edition].name}.`);
    read.set(f.edition, f);
  }
  const { version } = [...read.values()][0];
  const old = pushedVersion(store, version);
  const own = updates.find((u) => u.version === version);
  // consoles that have it would never take another one with the same number
  if (own && store.isReleased(own)) refuse(`DS Medic ${version} is out already. A new one needs a higher number.`);
  if (old?.given && old.files.some((f) => read.has(f.edition) && read.get(f.edition).sha1 !== f.sha1))
    refuse(`Consoles already got another DS Medic ${version}, and would never take this one. A new one needs a higher number.`);
  for (const f of read.values()) store.keep(f, f.bytes);
  const all = Object.keys(EDITIONS).map((k) => read.get(k) || old?.files.find((f) => f.edition === k)).filter(Boolean);
  store.sql.exec(
    `INSERT INTO versions (version, at, date, notes, who, given, secret, github, files) VALUES (?, ?, ?, ?, 'nobody', 0, ?, ?, ?)
     ON CONFLICT (version) DO UPDATE SET files = excluded.files, github = max(github, excluded.github)`,
    version, now, day(now), JSON.stringify(own?.notes || notes), hex(crypto.getRandomValues(new Uint8Array(8))), github ? 1 : 0,
    JSON.stringify(all.map(({ edition, size, sha1 }) => ({ edition, size, sha1 }))));
  return version;
}

// The newest version on the project's releases page that is not on any list
// here: { version, notes, test }, or null. store.js finds it.
export function newOnGitHub(store) {
  const found = JSON.parse(store.meta('github.new') || 'null');
  return found && !pushedVersion(store, found.version) && !updates.some((u) => u.version === found.version) ? found : null;
}

export async function addFromGitHub(store, now) {
  const found = newOnGitHub(store);
  if (!found) refuse('There is no new version on GitHub.');
  const files = await Promise.all(Object.values(EDITIONS).map(async ({ file }) => {
    const name = `${found.version}/${file}`;
    const bytes = await getRelease(name, () => store.notGitHubs(name));
    return bytes ? { name: file, bytes } : refuse(`GitHub did not hand out ${file}. Try again in a few minutes.`);
  }));
  const version = await addFiles(store, files, now, { github: true, notes: found.notes });
  if (version !== found.version) refuse(`The files of release v${found.version} are DS Medic ${version}.`);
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
  store.sql.exec('UPDATE versions SET notes = ? WHERE version = ?', JSON.stringify(notes), version);
}

// to: 'nobody', 'testers' or 'everyone'. A version of this repository that is
// out can only be taken back, and given to everyone again.
export function giveTo(store, version, to, now) {
  const u = pushedVersion(store, version);
  const own = updates.find((x) => x.version === version && store.isReleased(x));
  if (!u && !own) refuse(`There is no version ${version} here.`);
  if (own) {
    if (to === 'testers') refuse(`${version} is on GitHub, where everyone can get it.`);
    store.setMeta('held.' + version, to === 'nobody' ? 1 : 0);
  }
  if (!u) return;
  if (to !== 'nobody') {
    if (!u.notes.length) refuse('Write what is new first: consoles show it before they update.');
    const missing = missingFrom(u.files);
    if (to === 'everyone' && missing.length) refuse(`Still missing: ${buildNames(missing)}. The website offers every build, so add it first.`);
    const newest = store.newest();
    if (newest && newest.version !== version && compareVersions(newest.version, version) >= 0)
      refuse(`Everyone already gets ${newest.version}, which is not older than ${version}. No console would take it.`);
  }
  store.sql.exec('UPDATE versions SET who = ?, given = max(given, ?), date = CASE WHEN who = ? OR ? = 0 THEN date ELSE ? END WHERE version = ?',
    to, to === 'nobody' ? 0 : 1, to, to === 'nobody' ? 0 : 1, day(now), version);
}

export function removeVersion(store, version) {
  const u = pushedVersion(store, version);
  if (!u) refuse(`There is no version ${version} here.`);
  if (u.who !== 'nobody') refuse('Take it back first: consoles are offered it.');
  store.sql.exec('DELETE FROM versions WHERE version = ?', version);
  store.clearOut();
}
