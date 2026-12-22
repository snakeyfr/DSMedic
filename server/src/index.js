// DS Medic public server, a Cloudflare Worker.
//
//   POST /box              everything a console sends and asks, encrypted (seal.js)
//   GET  /tools/<file>     official tool and update files; DS Medic checks each
//   GET  /update/<v>/<f>   one against the encrypted lists before it uses it
//   GET  /key              this server's public key
//   GET  / and /privacy    pages for people. Their pictures never get here:
//                          Cloudflare hands out docs/ by itself (wrangler.jsonc)
//        /admin            what was sent, only with the password (admin.js)
//
// This part only passes things on: the keys and the data live in one Durable
// Object (store.js). It logs nothing.
// SPDX-License-Identifier: MIT
import { home } from './home.js';
import { LIMITS, MINUTE } from './limits.js';
import { AGENT, toolFile, updateFile, updates } from './lists.js';
import { icon, notFound, privacy, robots, style } from './pages.js';
import { looksSealed } from './seal.js';
import { Store } from './store.js';

export { Store };

const NO_STORE = { 'Cache-Control': 'no-store, no-transform' };
const text = (status, message, headers = {}) =>
  new Response(message + '\n', { status, headers: { 'Content-Type': 'text/plain; charset=utf-8', ...NO_STORE, ...headers } });

const PAGES = { '/privacy': privacy, '/style.css': style, '/icon.svg': icon, '/robots.txt': robots };
const OLD = ['/upload', '/feedback', '/fixes.txt', '/tools.txt', '/update.txt'];

// The request's bytes, or null when there are more than most.
async function readBytes(request, most) {
  if (Number(request.headers.get('Content-Length')) > most) return null;
  const parts = [];
  let n = 0;
  if (request.body)
    for await (const chunk of request.body) {
      n += chunk.length;
      if (n > most) return null;
      parts.push(chunk);
    }
  const out = new Uint8Array(n);
  let at = 0;
  for (const p of parts) {
    out.set(p, at);
    at += p.length;
  }
  return out;
}

async function box(request, store) {
  if (request.method !== 'POST') return text(405, 'DS Medic sends its messages here.', { Allow: 'POST' });
  const bytes = await readBytes(request, LIMITS.box);
  if (!bytes) return text(413, 'Too large.');
  if (!looksSealed(bytes)) return text(421, 'This was not sealed for this server.'); // the store need not see it
  const r = await store.box(bytes, request.headers.get('CF-Connecting-IP'));
  if (!r.sealed) return text(r.status, r.text);
  return new Response(r.sealed, { headers: { 'Content-Type': 'application/octet-stream', ...NO_STORE } });
}

const fileHeaders = (size) => ({
  'Content-Type': 'application/octet-stream',
  'Content-Length': String(size),
  'Cache-Control': 'public, max-age=3600, no-transform',
  'X-Content-Type-Options': 'nosniff',
});

// A tool or an update. Only names from the lists in this repository work, so
// this cannot be used to fetch anything else.
async function download(request, store, kind, name, ctx) {
  const f = kind === 'tools' ? toolFile(name) : updateFile(name);
  if (!f) return text(404, 'No such file.');
  if (request.method === 'HEAD') return new Response(null, { headers: fileHeaders(f.size) });
  const gate = await store.allowFile(kind, name, request.headers.get('CF-Connecting-IP'));
  if (gate.status !== 200) return text(gate.status, gate.text);
  const gone = () => text(502, "The project's download page did not answer. Try again later.");
  if (f.zip) {
    const bytes = await store.unpacked(name);
    return bytes ? new Response(bytes, { headers: fileHeaders(f.size) }) : gone();
  }
  const from = await fetch(f.url, {
    headers: AGENT,
    cf: { cacheEverything: true, cacheTtlByStatus: { '200-299': 86400, '300-599': 0 } },
  }).catch(() => null);
  const size = from?.headers.get('Content-Length');
  if (from?.status !== 200 || !from.body || (size !== null && Number(size) !== f.size)) {
    await from?.body?.cancel();
    return gone();
  }
  const { readable, writable } = new FixedLengthStream(f.size);
  ctx.waitUntil(from.body.pipeTo(writable).catch(() => {}));
  return new Response(readable, { headers: fileHeaders(f.size) });
}

// The newest release, for the home page. The store is asked now and then, not
// for every visitor. The page does not wait long for the answer: it can do
// without.
let newest = { until: 0, release: null };
async function newestRelease(store) {
  const now = Date.now();
  if (now >= newest.until) {
    const late = new Promise((done) => setTimeout(done, 2000));
    const version = await Promise.race([store.newestVersion(), late]).catch(() => undefined);
    newest =
      version === undefined
        ? { until: now + MINUTE, release: newest.release }
        : { until: now + 10 * MINUTE, release: updates.find((u) => u.version === version) || null };
  }
  return newest.release;
}

export default {
  async fetch(request, env, ctx) {
    const url = new URL(request.url);
    const path = url.pathname;
    const get = request.method === 'GET' || request.method === 'HEAD';
    const store = env.STORE.get(env.STORE.idFromName('main'));
    try {
      if (path === '/box') return await box(request, store);
      const file = /^\/(tools|update)\/([A-Za-z0-9][A-Za-z0-9._+\-/]{0,80})$/.exec(path);
      if (file && get) return await download(request, store, file[1] === 'tools' ? 'tools' : 'updates', file[2], ctx);
      if (path === '/key' && get) return text(200, await store.publicKey());
      if (OLD.includes(path))
        return Response.json({ ok: false, error: 'This server only takes encrypted messages. Please update DS Medic.' },
          { status: 426, headers: NO_STORE });
      // Pages for people: only over https (a DS never opens them).
      const local = url.hostname === '127.0.0.1' || url.hostname === 'localhost';
      if (url.protocol === 'http:' && !local) {
        url.protocol = 'https:';
        return Response.redirect(url.toString(), get ? 301 : 303);
      }
      if (path === '/admin' || path.startsWith('/admin/')) return await store.fetch(request);
      if (get && path === '/') return home(url.origin, await newestRelease(store));
      if (get && Object.hasOwn(PAGES, path)) return PAGES[path]();
      return notFound();
    } catch {
      return text(503, 'The server has a problem. Try again later.');
    }
  },
};
