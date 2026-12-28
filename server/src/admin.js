// DS Medic server - the private pages: signing in, and what their buttons do.
// panel.js has the pages themselves.
//
// Only for whoever knows ADMIN_PASSWORD, which is a secret in the Cloudflare
// dashboard and is not known to this code or the repository. Every change
// needs a POST with the form's token, from this site itself. What consoles
// will install needs the password once more.
// SPDX-License-Identifier: MIT
import { block, blockedLine, unblock } from './blocked.js';
import { concat, digest, hex, readBytes, same, utf8 } from './bytes.js';
import { IN, OUT, setCard } from './cards.js';
import { Refused, passwordProblem } from './check.js';
import { senderOf, whoIs } from './consoles.js';
import { copyOf } from './copies.js';
import { addFile, removeFile, removeNews, removeTip, saveNews, saveTip } from './extras.js';
import { fields, fromHere, pageBefore } from './forms.js';
import { html } from './html.js';
import { DAY, HOUR, LIMITS, SWITCHES, addressKey } from './limits.js';
import * as pages from './panel.js';
import { WHO, addFiles, addFromGitHub, giveTo, newOnGitHub, removeVersion, setNotes } from './pushed.js';
import { updates } from './lists.js';
import { buildNames, missingFrom } from './rom.js';
import { FEATURES, STATES, changeTester, newLink, putTester, removeTester } from './testers.js';

const COOKIE = '__Host-dsmedic';
const SESSION = 12 * HOUR;
const FORM = 32 * 1024; // bytes of a form without files
const { PRIVATE, show } = pages;

// ---- signing in --------------------------------------------------------------------------------

async function hmac(key, text) {
  const k = await crypto.subtle.importKey('raw', key, { name: 'HMAC', hash: 'SHA-256' }, false, ['sign']);
  return hex(new Uint8Array(await crypto.subtle.sign('HMAC', k, utf8(text))));
}

// A key that changes with the password: a new one signs everybody out.
const adminKey = (store) =>
  digest('SHA-256', concat(utf8('DSMedic admin v1'), store.seed().seed, utf8(store.env.ADMIN_PASSWORD)));

async function makeSession(store, now) {
  const start = `${now}.${hex(crypto.getRandomValues(new Uint8Array(16)))}`;
  return `${start}.${await hmac(await adminKey(store), 'session ' + start)}`;
}

// The session's own form token, or null when nobody is signed in.
async function checkSession(store, request, now) {
  const m = new RegExp(`(?:^|;\\s*)${COOKIE}=(\\d{13})\\.([0-9a-f]{32})\\.([0-9a-f]{64})(?:;|$)`).exec(
    request.headers.get('Cookie') || '');
  if (!m) return null;
  const at = Number(m[1]);
  if (at > now || now - at > SESSION || at < Number(store.meta('signed_out_before') || 0)) return null;
  const key = await adminKey(store);
  if (!same(utf8(m[3]), utf8(await hmac(key, `session ${m[1]}.${m[2]}`)))) return null;
  return hmac(key, `form ${m[1]}.${m[2]}`);
}

const cookie = (value, age) => `${COOKIE}=${value}; Path=/; Max-Age=${age}; Secure; HttpOnly; SameSite=Strict`;

// Whether the form has the right password. Wrong ones are limited, and the
// overview tells how many there were.
async function checkPassword(store, form, address, now) {
  if (!store.limiter.take('login', address, now)) throw new Refused(429, 'Too many tries. Wait 15 minutes.');
  const [given, wanted] = await Promise.all([String(form.get('password') || ''), store.env.ADMIN_PASSWORD].map((x) => digest('SHA-256', utf8(x))));
  if (!same(given, wanted)) {
    store.wrong('password');
    throw new Refused(403, 'That is not the password.');
  }
  store.limiter.giveBack('login', address);
}

// ---- requests ----------------------------------------------------------------------------------

const go = (where, headers = {}) => new Response(null, { status: 303, headers: { Location: where, ...PRIVATE, ...headers } });

// The fields of a form with files, or null when it is too big (forms.js reads
// the others).
async function filesAndFields(request) {
  const most = LIMITS.ownFile + FORM;
  const bytes = Number(request.headers.get('Content-Length')) > most ? null : await readBytes(request, most);
  if (!bytes) return null;
  return new Response(bytes, { headers: { 'Content-Type': request.headers.get('Content-Type') || '' } }).formData().catch(() => new FormData());
}

const tooBig = (c) => show('Too big', html`<h1>Too big</h1><p>That is more than ${LIMITS.ownFile / 1024 / 1024} MB, or more text than fits here.
<a href="/admin">Go to the overview</a></p>`, { ...c, status: 413 });

// The page that a form was on, when the browser says it: only ever one of the
// private pages of this site.
function backTo(request, url, or) {
  const from = pageBefore(request, url);
  return from && /^\/admin(\/|$)/.test(from.pathname) && from.pathname !== '/admin/login' ? from.pathname + from.search : or;
}

const PAGES = {
  '': pages.overview, '/reports': pages.reportList, '/feedback': pages.feedbackPage, '/testers': pages.testersPage, '/blocked': pages.blockedPage, '/updates': pages.updatesPage,
  '/website': pages.newsPage, '/website/files': pages.filesPage, '/website/tips': pages.tipsPage, '/data': pages.dataPage, '/settings': pages.settingsPage,
};
const ONE = { reports: pages.reportPage, testers: pages.testerPage, updates: pages.versionPage };

export async function admin(store, request) {
  const url = new URL(request.url);
  const path = url.pathname.replace(/\/+$/, '').slice('/admin'.length);
  const now = Date.now();
  const address = addressKey(request.headers.get('CF-Connecting-IP'));
  const problem = passwordProblem(store.env.ADMIN_PASSWORD);
  if (problem) return pages.setupPage(problem);
  const post = request.method === 'POST';
  if (!post && request.method !== 'GET') return new Response(null, { status: 405, headers: { Allow: 'GET, POST', ...PRIVATE } });
  if (post && !fromHere(request, url)) return show('Refused', html`<h1>Refused</h1><p>This came from another site.</p>`, { status: 403 });

  if (path === '/login' && post) {
    const form = await fields(request, 4096);
    if (!form) return tooBig({});
    try {
      await checkPassword(store, form, address, now);
    } catch (e) {
      if (e instanceof Refused) return pages.loginPage(e.message, e.status);
      throw e;
    }
    store.did('Signed in', now);
    return go('/admin', { 'Set-Cookie': cookie(await makeSession(store, now), SESSION / 1000) });
  }
  const token = await checkSession(store, request, now);
  if (path === '/login') return token ? go('/admin') : pages.loginPage();
  if (!token) return post ? pages.loginPage('Sign in again: that took too long.', 403) : go('/admin/login');
  const c = { store, token, url, now };

  if (!post) {
    store.writeTally(now);
    if (path === '' || path.startsWith('/updates')) await store.freshen(now, true); // new on GitHub?
    c.said = store.said.get(token);
    store.said.delete(token);
    if (Object.hasOwn(PAGES, path)) return PAGES[path](c);
    const [, kind, which] = /^\/([a-z]+)\/([A-Za-z0-9.-]{1,40})$/.exec(path) || [];
    return Object.hasOwn(ONE, kind) ? ONE[kind](c, which) : pages.notHere(c);
  }

  if (path !== '/do' && path !== '/upload') return new Response(null, { status: 405, headers: PRIVATE });
  const form = path === '/do' ? await fields(request, FORM) : await filesAndFields(request);
  if (!form) return tooBig(c);
  if (!same(utf8(String(form.get('token') || '')), utf8(token))) return show('Refused', html`<h1>Refused</h1><p>Open the page again and retry.</p>`, { ...c, status: 403 });
  const back = (or) => backTo(request, url, or);
  let done;
  try {
    done = await (path === '/do' ? act : upload)(store, form, { address, now, back });
  } catch (e) {
    if (!(e instanceof Refused)) throw e;
    // the same page again, with what was typed
    const values = Object.fromEntries([...form].filter(([k, v]) => typeof v === 'string' && !['token', 'act', 'what', 'password'].includes(k)));
    done = { to: back('/admin'), text: e.message, bad: true, values };
  }
  if (!done) return show('Not done', html`<h1>That did not work</h1><p>The server does not know this action.</p>`, { ...c, status: 400 });
  if (done instanceof Response) return done;
  if (store.said.size > 20) store.said.clear(); // nobody came to read them
  if (done.text) store.said.set(token, done);
  return go(done.to);
}

// ---- what the buttons do -----------------------------------------------------------------------
//
// Each one returns the page to go to and what to say there, or a Response. A
// Refused goes back to the form.

const many = (n, one, more = one + 's') => `${n.toLocaleString('en-US')} ${n === 1 ? one : more}`;
const read = (form) => (k) => String(form.get(k) ?? '').replace(/\r\n/g, '\n').trim();

async function act(store, form, { address, now, back }) {
  const get = read(form);
  const id = get('id');
  const version = get('version');
  const refuse = (why) => {
    throw new Refused(400, why);
  };
  // the console that was typed or chosen
  const whichConsole = () => whoIs(store, get('who')) || refuse(`${get('who') ? `"${get('who')}" is not` : 'Type'} a serial number like TW1234567890, a DS Medic ID like 1A2B-3C4D-5E6F-7081, or the ID of a report that is still here.`);
  switch (get('act')) {
    // ---- testers
    case 'tester-add': {
      const who = whichConsole();
      const name = get('name').slice(0, 60);
      if (blockedLine(store, who)) refuse(`${who} is blocked. Unblock it first, under Blocked.`);
      if (store.one('SELECT 1 AS x FROM testers WHERE who = ?', who)) return { to: '/admin/testers/' + who, text: `${who} is on the list already.` };
      await putTester(store, who, name, now, senderOf(store, get('who').toUpperCase())?.device);
      store.did(`Added the tester ${name || who}`, now);
      return { to: back('/admin/testers'), text: `${name || who} is a tester now. The console gets its features the next time it goes online. DS Medic 1.3.2 and older cannot: send its owner the address of the download page, which you find when you open the tester.` };
    }
    case 'tester-link': {
      const who = get('who');
      const t = store.one('SELECT name FROM testers WHERE who = ?', who);
      if (!t) refuse(`${who} is not on the list any more.`);
      newLink(store, who);
      store.did(`Made a new download page for ${t.name || who}`, now);
      return { to: `/admin/testers/${who}#page`, text: 'Here is the new address. The old one does not work any more.' };
    }
    case 'tester-save': {
      const who = get('who');
      const gets = get('all') === '1' ? null : form.getAll('gets').filter((x) => Object.hasOwn(FEATURES, x));
      const name = get('name').slice(0, 60);
      if (!changeTester(store, who, name, gets)) refuse(`${who} is not on the list any more.`);
      store.did(`Changed the tester ${name || who}`, now);
      return { to: '/admin/testers', text: `Saved. ${name || who} gets the change the next time the console goes online.` };
    }
    case 'tester-remove': {
      const who = get('who');
      const t = store.one('SELECT name FROM testers WHERE who = ?', who);
      if (!t) refuse(`${who} is not on the list any more.`);
      removeTester(store, who);
      store.did(`Took the tester ${t.name || who} off the list`, now);
      return { to: '/admin/testers', text: `${t.name || who} is off the list. The console loses its features the next time it goes online.` };
    }
    case 'card-in':
    case 'card-out': {
      const [who, device, yes] = [get('who'), get('device'), get('act') === 'card-in'];
      const t = store.one('SELECT name FROM testers WHERE who = ?', who);
      if (!t || !setCard(store, who, device, yes ? IN : OUT)) refuse(`${device} is not on the list any more.`);
      store.did(`${yes ? 'Let' : 'Kept'} ${device} ${yes ? 'in' : 'out'}, with the serial number of ${t.name || who}`, now);
      return { to: `/admin/testers/${who}#cards`, text: `${device} ${yes ? 'is let in. It gets the features' : 'gets nothing any more. It loses its features'} the next time it goes online.` };
    }
    // ---- blocked consoles
    case 'block': {
      const who = whichConsole();
      if (blockedLine(store, who)) return { to: '/admin/blocked', text: `${who} is blocked already.` };
      await block(store, who, get('why').slice(0, 200), now);
      store.did(`Blocked ${who}`, now);
      return { to: '/admin/blocked', text: `${who} is blocked from now on.` };
    }
    case 'unblock': {
      const who = get('who');
      if (!blockedLine(store, who)) refuse(`${who} is not blocked any more.`);
      unblock(store, who);
      store.did(`Unblocked ${who}`, now);
      return { to: back('/admin/blocked'), text: `${who} can use the server again.` };
    }
    case 'feature': {
      const to = get('to');
      if (!Object.hasOwn(FEATURES, id) || !Object.hasOwn(STATES, to) || !pages.statesOf(FEATURES[id]).includes(to)) break;
      store.setMeta('feature.' + id, to);
      store.did(`${FEATURES[id].name}: ${STATES[to]}`, now);
      const who = { off: 'nobody gets it', testers: 'testers get it', beta: 'testers and everyone on Beta get it', all: 'everyone gets it' }[to];
      return { to: '/admin/testers#features', text: `${FEATURES[id].name}: ${who} from now on.` };
    }

    // ---- updates
    case 'look': {
      await store.forgetReleases();
      await store.look(now);
      const [found, out] = [newOnGitHub(store).map((x) => x.tag).join(' and '), store.newest('tester')?.version];
      return { to: '/admin/updates', text: found ? `New on GitHub: ${found}.` : out ? `Nothing newer than ${out} is on GitHub.` : 'There is no version on GitHub, or it did not answer.' };
    }
    case 'version-github': {
      const v = await addFromGitHub(store, get('tag'), now);
      store.did(`Took DS Medic ${v} from GitHub`, now);
      return { to: '/admin/updates/' + v, text: `DS Medic ${v} is here. Say what is new and choose who gets it.` };
    }
    case 'version': {
      const to = get('to');
      if (to !== 'save' && (to === 'nobody' || !Object.hasOwn(WHO, to))) break;
      setNotes(store, version, get('notes'));
      if (to === 'save') return { to: '/admin/updates/' + version, text: 'Saved.' };
      await checkPassword(store, form, address, now);
      giveTo(store, version, to, now);
      store.did(`Pushed DS Medic ${version} to ${WHO[to]}`, now);
      const where = { testers: ': testers find it in the app under More > Updates', beta: ', in the app and on the website', everyone: ', in the app and on the website' }[to];
      return { to: '/admin/updates', text: `DS Medic ${version} is on ${WHO[to]} now${where}.` };
    }
    case 'version-again':
      await checkPassword(store, form, address, now);
      giveTo(store, version, updates.find((u) => u.version === version)?.who || 'everyone', now);
      store.did(`Gave out DS Medic ${version} again`, now);
      return { to: '/admin/updates', text: `DS Medic ${version} is out again.` };
    case 'version-back': {
      giveTo(store, version, 'nobody', now);
      store.did(`Took back DS Medic ${version}`, now);
      const next = store.newest()?.version;
      return { to: '/admin/updates', text: `DS Medic ${version} is taken back. ${next ? `Main has ${next} now.` : 'There is no version on Main now.'}` };
    }
    case 'version-delete':
      removeVersion(store, version);
      store.did(`Deleted DS Medic ${version} here`, now);
      return { to: '/admin/updates', text: `DS Medic ${version} is deleted here.` };

    // ---- the website
    case 'news-save':
      saveNews(store, { id, title: get('title'), text: get('text'), site: get('site') === '1', app: get('app') }, now);
      store.did(`${id ? 'Changed' : 'Published'} the news "${get('title').slice(0, 60)}"`, now);
      return { to: '/admin/website', text: id ? 'Saved.' : 'Published.' };
    case 'news-delete':
      removeNews(store, id);
      store.did('Deleted news', now);
      return { to: '/admin/website', text: 'Deleted.' };
    case 'tip-save':
      saveTip(store, { id, section: get('section'), words: get('words'), title: get('title'), text: get('text') }, now);
      store.did(`${id ? 'Changed' : 'Added'} the tip "${get('title').slice(0, 60)}"`, now);
      return { to: '/admin/website/tips', text: 'Saved. Consoles get it with "Check online for fixes" in Repair Mode.' };
    case 'tip-delete':
      removeTip(store, id);
      store.did('Deleted a tip', now);
      return { to: '/admin/website/tips', text: 'Deleted.' };
    case 'file-delete':
      removeFile(store, get('name'));
      store.did(`Deleted the file ${get('name')}`, now);
      return { to: '/admin/website/files', text: 'Deleted.' };

    // ---- reports and feedback
    case 'delete-report':
      store.deleteReports('id = ?', id);
      store.did('Deleted a report', now);
      return { to: '/admin/reports', text: `Deleted ${id}.` };
    case 'delete-chosen': {
      const ids = form.getAll('id').slice(0, 100);
      if (!ids.length) refuse('Tick the reports first that you want to delete.');
      const n = ids.reduce((sum, x) => sum + store.deleteReports('id = ?', x), 0);
      store.did(`Deleted ${many(n, 'report')}`, now);
      return { to: back('/admin/reports'), text: `Deleted ${many(n, 'report')}.` };
    }
    case 'delete-console': {
      const n = store.deleteReports('device = ?', get('device'));
      store.did(`Deleted all ${many(n, 'report')} of a console`, now);
      return { to: '/admin/reports', text: `Deleted ${many(n, 'report')}.` };
    }
    case 'delete-feedback':
      store.sql.exec('DELETE FROM feedback WHERE id = ?', id);
      store.did('Deleted a feedback message', now);
      return { to: back('/admin/feedback'), text: `Deleted ${id}.` };
    case 'delete-site-feedback': {
      if (get('sure') !== 'DELETE') refuse('Nothing was deleted: type DELETE in capital letters.');
      const { n } = store.one(`SELECT count(*) AS n FROM feedback WHERE ${pages.FROM_SITE}`);
      store.sql.exec(`DELETE FROM feedback WHERE ${pages.FROM_SITE}`);
      store.did(`Deleted ${many(n, 'message')} from the website`, now);
      return { to: '/admin/feedback', text: `Deleted ${many(n, 'message')} from the website.` };
    }

    // ---- data and settings
    case 'delete-old': {
      const days = Number(get('days'));
      if (!Number.isInteger(days) || days < 1 || days > LIMITS.keepDays) refuse('That is not a number of days.');
      const n = store.deleteReports('at < ?', now - days * DAY);
      store.sql.exec('DELETE FROM feedback WHERE at < ?', now - days * DAY);
      store.did(`Deleted reports and feedback older than ${days} days`, now);
      return { to: '/admin/data', text: `Deleted ${many(n, 'report')} older than ${days} days, and the feedback from then.` };
    }
    case 'delete-all': {
      if (get('sure') !== 'DELETE') refuse('Nothing was deleted: type DELETE in capital letters.');
      const n = store.deleteReports('1 = 1');
      store.sql.exec('DELETE FROM feedback');
      store.did('Deleted all reports and all feedback', now);
      return { to: '/admin/data', text: `Deleted all ${many(n, 'report')} and all feedback.` };
    }
    case 'export': {
      const copy = copyOf(store, get('what'), get('as'), now);
      if (copy) store.did(`Downloaded a copy of the ${get('what') === 'blocked' ? 'blocked consoles' : get('what')}`, now);
      return copy && attachment(...copy);
    }
    case 'switch':
      if (!Object.hasOwn(SWITCHES, get('name'))) break;
      store.setMeta('on.' + get('name'), get('to') === '1' ? '1' : '0');
      store.stocked = false; // files are only fetched for what is on
      store.did(`${SWITCHES[get('name')]}: ${get('to') === '1' ? 'on' : 'off'}`, now);
      return { to: '/admin/settings' };
    case 'key':
      await checkPassword(store, form, address, now);
      store.did("Downloaded the server's key", now);
      return attachment(`DS Medic server key - keep this private.

To put it back on a new server, add this as a secret named SERVER_SEED
(Cloudflare dashboard, this Worker, Settings, Variables and Secrets):

${hex(store.seed().seed)}

Its public key, which is built into the app:

${store.publicKey()}
`, 'dsmedic-server-key.txt', 'text/plain; charset=utf-8');
    case 'sign-out':
      return go('/admin/login', { 'Set-Cookie': cookie('', 0) });
    case 'sign-out-all':
      store.setMeta('signed_out_before', now + 1);
      store.did('Signed out everywhere', now);
      return go('/admin/login', { 'Set-Cookie': cookie('', 0) });
  }
  return null;
}

// Forms with files.
async function upload(store, form, { address, now }) {
  const get = read(form);
  const files = await Promise.all(form.getAll('files').filter((f) => typeof f !== 'string' && f.size > 0)
    .map(async (f) => ({ name: f.name, bytes: new Uint8Array(await f.arrayBuffer()) })));
  switch (get('what')) {
    case 'version': {
      const version = await addFiles(store, files, now);
      const { files: all } = pages.versionOf(store, version);
      store.did(`Uploaded DS Medic ${version}`, now);
      const missing = missingFrom(all);
      return {
        to: '/admin/updates/' + version,
        text: missing.length ? `DS Medic ${version} for ${buildNames(all.map((f) => f.edition))} is here. Still missing: ${buildNames(missing)}.`
          : `DS Medic ${version} is here, all three files. Say what is new and choose who gets it.`,
      };
    }
    case 'file': {
      const tool = get('tool') === '1' && { title: get('title'), about: get('about'), install: get('install'), console: get('console'), nand: get('nand') === '1' };
      if (tool) await checkPassword(store, form, address, now);
      const name = await addFile(store, { ...files[0], old: get('old'), about: get('about'), site: get('site') === '1', tool }, now);
      store.did(`Added the file ${name}`, now);
      return { to: '/admin/website/files', text: `${name} is online.` };
    }
  }
  return null;
}

const attachment = (body, name, type) =>
  new Response(body, {
    headers: { 'Content-Type': type, 'Content-Disposition': `attachment; filename="${name}"`, 'X-Content-Type-Options': 'nosniff', ...PRIVATE },
  });
