// DS Medic server - the page that says whether the server works. For people
// whose console could not reach it.
// SPDX-License-Identifier: MIT
import { html, page } from '../shared/html.js';
import { FOOT, NAV, PROJECT } from './pages.js';

const state = (on) => html`<span class="badge ${on ? 'pass' : 'warn'}">${on ? 'Works' : 'Paused'}</span>`;

const rows = (s) => [
  ['Updates for DS Medic', s.updates, [s.main && `Main has ${s.main}`, s.beta && `Beta has ${s.beta}`].filter(Boolean).join(', ')],
  ['Files for Install Tools', s.tools, ''],
  ['Diagnostics reports', s.reports, s.reports ? '' : 'Consoles keep their reports on the card until this is on again'],
  ['Feedback from consoles', s.feedback, ''],
  ['Feedback from this website', s.site_feedback, ''],
  ['Requests to be a tester', s.applicants, ''],
];

// s: what the store says (store/store.js, status), or null when it does not answer.
export const statusPage = (s) => page('Is the server working? - DS Medic', html`<div class="text">${s
  && html`<div class="card"><table class="facts">${rows(s).map(([what, on, more]) => html`<tr><th>${what}</th><td>${state(on)} <span class="quiet">${more}</span></td></tr>`)}</table></div>`}
<h2>Your console says that the server did not answer</h2>
<ol class="news">
<li>Try it once more, closer to your router.</li>
<li>Run the <b>Network Test</b> in the app, under Wi-Fi. It says which step fails: the Wi-Fi, the address, the internet, or this server.</li>
<li>Do you have DS Medic 1.3.0 or 1.3.1? On many networks these can only go online once each time they are started. Copy
<a href="/#download">the newest version</a> to your card once: it does not have that problem.</li>
<li>Some networks, for example in schools and hotels, only let web browsers through. Then a phone's hotspot helps, if the console can join it.</li>
</ol>
<p>The checks and repairs need no server. Still stuck? <a href="/feedback">Send feedback</a>, or <a href="${PROJECT}/issues">open an issue on GitHub</a>.</p></div>`,
{ headers: { 'Cache-Control': 'no-store' }, nav: NAV, foot: FOOT, top: html`<h1>Is the server working?</h1>
<p class="lead">${s ? 'Yes, it is online.' : 'Partly: this page answers, but the part with the updates and tools does not. Please try again in a few minutes.'}</p>` });
