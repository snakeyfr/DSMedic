// DS Medic server - a tester's own download page.
//
// DS Medic 1.3.2 and older do not say which console asks for updates, so the
// server cannot offer them a version for testers. Other consoles cannot go
// online at all. So each tester also has a page whose address nobody can guess
// (testers.js). It always has the newest version for this tester, to copy to
// the card. From 1.4.0 on, DS Medic then gets the next ones by itself.
// SPDX-License-Identifier: MIT
import { day, filesAt, ways } from './home.js';
import { html, page } from './html.js';
import { FOOT, NAV, PROJECT } from './pages.js';

// release: { version, date, notes, test, files }, or null when there is
// nothing to hand out. path: of this page.
export const testPage = (path, release) => page('For testers - DS Medic', html`<h1>DS Medic for testers</h1>
<p class="lead">Thank you for testing! This page is only for you, and it always has the newest DS Medic that you can get.</p>
${release ? html`<div class="card"><p class="big">DS Medic ${release.version} ${release.test && html`<span class="badge info">Test version</span>`}</p>
<p class="quiet">${day(release.date)}. ${release.test ? 'Only testers have it so far.' : 'There is no test version right now, so this is the one that everybody gets.'}</p>
<ul>${release.notes.map((what) => html`<li>${what}</li>
`)}</ul></div>
<h2 id="download">Which console do you have?</h2>
${ways(filesAt(release, path + '/'))}
<h2>Good to know</h2>
<ul class="news">
<li>If DS Medic is on your card already, copy the new file over it. Your settings stay.</li>
<li>With Wi-Fi you need this page only once. From version 1.4.0 on, DS Medic finds the next test versions by itself, under <b>More &gt; Updates</b>.</li>
<li>Without Wi-Fi, come back here now and then. This page changes with every new version.</li>
<li>Something is wrong or could be better? Choose <b>More &gt; Feedback</b> in the app, or <a href="${PROJECT}/issues">open an issue on GitHub</a>. Say which
version it was.</li>
</ul>` : html`<p class="card">There is nothing to download right now. Please try again later.</p>`}
<p class="quiet">Please keep the address of this page to yourself. It stops working when you are no longer a tester.</p>`,
{ headers: { 'Cache-Control': 'no-store', 'X-Robots-Tag': 'noindex, nofollow' }, nav: NAV, foot: FOOT });
