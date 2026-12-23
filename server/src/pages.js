// DS Medic server - the public pages except the home page (home.js): what
// happens to the data consoles send. DS Medic shows the same promises on the
// console.
// SPDX-License-Identifier: MIT
import { html, page } from './html.js';
import { LIMITS } from './limits.js';
import { STYLE } from './style.js';

export const PROJECT = 'https://github.com/snakeyfr/DSMedic';
export const PUBLIC = { 'Cache-Control': 'public, max-age=300' };

// At the top and the bottom of every page for visitors.
export const NAV = html`<nav class="site" aria-label="DS Medic"><a href="/#download">Download</a><a class="wide" href="/#features">What it does</a><a href="/#questions">Questions</a><a
class="wide" href="/privacy">Privacy</a><a href="${PROJECT}">GitHub</a></nav>`;
export const FOOT = html`<footer>
<p><a href="${PROJECT}">Source code</a> <a href="${PROJECT}/issues">Report a problem</a> <a href="/privacy">Your data and privacy</a></p>
<p class="quiet">DS Medic is free and open source, this website and its server included. Some of it was made with the help of AI,
<a href="/#made">and made well</a>. It is a homebrew project and has nothing to do with Nintendo.</p>
</footer>
`;

export const privacy = () => page('Privacy - DS Medic', html`<h1>Your data and privacy</h1>
<p>In short: DS Medic only goes online when you choose something that needs it, and it only sends a report or feedback when you say so.
What you send is only used to improve DS Medic. It is never shared, sold or used against you, and you can delete it.</p>
<h2>What a diagnostics report holds</h2>
<p>DS Medic asks before it sends one, and <b>View data</b> shows you all of it first.</p>
<ul>
<li>The console: model, motherboard revision, region, language, system version and, on a DSi, its <b>serial number</b>.</li>
<li>A device ID that DS Medic makes up for your console and card, so that two reports from one console can be told from
reports of two consoles.</li>
<li>The flashcart or SD card type, the battery level, and the DS Medic version.</li>
<li>The results of the tests you ran, the repairs you made, and errors DS Medic had.</li>
</ul>
<h2>What feedback holds</h2>
<p>What you typed and the rating you gave, with the DS Medic version, console model, system version and flashcart. The
test results go with it only if you say so. There is no serial number or device ID in it.</p>
<h2>When it looks for unlocked features</h2>
<p>A few consoles can use new features before everybody else: the people who run DS Medic keep a list of them. From version 1.3.3 on, DS Medic
asks this server whether your console is on it, but only while it is online for something you chose, and only if <b>Unlocked features</b> is on in its
settings. It sends its version and edition, the secret number behind your device ID and, on a DSi, a code made from the serial number.</p>
<ul>
<li>If your console is not on the list, the server answers and keeps nothing of this.</li>
<li>If it is, the list has its serial number or device ID and the name that the people who run DS Medic gave it. The server also notes when it was
last online and with which DS Medic version. <b>Delete my data</b> deletes that. To get off the list, <a href="${PROJECT}/issues">open an issue</a>.</li>
</ul>
<h2>What DS Medic never sends</h2>
<p>Wi-Fi names and passwords, IP and MAC addresses, the DSi's console ID, your nickname, birthday and message, photos,
saves and other files.</p>
<h2>How it travels</h2>
<p>The console encrypts everything it sends for this server. Others on the network can see that a console talks to
this server and which tools or updates it downloads, but not what it sends.</p>
<h2>Who can see it, and for how long</h2>
<ul>
<li>Only the people who run DS Medic, behind a password.</li>
<li>Reports and feedback are deleted by themselves after ${LIMITS.keepDays} days.</li>
<li>Your IP address is not stored. To stop abuse, the server counts the requests of each address in its memory, and
forgets them after about an hour.</li>
<li>This server runs on the computers of a company called Cloudflare. They handle the connection and hold the server's
storage (<a href="https://www.cloudflare.com/privacypolicy/">Cloudflare's privacy policy</a>).</li>
</ul>
<h2>The download counter</h2>
<p>This server counts how often DS Medic and the other files here were downloaded: on GitHub, with the buttons of this website, and by consoles that
updated themselves. After an update, a console sends its new version and edition for this, and nothing about itself. These
are only numbers. Nothing is kept about who downloaded it.</p>
<h2>Deleting it</h2>
<p>In DS Medic, open <b>Settings</b>, then <b>Diagnostics</b>, then <b>Delete my data</b>. That deletes every report
your console sent, at once. For feedback, or if you no longer have the console, <a href="${PROJECT}/issues">open an
issue</a> with the ID that DS Medic showed (it looks like DM-7K3F-9QXC). Please do not post serial numbers there.</p>
<h2>Turning it off</h2>
<p>In DS Medic, open <b>Settings</b>. <b>Diagnostics</b> turns the reports off, and <b>Unlocked features</b> turns off the check for them.
Everything else keeps working.</p>`,
{ headers: PUBLIC, nav: NAV, foot: FOOT });

export const notFound = () => page('Not found - DS Medic', html`<h1>Nothing here</h1><p><a href="/">Go to the home page</a></p>`,
  { status: 404, nav: NAV, foot: FOOT });

const file = (type, body) => () =>
  new Response(body, { headers: { 'Content-Type': type, 'X-Content-Type-Options': 'nosniff', 'Cache-Control': 'public, max-age=3600' } });

export const robots = file('text/plain; charset=utf-8', 'User-agent: *\nDisallow: /admin\nDisallow: /get/\nDisallow: /tools/\nDisallow: /update/\nDisallow: /files/\n');

export const icon = file('image/svg+xml', `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32">
<rect x="1" y="1" width="30" height="30" rx="7" fill="#2f7fe0"/>
<path d="M13 5h6v7h7v6h-7v7h-6v-7H6v-6h7z" fill="#fff"/>
<path d="M4 26h8l2-4 3 6 2-2h9" fill="none" stroke="#bfe0ff" stroke-width="2" stroke-linejoin="round"/></svg>
`);

export const style = file('text/css; charset=utf-8', STYLE);
