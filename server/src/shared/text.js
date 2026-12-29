// DS Medic server - texts for the small screens of a DS, and version numbers.
// SPDX-License-Identifier: MIT

const LIKE = {
  '‘': "'", '’': "'", '‚': "'", '“': '"', '”': '"', '„': '"', '«': '"', '»': '"', '–': '-', '—': '-', '•': '-', '→': '->', '×': 'x',
  'ß': 'ss', 'æ': 'ae', 'Æ': 'AE', 'œ': 'oe', 'Œ': 'OE', 'ø': 'o', 'Ø': 'O', 'ł': 'l', 'Ł': 'L',
};
const ODD = new RegExp(`[${Object.keys(LIKE).join('')}]`, 'g');

// The same words in the characters that a DS can show, plain ASCII. An é
// becomes an e, and what has no such form is left out.
export const plain = (text) =>
  String(text).replace(/\r\n?/g, '\n').replace(/\t/g, ' ').replace(ODD, (c) => LIKE[c]).normalize('NFKD')
    .replace(/[^\x20-\x7e\n]/g, '').replace(/ {2,}/g, ' ').replace(/ *\n */g, '\n').trim();

// Not longer than most: cut between two words.
export function cut(text, most) {
  if (text.length <= most) return text;
  const part = text.slice(0, most - 2);
  const at = part.lastIndexOf(' ');
  return (at > most / 2 ? part.slice(0, at) : part.slice(0, most - 3)).replace(/[ ,.;:-]+$/, '') + '...';
}

// How many lines a text takes on a screen that has room for wide characters.
export function linesOf(text, wide) {
  let lines = 0;
  for (const part of text.split('\n')) {
    let at = 0;
    lines++;
    for (const word of part.split(' ')) {
      if (at && at + 1 + word.length > wide) (lines++, (at = 0));
      at += (at ? 1 : 0) + word.length;
      for (; at > wide; at -= wide) lines++;
    }
  }
  return lines;
}

// What is new, one line each: up to 8 with 99 characters (src/core/online/update.h).
export const NOTES = 8;
export const NOTE = 99;
export const noteLines = (text) => plain(text).split('\n').map((x) => x.replace(/^[-*]\s+/, '').trim()).filter(Boolean);

// The same from the text of a release on GitHub: its list, without the marks.
export function notesFrom(markdown) {
  const all = plain(markdown).split('\n');
  const list = all.filter((x) => /^[-*] /.test(x));
  return (list.length ? list : all.filter((x) => x && !/^[#>|<!`-]/.test(x)))
    .map((x) => x.replace(/^[-*] +/, '').replace(/\[([^\]]*)\]\([^)]*\)/g, '$1').replace(/[*`_]{1,2}(?=\S)|(?<=\S)[*`_]{1,2}/g, ''))
    .map((x) => cut(x, NOTE)).slice(0, NOTES);
}

// The ID of a report or of feedback without the words that an old version of DS Medic showed behind it
// (store/outdated.js).
export const withoutNote = (typed) => typed.replace(/^\s*(DM-[2-9A-Z]{4}-[2-9A-Z]{4})_[\w-]*\s*$/i, '$1');

// ---- version numbers ---------------------------------------------------------------------------
//
// 1.4.0 is the version. The fourth number, as in 1.4.0.2, says which build of
// it, and goes up whenever a version is built again for others to use. The
// first builds, up to 1.4.0, have none. Consoles compare all four.
//
// On GitHub, 1.5.0.2 is the release v1.5.0 when it is for everyone, and the
// pre-release v1.5.0-beta.2 when it is for Beta.

export function compareVersions(a, b) {
  const [x, y] = [a, b].map((v) => v.split('.').map(Number));
  for (let i = 0; i < 4; i++) if ((x[i] || 0) !== (y[i] || 0)) return (x[i] || 0) - (y[i] || 0);
  return 0;
}

export const withoutBuild = (version) => version.split('.').slice(0, 3).join('.');
const buildOf = (version) => version.split('.')[3] || 1;
export const tagOf = (version, beta) => `v${withoutBuild(version)}${beta ? `-beta.${buildOf(version)}` : ''}`;

// The same for people: 1.5.0, or 1.5.0 beta 2.
export const nameOf = (version, beta) => withoutBuild(version) + (beta ? ` beta ${buildOf(version)}` : '');

// A version as people type it: v1.5, 1.5.0-beta.2 or 1.5.0 beta 2. Null when it is none.
export function versionFrom(typed) {
  const [, version, build] = /^v?\s*(\d{1,4}(?:\.\d{1,4}){1,3})(?:[\s-]*beta[\s.-]*(\d{1,4})?)?$/i.exec(String(typed ?? '').trim()) || [];
  if (!version) return null;
  return build ? [...version.split('.'), '0'].slice(0, 3).join('.') + '.' + build : version;
}

// The newest release first. A beta comes before its version: v1.5.0-beta.2
// is older than v1.5.0. Tags that are none of the two are left out.
export function sortTags(tags) {
  const number = (tag) => {
    const [, version, build = 9999] = /^v(\d{1,4}(?:\.\d{1,4}){1,2})(?:-beta\.(\d{1,4}))?$/.exec(tag) || [];
    return version && [...version.split('.'), 0].slice(0, 3).join('.') + '.' + build;
  };
  return tags.filter(number).sort((a, b) => compareVersions(number(b), number(a)));
}
export const isBeta = (tag) => tag.includes('-beta.');
