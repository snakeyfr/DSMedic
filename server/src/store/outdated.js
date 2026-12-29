// DS Medic server - copies of DS Medic that are not the newest version. The server tells them, because
// they do not ask by themselves. From 2.0 on DS Medic does that, with Yes, No and Don't ask again.
//
// A console names its version with each request ("DSMedic/1.4.1.1 (Nintendo DS)"). A copy that is out
// there cannot be changed any more, so each one is told in a way that it can show:
//
//   1.3.0, 1.3.1   get no update, but a sentence: most of their updates fail (1.3.2 mended that)
//   up to 1.3.2    a line on top of Install Tools, and words behind the ID of a report
//   from 1.4.0     a message, once a day, with what is unlocked for them (letters.js)
//   all of them    words behind the ID of feedback
//
// Nothing about the console is kept for this.
// SPDX-License-Identifier: MIT
import { Refused } from '../shared/check.js';
import { DAY } from '../shared/limits.js';
import { compareVersions, nameOf, withoutBuild } from '../shared/text.js';

const UPDATES_WORK = '1.3.2'; // from this version on
const HAS_MESSAGES = '1.4.0';
const ASKS_ITSELF = '2.0.0';

export const NO_UPDATES = 'Please get 1.3.2+ for updates to function as intended.';
const PAGE = 'https://github.com/snakeyfr/DSMedic/releases';

const isBefore = (version, other) => compareVersions(version, other) < 0;

// The version in the User-Agent of a request, or null when it is no DS Medic.
export const versionIn = (agent) => /^DSMedic\/(\d{1,4}(?:\.\d{1,4}){1,3})(?![\d.])/.exec(agent || '')?.[1] || null;

// Whether this version cannot update itself.
export const cannotUpdate = (version) => Boolean(version) && isBefore(version, UPDATES_WORK);
export function refuseUpdates(version) {
  if (cannotUpdate(version)) throw new Refused(403, NO_UPDATES);
}

// What this copy should be told: { from, to }, both versions as people write them. Null when it has the
// newest version of its branch, or asks by itself.
export function newerThan(store, version, branch = 'main') {
  if (!version || !isBefore(version, ASKS_ITSELF) || !store.db.on('updates')) return null;
  const newest = store.releases.offered(branch);
  if (!newest || !isBefore(version, newest.version)) return null;
  return { from: withoutBuild(version), to: nameOf(newest.version, newest.who === 'beta') };
}

// The message for a version that has messages. Its number is the start of the day, and DS Medic shows no
// number twice, so it comes once a day at most.
export function updateMessage(store, version, branch, now) {
  const x = newerThan(store, version, branch);
  return x && {
    id: Math.floor((now - (now % DAY)) / 1000),
    title: 'Update available',
    text: `DS Medic ${x.to} is out. You have ${x.from}.\nGet it under More > Updates.`,
  };
}

// The first entry of the tools list, a link: DS Medic shows its address as a QR code.
export function updateLink(store, version) {
  const x = newerThan(store, version);
  if (!x) return '';
  const how = cannotUpdate(version) ? NO_UPDATES : 'Get it under Updates, or from the releases page with your phone.';
  return ['', '[link]', 'id = update', `name = DS Medic ${x.to} is out`, `url = ${PAGE}`, 'console = any', 'nand = no',
    `about = Update available. You have ${x.from}. ${how}`, ''].join('\n');
}

export const hasMessages = (version) => Boolean(version) && !isBefore(version, HAS_MESSAGES);

// An ID as an old version is told it: DM-7K3F-9QXC_UPDATE-1-5-0. It shows an ID as it is, and behind
// "Feedback ID: " there is room for 27 characters in a line. (withoutNote() in shared/text.js takes the
// words off when somebody types them.)
export function idWithNote(store, id, version) {
  const x = newerThan(store, version);
  if (!x) return id;
  const number = x.to.replace(/[^0-9a-z]+/gi, '-').toUpperCase();
  const all = `${id}_UPDATE-${number}`;
  return all.length <= 27 ? all : `${id}_UPDATE`;
}
