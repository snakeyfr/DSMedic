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
import { digest, hex, readBytes } from './bytes.js';

const GITHUB = 'https://github.com/';
const PROJECT = 'snakeyfr/DSMedic';

// What this server says about itself when it fetches an official file.
const AGENT = { 'User-Agent': 'homebrew-file-server/1.0' };

export const fixesList = () => FIXES;

// ---- tools -------------------------------------------------------------------------------------

const download = (repo, tag, asset) => `${GITHUB}${repo}/releases/download/${tag}/${asset}`;
const toolName = (t) => (t.entry || t.asset).replace(/(\.[a-z0-9]+)$/i, `-${t.version}$1`);

// name in /tools/<name> -> { name, url, size, sha1, zip }
const toolFiles = new Map(
  TOOLS.tools.map((t) => [
    toolName(t),
    {
      name: toolName(t),
      url: download(t.repo, t.tag, t.asset),
      size: t.size,
      sha1: t.sha1,
      zip: t.entry ? { at: t.at, packed: t.packed } : null,
    },
  ]),
);
export const toolFile = (name) => toolFiles.get(name) || null;
export const tools = [...toolFiles.values()];

// The text form the console reads (src/core/tools.h), with the tools that
// has(file) is true for.
export function toolsList(has) {
  const out = ['[tools]', `updated = ${TOOLS.updated}`];
  const put = (t, keys) => {
    for (const k of keys) if (t[k] !== undefined) out.push(`${k} = ${t[k]}`);
  };
  for (const t of TOOLS.tools) {
    if (!has(toolFile(toolName(t)))) continue;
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
        name: file,
        url: download(PROJECT, 'v' + version[1], file.split('/').pop()),
        size: Number(get('size')),
        sha1: get('sha1'),
      });
    }
    const date = (/^date\s*=\s*(\S+)/m.exec(block) || [])[1] || '';
    const notes = [...block.matchAll(/^notes\s*=\s*(\S.*)$/gm)].map((m) => m[1].trim());
    if (files.length) all.push({ version: version[1], date, notes, text: block.trimEnd() + '\n', files });
  }
  return all;
}

export const updates = readUpdates(UPDATES);
const updateFiles = new Map(updates.flatMap((u) => u.files.map((f) => [f.name, f])));
export const updateFile = (name) => updateFiles.get(name) || null;

// ---- files -------------------------------------------------------------------------------------

// Gets a tool or an update from its project and checks it, byte for byte. Null
// when it is not the one on the list. counted() is called when GitHub counted
// this as a download.
export async function getFile({ url, size, sha1, zip }, counted = () => {}) {
  const part = zip && { Range: `bytes=${zip.at}-${zip.at + zip.packed - 1}` };
  const r = await fetch(url, { headers: { ...AGENT, ...part }, signal: AbortSignal.timeout(60_000) });
  if (r.ok) counted();
  let data = r.status === (zip ? 206 : 200) ? await readBytes(r, zip ? zip.packed : size) : null;
  if (!data) await r.body?.cancel().catch(() => {});
  // a tool that its project only publishes inside a zip: this is its part of it
  if (data && zip) data = await readBytes(new Response(new Blob([data]).stream().pipeThrough(new DecompressionStream('deflate-raw'))), size);
  return data?.length === size && hex(await digest('SHA-1', data)) === sha1 ? data : null;
}

// ---- releases ----------------------------------------------------------------------------------
//
// GitHub counts every request to a release's file as a download, also one that
// only asks how big it is. So nothing here asks for a file just to look.

// The files of the website's download buttons, /get/<name>, and their edition.
export const BUTTONS = { 'DSMedic_TWL.nds': 'twl', 'DSMedic_Flashcart.nds': 'flashcart' };
export const latest = (name) => `${GITHUB}${PROJECT}/releases/latest/download/${name}`;

// What is on the project's releases page: tag -> { file name -> { size, count } }.
// count is how often GitHub handed the file out. Null when GitHub does not say.
export async function readReleases() {
  try {
    const r = await fetch(`https://api.github.com/repos/${PROJECT}/releases?per_page=100`, {
      headers: { ...AGENT, Accept: 'application/vnd.github+json' },
      signal: AbortSignal.timeout(8000),
    });
    if (r.status !== 200) {
      await r.body?.cancel();
      return null;
    }
    const whole = (n) => (Number.isSafeInteger(n) && n >= 0 ? n : 0);
    const out = new Map();
    for (const { tag_name: tag, draft, assets } of await r.json())
      if (!draft) out.set(String(tag), new Map(assets.map((a) => [String(a.name), { size: whole(a.size), count: whole(a.download_count) }])));
    return out;
  } catch {
    return null;
  }
}

// GitHub often refuses that list to an address that many share, as Cloudflare's
// are. Then this asks Shields.io, which draws such numbers for many projects'
// pages: how often all files together were handed out. Null when it does not say.
export async function readTotal() {
  try {
    const r = await fetch(`https://img.shields.io/github/downloads/${PROJECT}/total.json`, {
      headers: AGENT,
      signal: AbortSignal.timeout(8000),
    });
    const { message } = r.status === 200 ? await r.json() : {};
    const [, n, unit] = /^(\d+(?:\.\d)?)([kM]?)$/.exec(message) || [];
    if (!n) return null;
    // from 1000 on it rounds, 1.2k or 12k: then the least that this can be
    return unit ? Math.round((n - (n < 10 ? 0.05 : 0.5)) * { k: 1e3, M: 1e6 }[unit]) : Number(n);
  } catch {
    return null;
  }
}

// And for which versions are out: the names of the files on one version's
// page. Null when there is no such page, or another one in its place: the real
// one always has a link to the version's source code.
export async function filesOnPage(version) {
  try {
    const r = await fetch(`${GITHUB}${PROJECT}/releases/expanded_assets/v${version}`, {
      headers: AGENT,
      signal: AbortSignal.timeout(8000),
    });
    const page = await r.text();
    if (r.status !== 200 || !page.includes(`/${PROJECT}/archive/refs/tags/v${version}.zip"`)) return null;
    return [...page.matchAll(/\/releases\/download\/v[\d.]+\/([\w.-]+)"/g)].map((m) => m[1]);
  } catch {
    return null;
  }
}
