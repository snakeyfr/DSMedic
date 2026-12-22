// DS Medic public server, a Cloudflare Worker.
//
//   POST /box              everything a console sends and asks, encrypted (seal.js)
//   GET  /tools/<file>     official tool and update files; DS Medic checks each
//   GET  /update/<v>/<f>   one against the encrypted lists before it uses it
//   GET  /key              this server's public key
//   GET  / and /privacy    pages for people. Their pictures never get here:
//                          Cloudflare hands out docs/ by itself (wrangler.jsonc)
//   GET  /get/<file>       the website's download buttons: counted, then GitHub
//                          gives the file
//   GET  /downloads.svg    the download counter as a picture, for GitHub
//        /admin            what was sent, only with the password (admin.js)
//
// This part only passes things on: the keys and the data live in one Durable
// Object (store.js). It logs nothing.
// SPDX-License-Identifier: MIT
import { counterPicture } from './counter.js';
import { home } from './home.js';
import { LIMITS } from './limits.js';
import { AGENT, BUTTONS, latest, toolFile, updateFile, updates } from './lists.js';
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
  // This is no download for the counter yet: a console that has installed it says so.
  if (kind === 'updates') ctx.waitUntil(store.notGitHubs(name).catch(() => {}));
  const { readable, writable } = new FixedLengthStream(f.size);
  ctx.waitUntil(from.body.pipeTo(writable).catch(() => {}));
  return new Response(readable, { headers: fileHeaders(f.size) });
}

// What the store says, or null when it takes too long. The pages for people
// can do without.
const soon = (answer) => Promise.race([answer, new Promise((done) => setTimeout(done, 2000, null))]).catch(() => null);

// The newest release and the download counter. When the store does not answer:
// what it said last.
let last = { version: null, downloads: null };
async function front(store) {
  last = (await soon(store.front())) || last;
  return { release: updates.find((u) => u.version === last.version) || null, downloads: last.downloads };
}

// Programs that look through the web, link previews, and browsers that load
// ahead or show a page's pictures: no downloads.
const ROBOT = /bot\b|crawl|spider|slurp|preview|scan|monitor|facebookexternalhit/i;
function isDownload(request) {
  const h = (name) => request.headers.get(name) || '';
  return (
    !/prefetch|preview|prerender/.test(h('Sec-Purpose') + h('Purpose')) &&
    ['', 'document', 'empty'].includes(h('Sec-Fetch-Dest')) &&
    !ROBOT.test(h('User-Agent'))
  );
}

// A download button of the website. It works even when the counting does not.
async function button(request, store, name) {
  const url = await soon(store.button(name, request.headers.get('CF-Connecting-IP'), isDownload(request), request.method === 'GET'));
  return new Response(null, { status: 302, headers: { Location: url || latest(name), ...NO_STORE } });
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
      if (get && path === '/') return home(url.origin, await front(store));
      if (get && path === '/downloads.svg') return counterPicture((await front(store)).downloads);
      if (get && path.startsWith('/get/') && Object.hasOwn(BUTTONS, path.slice(5))) return await button(request, store, path.slice(5));
      if (get && Object.hasOwn(PAGES, path)) return PAGES[path]();
      return notFound();
    } catch {
      return text(503, 'The server has a problem. Try again later.');
    }
  },
};
