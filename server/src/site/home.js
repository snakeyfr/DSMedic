// DS Medic server - the home page: what DS Medic does, what it looks like and
// which file to get. The pictures are the ones of the project page: Cloudflare
// hands out docs/ by itself (wrangler.jsonc).
// SPDX-License-Identifier: MIT
import { counterRow } from './counter.js';
import { icon } from './icons.js';
import { html, page } from '../shared/html.js';
import { LIMITS } from '../shared/limits.js';
import { compareVersions } from '../shared/text.js';
import { BUTTONS } from '../store/lists.js';
import { FOOT, NAV, PICTURE, PICTURES, preview, PROJECT } from './pages.js';

const ABOUT =
  'Free homebrew app that checks a Nintendo DSi, DSi XL, DS or DS Lite and says in plain words what it found. For TWiLight Menu++, the DSpico and flashcarts.';

// The version that the pictures show. Until it is the finished one, the page says so.
const SHOWN = '2.0.0';
export const isAhead = (release) => !release || compareVersions(release.version, SHOWN) < 0;
const NEW = html`<span class="badge new">New in 2.0</span>`;

const shot = (name) => `/screenshots/${name}.png?v=${PICTURES}`;

// The DS at the top: the five tabs of the app. A press on one shows it, without a script.
const TABS = [
  ['01_check', 'Check', 'the start screen, after a check. One thing to look at: the memory card. Everything else is good'],
  ['03_tests', 'Tests', 'a tile for each part that can be tested, from the display to the slots'],
  ['04_repair', 'Fix', 'Repair Mode, with what the check found, and tools such as the Stuck Pixel Fixer'],
  ['05_info', 'Info', 'eleven pages about the console, and the results'],
  ['06_more', 'More', 'tools to install, updates, settings and feedback'],
];

// [picture, which half of it, what it shows, title, text, only from 2.0 on]. A picture has both screens.
const FEATURES = [
  ['02_results', 'both', 'The results of a Quick Health Check on a DSi. One thing to check: the memory card. Settings, battery, clock, memory and NAND are good',
    'Quick Health Check', 'What is fine, what is not, and what you can do about it. A DS or DS Lite gets the Basic Health Check.'],
  ['08_nand_map', 'top', 'A map with a small square for each block of the NAND. Two of them are red',
    'NAND Health', "Counts the bad blocks of a DSi's NAND and checks its system files. One or two bad blocks are normal."],
  ['09_buttons', 'both', 'The buttons test. A drawing of the DSi shows the pressed buttons in green, and a list counts each press. Button A made a double contact',
    'Buttons, touch screen, sound, cameras', 'You press, touch and listen, and DS Medic measures.'],
  ['16_battery_test', 'top', 'The Battery Test. Last test: 5 h 45 min until the battery was low, 7 h until the console was off',
    'Battery Test', 'How long a full battery lasts, next to the hours of a new one.'],
  ['04_repair', 'bottom', 'Repair Mode, with what was found and tools below it',
    'Repair Mode', 'A repair or a tip for each problem. What could do harm is experimental, and off until you turn it on.'],
  ['11_sound_lab', 'top', 'How loud each speaker is from 125 to 6300 Hz. The lines for left and right lie on each other',
    'Screen Lab and Sound Lab', 'Test pictures as monitor testers use them, and what the speakers and the microphone can do.', NEW],
  ['12_chip_test', 'bottom', 'The Chip Test: all parts of the main chip are good',
    'Chip Test and Stress Test', 'Checks the hidden parts of the main chip, and repeats it for hours to find rare faults.', NEW],
];

const CHECKS = [
  ['hard-drives', 'NAND', "the DSi's internal memory: bad blocks, file systems, system files, titles, and Unlaunch"],
  ['sim-card', 'SD card or flashcart', 'file system, free space, real speed, and whether the card is a fake'],
  ['battery-high', 'Battery and power', 'the level as the console reports it, and the charger'],
  ['memory', 'Memory', 'main and video memory'],
  ['cpu', 'Chips', 'maths unit, timers, memory copying and 3D graphics', NEW],
  ['gear-six', 'Firmware and settings', 'the header, and both copies of your settings'],
  ['clock', 'Clock', 'date, time and whether it keeps time'],
  ['hand-pointing', 'Touch screen', 'accuracy, a steady hold and places that do not answer'],
  ['game-controller', 'Buttons and lid', 'stuck or bouncing switches, and the lid sensor'],
  ['monitor', 'Both screens', 'test pictures for stuck or dark dots, and the backlight'],
  ['speaker-high', 'Speakers and microphone', 'each speaker, a sweep of tones and the microphone'],
  ['camera', 'Cameras', "the live picture of the DSi's two"],
  ['wifi-high', 'Wi-Fi', 'signal, busy channels and your connection'],
  ['puzzle-piece', 'Homebrew setup', 'TWiLight Menu++, Unlaunch or your flashcart'],
  ['cardholder', 'Game slots', 'the DS slot, and the GBA slot of a DS or DS Lite'],
];

// What helps when something was found, or before it is (More, Repair Mode and Reports).
const TOOLS = [
  ['floppy-disk', 'NAND backup', 'make one of your DSi, or check one that you have'],
  ['images', 'Photos', 'save the photos of a DSi to the card'],
  ['grid-nine', 'Stuck pixels', 'flashes colours over a stuck dot. People report that it helped, but it is not certain'],
  ['download-simple', 'Install Tools', 'gets nds-bootstrap, GodMode9i and others, and checks them byte for byte'],
  ['file-text', 'Reports', 'saved on the card, or a short one as a QR code for your phone'],
  ['pulse', 'Live Monitor', 'what the console measures right now, at a glance', NEW],
  ['magnifying-glass', 'Search online', 'opens a search for the problem on your phone'],
  ['chat-circle-dots', 'Feedback', 'typed on the console. It goes to the same list as the feedback from this website'],
];
// mark: what is new in the version that the pictures show, while that is not the finished one yet
const list = (all, mark) => html`<ul class="checks">
${all.map(([sign, what, about, fresh]) => html`<li>${icon(sign)}<b>${what}${mark && fresh}</b><span>${about}</span></li>
`)}</ul>`;

// The files, by build: { twl, dspico, flashcart }. Their addresses are the
// server's own, so that it can count the downloads. GitHub gives the file
// (index.js). A release without a file for the DSpico, until 1.3.2: the one for
// flashcarts is right for it.
export function filesAt(release, where) {
  const all = {};
  const version = release ? release.name || release.version : '';
  for (const [name, edition] of Object.entries(BUTTONS)) {
    const f = release?.files.find((x) => x.edition === edition);
    all[edition] = { name, version, url: where + name, size: f ? `${Math.round(f.size / 1024)} KB` : '' };
  }
  if (release && !all.dspico.size) all.dspico = all.flashcart;
  return all;
}

export const day = (date) =>
  new Date(date + 'T00:00:00Z').toLocaleDateString('en-GB', { day: 'numeric', month: 'long', year: 'numeric', timeZone: 'UTC' });

// Text from the admin page: its https:// links work, the rest stays text.
const linked = (text) =>
  text.split(/(https:\/\/[^\s<>"']*[^\s<>"'.,;:!?)])/).map((x, i) => (i % 2 ? html`<a href="${x}" rel="nofollow noopener">${x}</a>` : x));

const isoDay = (ms) => new Date(ms).toISOString().slice(0, 10);
const size = (n) => (n < 1024 * 1024 ? `${Math.ceil(n / 1024)} KB` : `${(n / 1024 / 1024).toFixed(1)} MB`);

// The ways to get started: [console, file, what to do with it]. Each has the file that fits, so nobody has to know
// what the builds are. In a DSi, 3DS or 2DS, the DSpico is the only flashcart that works.
const start = ({ twl, dspico, flashcart }) => [
  ['DSi or DSi XL', twl, html`Copy it to the SD card and start it from TWiLight Menu++. No homebrew yet? The <a href="https://dsi.cfw.guide/">DSi guide</a> shows how.`],
  ['3DS or 2DS', twl, 'Copy it to the SD card and start it from TWiLight Menu++. It checks everything except the NAND.'],
  ['DS or DS Lite', flashcart, "Copy it to your flashcart's microSD card and start it from the card's menu."],
  ['DSpico', dspico, html`For every console, on the DSpico's microSD card. In a DSi, 3DS or 2DS it is the <b>only flashcart that works</b>.`],
];
const button = (file) => html`<a class="button" href="${file.url}" rel="nofollow">Download ${file.version} <span>${file.name}${file.size && `, ${file.size}`}</span></a>`;
export const ways = (all) => html`<div class="two ways">
${start(all).map(([console, file, how]) => html`<section class="card">
<h3>${console}</h3>
${button(file)}
<p class="quiet">${how}</p>
</section>
`)}</div>`;

const questions = () => [
  ['Can it brick my console?', html`The checks cannot: they only read. The repairs that write to the NAND could. They are <b>experimental</b>: as of December 23, 2026 they
have only been tried on simulated consoles and in an emulator, not on a real one. That is why they are off until you turn them on in the settings, and why we recommend
leaving them off.`],
  ['Which flashcarts work?', html`On a DS or DS Lite, more than 40: R4, Acekard, DSTT, DSpico, SuperCard, EZ-Flash and others. On a DSi, DSi XL, 3DS or 2DS, DS Medic is
only compatible with the <b>DSpico</b> as a flashcart. With any other card, use TWiLight Menu++ on the SD card of the console.`],
  ['Why does my DSi get the Basic Health Check?', html`It runs in DS mode, where no app can reach the NAND, the SD card slot or the cameras, or it runs the file for flashcarts.
Start <b>DSMedic_TWL.nds</b> from TWiLight Menu++ or Unlaunch for the full check.`],
  ['How worn is my battery?', html`No chip in these consoles says that. The slow way works: the <b>Battery Test</b> lets a full battery run until the console switches off,
and puts the hours next to those that Nintendo gives for a new one.`],
  ['What does it send?', html`Nothing, unless you agree on the console. You can look at a report before it goes, and delete it from the console later. It is encrypted, never
shared, and deleted after ${LIMITS.keepDays} days. <a href="/privacy">Your data and privacy</a> has the rest. The checks need no internet.`],
  ['How do I update?', html`In the app, choose <b>More &gt; Updates</b>, then <b>Main</b> for finished versions or <b>Beta</b> for what comes next. You can go back at any time.
If 1.3.0 or 1.3.1 says that the server did not answer, copy the new file to your card once. <a href="${PROJECT}/releases">All versions</a> are on GitHub.`],
  ['How do I become a tester?', html`<a href="/tester">Ask here</a>, or in the app from version 2.0 on: <b>More &gt; Settings &gt; Ask to be a tester</b>. Testers get new tools and
versions before everybody else.`],
  ['My DSi does not start. What does the error mean?', html`<b>1-2435-8325</b>: the partition table or a file that the DSi needs to start is damaged. <b>2-2435-8325</b>: the
NAND could not be read, or the System Menu is damaged. "An error has occurred. Press and hold the Power Button": the System Menu started, but a system file is missing or damaged. The
<a href="${PROJECT}#when-a-dsi-does-not-start">project page</a> has more.`],
  ['It found a problem. Who can help?', html`Repair Mode has a repair or a tip for most problems. You can also <a href="${PROJECT}/issues">ask on GitHub</a> with the report that is in the
folder <b>DSMedic</b> on your card.`],
];

// The way to the beta builds. The page behind it also says when there is none that is newer than Main.
const betaCard = (beta) => html`<div class="card beta">
<div><h2 id="beta">Want new things sooner?</h2>
<p>The <b>Beta</b> has what comes next, and everybody can use it. Testers get things even earlier.${!beta && ' There is no beta right now: Main has the newest version.'}</p></div>
<p><a class="button" href="/beta">${beta ? html`Get the beta <span>DS Medic ${beta.name}</span>` : 'Beta builds'}</a> <a class="button plain" href="/tester">Become a tester</a></p>
</div>`;

// An open DS with a picture for each tab. The tabs on its lower screen are the labels of hidden choices, so that no script is needed.
const openDS = html`<div class="ds" role="group" aria-label="DS Medic on a DSi">
${TABS.map(([, name], i) => html`<input type="radio" name="tab" id="tab${i + 1}" aria-label="${name}"${i ? '' : html` checked`}>`)}
<div class="half upper"><div class="screen">${TABS.map(([name, tab, about]) => html`<img src="${shot(name)}" width="256" height="390" alt="${tab}: ${about}">`)}</div></div>
<div class="hinge"></div>
<div class="half lower"><div class="screen">${TABS.map(([name]) => html`<img src="${shot(name)}" width="256" height="390" alt="">`)}${
  TABS.map(([, tab], i) => html`<label for="tab${i + 1}" title="${tab}">${tab}</label>`)}</div></div>
</div>`;

const gallery = (mark) => html`<ul class="shots">
${FEATURES.map(([name, half, alt, title, text, fresh]) => html`<li class="${half === 'both' ? 'wide' : ''}"><div class="pictures">${half !== 'bottom'
  && html`<img src="${shot(name)}" width="256" height="390" loading="lazy" alt="${alt}">`}${half !== 'top'
  && html`<img class="down" src="${shot(name)}" width="256" height="390" loading="lazy" alt="${half === 'both' ? '' : alt}">`}</div>
<h3>${title}${mark && fresh}</h3>
<p>${text}</p></li>
`)}</ul>`;

// Three things to know before the first download.
const KNOW = html`<ul class="know">
<li>${icon('shield-check')}<b>The checks only read</b><span>They never write to the NAND or the firmware.</span></li>
<li>${icon('lock-key')}<b>Nothing is sent unless you agree</b><span>And you can look at all of it first.</span></li>
<li>${icon('github-logo')}<b>Free and open source</b><span>The app, this website and its server.</span></li>
</ul>`;

// origin: this server's own address. release: the newest finished version. beta:
// a newer one, for Beta. downloads: the counter. They are null when not known.
// news and files: from the admin page (all of it: store.js, front).
export function home(origin, { release, beta, downloads, news = [], files: more = [] }) {
  const all = filesAt(release, '/get/');
  const { twl, dspico, flashcart } = all;
  const three = dspico !== flashcart;
  const changes = release?.notes.length > 0; // the same words that DS Medic shows before it updates itself
  const version = release && `Version ${release.version}`;
  const number = release ? release.version + ' ' : '';
  const ahead = isAhead(release); // the pictures are of a newer version
  const top = html`<div class="hero">
<div>
${beta && html`<a class="pill" href="/beta">New: DS Medic ${beta.name} ${icon('arrow-right')}</a>
`}<h1>A health check for your DSi and DS</h1>
<p class="lead">A free homebrew app that tests your console, says in plain words what it found, and helps you to fix it.</p>
<p class="get"><a class="button" href="${twl.url}" rel="nofollow">Download ${number}for TWiLight Menu++ <span>DSi, DSi XL, 3DS and 2DS</span></a>
${three && html`<a class="button" href="${dspico.url}" rel="nofollow">Download ${number}for DSpico <span>All DS, DSi and 3DS models</span></a>
`}<a class="button" href="${flashcart.url}" rel="nofollow">Download ${number}for flashcarts <span>DS and DS Lite${three ? '' : '. DSi, 3DS, 2DS: DSpico only'}</span></a>
<a class="button betas" href="/beta">Beta builds <span>${beta ? `DS Medic ${beta.name}` : 'What comes next, before it is finished'}</span></a></p>
<p class="under">${release && html`${release.tag ? html`<a href="${PROJECT}/releases/tag/${release.tag}">${version}</a>` : version}, ${day(release.date)}. `}${changes
&& html`<a href="#new">What's new?</a> `}<a href="#download">Which file do I need?</a></p>
<p class="notice"><b>AI notice:</b> DS Medic was made with the help of AI. <a href="/ai">How it is checked</a></p>
</div>
<div>${openDS}
<p class="hint">Press the tabs on the lower screen.${ahead && html` This is 2.0, which comes out as a <a href="#beta">beta</a> first.`}</p>
</div>
</div>`;
  return page('DS Medic: a health check for Nintendo DSi and DS', html`${counterRow(downloads)}
${KNOW}
${news.length > 0 && html`
<h2 id="news">News</h2>
${news.map((x) => html`<article class="card"><h3>${x.title} <span class="quiet">${day(isoDay(x.at))}</span></h3>
<p class="said">${linked(x.text)}</p></article>
`)}`}
<h2 id="download">Which console do you have?</h2>
${ways(all)}
${betaCard(beta)}
${more.length > 0 && html`
<h2 id="files">More downloads</h2>
<div class="card"><table class="more">${more.map((f) => html`<tr><td><a href="/files/${f.name}" class="name" rel="nofollow">${f.name}</a> <span class="quiet">${size(f.size)}</span></td>
<td>${f.about}</td></tr>
`)}</table></div>
`}
<h2 id="features">What it does</h2>
${ahead && html`<p class="quiet text">The pictures show version 2.0. The finished version still has the old look.</p>
`}${gallery(ahead)}

<h2 id="questions">Questions</h2>
<div class="questions">
<details class="card"><summary>Everything it checks</summary>
<div class="inside">${list(CHECKS, ahead)}
<h3>Tools that come with it</h3>
${list(TOOLS, ahead)}</div></details>
${questions().map(([q, a]) => html`<details class="card"><summary>${q}</summary>
<p>${a}</p></details>
`)}</div>
${changes && html`
<h2 id="new">New in ${release.version}</h2>
<ul class="news">
${release.notes.slice(0, 4).map((what) => html`<li>${what}</li>
`)}</ul>
${release.tag && html`<p class="quiet"><a href="${PROJECT}/releases/tag/${release.tag}">Everything that is new</a></p>
`}`}
<div class="card" id="help"><h3>It keeps getting better</h3>
<p>What people find on their own consoles gets fixed first. Is something wrong or missing?</p>
<p><a class="button" href="/feedback">Send feedback</a></p></div>`,
  { headers: { 'Cache-Control': 'no-cache' }, nav: NAV, top, foot: FOOT, // no-cache: the counter goes on
    head: preview(origin, '/', 'A health check for your DSi and DS', ABOUT, PICTURE) });
}
