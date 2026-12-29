// DS Medic server, private pages: people who would like to be testers, on top of the testers' list.
// SPDX-License-Identifier: MIT
import { html } from '../shared/html.js';
import { LIMITS } from '../shared/limits.js';
import { accept, applicants, decline, nameOfConsole, testerLineOf, writeBack } from '../store/applicants.js';
import { isSerial } from '../store/consoles.js';
import { TEXT_ROOM, lettersTo } from '../store/letters.js';
import { EDITIONS } from '../store/rom.js';
import { ago, hidden, many } from './pieces.js';
import { countOf } from './reports.js';

// What to say to the person, with three buttons: all of them send it.
function answerForm(c, a) {
  const id = `words-${a.device}`;
  const was = c.said?.values?.device === a.device ? c.said.values.words : ''; // when it did not work
  return html`<form method="post" action="/admin/do" class="form">${hidden({ token: c.token, device: a.device })}
<p class="field"><label for="${id}">Your answer</label>
<textarea id="${id}" name="words" rows="3" maxlength="600">${was}</textarea>
<small>DS Medic shows it on their console. About ${TEXT_ROOM} characters fit. Left empty, Accept and Decline send a short friendly text by themselves.</small></p>
<div class="choices"><button name="act" value="applicant-yes" class="small">Accept</button><button name="act" value="applicant-reply" class="small plain">Only write back</button><button
name="act" value="applicant-no" class="small bad">Decline</button></div></form>`;
}

// One request. The console's page has it as well.
export function applicantCard(c, a) {
  const { store } = c;
  const [who, t] = [nameOfConsole(store, a), testerLineOf(store, a)];
  const reports = countOf(store, who);
  const letters = lettersTo(store, a.device).slice(0, 3).reverse(); // the last ones, the oldest first
  const about = [a.model, a.version && `DS Medic ${a.version}${a.edition ? ` (${EDITIONS[a.edition]?.name || a.edition})` : ''}`].filter(Boolean).join(', ');
  return html`<article class="card"><p><b>${a.name}</b> <span class="quiet">${ago(a.at, c.now)}, from the ${a.site ? 'website' : 'app'}</span></p>
<p class="said">${a.text}</p>
<p class="quiet">${about}<br>${isSerial(who) && html`Serial number <code>${who}</code>, `}DS Medic ID <code>${a.device}</code>, ${
  reports ? html`<a href="/admin/consoles/${who}">${many(reports, 'report')}</a>` : 'no reports yet'}</p>
${t && html`<p class="note">This serial number belongs to the tester <a href="/admin/testers/${t.who}">${t.name || t.who}</a> already. It can be the same person with another
memory card, or somebody who only knows the number. Ask them before you accept.</p>`}
${letters.map((x) => html`<div class="note"><b>You wrote</b> <span class="quiet">${ago(x.at, c.now)}, ${
  x.sent ? 'their console has it' : 'it waits until their console goes online'}</span><div class="said">${x.text}</div></div>`)}
${answerForm(c, a)}</article>`;
}

export function applicantsPart(c) {
  const all = applicants(c.store);
  return html`<h2 id="requests">Requests${all.length > 0 && ` (${all.length})`}</h2>
${all.length ? html`<p>These people would like to be testers. What you write goes to their console as a message, the next time it goes online. After <b>Only write
back</b> the request stays here, and their answer takes its place.</p>
${all.map((a) => applicantCard(c, a))}` : html`<p class="quiet">Nobody waits for an answer. People ask in the app, under <b>Settings</b> (from version 2.0 on), or on <a href="/tester">the website</a>.
A request that nobody answers is deleted after ${LIMITS.keepDays} days.${!c.store.db.on('applicants') && html` Right now, requests are turned off in <a href="/admin/settings">Settings</a>.`}</p>`}`;
}

const backTo = (back) => (/^\/admin\/consoles\//.test(back('')) ? back('') : '/admin/testers');

export const actions = {
  async 'applicant-yes'({ store, get, now, back }) {
    const t = await accept(store, get('device'), get('words'), now);
    store.db.did(`Accepted the tester ${t.name || t.who}`, now);
    return { to: backTo(back), text: `${t.name || t.who} is a tester now. The console gets its features and a message the next time it goes online.` };
  },
  'applicant-no'({ store, get, now, back }) {
    const a = decline(store, get('device'), get('words'), now);
    store.db.did(`Declined the request of ${a.name}`, now);
    return { to: backTo(back), text: `Declined. The console of ${a.name} gets a message about it.` };
  },
  'applicant-reply'({ store, get, now, back }) {
    const a = writeBack(store, get('device'), get('words'), now);
    store.db.did(`Wrote back to ${a.name}, who would like to be a tester`, now);
    return { to: backTo(back), text: `Sent. ${a.name} gets it the next time the console goes online. The request stays here until you accept or decline it.` };
  },
};
