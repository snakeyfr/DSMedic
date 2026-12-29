// DS Medic server - the download pages besides the home page: the one for Beta,
// and each tester's own.
//
// DS Medic 1.3.2 and older knows no branches, and does not say which console
// asks for updates. Other consoles cannot go online at all. So there is a page
// with the newest beta, and each tester has one whose address nobody can guess
// (testers.js), with the newest version for this tester. Its file is copied to
// the card once. Then DS Medic gets the next ones by itself.
// SPDX-License-Identifier: MIT
import { day, filesAt, isAhead, ways } from './home.js';
import { html, page } from '../shared/html.js';
import { FOOT, NAV, PROJECT } from './pages.js';

const BADGE = { testers: html`<span class="badge info">Test version</span>`, beta: html`<span class="badge warn">Beta</span>` };
const FOR = {
  testers: 'Only testers have it so far.',
  beta: 'It is a beta, which everyone can get.',
  everyone: 'There is no test version right now, so this is the one that everybody gets.',
};

// A version with its files. where: their address, up to the file's name.
const version = (release, who, line, where) => html`<div class="card"><p class="big">DS Medic ${release.name || release.version} ${BADGE[who]}</p>
<p class="quiet">${day(release.date)}. ${line}</p>
<ul>${release.notes.map((what) => html`<li>${what}</li>
`)}</ul></div>
<h2 id="download">Which console do you have?</h2>
${ways(filesAt(release, where))}`;

const REPORT = html`<li>Something is wrong or could be better? Choose <b>More &gt; Feedback</b> in the app, or <a href="${PROJECT}/issues">open an issue on GitHub</a>. Say which
version it was.</li>`;

const noBeta = (release) => html`<div class="card"><p class="big">There is no beta right now</p>
<p>${isAhead(release) ? html`The next one is version 2.0, with a new look and more tests. <a href="/#features">The pictures on the home page</a> show it. `
    : ''}It shows up on this page as soon as it is out.</p>
<p><a class="button" href="/#download">Get ${release ? release.version : 'the finished version'}</a> <a class="button plain" href="${PROJECT}/releases">All versions on GitHub</a></p></div>`;

// release: the finished version. beta: a newer one, or null. Both are { version, date, notes, files }.
export const betaPage = ({ release, beta }) => page('Beta - DS Medic', html`${beta
  ? version(beta, 'beta', 'Newer than the finished version, and tried by fewer people.', '/get/beta/') : noBeta(release)}
<h2>Good to know</h2>
<ul class="news">
<li>From version 1.4.0 on, you can also get betas in the app: choose <b>More &gt; Updates</b>, then <b>Beta</b>.</li>
<li>You can go back at any time: choose <b>Main</b> there, or copy <a href="/#download">the normal download</a> over it. Your settings stay.</li>
${REPORT}
<li>Testers get new things even before a beta. <a href="/tester">Ask to be one</a>.</li>
</ul>`,
{ headers: { 'Cache-Control': 'no-cache' }, nav: NAV, foot: FOOT, top: html`<h1>DS Medic Beta</h1>
<p class="lead">What comes next, before it is finished. Everybody can try it, and what you find gets fixed before the version is out.</p>` });

// release: the same, and who gets it (pushed.js). Null when there is nothing
// to hand out. path: of this page.
export const testPage = (path, release) => page('For testers - DS Medic', html`${release ? html`${version(release, release.who, FOR[release.who], path + '/')}
<h2>Good to know</h2>
<ul class="news">
<li>If DS Medic is on your card already, copy the new file over it. Your settings stay.</li>
<li>With Wi-Fi you need this page only once. From version 1.4.0 on, DS Medic finds the next test versions by itself, under <b>More &gt; Updates</b>.</li>
<li>Without Wi-Fi, come back here now and then. This page changes with every new version.</li>
${REPORT}
</ul>` : html`<p class="card">There is nothing to download right now. Please try again later.</p>`}
<p class="quiet">Please keep the address of this page to yourself. It stops working when you are no longer a tester.</p>`,
{ headers: { 'Cache-Control': 'no-store', 'X-Robots-Tag': 'noindex, nofollow' }, nav: NAV, foot: FOOT, top: html`<h1>DS Medic for testers</h1>
<p class="lead">Thank you for testing! This page is only for you, and it always has the newest DS Medic that you can get.</p>` });
