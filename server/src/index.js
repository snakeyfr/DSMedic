// DS Medic public server, a Cloudflare Worker.
//
//   POST /box              everything a console sends and asks, encrypted (seal.js)
//   GET  /tools/<file>     official tool and update files; DS Medic checks each
//   GET  /update/<v>/<f>   one against the encrypted lists before it uses it
//   GET  /key              this server's public key, for what consoles send
//   GET  /sign-key         and the one that shows them what it has signed (sign.js)
//   GET  /, /privacy, /ai  pages for people. Their pictures never get here:
//                          Cloudflare hands out docs/ by itself (wrangler.jsonc)
//        /feedback         the website's feedback form (feedback.js)
//        /look.css         light or dark, and POST /look/dark to choose (look.js)
//   GET  /get/<file>       the website's download buttons: counted, then GitHub
//        /get/beta/<file>  gives the file
//        /beta             the page with the newest beta (testpage.js)
//   GET  /files/<file>     other downloads of the website
//   GET  /test/<code>      a tester's own page, and its files (testpage.js)
//   GET  /downloads.svg    the download counter as a picture, for GitHub
//        /admin            what was sent, only with the password (admin.js)
//
// This part only passes things on: the keys and the data live in one Durable
// Object (store.js). It logs nothing.
// SPDX-License-Identifier: MIT
import { ask } from './ask.js';
import { readBytes } from './bytes.js';
import { counterPicture } from './counter.js';
import { feedbackPage, sendFeedback } from './feedback.js';
import { home } from './home.js';
import { LIMITS } from './limits.js';
import { BUTTONS, latest } from './lists.js';
import { chooseLook, lookStyle, LOOK_URL } from './look.js';
import { ai, icon, notFound, privacy, robots, style } from './pages.js';
import { looksSealed } from './seal.js';
import { Store } from './store.js';
import { betaPage, testPage } from './testpage.js';

export { Store };

const NO_STORE = { 'Cache-Control': 'no-store, no-transform' };
const text = (status, message, headers = {}) =>
  new Response(message + '\n', { status, headers: { 'Content-Type': 'text/plain; charset=utf-8', ...NO_STORE, ...headers } });

const PAGES = { '/privacy': privacy, '/ai': ai, '/style.css': style, '/icon.svg': icon, '/robots.txt': robots };

// What versions before 1.3.0 ask for, without encryption. They sent JSON to
// /feedback, which is a form of the website now.
const OLD = ['/upload', '/fixes.txt', '/tools.txt', '/update.txt'];
const isForm = (request) => /^application\/x-www-form-urlencoded/i.test(request.headers.get('Content-Type'));
const isOld = (path, request) => OLD.includes(path) || (path === '/feedback' && request.method === 'POST' && !isForm(request));

const theStore = (env) => env.STORE.get(env.STORE.idFromName('main'));

async function box(request, env) {
  if (request.method !== 'POST') return text(405, 'DS Medic sends its messages here.', { Allow: 'POST' });
  const bytes = await readBytes(request, LIMITS.box);
  if (!bytes) return text(413, 'Too large.');
  if (!looksSealed(bytes)) return text(421, 'This was not sealed for this server.'); // the store need not see it
  const r = await ask(() => theStore(env), (store) => store.box(bytes, request.headers.get('CF-Connecting-IP')));
  if (!r.sealed) return text(r.status, r.text);
  return new Response(r.sealed, { headers: { 'Content-Type': 'application/octet-stream', ...NO_STORE } });
}

const fileHeaders = (size) => ({
  'Content-Type': 'application/octet-stream',
  'Content-Length': String(size),
  'Cache-Control': 'public, max-age=3600, no-transform',
  'X-Content-Type-Options': 'nosniff',
});

// A tool, an update, or a file of the website. Only names from the lists of
// this repository and of the admin page work, so this cannot be used to fetch
// anything else. Browsers save it, whatever it is: they never open it here.
async function download(request, env, kind, name) {
  const head = request.method === 'HEAD';
  const r = await ask(() => theStore(env), (store) => store.download(kind, name, request.headers.get('CF-Connecting-IP'), head));
  if (r.status) return text(r.status, r.text);
  const headers = {
    ...fileHeaders(r.size),
    ...((kind === 'files' || kind === 'test') && { 'Content-Disposition': 'attachment', 'Content-Security-Policy': "default-src 'none'; sandbox" }),
    ...(kind === 'test' && NO_STORE), // the next version has the same address
  };
  return new Response(head ? null : r.bytes, { headers });
}

// What the store says, or null when it takes too long. The pages for people
// can do without.
const soon = (answer) => Promise.race([answer, new Promise((done) => setTimeout(done, 2000, null))]).catch(() => null);

// The newest release, the newest beta and the download counter. When the store
// does not answer: what it said last.
let last = { release: null, beta: null, downloads: null };
async function front(env) {
  last = (await soon(ask(() => theStore(env), (store) => store.front()))) || last;
  return last;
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
async function button(request, env, name, branch) {
  const url = await soon(
    theStore(env).button(name, request.headers.get('CF-Connecting-IP'), isDownload(request), request.method === 'GET', branch));
  return new Response(null, { status: 302, headers: { Location: url || latest(name), ...NO_STORE } });
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    const path = url.pathname;
    const get = request.method === 'GET' || request.method === 'HEAD';
    try {
      if (path === '/box') return await box(request, env);
      const file = /^\/(tools|update|files)\/([A-Za-z0-9][A-Za-z0-9._+\-/]{0,80})$/.exec(path);
      if (file && get) return await download(request, env, file[1] === 'update' ? 'updates' : file[1], file[2]);
      if (path === '/key' && get) return text(200, await ask(() => theStore(env), (store) => store.publicKey()));
      if (path === '/sign-key' && get) return text(200, await ask(() => theStore(env), (store) => store.signKey()));
      if (isOld(path, request))
        return Response.json({ ok: false, error: 'This server only takes encrypted messages. Please update DS Medic.' },
          { status: 426, headers: NO_STORE });
      // Pages for people: only over https (a DS never opens them).
      const local = url.hostname === '127.0.0.1' || url.hostname === 'localhost';
      if (url.protocol === 'http:' && !local) {
        url.protocol = 'https:';
        return Response.redirect(url.toString(), get ? 301 : 303);
      }
      if (path === '/admin' || path.startsWith('/admin/')) return await theStore(env).fetch(request);
      const tester = /^\/test\/([0-9a-f]{24})(?:\/([\w.-]{1,40}))?$/.exec(path);
      if (tester && get) {
        const [, code, name] = tester;
        if (name) return await download(request, env, 'test', `${code}/${name}`);
        const t = await ask(() => theStore(env), (store) => store.testPage(code));
        return t ? testPage(path, t.release) : notFound();
      }
      if (path === '/feedback' && get) return feedbackPage(url, await soon(ask(() => theStore(env), (store) => store.takesFeedback())));
      if (path === '/feedback' && request.method === 'POST')
        return await sendFeedback(request, url, (typed) => ask(() => theStore(env), (store) => store.siteFeedback(typed, request.headers.get('CF-Connecting-IP'))));
      if (get && path === LOOK_URL) return lookStyle(request);
      const [, look] = /^\/look\/(dark|light)$/.exec(path) || [];
      if (look && request.method === 'POST') return chooseLook(request, url, look);
      if (get && path === '/') return home(url.origin, await front(env));
      if (get && path === '/downloads.svg') return counterPicture((await front(env)).downloads);
      if (get && path === '/beta') return betaPage((await front(env)).beta);
      const [, beta, wanted] = /^\/get\/(beta\/)?(\w+\.nds)$/.exec(path) || [];
      if (get && Object.hasOwn(BUTTONS, wanted)) return await button(request, env, wanted, beta ? 'beta' : 'main');
      if (get && Object.hasOwn(PAGES, path)) return PAGES[path](url.origin);
      return notFound();
    } catch {
      return text(503, 'The server has a problem. Try again later.');
    }
  },
};
