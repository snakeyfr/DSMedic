// Runs the real server (the bundle that would be deployed) in Cloudflare's
// own runtime on this computer, with a stand-in for GitHub.
// SPDX-License-Identifier: MIT
import { execFile } from 'node:child_process';
import { createHash, randomBytes } from 'node:crypto';
import { cp, mkdtemp, readFile, readdir, rm, writeFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { promisify } from 'node:util';
import { deflateRawSync } from 'node:zlib';
import { Miniflare, convertV4MiniflareOptions } from 'miniflare';
import { openAnswer, sealBox } from '../src/shared/seal.js';

const run = promisify(execFile);
const HERE = dirname(fileURLToPath(import.meta.url));
export const ROOT = join(HERE, '..', '..');
export const PASSWORD = 'correct horse battery';
export const sha1 = (b) => createHash('sha1').update(b).digest('hex');

// changeTools(doc) can change the tools list for a test, and updates replaces
// the updates list: then a copy of the server is bundled, not the one in the
// repository.
async function bundle(changeTools, updates) {
  const dir = await mkdtemp(join(tmpdir(), 'dsmedic-server-'));
  let root = ROOT;
  if (changeTools || updates !== undefined) {
    root = join(dir, 'copy');
    for (const f of ['wrangler.jsonc', 'server/src', 'server/vendor', 'server/content', 'tools/fixes.txt', 'docs'])
      await cp(join(ROOT, f), join(root, f), { recursive: true });
    const list = join(root, 'server/content/tools.json');
    if (changeTools) await writeFile(list, JSON.stringify(changeTools(JSON.parse(await readFile(list, 'utf8')))));
    if (updates !== undefined) await writeFile(join(root, 'server/content/update.txt'), updates);
  }
  const wrangler = join(dirname(createRequire(import.meta.url).resolve('wrangler/package.json')), 'bin', 'wrangler.js');
  await run(process.execPath, [wrangler, 'deploy', '--dry-run', '--config', join(root, 'wrangler.jsonc'), '--outdir', join(dir, 'out')], {
    env: { ...process.env, WRANGLER_SEND_METRICS: 'false', WRANGLER_HIDE_BANNER: 'true', CI: 'true' },
  });
  return dir;
}

// The list of DS Medic's releases, where the server asks for it, and as GitHub
// gives it. files: [tag, name, size, count, bytes] each. With the bytes it says their
// SHA-256, as GitHub does.
export const RELEASES = 'https://api.github.com/repos/snakeyfr/DSMedic/releases?per_page=100';
export const DOWNLOAD = 'https://github.com/snakeyfr/DSMedic/releases/download/';
export const FILES = ['DSMedic_TWL.nds', 'DSMedic_DSpico.nds', 'DSMedic_Flashcart.nds'];
export const BUILDS = ['twl', 'dspico', 'flashcart']; // the same, as the lists call them
// One version in an updates list. sha1Of(name): its file's.
export const updateBlock = (version, size, sha1Of, { names = FILES, date = '2027-01-09', notes = ['Better'], branch, sha256Of } = {}) =>
  `[update]\nversion = ${version}\ndate = ${date}\n${branch ? `branch = ${branch}\n` : ''}${notes.map((x) => `notes = ${x}\n`).join('')}` +
  names.map((name) => `[file]\nedition = ${BUILDS[FILES.indexOf(name)]}\nfile = ${version}/${name}\nsize = ${size}\nsha1 = ${sha1Of(name)}\n${sha256Of ? `sha256 = ${sha256Of(name)}\n` : ''}`).join('') + '\n';
export function releases(files) {
  const all = new Map();
  for (const [tag, name, size, count = 0, bytes] of files) {
    if (!all.has(tag)) all.set(tag, { tag_name: tag, draft: false, prerelease: false, body: 'Notes', assets: [] });
    all.get(tag).assets.push({ name, size, download_count: count, state: 'uploaded', digest: bytes ? 'sha256:' + createHash('sha256').update(bytes).digest('hex') : null });
  }
  return Response.json([...all.values()]);
}

// Made-up files for every tool on the list, as its project would have them:
// address -> bytes. Changes the list so that it fits them.
export function madeUp(doc) {
  const files = new Map();
  for (const t of doc.tools) {
    const data = Buffer.alloc(t.size, `${t.id} ${t.version} `);
    t.sha1 = sha1(data);
    const url = `https://github.com/${t.repo}/releases/download/${t.tag}/${t.asset}`;
    if (!t.entry) {
      files.set(url, data);
      continue;
    }
    const before = files.get(url) || Buffer.alloc(58, 0x50); // more than one tool can be in one archive
    const packed = deflateRawSync(data);
    Object.assign(t, { at: before.length, packed: packed.length });
    files.set(url, Buffer.concat([before, packed, Buffer.alloc(77, 0x51)]));
  }
  return files;
}

// A small file that says about itself what a DS Medic file does. keys: of the
// server that it talks to.
export function rom(keys, { version = '9.2.0', edition = 'TWiLight Menu++', title = 'DS Medic', word = 'build', fill = 0x11 } = {}) {
  const b = Buffer.alloc(0x6000, fill);
  b.writeUInt32LE(0x5000, 0x68); // the banner
  b.writeUInt32LE(b.length, 0x80);
  b.write(`DSMedic/${version} (Nintendo DS)\0${keys}\0`, 0x4100, 'latin1');
  b.fill(0, 0x5340, 0x5440).write(`${title}\nSystem Diagnostic\n${edition} ${word}`, 0x5340, 'utf16le');
  let c = 0xffff;
  for (const x of b.subarray(0, 0x15e)) for (let i = 0, y = x; i < 8; i++, y >>= 1) c = (c ^ y) & 1 ? (c >> 1) ^ 0xa001 : c >> 1;
  b.writeUInt16LE(c, 0x15e);
  return b;
}

// Files in a .zip: { name: bytes }.
export function zip(files) {
  const [parts, list] = [[], []];
  let at = 0;
  for (const [name, data] of Object.entries(files)) {
    const [n, packed] = [Buffer.from(name), deflateRawSync(data)];
    const about = Buffer.alloc(26); // what the head of the file and the list both say
    about.writeUInt16LE(20, 0);
    about.writeUInt16LE(8, 4);
    about.writeUInt32LE(packed.length, 14);
    about.writeUInt32LE(data.length, 18);
    about.writeUInt16LE(n.length, 22);
    const [head, entry] = [Buffer.from('PK\x03\x04', 'latin1'), Buffer.alloc(46)];
    entry.write('PK\x01\x02', 'latin1');
    about.copy(entry, 6);
    entry.writeUInt32LE(at, 42);
    parts.push(head, about, n, packed);
    list.push(entry, n);
    at += 30 + n.length + packed.length;
  }
  const all = Buffer.concat(list);
  const end = Buffer.alloc(22);
  end.write('PK\x05\x06', 'latin1');
  end.writeUInt16LE(list.length / 2, 8);
  end.writeUInt16LE(list.length / 2, 10);
  end.writeUInt32LE(all.length, 12);
  end.writeUInt32LE(at, 16);
  return Buffer.concat([...parts, all, end]);
}

// All of a file, or the part of it that was asked for.
export function give(bytes, request) {
  const range = /^bytes=(\d+)-(\d+)$/.exec(request.headers.get('Range') || '');
  if (!range) return new Response(bytes, { headers: { 'Content-Length': String(bytes.length) } });
  const [from, to] = [Number(range[1]), Number(range[2])];
  return new Response(bytes.subarray(from, to + 1), { status: 206, headers: { 'Content-Range': `bytes ${from}-${to}/${bytes.length}` } });
}

// github(url, request) -> Response stands in for the internet. keep: a folder
// where the storage stays, for a server that is stopped and started again.
export async function start({ github = () => new Response('nothing', { status: 404 }), vars = {}, port = 0, changeTools, updates, keep } = {}) {
  const temp = await bundle(changeTools, updates);
  const dir = join(temp, 'out');
  const modules = [{ type: 'ESModule', path: join(dir, 'index.js') }];
  for (const f of await readdir(dir)) if (f.endsWith('.txt')) modules.push({ type: 'Text', path: join(dir, f) });
  const mf = new Miniflare({ ...convertV4MiniflareOptions({
    modules,
    modulesRoot: dir,
    compatibilityDate: '2026-12-01',
    durableObjects: { STORE: { className: 'Store', useSQLite: true } },
    bindings: { ADMIN_PASSWORD: PASSWORD, ...vars },
    // as in wrangler.jsonc: these files are looked at first, then the server
    assets: { directory: join(ROOT, 'docs'), routerConfig: { has_user_worker: true }, assetConfig: { html_handling: 'none' } },
    outboundService: async (request) => github(request.url, request),
    host: '127.0.0.1',
    port,
  }), ...(keep && { resourcePersistencePath: keep }) });
  const base = await mf.ready;
  const store = async () => {
    const ns = await mf.getDurableObjectNamespace('STORE');
    return ns.get(ns.idFromName('main'));
  };
  const read = async (path) => (await (await mf.dispatchFetch('http://ds.example/' + path)).text()).trim();
  const [key, signKey] = [Buffer.from(await read('key'), 'hex'), await read('sign-key')];
  return {
    mf,
    base,
    key,
    signKey,
    keys: `${key.toString('hex')}\0${signKey}`, // both, as they are in a DS Medic file
    store,
    get: (path, init) => mf.dispatchFetch('https://ds.example' + path, { redirect: 'manual', ...init }),
    // One sealed request, as a console sends it.
    // agent: the DS Medic that asks, such as DSMedic/1.4.1.1 (Nintendo DS).
    async ask(op, body = '', { ip = '198.51.100.7', seed, change, agent } = {}) {
      const { box, answer } = await sealBox(key, op, typeof body === 'object' && !(body instanceof Uint8Array) ? JSON.stringify(body) : body, seed);
      const r = await mf.dispatchFetch('http://ds.example/box', {
        method: 'POST',
        body: change ? change(box) : box,
        headers: { 'CF-Connecting-IP': ip, 'Content-Type': 'application/octet-stream', ...(agent && { 'User-Agent': agent }) },
      });
      const bytes = new Uint8Array(await r.arrayBuffer());
      const got = openAnswer(answer, bytes);
      if (!got) return { http: r.status, sealed: false, text: Buffer.from(bytes).toString() };
      let json = null;
      try {
        json = JSON.parse(got.body);
      } catch {
        // a list
      }
      return { http: r.status, sealed: true, status: got.status, text: got.body, json, bytes };
    },
    async stop() {
      await mf.dispose();
      await rm(temp, { recursive: true, force: true });
    },
  };
}

export const token = () => randomBytes(32);

export async function deviceId(tok) {
  const h = createHash('sha512').update('DSMedic device v2').update(tok).digest('hex').slice(0, 16).toUpperCase();
  return h.match(/.{4}/g).join('-');
}

let seq = 0;
// A report like the ones DS Medic sends; change it with fields.
export function report(device, { serial = 'TW1234567890', model = 'Nintendo DSi', lines, results, errors = [], repairs = [], ...top } = {}) {
  return {
    schema: 'dsmedic-diag/1',
    app: { name: 'DS Medic', version: '1.4.0', edition: 'TWiLight' },
    upload: { trigger: 'after-test:quick', session: 'E4536372', seq: ++seq, uptime_s: 3, console_time: '2026-12-20T10:00:03' },
    device: {
      id: device, serial, model, model_no: 'TWL-001', board: 'C/TWL-CPU-01', board_sure: 'Likely', mode: 'DSi', basic: false,
      unit: 'retail', emulator: null, region: 'USA', language: 'English', system_version: '1.4.5U', firmware: 'DSi/3DS (TWL)',
      console_type: '57', ram_mb: 16, storage: 'DSi SD card', flashcart: null, battery: '4 of 4 bars', charging: false,
      heap_free_kb: 12288, fifo_errors: 0,
    },
    overall: { fails: 0, warns: 1, good: 0 },
    results: results || [
      { id: 'storage', title: 'Storage / SD Card', status: 'WARN', ms: 66, pass: 8, warn: 1, fail: 0,
        summary: '1 warning', lines: lines || [['PASS', 'File system is FAT32'], ['WARN', 'FAT32 volume with only 2013 clusters']], cut: 0 },
    ],
    repairs,
    errors,
    ...top,
  };
}

export function feedback(text, more = {}) {
  return {
    schema: 'dsmedic-feedback/1',
    app: { name: 'DS Medic', version: '1.3.0', edition: 'TWiLight' },
    feedback: { kind: 'idea', rating: 5, text },
    device: { model: 'Nintendo DSi', system_version: '1.4.5U', mode: 'DSi', flashcart: null },
    results: null,
    ...more,
  };
}

// What is wrong with the tags of a page. A browser does not complain: it tears
// a form out of its paragraph, or puts the rest of the page into one card.
export function wrongTags(page) {
  const alone = /^(meta|link|img|input|br|hr)$/;
  const blocks = /^(p|div|form|ul|ol|table|section|article|details|fieldset|h[1-6]|header|main|footer)$/;
  const [open, wrong] = [[], []];
  for (const [, end, tag] of page.matchAll(/<(\/?)([a-z][a-z0-9]*)(?:\s[^>]*)?>/g)) {
    if (alone.test(tag)) continue;
    if (end) {
      const last = open.pop();
      if (last !== tag) wrong.push(`</${tag}> ends a <${last}>`);
      continue;
    }
    if (blocks.test(tag) && open.includes('p')) wrong.push(`<${tag}> in a <p>`);
    if (tag === 'form' && open.includes('form')) wrong.push('<form> in a <form>');
    open.push(tag);
  }
  if (open.length) wrong.push(`not closed: ${open.join(' ')}`);
  const all = (name) => [...page.matchAll(new RegExp(`\\s${name}="([^"]*)"`, 'g'))].map((m) => m[1]);
  const ids = all('id');
  for (const id of new Set(ids)) if (ids.filter((x) => x === id).length > 1) wrong.push(`more than one id="${id}"`);
  for (const id of all('for')) if (!ids.includes(id)) wrong.push(`a label for nothing: ${id}`);
  return wrong;
}

// A browser with cookies, for the admin pages. Each has its own address
// unless one is given: sign-ins are limited by address.
let browsers = 0;
export function browser(server, ip = `203.0.114.${++browsers}`) {
  let jar = '';
  const send = async (path, init = {}) => {
    const r = await server.get(path, {
      ...init,
      headers: { 'CF-Connecting-IP': ip, ...(jar && { Cookie: jar }), ...(init.method === 'POST' && { Origin: 'https://ds.example', 'Sec-Fetch-Site': 'same-origin' }), ...init.headers },
    });
    const set = r.headers.get('Set-Cookie');
    if (set) jar = /Max-Age=0/.test(set) ? '' : set.split(';')[0];
    return { status: r.status, where: r.headers.get('Location'), headers: r.headers, text: await r.text(), set };
  };
  const me = {
    get: (path, headers) => send(path, { headers }),
    post: (path, fields, headers) => send(path, { method: 'POST', body: new URLSearchParams(fields), headers }),
    login: (password = PASSWORD) => me.post('/admin/login', { password }),
    get cookie() {
      return jar;
    },
    set cookie(v) {
      jar = v;
    },
    async token(path = '/admin/settings') {
      return /name="token" value="([0-9a-f]+)"/.exec((await me.get(path)).text)?.[1];
    },
    // fields: names and values, or [name, value] pairs with the token among them
    act: async (fields, headers) => me.post('/admin/do', Array.isArray(fields) ? fields : { token: await me.token(), ...fields }, headers),
    // files: { name: bytes }
    async upload(what, files, fields = {}) {
      const form = new FormData();
      for (const [k, v] of Object.entries({ token: await me.token(), what, ...fields })) form.append(k, v);
      for (const [name, bytes] of Object.entries(files)) form.append('files', new Blob([bytes]), name);
      const r = new Response(form);
      return send('/admin/upload', { method: 'POST', body: Buffer.from(await r.arrayBuffer()), headers: { 'Content-Type': r.headers.get('Content-Type') } });
    },
    // An action, and what the page after it says.
    async done(answer) {
      const r = await answer;
      if (r.status !== 303) return `${r.status} ${r.text.slice(0, 200)}`;
      return /<p class="note (?:good|bad)" role="status">([^<]*)<\/p>/.exec((await me.get(r.where)).text)?.[1];
    },
  };
  return me;
}

// Turns the database of a test server into one from before the numbered steps
// (src/store/database.js): what the later steps added goes, and so does their number.
export async function asBeforeSteps(store) {
  for (const x of ['ALTER TABLE feedback DROP COLUMN done', 'ALTER TABLE feedback DROP COLUMN note', 'DROP TABLE letters', 'DROP TABLE applicants',
    "DELETE FROM meta WHERE k = 'steps'"])
    await store.all(x);
}

// An archive that holds one file, packed, at some place in it.
export function archive(data, at = 100) {
  const packed = deflateRawSync(data);
  return { bytes: Buffer.concat([Buffer.alloc(at, 0x50), packed, Buffer.alloc(77, 0x51)]), at, packed: packed.length };
}
