// DS Medic server - the private pages. Each part of the menu has its own file,
// with its pages and with what their buttons do:
//
//   pages     address below /admin -> page(c)
//   one       the same for /admin/<name>/<which> -> page(c, which)
//   actions   the act of a form -> what it does (below)
//   uploads   the same for forms with files
//
// Every change needs a POST with the form's token, from this site itself. What
// consoles will install needs the password once more.
// SPDX-License-Identifier: MIT
import { readBytes, same, utf8 } from '../shared/bytes.js';
import { Refused, passwordProblem } from '../shared/check.js';
import { fields, fromHere, pageBefore } from '../shared/forms.js';
import { html } from '../shared/html.js';
import { LIMITS, addressKey } from '../shared/limits.js';
import * as applicants from './applicants.js';
import * as blocked from './blocked.js';
import * as consoles from './consoles.js';
import * as data from './data.js';
import * as feedback from './feedback.js';
import * as insights from './insights.js';
import * as overview from './overview.js';
import { PRIVATE, notHere, show } from './pieces.js';
import * as reports from './reports.js';
import { checkPassword, checkSession, loginPage, setupPage, signIn, signOut } from './session.js';
import * as settings from './settings.js';
import * as testers from './testers.js';
import * as updates from './updates.js';
import * as website from './website.js';

const PARTS = [overview, reports, consoles, feedback, testers, applicants, blocked, updates, website, insights, data, settings];
const all = (kind) => Object.assign({}, ...PARTS.map((part) => part[kind]));
const [PAGES, ONE, ACTIONS, UPLOADS] = ['pages', 'one', 'actions', 'uploads'].map(all);
const own = (list, key) => (Object.hasOwn(list, key) ? list[key] : null);

const FORM = 32 * 1024; // bytes of a form without files

const go = (where, headers = {}) => new Response(null, { status: 303, headers: { Location: where, ...PRIVATE, ...headers } });
const refused = (why, c = {}) => show('Refused', html`<h1>Refused</h1><p>${why}</p>`, { ...c, status: 403 });
const tooBig = (c) => show('Too big', html`<h1>Too big</h1><p>That is more than ${LIMITS.ownFile / 1024 / 1024} MB, or more text than fits here.
<a href="/admin">Go to the overview</a></p>`, { ...c, status: 413 });

export async function admin(store, request) {
  const url = new URL(request.url);
  const path = url.pathname.replace(/\/+$/, '').slice('/admin'.length);
  const now = Date.now();
  const problem = passwordProblem(store.env.ADMIN_PASSWORD);
  if (problem) return setupPage(problem);
  const post = request.method === 'POST';
  if (!post && request.method !== 'GET') return new Response(null, { status: 405, headers: { Allow: 'GET, POST', ...PRIVATE } });
  if (post && !fromHere(request, url)) return refused('This came from another site.');
  if (path === '/login' && post) return login(store, request, now);

  const token = await checkSession(store, request, now);
  if (path === '/login') return token ? go('/admin') : loginPage();
  if (!token) return post ? loginPage('Sign in again: that took too long.', 403) : go('/admin/login');
  const c = { store, token, url, now };
  return post ? press(c, request, path) : look(c, path);
}

async function login(store, request, now) {
  const form = await fields(request, 4096);
  if (!form) return tooBig({});
  try {
    await checkPassword(store, form, addressKey(request.headers.get('CF-Connecting-IP')), now);
  } catch (e) {
    if (e instanceof Refused) return loginPage(e.message, e.status);
    throw e;
  }
  store.db.did('Signed in', now);
  return go('/admin', await signIn(store, now));
}

// ---- looking at a page ---------------------------------------------------------------------------

async function look(c, path) {
  const { store, token, now } = c;
  store.db.writeTally(now);
  if (path === '' || path.startsWith('/updates')) await store.releases.freshen(now, true); // new on GitHub?
  c.said = store.said.get(token);
  store.said.delete(token);
  const page = own(PAGES, path);
  const [, kind, which] = /^\/([a-z]+)\/([A-Za-z0-9.-]{1,40})$/.exec(path) || [];
  const one = own(ONE, kind);
  const answer = await (page ? page(c) : one ? one(c, which) : notHere(c));
  return typeof answer === 'string' ? go(answer) : answer; // a page can lead to another one
}

// ---- pressing a button ---------------------------------------------------------------------------
//
// What a button does gets { store, form, get, all, now, back, password }:
//   get(name)      a field, all(name) every one with this name
//   back(or)       the page that the form was on, or this one
//   password()     refuses when the form does not have the right password
// It returns the page to go to and what to say there, { to, text }, or a
// Response. A Refused leads back to the form, with what was typed.

// The fields of a form with files, or null when it is too big.
async function filesAndFields(request) {
  const most = LIMITS.ownFile + FORM;
  const bytes = Number(request.headers.get('Content-Length')) > most ? null : await readBytes(request, most);
  if (!bytes) return null;
  return new Response(bytes, { headers: { 'Content-Type': request.headers.get('Content-Type') || '' } }).formData().catch(() => new FormData());
}
const filesOf = (form) => Promise.all(form.getAll('files').filter((f) => typeof f !== 'string' && f.size > 0)
  .map(async (f) => ({ name: f.name, bytes: new Uint8Array(await f.arrayBuffer()) })));

// The page that a form was on, when the browser says it: only ever one of the
// private pages of this site.
function backTo(request, url, or) {
  const from = pageBefore(request, url);
  return from && /^\/admin(\/|$)/.test(from.pathname) && from.pathname !== '/admin/login' ? from.pathname + from.search : or;
}

async function press(c, request, path) {
  const { store, token, url, now } = c;
  const files = path === '/upload';
  if (path !== '/do' && !files) return new Response(null, { status: 405, headers: PRIVATE });
  const form = files ? await filesAndFields(request) : await fields(request, FORM);
  if (!form) return tooBig(c);
  if (!same(utf8(String(form.get('token') || '')), utf8(token))) return refused('Open the page again and retry.', c);
  const run = files ? own(UPLOADS, String(form.get('what'))) : own(ACTIONS, String(form.get('act')));
  const back = (or) => backTo(request, url, or);
  let done = null;
  try {
    done = run && await run({
      store, form, now, back,
      get: (k) => String(form.get(k) ?? '').replace(/\r\n/g, '\n').trim(),
      all: (k) => form.getAll(k).map(String),
      password: () => checkPassword(store, form, addressKey(request.headers.get('CF-Connecting-IP')), now),
      files: files && await filesOf(form),
    });
  } catch (e) {
    if (!(e instanceof Refused)) throw e;
    const kept = [...form].filter(([k, v]) => typeof v === 'string' && !['token', 'act', 'what', 'password'].includes(k));
    done = { to: back('/admin'), text: e.message, bad: true, values: Object.fromEntries(kept) };
  }
  if (!done) return show('Not done', html`<h1>That did not work</h1><p>The server does not know this action.</p>`, { ...c, status: 400 });
  if (done instanceof Response) return done;
  if (store.said.size > 20) store.said.clear(); // nobody came to read them
  if (done.text) store.said.set(token, done);
  return go(done.to, done.signOut ? signOut : {});
}
