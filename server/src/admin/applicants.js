// DS Medic server, private pages: people who would like to be testers, on top of the testers' list.
// SPDX-License-Identifier: MIT
import { html } from '../shared/html.js';
import { LIMITS } from '../shared/limits.js';
import { accept, applicants, decline, nameOfConsole, testerLineOf } from '../store/applicants.js';
import { isSerial } from '../store/consoles.js';
import { EDITIONS } from '../store/rom.js';
import { ago, button, many } from './pieces.js';
import { countOf } from './reports.js';

export const howManyAsk = (store) => store.db.one('SELECT count(*) AS n FROM applicants').n;

// One request. The console's page has it as well.
export function applicantCard(c, a) {
  const { store } = c;
  const [who, t] = [nameOfConsole(store, a), testerLineOf(store, a)];
  const reports = countOf(store, who);
  const about = [a.model, a.version && `DS Medic ${a.version}${a.edition ? ` (${EDITIONS[a.edition]?.name || a.edition})` : ''}`].filter(Boolean).join(', ');
  return html`<article class="card"><p><b>${a.name}</b> <span class="quiet">${ago(a.at, c.now)}, from the ${a.site ? 'website' : 'app'}</span></p>
<p class="said">${a.text}</p>
<p class="quiet">${about}<br>${isSerial(who) && html`Serial number <code>${who}</code>, `}DS Medic ID <code>${a.device}</code>, ${
  reports ? html`<a href="/admin/consoles/${who}">${many(reports, 'report')}</a>` : 'no reports yet'}</p>
${t && html`<p class="note">This serial number belongs to the tester <a href="/admin/testers/${t.who}">${t.name || t.who}</a> already. It can be the same person with another
memory card, or somebody who only knows the number. Ask them before you accept.</p>`}
<div class="choices">${button(c, 'applicant-yes', 'Accept', { device: a.device }, 'small')}${button(c, 'applicant-no', 'Decline', { device: a.device }, 'small bad')}</div></article>`;
}

export function applicantsPart(c) {
  const all = applicants(c.store);
  return html`<h2 id="requests">Requests${all.length > 0 && ` (${all.length})`}</h2>
${all.length ? html`<p>These people would like to be testers. Whatever you choose, the console gets a message about it the next time it goes online.</p>
${all.map((a) => applicantCard(c, a))}` : html`<p class="quiet">Nobody waits for an answer. People ask in the app, under <b>Settings</b> (from version 2.0 on), or on <a href="/tester">the website</a>.
A request that nobody answers is deleted after ${LIMITS.keepDays} days.${!c.store.db.on('applicants') && html` Right now, requests are turned off in <a href="/admin/settings">Settings</a>.`}</p>`}`;
}

const backTo = (back) => (/^\/admin\/consoles\//.test(back('')) ? back('') : '/admin/testers');

export const actions = {
  async 'applicant-yes'({ store, get, now, back }) {
    const t = await accept(store, get('device'), now);
    store.db.did(`Accepted the tester ${t.name || t.who}`, now);
    return { to: backTo(back), text: `${t.name || t.who} is a tester now. The console gets its features and a message the next time it goes online.` };
  },
  'applicant-no'({ store, get, now, back }) {
    const a = decline(store, get('device'), now);
    store.db.did(`Declined the request of ${a.name}`, now);
    return { to: backTo(back), text: `Declined. The console of ${a.name} gets a friendly message about it.` };
  },
};
