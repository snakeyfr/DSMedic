// DS Medic server, private pages: what the server does, its key, and signing out.
// SPDX-License-Identifier: MIT
import { hex } from '../shared/bytes.js';
import { html } from '../shared/html.js';
import { SWITCHES } from '../shared/limits.js';
import { attachment } from './data.js';
import { GUIDE, badge, button, form, show } from './pieces.js';
import * as selfcheck from './selfcheck.js';

const KEY_FROM = {
  secret: 'The key comes from the secret SERVER_SEED.',
  'bad-secret': 'SERVER_SEED is set but is not 64 hex digits, so it is not used.',
  storage: 'The server made the key itself and keeps it in its storage.',
};

function settingsPage(c) {
  const { store } = c;
  const line = ([k, name]) => {
    const on = store.db.on(k);
    return html`<div>${badge(on ? 'pass' : 'none', on ? 'ON' : 'OFF')} ${name} ${button(c, 'switch', on ? 'Turn off' : 'Turn on', { name: k, to: on ? '0' : '1' }, 'small plain')}</div>`;
  };
  return show('Settings', html`<h1>Settings</h1>
<h2>What the server does</h2>
<div class="card switches">${Object.entries(SWITCHES).map(line)}
<p class="quiet">While reports are off they wait on the consoles' cards. What testers can use is under <a href="/admin/testers#features">Testers</a>.</p></div>
<h2>Is everything all right?</h2>
<div class="card"><p>The server can check its database, key, signatures, files and lists.</p><a class="button" href="/admin/settings/check">Check the server</a></div>
<h2>The server's key</h2>
<div class="card"><p>DS Medic encrypts for this server's key, which is built into the app. If the server is ever deleted, the app
needs the same key again: keep a copy somewhere safe, and show it to nobody. With it, somebody could read what consoles send.</p>
<p class="quiet">Public key (not secret): <code>${store.publicKey()}</code><br>And the one for signatures: <code>${store.signKey()}</code><br>${KEY_FROM[store.seedFrom]}</p>
${form(c, 'key', html`<label for="again">Password again</label>
<input id="again" name="password" type="password" autocomplete="current-password" maxlength="200" required>
<button>Download the key</button>`, 'row')}</div>
<h2>Password and signing out</h2>
<div class="card"><p>You are signed in for 12 hours. The password is the secret <code>ADMIN_PASSWORD</code> of this Worker in the Cloudflare dashboard:
change it there, and everybody is signed out.</p>
${button(c, 'sign-out', 'Sign out')} ${button(c, 'sign-out-all', 'Sign out everywhere', {}, 'plain')}</div>
<p class="quiet">More in the <a href="${GUIDE}">guide</a>.</p>`, { ...c, here: '/settings' });
}

const keyFile = (store) => `DS Medic server key - keep this private.

To put it back on a new server, add this as a secret named SERVER_SEED
(Cloudflare dashboard, this Worker, Settings, Variables and Secrets):

${hex(store.seed().seed)}

Its public key, which is built into the app:

${store.publicKey()}
`;

export const pages = { '/settings': settingsPage, ...selfcheck.pages };
export const actions = {
  switch({ store, get, now }) {
    const [name, on] = [get('name'), get('to') === '1'];
    if (!Object.hasOwn(SWITCHES, name)) return null;
    store.db.setMeta('on.' + name, on ? '1' : '0');
    store.files.stocked = false; // files are only fetched for what is on
    store.db.did(`${SWITCHES[name]}: ${on ? 'on' : 'off'}`, now);
    return { to: '/admin/settings' };
  },
  async key({ store, now, password }) {
    await password();
    store.db.did("Downloaded the server's key", now);
    return attachment(keyFile(store), 'dsmedic-server-key.txt', 'text/plain; charset=utf-8');
  },
  'sign-out': () => ({ to: '/admin/login', signOut: true }),
  'sign-out-all'({ store, now }) {
    store.db.setMeta('signed_out_before', now + 1);
    store.db.did('Signed out everywhere', now);
    return { to: '/admin/login', signOut: true };
  },
};
