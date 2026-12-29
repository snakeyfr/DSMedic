// DS Medic server - the form for people who would like to be testers. The app has the same under Settings, from
// version 2.0 on. Only the admin page shows what they write (admin/applicants.js).
//
// It needs no script and no account, like the form for feedback (feedback.js).
// SPDX-License-Identifier: MIT
import { APPLICATION } from '../shared/check.js';
import { fields, fromHere } from '../shared/forms.js';
import { html, page } from '../shared/html.js';
import { CONSOLES } from './feedback.js';
import { FOOT, NAV, PICTURE, PROJECT, preview } from './pages.js';

const NO_STORE = { 'Cache-Control': 'no-store' };
const FORM = 20 * 1024; // bytes: the longest text, in letters that take the most

const show = (title, lead, body, more) => page('Become a tester - DS Medic', html`<div class="text">${body}</div>`,
  { headers: NO_STORE, nav: NAV, foot: FOOT, top: html`<h1>${title}</h1><p class="lead">${lead}</p>`, ...more });

const off = () => show('Become a tester', 'DS Medic is not looking for testers right now. Please try again another time.',
  html`<p>Everybody can try new versions early: <a href="/beta">get the beta</a>.</p>`);

const thanks = () => show('Thank you!', 'The people who run DS Medic have your request now.', html`<p>The answer comes as a message in DS Medic, when it goes online the next
time after somebody has looked at it. Leave <b>Unlocked features</b> on in its settings: the message comes with them. If it is a question, send this form again
with your answer.</p>
<p>Is the console a tester already? Then nothing changes.</p>
<p><a class="button" href="/">Home page</a> <a class="button plain" href="/beta">Beta builds</a></p>`);

// was: what somebody typed, when it could not be taken. wrong: why not.
function form(url, was = {}, wrong = null, status = 200) {
  const option = (name) => html`<option${was.model === name ? html` selected` : ''}>${name}</option>`;
  return show('Become a tester', 'Testers get new tools and versions before everybody else, and say how they do on their console.', html`${wrong
  && html`<p class="note bad" role="alert">${wrong}</p>
`}<form method="post" action="/tester" class="card form">
<p class="field"><label for="name">Your name</label>
<input id="name" name="name" value="${was.name}" maxlength="${APPLICATION.name}" required autocomplete="nickname">
<small>A nickname is fine.</small></p>
<p class="field"><label for="id">The DS Medic ID of your console</label>
<input id="id" name="id" value="${was.id}" maxlength="40" required autocomplete="off" autocapitalize="characters" spellcheck="false" placeholder="1A2B-3C4D-5E6F-7081">
<small>In the app: <b>More &gt; Settings &gt; Unlocked features &gt; Serial number and ID</b>, from version 1.4.0 on. The ID of a report that you sent works, too.</small></p>
<p class="field"><label for="model">Your console</label>
<select id="model" name="model" required><option value="">Please choose</option>${CONSOLES.map(option)}</select></p>
<p class="field"><label for="text">Which consoles and flashcarts do you have, and what would you like to try?</label>
<textarea id="text" name="text" rows="6" maxlength="${APPLICATION.text}" required>${was.text}</textarea></p>
<p class="apart" aria-hidden="true"><label for="website">Leave this empty</label>
<input id="website" name="website" value="" tabindex="-1" autocomplete="off"></p>
<p><button>Ask to be a tester</button></p>
</form>
<h2>Good to know</h2>
<ul>
<li>Test versions are not finished. Something in them can go wrong, so keep a backup of your card.</li>
<li>What testers find is what gets fixed first: <b>Send Feedback</b> in the app is the way to say it.</li>
<li>Only the people who run DS Medic can read what you write here. <a href="/privacy#testers">What is kept, and for how long</a></li>
<li>Please leave out serial numbers and other private things. The DS Medic ID is made from a random number and says nothing about you.</li>
<li>You would only like to try what comes next? <a href="/beta">The beta</a> is for everybody, without asking.</li>
</ul>`, { status, head: preview(url.origin, '/tester', 'Become a DS Medic tester', 'Get new tools and versions of DS Medic first, and say how they do on your console.', PICTURE) });
}

// open: whether the server takes requests right now.
export function applyPage(url, open) {
  if (url.searchParams.has('sent')) return thanks();
  return open === false ? off() : form(url);
}

// keep(typed): stores it, and returns {}, or { status, text } that says why not. Then what was typed stays in the form.
export async function sendApplication(request, url, keep) {
  if (!fromHere(request, url)) return form(url, {}, 'That came from another website. Please write it here.', 403);
  const sent = await fields(request, FORM);
  if (!sent) return form(url, {}, 'That is longer than fits here.', 413);
  const typed = Object.fromEntries(['name', 'id', 'model', 'text', 'website'].map((k) => [k, sent.get(k) || '']));
  const r = await keep(typed).catch(() => ({ status: 503, text: 'The server has a problem. What you typed is still here: please try again in a minute.' }));
  if (!r.text) return new Response(null, { status: 303, headers: { Location: '/tester?sent=1', ...NO_STORE } });
  return form(url, typed, r.text, r.status);
}
