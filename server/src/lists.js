// DS Medic server - what it hands out: the fixes, tools and updates lists, and
// which official file each tool and update really is.
//
// All of it comes from files in this repository, so that every version a
// console may download was looked at first (tools/pin_server_tools.py and
// tools/make_dist.py write the sizes and SHA-1s). Nothing is fetched from an
// address that a visitor can choose.
// SPDX-License-Identifier: MIT
import FIXES from '../../tools/fixes.txt';
import TOOLS from '../content/tools.json';
import UPDATES from '../content/update.txt';

const GITHUB = 'https://github.com/';
const PROJECT = 'snakeyfr/DSMedic';

// What this server says about itself when it fetches an official file.
export const AGENT = { 'User-Agent': 'homebrew-file-server/1.0' };

export const fixesList = () => FIXES;

// ---- tools -------------------------------------------------------------------------------------

const download = (repo, tag, asset) => `${GITHUB}${repo}/releases/download/${tag}/${asset}`;
const toolName = (t) => (t.entry || t.asset).replace(/(\.[a-z0-9]+)$/i, `-${t.version}$1`);

// name in /tools/<name> -> { url, size, sha1, zip }
const toolFiles = new Map(
  TOOLS.tools.map((t) => [
    toolName(t),
    {
      id: t.id,
      url: download(t.repo, t.tag, t.asset),
      size: t.size,
      sha1: t.sha1,
      zip: t.entry ? { at: t.at, packed: t.packed } : null,
    },
  ]),
);
export const toolFile = (name) => toolFiles.get(name) || null;

// The text form the console reads (src/core/tools.h).
export function toolsList() {
  const out = ['[tools]', `updated = ${TOOLS.updated}`];
  const put = (t, keys) => {
    for (const k of keys) if (t[k] !== undefined) out.push(`${k} = ${t[k]}`);
  };
  for (const t of TOOLS.tools) {
    out.push('', '[tool]');
    put(t, ['id', 'name', 'version']);
    out.push(`file = ${toolName(t)}`);
    put(t, ['size', 'sha1', 'install', 'where', 'console', 'card', 'kind', 'nand', 'fixes', 'about']);
    out.push(`about = Free software (${t.license}), source: github.com/${t.repo}`);
    put(t, ['note']);
  }
  for (const l of TOOLS.links) {
    out.push('', '[link]');
    put(l, ['id', 'name', 'url', 'where', 'console', 'card', 'nand', 'fixes', 'about']);
  }
  return out.join('\n') + '\n';
}

// ---- updates -----------------------------------------------------------------------------------

// content/update.txt holds one [update] block for each version, the newest
// first, each followed by its [file] blocks. A version is only offered once
// its files are on the project's releases page (store.js looks). A block
// without files is a release that is still being prepared.
function readUpdates(text) {
  const all = [];
  for (const block of text.split(/^(?=\[update\]\s*$)/m)) {
    if (!block.startsWith('[update]')) continue;
    const version = /^version\s*=\s*(\S+)/m.exec(block);
    if (!version) continue;
    const files = [];
    for (const f of block.split(/^\[file\]\s*$/m).slice(1)) {
      const get = (k) => (new RegExp(`^${k}\\s*=\\s*(\\S+)`, 'm').exec(f) || [])[1] || '';
      const file = get('file'); // "1.3.0/DSMedic_TWL.nds"
      files.push({
        edition: get('edition'),
        file,
        url: download(PROJECT, 'v' + version[1], file.split('/').pop()),
        size: Number(get('size')),
        sha1: get('sha1'),
      });
    }
    const date = (/^date\s*=\s*(\S+)/m.exec(block) || [])[1] || '';
    if (files.length) all.push({ version: version[1], date, text: block.trimEnd() + '\n', files });
  }
  return all;
}

export const updates = readUpdates(UPDATES);
const updateFiles = new Map(updates.flatMap((u) => u.files.map((f) => [f.file, f])));
export const updateFile = (name) => updateFiles.get(name) || null;
