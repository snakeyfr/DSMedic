// DS Medic public server, a Cloudflare Worker.
//
// This file says which address does what. It only passes things on: the keys
// and the data are in one Durable Object (store/store.js). Nothing is logged.
//
//   shared/   small helpers, the limits, and what may be in a message
//   store/    everything that is kept, and what consoles are answered
//   site/     the pages for visitors
//   admin/    the private pages, only with the password
//
// PROTOCOL.md has what consoles send and get.
// SPDX-License-Identifier: MIT
import { ask } from './ask.js';
import { readBytes } from './shared/bytes.js';
import { LIMITS } from './shared/limits.js';
import { looksSealed } from './shared/seal.js';
import { applyPage, sendApplication } from './site/apply.js';
import { counterPicture } from './site/counter.js';
import { feedbackPage, sendFeedback } from './site/feedback.js';
import { home } from './site/home.js';
import { LOOK_URL, chooseLook, lookStyle } from './site/look.js';
import { ai, icon, notFound, privacy, robots, style } from './site/pages.js';
import { statusPage } from './site/status.js';
import { betaPage, testPage } from './site/testpage.js';
import { BUTTONS, latest } from './store/lists.js';
import { NO_UPDATES, cannotUpdate, versionIn } from './store/outdated.js';
import { Store } from './store/store.js';

export { Store };

const NO_STORE = { 'Cache-Control': 'no-store, no-transform' };
const text = (status, message, headers = {}) =>
  new Response(message + '\n', { status, headers: { 'Content-Type': 'text/plain; charset=utf-8', ...NO_STORE, ...headers } });

const theStore = (env) => env.STORE.get(env.STORE.idFromName('main'));
const askStore = (env, what) => ask(() => theStore(env), what);
const addressOf = (request) => request.headers.get('CF-Connecting-IP');
const versionOf = (request) => versionIn(request.headers.get('User-Agent')); // of the DS Medic that asks

// ---- for consoles --------------------------------------------------------------------------------

async function box({ request, env }) {
  if (request.method !== 'POST') return text(405, 'DS Medic sends its messages here.', { Allow: 'POST' });
  const bytes = await readBytes(request, LIMITS.box);
  if (!bytes) return text(413, 'Too large.');
  if (!looksSealed(bytes)) return text(421, 'This was not sealed for this server.'); // the store need not see it
  const r = await askStore(env, (store) => store.box(bytes, addressOf(request), versionOf(request)));
  if (!r.sealed) return text(r.status, r.text);
  return new Response(r.sealed, { headers: { 'Content-Type': 'application/octet-stream', ...NO_STORE } });
}

// A tool, an update, or a file of the website. Only names from the lists of
// this repository and of the admin page work, so this cannot be used to fetch
// anything else. Browsers save it, whatever it is: they never open it here.
async function download({ request, env }, kind, name) {
  if (kind === 'updates' && cannotUpdate(versionOf(request))) return text(403, NO_UPDATES);
  const head = request.method === 'HEAD';
  const r = await askStore(env, (store) => store.download(kind, name, addressOf(request), head));
  if (r.status) return text(r.status, r.text);
  const headers = {
    'Content-Type': 'application/octet-stream',
    'Content-Length': String(r.size),
    'Cache-Control': 'public, max-age=3600, no-transform',
    'X-Content-Type-Options': 'nosniff',
    ...((kind === 'files' || kind === 'test') && { 'Content-Disposition': 'attachment', 'Content-Security-Policy': "default-src 'none'; sandbox" }),
    ...(kind === 'test' && NO_STORE), // the next version has the same address
  };
  return new Response(head ? null : r.bytes, { headers });
}

const publicKey = async ({ env }) => text(200, await askStore(env, (store) => store.publicKey()));
const signKey = async ({ env }) => text(200, await askStore(env, (store) => store.signKey()));

// What versions before 1.3.0 ask for, without encryption. They sent JSON to
// /feedback, which is a form of the website now.
const tooOld = () => Response.json({ ok: false, error: 'This server only takes encrypted messages. Please update DS Medic.' }, { status: 426, headers: NO_STORE });
const isForm = (request) => /^application\/x-www-form-urlencoded/i.test(request.headers.get('Content-Type'));

// ---- for people ----------------------------------------------------------------------------------

// What the store says, or null when it takes too long. The pages for people
// can do without.
const soon = (answer) => Promise.race([answer, new Promise((done) => setTimeout(done, 2000, null))]).catch(() => null);

// The newest release, the newest beta and the download counter. When the store
// does not answer: what it said last.
let last = { release: null, beta: null, downloads: null };
async function front(env) {
  last = (await soon(askStore(env, (store) => store.front()))) || last;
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
async function button({ request, env }, beta, name) {
  if (!Object.hasOwn(BUTTONS, name)) return notFound();
  const branch = beta ? 'beta' : 'main';
  const url = await soon(theStore(env).button(name, addressOf(request), isDownload(request), request.method === 'GET', branch));
  return new Response(null, { status: 302, headers: { Location: url || latest(name), ...NO_STORE } });
}

// A tester's own page, and its files.
async function forTester(c, code, name) {
  if (name) return download(c, 'test', `${code}/${name}`);
  const t = await askStore(c.env, (store) => store.testPage(code));
  return t ? testPage(c.url.pathname, t.release) : notFound();
}

const feedback = async ({ url, env }) => feedbackPage(url, await soon(askStore(env, (store) => store.takesFeedback())));
const takeFeedback = ({ request, url, env }) =>
  sendFeedback(request, url, (typed) => askStore(env, (store) => store.siteFeedback(typed, addressOf(request))));

const apply = async ({ url, env }) => applyPage(url, await soon(askStore(env, (store) => store.takesApplications())));
const takeApplication = ({ request, url, env }) =>
  sendApplication(request, url, (typed) => askStore(env, (store) => store.application(typed, addressOf(request))));

// ---- which address does what ---------------------------------------------------------------------
//
// [methods, address, what it does]. The first one that fits counts. What is
// in brackets in an address goes to the function as well. GET means HEAD too.

const PLAIN = [ // DS consoles have no https, so these work without it as well
  ['*', /^\/box$/, box],
  ['GET', /^\/tools\/([A-Za-z0-9][\w.+\-/]{0,80})$/, (c, name) => download(c, 'tools', name)],
  ['GET', /^\/update\/([A-Za-z0-9][\w.+\-/]{0,80})$/, (c, name) => download(c, 'updates', name)],
  ['GET', /^\/files\/([A-Za-z0-9][\w.+\-/]{0,80})$/, (c, name) => download(c, 'files', name)],
  ['GET', /^\/key$/, publicKey],
  ['GET', /^\/sign-key$/, signKey],
  ['*', /^\/(?:upload|fixes\.txt|tools\.txt|update\.txt)$/, tooOld],
];

const PAGES = [
  ['*', /^\/admin(?:\/.*)?$/, ({ request, env }) => theStore(env).fetch(request)],
  ['GET', /^\/$/, async ({ url, env }) => home(url.origin, await front(env))],
  ['GET', /^\/beta$/, async ({ env }) => betaPage(await front(env))],
  ['GET', /^\/get\/(beta\/)?(\w+\.nds)$/, button],
  ['GET', /^\/test\/([0-9a-f]{24})(?:\/([\w.-]{1,40}))?$/, forTester],
  ['GET', /^\/feedback$/, feedback],
  ['POST', /^\/feedback$/, takeFeedback],
  ['GET', /^\/tester$/, apply],
  ['POST', /^\/tester$/, takeApplication],
  ['GET', /^\/status$/, async ({ env }) => statusPage(await soon(askStore(env, (store) => store.status())))],
  ['GET', /^\/downloads\.svg$/, async ({ env }) => counterPicture((await front(env)).downloads)],
  ['GET', /^\/privacy$/, privacy],
  ['GET', /^\/ai$/, ({ url }) => ai(url.origin)],
  ['GET', /^\/style\.css$/, style],
  ['GET', new RegExp(`^${LOOK_URL.replace('.', '\\.')}$`), ({ request }) => lookStyle(request)],
  ['POST', /^\/look\/(dark|light)$/, ({ request, url }, look) => chooseLook(request, url, look)],
  ['GET', /^\/icon\.svg$/, icon],
  ['GET', /^\/robots\.txt$/, robots],
];

function find(routes, method, path) {
  const as = method === 'HEAD' ? 'GET' : method;
  for (const [methods, address, run] of routes) {
    const found = (methods === '*' || methods === as) && address.exec(path);
    if (found) return (c) => run(c, ...found.slice(1));
  }
  return null;
}

async function answer(request, env) {
  const url = new URL(request.url);
  const c = { request, env, url };
  const { method } = request;
  if (url.pathname === '/feedback' && method === 'POST' && !isForm(request)) return tooOld();
  const plain = find(PLAIN, method, url.pathname);
  if (plain) return plain(c);
  // Pages for people: only over https (a DS never opens them).
  const local = url.hostname === '127.0.0.1' || url.hostname === 'localhost';
  if (url.protocol === 'http:' && !local) {
    url.protocol = 'https:';
    return Response.redirect(url.toString(), method === 'GET' || method === 'HEAD' ? 301 : 303);
  }
  const run = find(PAGES, method, url.pathname);
  return run ? run(c) : notFound();
}

export default {
  async fetch(request, env) {
    try {
      return await answer(request, env);
    } catch {
      return text(503, 'The server has a problem. Try again later.');
    }
  },
};
