// DS Medic server - the public pages except the home page (home.js): what
// happens to the data consoles send, and how DS Medic was made. DS Medic says
// the same on the console.
// SPDX-License-Identifier: MIT
import { html, page } from '../shared/html.js';
import { LIMITS } from '../shared/limits.js';
import { ICON, STYLE } from './style.js';

export const PROJECT = 'https://github.com/snakeyfr/DSMedic';
// what social.png shows, for people who cannot see it
export const PICTURE = 'DS Medic on a DSi: the first screen, with the Quick Health Check';
// Goes into the address of every picture, so that no browser shows old ones: the first
// digits of a checksum over all of them. test/server.test.mjs says what it has to be.
export const PICTURES = '3dc2f0e1';
export const PUBLIC = { 'Cache-Control': 'public, max-age=300' };

// At the top and the bottom of every page for visitors.
export const NAV = html`<nav class="site" aria-label="DS Medic"><a href="/#download">Download</a><a class="wide" href="/beta">Beta</a><a class="wide" href="/#features">What it does</a><a href="/#questions">Questions</a><a
href="/feedback">Feedback</a><a class="wide" href="/privacy">Privacy</a><a href="${PROJECT}">GitHub</a></nav>`;
export const FOOT = html`<footer><div>
<p><a href="/feedback">Send feedback</a> <a href="/tester">Become a tester</a> <a href="${PROJECT}">Source code</a> <a href="/privacy">Your data and privacy</a> <a href="/status">Is the server working?</a></p>
<p>DS Medic is free and open source, this website and its server included. It was <a href="/ai">made with the help of AI</a>.
It is a homebrew project and has nothing to do with Nintendo.</p>
</div></footer>
`;

export const privacy = () => page('Privacy - DS Medic', html`<div class="text">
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
<p>From <a href="/feedback">the form on this website</a>, the server keeps what you wrote, and the console and version if you chose them.
E-mail and other addresses in the text are taken out before it is stored.</p>
<p>The people who run DS Medic can add a note of their own to it, for example what became of it. It is deleted together with the feedback.</p>
<h2>When it looks for unlocked features</h2>
<p>A few consoles can use new features before everybody else: the people who run DS Medic keep a list of them. From version 1.4.0 on, DS Medic
asks this server whether your console is on it, but only while it is online for something you chose, and only if <b>Unlocked features</b> is on in its
settings. It sends its version and edition, the branch you chose for updates (Main, Beta or Tester), the secret number behind your device ID and, on
a DSi, a code made from the serial number. Looking for updates on the Tester branch sends the same.</p>
<ul>
<li>If neither your serial number nor your device ID is on the list, the server answers and keeps nothing of this.</li>
<li>If your console is on it, the list has its serial number or device ID and the name that the people who run DS Medic gave it. The server also notes its device ID,
when it was last online and with which DS Medic version. <b>Delete my data</b> deletes that. To get off the list, <a href="${PROJECT}/issues">open an issue</a>.</li>
<li>A serial number on the list only works for one console and its memory card. If yours sends the number of another console, or if you use a second card, the
server notes the device ID, the time and the version, so that the people who run DS Medic can let it in or keep it out. It forgets one that was not let in after
30 days, and <b>Delete my data</b> deletes it at once.</li>
<li>The answer is signed for your console, with its device ID and the code made from the serial number in it. DS Medic keeps it on your memory card, from
version 1.5.0 on in a file that starts with <code>DSMedic/unlocked_</code>.</li>
<li>The same answer tells a console that it was blocked. The list of blocked consoles has the serial number or device ID, and a reason. The server also
notes when a blocked console last tried, and with which DS Medic version. <b>Delete my data</b> deletes that too, but not the block.</li>
<li>Each console on the list also has a private download page. The server counts how often a version is downloaded there, but not by whom.</li>
<li>The answer can hold a message for your console, for example a question about a report that it sent. The server keeps such a message with the console's
device ID for ${LIMITS.keepDays} days at most, and <b>Delete my data</b> deletes it at once.</li>
</ul>
<h2 id="testers">When you ask to be a tester</h2>
<p>That is only sent when you ask for it, in the settings of the app (from version 2.0 on) or <a href="/tester">on this website</a>. It holds the name and the words that you typed,
your DS Medic ID (which is the device ID) and your console. The app also sends its version and, on a DSi, the serial number, because the list of testers goes by it. The server keeps
this until the people who run DS Medic have said yes or no, and for ${LIMITS.keepDays} days at most. <b>Delete my data</b> deletes it at once. With a yes, the serial number or the ID and
your name go on the list. E-mail and other addresses in the text are taken out before it is stored.</p>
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
<h2>Cookies</h2>
<p>If you press <b>Dark mode</b> or <b>Light mode</b>, your browser keeps that one word in a cookie, for up to a year. This website has no
other cookie for visitors.</p>
<h2>The download counter</h2>
<p>This server counts how often DS Medic and the other files here were downloaded: on GitHub, with the buttons of this website, and by consoles that
updated themselves. After an update, a console sends its new version and edition for this, and nothing about itself. These
are only numbers. Nothing is kept about who downloaded it.</p>
<h2>Deleting it</h2>
<p>In DS Medic, open <b>Settings</b>, then <b>Diagnostics</b>, then <b>Delete my data</b>. That deletes every report
your console sent and every message to it, at once. For feedback, or if you no longer have the console, <a href="${PROJECT}/issues">open an
issue</a> with the ID that DS Medic or this website showed (it looks like DM-7K3F-9QXC). Please do not post serial numbers there.</p>
<h2>Turning it off</h2>
<p>In DS Medic, open <b>Settings</b>. <b>Diagnostics</b> turns the reports off, and <b>Unlocked features</b> turns off the check for them.
Everything else keeps working.</p>
</div>`,
{ headers: PUBLIC, nav: NAV, foot: FOOT, top: html`<h1>Your data and privacy</h1>
<p class="lead">In short: DS Medic only goes online when you choose something that needs it, and it only sends a report or feedback when you say so.
What you send is only used to improve DS Medic. It is never shared, sold or used against you, and you can delete it.</p>` });

// What a link to one of the pages looks like in a chat or on social media.
export const preview = (origin, path, title, about, picture) => html`<meta name="description" content="${about}">
<link rel="canonical" href="${origin}${path}">
<meta property="og:type" content="website">
<meta property="og:site_name" content="DS Medic">
<meta property="og:title" content="${title}">
<meta property="og:description" content="${about}">
<meta property="og:url" content="${origin}${path}">
<meta property="og:image" content="${origin}/social.png?v=${PICTURES}">
<meta property="og:image:width" content="1200">
<meta property="og:image:height" content="630">
<meta property="og:image:alt" content="${picture}">
<meta name="twitter:card" content="summary_large_image">
`;

// The answer for everybody who asks, or complains: a page to link to.
export const ai = (origin) => page('Was DS Medic made with AI?', html`<div class="text">
<h2>How it is checked</h2>
<ul>
<li>More than 11,000 automatic checks run before a version comes out: on a computer, on simulated consoles, and with the real files in an emulator.</li>
<li>The tests of the repairs cut the power at every single write. Afterwards everything has to be repaired, or exactly as it was. In an emulated DSi, the
NAND repairs also fixed 11 kinds of damage in copies of a NAND, and the DSi's own menu started from every copy.</li>
<li>Every check names the public documentation that it rests on. <a href="${PROJECT}/blob/main/SOURCES.md">The list of sources</a> also says what was not tested.</li>
<li>It runs on real consoles, and what people report from theirs is what the next version fixes first. Up to version 1.3.2 some results were guesses, which a
developer who read the code pointed out. Those are gone.</li>
<li>All of it is open: anybody can read <a href="${PROJECT}">the source code</a> of the app, this website and its server, see
<a href="${PROJECT}#testing">how it is tested</a>, and look through <a href="${PROJECT}/commits/main">every change</a>. Each one that Claude helped with says so.</li>
</ul>
<h2>What that means for your console</h2>
<ul>
<li>The checks only read. They never write to the NAND or the firmware.</li>
<li>The repairs that write to the NAND, to the card's file system or to the firmware are <b>experimental</b>. As of December 23, 2026 they have only been tried on simulated
consoles and in an emulator, not on a real one. They are off until you turn them on.</li>
<li>A repair of the NAND needs a checked backup first, and it is undone if a write fails.</li>
<li>There is no AI inside DS Medic. Its results come from fixed rules, and the checks need no internet.</li>
</ul>
<h2>If you would rather not use it</h2>
<p>That is fine. Not everybody wants software that AI helped to make. This page is here so that you know before you download it.</p>
<h2>Did it get something wrong?</h2>
<p>Then please say what happened: <a href="/feedback">on this website</a>, with <b>Send Feedback</b> in the app, or
<a href="${PROJECT}/issues">on GitHub</a>. What it said and what you expected is all it takes.</p>
</div>`,
{ headers: PUBLIC, nav: NAV, foot: FOOT, top: html`<h1>Was DS Medic made with AI?</h1>
<p class="lead">Yes. Claude, an AI assistant, helped write the code, the tests, and the website. A person decides what DS Medic does, and
puts out every version.</p>`, head: preview(origin, '/ai', 'Was DS Medic made with AI?',
  'Yes, and here is how it is checked, what that means for your console, and where to say so if it gets something wrong.',
  PICTURE) });

export const notFound = () => page('Not found - DS Medic', html`<p><a class="button" href="/">Go to the home page</a></p>`,
  { status: 404, nav: NAV, foot: FOOT, top: html`<h1>Nothing here</h1><p class="lead">There is no page with this address.</p>` });

const file = (type, body) => () =>
  new Response(body, { headers: { 'Content-Type': type, 'X-Content-Type-Options': 'nosniff', 'Cache-Control': 'public, max-age=3600' } });

export const robots = file('text/plain; charset=utf-8', 'User-agent: *\nDisallow: /admin\nDisallow: /get/\nDisallow: /tools/\nDisallow: /update/\nDisallow: /files/\nDisallow: /test/\n');

export const icon = file('image/svg+xml', ICON);

export const style = file('text/css; charset=utf-8', STYLE);
