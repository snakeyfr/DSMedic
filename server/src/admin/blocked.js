// DS Medic server, private pages: the consoles that cannot use the server.
// SPDX-License-Identifier: MIT
import { refuse } from '../shared/check.js';
import { html } from '../shared/html.js';
import { block, blockedLine, unblock } from '../store/blocked.js';
import { ago, button, field, form, show, table, whoField } from './pieces.js';
import { whichConsole } from './testers.js';

function listPage(c) {
  const rows = c.store.db.all('SELECT * FROM blocked ORDER BY at DESC, who').map((x) => [
    html`<a href="/admin/reports?q=${x.who}"><code>${x.who}</code></a>`, html`<span class="said">${x.why || '-'}</span>`, ago(x.at, c.now),
    x.tried ? html`${ago(x.tried, c.now)} <span class="quiet more">${x.version}</span>` : html`<span class="quiet">not yet</span>`,
    button(c, 'unblock', 'Unblock', { who: x.who }, 'small plain')]);
  return show('Blocked', html`<h1>Blocked consoles</h1>
<p>A console on this list cannot use the server. It takes no reports from it, and unlocks no features and test versions.</p>
<ul>
<li><b>DS Medic 1.4.1 and newer</b> also stops asking the server for updates, tips and tools, and sends no feedback. It learns that it is
blocked the first time it goes online, if <b>Unlocked features</b> is on in its settings.</li>
<li><b>DS Medic 1.4.0 and older</b> does not say which console asks for those, so they still work there.</li>
<li>The checks and repairs work without the server, and nobody can block them.</li>
</ul>
<h2>Block a console</h2>
${form(c, 'block', html`
${whoField(c)}
${field(c, 'why', 'Why', { maxlength: 200, autocomplete: 'off', hint: 'Only you see it.' })}
<button class="bad">Block</button>
<p class="quiet"><b>DSi and DSi XL:</b> the serial number on the label. <b>DS and DS Lite:</b> the DS Medic ID, which is in their reports. It belongs
to a console and its memory card, so with another card the same console is a new one. Each report has a <b>Block</b> button, too.</p>`, 'card form')}
<h2>On the list</h2>
${table(['Console', 'Why', 'Blocked', 'Last tried', ''], rows, 'Nobody is blocked.')}`, { ...c, here: '/blocked' });
}

export const pages = { '/blocked': listPage };
export const actions = {
  async block({ store, get, now }) {
    const who = whichConsole(store, get('who'));
    if (blockedLine(store, who)) return { to: '/admin/blocked', text: `${who} is blocked already.` };
    await block(store, who, get('why').slice(0, 200), now);
    store.db.did(`Blocked ${who}`, now);
    return { to: '/admin/blocked', text: `${who} is blocked from now on.` };
  },
  unblock({ store, get, now, back }) {
    const who = get('who');
    if (!blockedLine(store, who)) refuse(`${who} is not blocked any more.`);
    unblock(store, who);
    store.db.did(`Unblocked ${who}`, now);
    return { to: back('/admin/blocked'), text: `${who} can use the server again.` };
  },
};
