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

// ---- version numbers ---------------------------------------------------------------------------
//
// 2 to 4 numbers. A fourth one is for test versions: 1.4.0.1 is newer than
// 1.4.0 and older than 1.4.1.

export function compareVersions(a, b) {
  const [x, y] = [a, b].map((v) => v.split('.').map(Number));
  for (let i = 0; i < 4; i++) if ((x[i] || 0) !== (y[i] || 0)) return (x[i] || 0) - (y[i] || 0);
  return 0;
}
