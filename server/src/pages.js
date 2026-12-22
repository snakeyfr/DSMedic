// DS Medic server - the public pages: what this is, and what happens to the
// data consoles send. DS Medic shows the same promises on the console.
// SPDX-License-Identifier: MIT
import { html, page } from './html.js';
import { LIMITS } from './limits.js';

const PROJECT = 'https://github.com/snakeyfr/DSMedic';
const PUBLIC = { 'Cache-Control': 'public, max-age=300' };

export const home = () => page('DS Medic', html`<h1>DS Medic's server</h1>
<p>DS Medic is a free health checker and repair app for the Nintendo DSi, DSi XL, DS and DS Lite. This is the server
it talks to: it takes the diagnostics and feedback that people choose to send, and gives consoles the newest fixes
list, updates and tools.</p>
<p><a class="button" href="${PROJECT}">Get DS Medic</a> <a class="button plain" href="/privacy">Your data and privacy</a></p>
<h2>How it stays safe</h2>
<ul>
<li>Nothing is sent unless you agree on the console, and you can look at a report before it goes.</li>
<li>What you send is encrypted on the console, for this server only.</li>
<li>Updates and tools are official releases. DS Medic checks each one before it uses it.</li>
<li>You can delete what your console sent, from the console itself.</li>
</ul>
<p class="quiet">Everything here is open source, this server included:
<a href="${PROJECT}/tree/main/server">look at the code</a>. DS Medic is a homebrew project and has nothing to do with Nintendo.</p>`,
{ headers: PUBLIC });

export const privacy = () => page('Privacy - DS Medic', html`<h1>Your data and privacy</h1>
<p>In short: nothing is sent unless you say so, it is only used to improve DS Medic, it is never shared, sold or used
against you, and you can delete it.</p>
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
<h2>What DS Medic never puts in them</h2>
<p>Wi-Fi names and passwords, IP and MAC addresses, the DSi's console ID, your nickname, birthday and message, photos,
saves and other files.</p>
<h2>How it travels</h2>
<p>The console encrypts reports and feedback for this server. Others on the network can see that a console talks to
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
<h2>Deleting it</h2>
<p>In DS Medic, open <b>Settings</b>, then <b>Diagnostics</b>, then <b>Delete my data</b>. That deletes every report
your console sent, at once. For feedback, or if you no longer have the console, <a href="${PROJECT}/issues">open an
issue</a> with the ID that DS Medic showed (it looks like DM-7K3F-9QXC). Please do not post serial numbers there.</p>
<h2>Turning it off</h2>
<p>In DS Medic, open <b>Settings</b>, then <b>Diagnostics</b>, and turn it off. Everything else keeps working.</p>`,
{ headers: PUBLIC });

export const notFound = () => page('Not found - DS Medic', html`<h1>Nothing here</h1><p><a href="/">DS Medic's server</a></p>`, { status: 404 });

const file = (type, body) => () =>
  new Response(body, { headers: { 'Content-Type': type, 'X-Content-Type-Options': 'nosniff', 'Cache-Control': 'public, max-age=3600' } });

export const robots = file('text/plain; charset=utf-8', 'User-agent: *\nDisallow: /admin\nDisallow: /tools/\nDisallow: /update/\n');

export const icon = file('image/svg+xml', `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32">
<rect x="1" y="1" width="30" height="30" rx="7" fill="#2f7fe0"/>
<path d="M13 5h6v7h7v6h-7v7h-6v-7H6v-6h7z" fill="#fff"/>
<path d="M4 26h8l2-4 3 6 2-2h9" fill="none" stroke="#bfe0ff" stroke-width="2" stroke-linejoin="round"/></svg>
`);

export const style = file('text/css; charset=utf-8', `
:root { color-scheme: dark; --bg: #0b1220; --card: #141e33; --line: #263654; --text: #e8eefb; --quiet: #a3b3d0;
  --accent: #6db3ff; --button: #2566c4; --pass: #1d7a46; --warn: #8a5a00; --fail: #b3261e; --none: #44536f; }
* { box-sizing: border-box; }
body { margin: 0; background: var(--bg); color: var(--text); font: 16px/1.55 system-ui, sans-serif; }
header, main { max-width: 1000px; margin: 0 auto; padding: 0 16px; }
header { display: flex; flex-wrap: wrap; align-items: center; gap: 8px 20px; padding-top: 14px; padding-bottom: 10px; }
main { padding-bottom: 60px; }
.brand { display: inline-flex; align-items: center; gap: 10px; font-weight: 700; font-size: 18px; color: var(--text); text-decoration: none; }
nav { display: flex; flex-wrap: wrap; gap: 4px; }
nav a, .tabs a { padding: 8px 12px; border-radius: 8px; color: var(--quiet); text-decoration: none; }
nav a[aria-current], .tabs a[aria-current] { background: var(--card); color: var(--text); }
.tabs { display: flex; flex-wrap: wrap; gap: 4px; }
a { color: var(--accent); }
a:focus-visible, button:focus-visible, input:focus-visible, summary:focus-visible { outline: 3px solid var(--accent); outline-offset: 2px; }
h1 { font-size: 28px; line-height: 1.2; margin: 22px 0 14px; }
h2 { font-size: 20px; margin: 32px 0 10px; }
h3 { font-size: 16px; margin: 0 0 8px; }
p, ul, ol { margin: 0 0 14px; }
code { word-break: break-all; }
.quiet { color: var(--quiet); }
.card { background: var(--card); border: 1px solid var(--line); border-radius: 12px; padding: 16px; margin: 0 0 14px; }
.card > :last-child { margin-bottom: 0; }
.note { background: #1b2c4d; border-left: 4px solid var(--accent); border-radius: 6px; padding: 10px 14px; }
.note.bad { background: #3a1815; border-color: #ff8a80; }
.tiles { display: grid; grid-template-columns: repeat(auto-fit, minmax(180px, 1fr)); gap: 12px; }
.tiles .card { margin: 0; color: var(--quiet); }
.tiles .card > b { display: block; font-size: 26px; color: var(--text); }
.tiles h3 { color: var(--text); }
table { border-collapse: collapse; width: 100%; }
th, td { text-align: left; padding: 8px 10px; border-bottom: 1px solid var(--line); vertical-align: top; }
thead th { color: var(--quiet); font-weight: 600; }
.wide { overflow-x: auto; margin: 0 0 14px; }
.wide td { white-space: nowrap; }
.wide td:last-child { white-space: normal; min-width: 160px; }
.share td, .lines td { padding: 5px 0; }
.share td:last-child { text-align: right; }
.lines td:first-child { width: 70px; }
.facts th { width: 150px; padding-left: 0; color: var(--quiet); font-weight: 600; }
tr:last-child > td, tr:last-child > th { border-bottom: 0; }
.badge { display: inline-block; min-width: 30px; padding: 1px 8px; border-radius: 6px; font-size: 13px; font-weight: 700;
  text-align: center; color: #fff; background: var(--none); }
.badge.pass { background: var(--pass); } .badge.warn { background: var(--warn); } .badge.fail { background: var(--fail); }
.badge + .badge { margin-left: 4px; }
.stars { color: #ffcf5c; }
summary { cursor: pointer; }
details .lines { margin-top: 10px; }
label { display: block; margin: 0 0 6px; }
input:not([type=checkbox]):not([type=hidden]) { font: inherit; color: var(--text); background: var(--bg); border: 1px solid #5b6f97;
  border-radius: 8px; padding: 9px 12px; width: 100%; max-width: 420px; }
.row { margin: 14px 0 0; }
.row input:not([type=hidden]) { width: 200px; }
.check { margin: 12px 0; }
button, .button { display: inline-block; font: inherit; font-weight: 600; color: #fff; background: var(--button); border: 0;
  border-radius: 8px; padding: 9px 16px; text-decoration: none; cursor: pointer; margin: 4px 0; }
.button.plain { background: var(--none); }
button.bad { background: var(--fail); }
button.small { padding: 5px 12px; }
.inline { display: inline; }
.login { max-width: 460px; }
.login button { margin-top: 14px; }
@media (max-width: 560px) { .facts th { width: 110px; } th, td { padding: 7px 6px; } nav { gap: 0; } nav a { padding: 8px 9px; } }
`);
