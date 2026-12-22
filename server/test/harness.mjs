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
import { openAnswer, sealBox } from '../src/seal.js';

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
// gives it. files: [tag, name, size, count] each.
export const RELEASES = 'https://api.github.com/repos/snakeyfr/DSMedic/releases?per_page=100';
export const DOWNLOAD = 'https://github.com/snakeyfr/DSMedic/releases/download/';
export const FILES = ['DSMedic_TWL.nds', 'DSMedic_Flashcart.nds'];
export function releases(files) {
  const all = new Map();
  for (const [tag, name, size, count = 0] of files) {
    if (!all.has(tag)) all.set(tag, { tag_name: tag, draft: false, prerelease: false, body: 'Notes', assets: [] });
    all.get(tag).assets.push({ name, size, download_count: count, state: 'uploaded' });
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
  const key = Buffer.from((await (await mf.dispatchFetch('http://ds.example/key')).text()).trim(), 'hex');
  return {
    mf,
    base,
    key,
    store,
    get: (path, init) => mf.dispatchFetch('https://ds.example' + path, { redirect: 'manual', ...init }),
    // One sealed request, as a console sends it.
    async ask(op, body = '', { ip = '198.51.100.7', seed, change } = {}) {
      const { box, answer } = await sealBox(key, op, typeof body === 'object' && !(body instanceof Uint8Array) ? JSON.stringify(body) : body, seed);
      const r = await mf.dispatchFetch('http://ds.example/box', {
        method: 'POST',
        body: change ? change(box) : box,
        headers: { 'CF-Connecting-IP': ip, 'Content-Type': 'application/octet-stream' },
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
    app: { name: 'DS Medic', version: '1.3.0', edition: 'TWiLight' },
    upload: { trigger: 'after-test:quick', session: 'E4536372', seq: ++seq, uptime_s: 3, console_time: '2026-12-20T10:00:03' },
    device: {
      id: device, serial, model, model_no: 'TWL-001', board: 'C/TWL-CPU-01', board_sure: 'Likely', mode: 'DSi', basic: false,
      unit: 'retail', emulator: null, region: 'USA', language: 'English', system_version: '1.4.5U', firmware: 'DSi/3DS (TWL)',
      console_type: '57', ram_mb: 16, storage: 'DSi SD card', flashcart: null, battery_pct: 100, charging: false,
      heap_free_kb: 12288, fifo_errors: 0,
    },
    overall: { score: 92, verdict: 'EXCELLENT', fails: 0 },
    results: results || [
      { id: 'storage', title: 'Storage / SD Card', status: 'WARN', score: 90, ms: 66, pass: 8, warn: 1, fail: 0,
        summary: '90/100 EXCELLENT', lines: lines || [['PASS', 'File system is FAT32'], ['WARN', 'FAT32 volume with only 2013 clusters']], cut: 0 },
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
    act: async (fields, headers) => me.post('/admin/do', { token: await me.token(), ...fields }, headers),
  };
  return me;
}

// An archive that holds one file, packed, at some place in it.
export function archive(data, at = 100) {
  const packed = deflateRawSync(data);
  return { bytes: Buffer.concat([Buffer.alloc(at, 0x50), packed, Buffer.alloc(77, 0x51)]), at, packed: packed.length };
}
