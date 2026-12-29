// DS Medic server - the feedback form of the website, for people who have no
// console at hand or no Wi-Fi on it. What they write lands in the same list
// as the feedback from consoles (store.js, siteFeedback), and only the admin
// page shows it.
//
// The form needs no script. A field that only robots see and fill in, a limit
// for each address and one for the day keep junk away (limits.js).
// SPDX-License-Identifier: MIT
import { hex } from '../shared/bytes.js';
import { KINDS, SITE_TEXT } from '../shared/check.js';
import { fields, fromHere } from '../shared/forms.js';
import { html, page } from '../shared/html.js';
import { updates } from '../store/lists.js';
import { FOOT, NAV, PICTURE, preview, PROJECT } from './pages.js';

const NO_STORE = { 'Cache-Control': 'no-store' };
const FORM = 40 * 1024; // bytes: the longest message, in letters that take the most
const ID = /^DM-[2-9A-Z]{4}-[2-9A-Z]{4}$/;

// the same words as in the app (src/app/online/send_feedback.c)
const ABOUT = { problem: 'Report a problem', idea: 'Suggest an idea', confusing: 'Something was confusing', praise: 'Say what you like' };
// the names that DS Medic sends for them, so that a search finds both
export const CONSOLES = ['Nintendo DSi', 'Nintendo DSi XL', 'Nintendo DS Lite', 'Nintendo DS', 'Nintendo 3DS or 2DS'];

const show = (title, lead, body, more) => page('Send feedback - DS Medic', html`<div class="text">${body}</div>`,
  { headers: NO_STORE, nav: NAV, foot: FOOT, top: html`<h1>${title}</h1>${lead && html`<p class="lead">${lead}</p>`}`, ...more });

const off = () => show('Send feedback', '', html`<p class="note">The form is turned off right now. Please <a href="${PROJECT}/issues">open an issue on GitHub</a> instead.</p>`);

const thanks = (id) => show('Thank you!', 'Your message is in the same list as the feedback from consoles.', html`<p>Its ID is <b>${id}</b>. If you ever want it deleted, <a href="${PROJECT}/issues">open an issue on GitHub</a> with this ID.</p>
<p><a class="button" href="/">Home page</a> <a class="button plain" href="/feedback">Write another one</a></p>`);

// was: what somebody typed, when it could not be taken. wrong: why not.
function form(url, was = {}, wrong = null, status = 200) {
  const kind = was.kind || url.searchParams.get('about');
  const option = (name) => html`<option${was.console === name ? html` selected` : ''}>${name}</option>`;
  return show('Send feedback', 'Did you find a bug, or do you have an idea? Write it here. You need no account.', html`${wrong
  && html`<p class="note bad" role="alert">${wrong}</p>
`}<form method="post" action="/feedback" class="card form">
<input type="hidden" name="once" value="${was.once || hex(crypto.getRandomValues(new Uint8Array(16)))}">
<fieldset><legend>What is it about?</legend>
${KINDS.map((k) => html`<label class="check"><input type="radio" name="kind" value="${k}" required${k === kind ? html` checked` : ''}> ${ABOUT[k]}</label>
`)}</fieldset>
<p class="field"><label for="text">Your message</label>
<textarea id="text" name="text" rows="8" maxlength="${SITE_TEXT}" required>${was.text}</textarea>
<small>For a problem: what did you do, what happened, and what did you expect?</small></p>
<p class="field"><label for="console">Your console</label>
<select id="console" name="console"><option value="">I would rather not say</option>${CONSOLES.map(option)}</select></p>
<p class="field"><label for="version">Your DS Medic version, if you know it</label>
<input id="version" name="version" value="${was.version}" maxlength="24" placeholder="${updates[0]?.version}" autocomplete="off"></p>
<p class="apart" aria-hidden="true"><label for="website">Leave this empty</label>
<input id="website" name="website" value="" tabindex="-1" autocomplete="off"></p>
<p><button>Send</button></p>
</form>
<h2>Good to know</h2>
<ul>
<li>Only the people who run DS Medic can read it, together with the feedback from consoles. <a href="/privacy">What is kept, and for how long</a></li>
<li>Nobody can write back to you from here. For an answer, <a href="${PROJECT}/issues">open an issue on GitHub</a>.</li>
<li>Please leave out names and other private things. E-mail addresses are taken out before the message is stored.</li>
<li>With DS Medic at hand, choose <b>Send Feedback</b> there: it can add the results of your tests.</li>
</ul>`, { status, head: preview(url.origin, '/feedback', 'Send feedback about DS Medic', 'Report a bug or suggest an idea for DS Medic. You need no account.',
    PICTURE) });
}

// open: whether the server takes feedback from here right now.
export function feedbackPage(url, open) {
  const sent = url.searchParams.get('sent');
  if (ID.test(sent)) return thanks(sent);
  return open === false ? off() : form(url);
}

// keep(message): stores it, and returns { id }, or { status, text } that says
// why not. Then what was typed stays in the form.
export async function sendFeedback(request, url, keep) {
  if (!fromHere(request, url)) return form(url, {}, 'That came from another website. Please write it here.', 403);
  const sent = await fields(request, FORM);
  if (!sent) return form(url, {}, 'That is longer than fits here.', 413);
  const typed = Object.fromEntries(['kind', 'text', 'console', 'version', 'once', 'website'].map((k) => [k, (sent.get(k) || '').replace(/\r\n?/g, '\n')]));
  const r = await keep(typed).catch(() => ({ status: 503, text: 'The server has a problem. Your message is still here: please try again in a minute.' }));
  if (r.id) return new Response(null, { status: 303, headers: { Location: `/feedback?sent=${r.id}`, ...NO_STORE } });
  return form(url, typed, r.text, r.status);
}
