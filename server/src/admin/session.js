// DS Medic server - signing in to the private pages.
//
// Only for whoever knows ADMIN_PASSWORD, which is a secret in the Cloudflare
// dashboard and is not known to this code or the repository.
// SPDX-License-Identifier: MIT
import { concat, digest, hex, same, utf8 } from '../shared/bytes.js';
import { refuse } from '../shared/check.js';
import { html } from '../shared/html.js';
import { HOUR } from '../shared/limits.js';
import { GUIDE, show } from './pieces.js';

const COOKIE = '__Host-dsmedic';
export const SESSION = 12 * HOUR;

async function hmac(key, text) {
  const k = await crypto.subtle.importKey('raw', key, { name: 'HMAC', hash: 'SHA-256' }, false, ['sign']);
  return hex(new Uint8Array(await crypto.subtle.sign('HMAC', k, utf8(text))));
}

// A key that changes with the password: a new one signs everybody out.
const adminKey = (store) =>
  digest('SHA-256', concat(utf8('DSMedic admin v1'), store.seed().seed, utf8(store.env.ADMIN_PASSWORD)));

const cookie = (value, age) => `${COOKIE}=${value}; Path=/; Max-Age=${age}; Secure; HttpOnly; SameSite=Strict`;

// The headers that sign somebody in, and out.
export async function signIn(store, now) {
  const start = `${now}.${hex(crypto.getRandomValues(new Uint8Array(16)))}`;
  const session = `${start}.${await hmac(await adminKey(store), 'session ' + start)}`;
  return { 'Set-Cookie': cookie(session, SESSION / 1000) };
}
export const signOut = { 'Set-Cookie': cookie('', 0) };

// The session's own form token, or null when nobody is signed in.
export async function checkSession(store, request, now) {
  const m = new RegExp(`(?:^|;\\s*)${COOKIE}=(\\d{13})\\.([0-9a-f]{32})\\.([0-9a-f]{64})(?:;|$)`).exec(
    request.headers.get('Cookie') || '');
  if (!m) return null;
  const at = Number(m[1]);
  if (at > now || now - at > SESSION || at < Number(store.db.meta('signed_out_before') || 0)) return null;
  const key = await adminKey(store);
  if (!same(utf8(m[3]), utf8(await hmac(key, `session ${m[1]}.${m[2]}`)))) return null;
  return hmac(key, `form ${m[1]}.${m[2]}`);
}

// Refuses when the form does not have the right password. Wrong ones are
// limited, and the overview tells how many there were.
export async function checkPassword(store, form, address, now) {
  if (!store.limiter.take('login', address, now)) refuse('Too many tries. Wait 15 minutes.', 429);
  const both = [String(form.get('password') || ''), store.env.ADMIN_PASSWORD];
  const [given, wanted] = await Promise.all(both.map((x) => digest('SHA-256', utf8(x))));
  if (!same(given, wanted)) {
    store.db.wrong('password');
    refuse('That is not the password.', 403);
  }
  store.limiter.giveBack('login', address);
}

export function loginPage(message, status = 200) {
  return show('Sign in', html`<h1>Admin</h1>
${message && html`<p class="note bad">${message}</p>`}
<form method="post" action="/admin/login" class="card login">
<label for="pw">Password</label>
<input id="pw" name="password" type="password" autocomplete="current-password" maxlength="200" required autofocus>
<button>Sign in</button>
</form>
<p class="quiet">For the people who run DS Medic. Looking for the app? It is on the <a href="/">home page</a>.</p>`, { status });
}

export function setupPage(problem) {
  return show('Set up', html`<h1>The admin page is off</h1>
<p>${problem}</p>
<ol>
<li>In the Cloudflare dashboard open <b>Workers &amp; Pages</b>, then this Worker, then <b>Settings</b>.</li>
<li>Under <b>Variables and Secrets</b> choose <b>Add</b>, type <b>Secret</b>, name <code>ADMIN_PASSWORD</code>.</li>
<li>Use a long password that you use nowhere else (12 characters or more), then deploy.</li>
</ol>
<p>Everything else on this server works without it. More in the <a href="${GUIDE}">setup guide</a>.</p>`, { status: 503 });
}
