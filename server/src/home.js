// DS Medic server - the home page: what DS Medic does, what it looks like and
// which file to get. The pictures are the ones of the project page: Cloudflare
// hands out docs/ by itself (wrangler.jsonc).
// SPDX-License-Identifier: MIT
import { counterRow } from './counter.js';
import { html, page } from './html.js';
import { LIMITS } from './limits.js';
import { BUTTONS } from './lists.js';
import { FOOT, NAV, PROJECT } from './pages.js';

const ABOUT =
  'Free homebrew app that tests a Nintendo DSi, DSi XL, DS or DS Lite, gives it a health score and repairs many problems. For TWiLight Menu++ and flashcarts.';

const shot = (name) => `/screenshots/${name}.png`;

const FEATURES = [
  ['01_main_menu', 'The main menu, with Quick Health Check chosen', 'Quick Health Check',
    'Checks the firmware, battery, clock, memory, card and, on a DSi, the NAND in about a minute. Every part gets a score, and you can read the results in plain words.'],
  ['03_repair_mode', 'Repair Mode with five repairs and one tip. The first one: the two FAT copies of the SD card differ', 'Repair Mode',
    'Lists what it can fix, and gives tips for the rest. You see every change before it is made. If a repair fails, everything is put back.'],
  ['04_battery_health_test', 'The verdict of the battery test: Good, capacity about 90% of new', 'Battery Health Test',
    'About 2 minutes at rest, under load and at rest again. Then it tells you clearly how worn the battery is.'],
  ['05_system_info', 'System Info for a DSi: model TWL-001, motherboard C/TWL-CPU-01, the first of two', 'System Info',
    'Eleven pages about your console: the exact model, the motherboard revision, the system version, the chips and more.'],
  ['06_touch_screen_test', 'The touch screen test with nine targets. Average error: 0.0 pixels', 'Tests you do yourself',
    'Tap targets to see how exact the touch screen is, look for dead pixels, and try every button, the hinge, the sound and the cameras.'],
  ['08_ds_lite_basic_check_melonDS', 'The Basic Health Check on a DS Lite: 98 out of 100, EXCELLENT', 'DS and DS Lite too',
    "They get the Basic Health Check, with every test that works on them. DS Medic takes on the colour you chose in the console's settings."],
];

const CHECKS = [
  ['NAND', "the DSi's internal memory: its chip, file system, system files and titles"],
  ['SD card or flashcart', 'file system, free space and real speed'],
  ['Battery and power', 'level, charger and wear'],
  ['Memory', 'main and video memory'],
  ['Firmware and settings', 'the header, and both copies of your settings'],
  ['Clock', 'date, time and whether it keeps time'],
  ['Touch screen', 'accuracy, dead spots and pressure'],
  ['Buttons and hinge', 'worn, stuck or bouncing switches'],
  ['Both screens', 'dead or stuck pixels, and the backlight'],
  ['Speakers and microphone', 'each speaker, a sweep of tones and the microphone'],
  ['Cameras', "both of the DSi's, live"],
  ['Wi-Fi', 'signal, busy channels and your connection'],
  ['Homebrew setup', 'TWiLight Menu++, Unlaunch or your flashcart'],
  ['Game slots', 'the DS slot, and the GBA slot of a DS or DS Lite'],
];

// The files, by build: { twl, dspico, flashcart }. Their addresses are the
// server's own, so that it can count the downloads. GitHub gives the file
// (index.js). A release without a file for the DSpico, until 1.3.2: the one for
// flashcarts is right for it.
function files(release) {
  const all = {};
  for (const [name, edition] of Object.entries(BUTTONS)) {
    const f = release?.files.find((x) => x.edition === edition);
    all[edition] = { name, url: `/get/${name}`, size: f ? `${Math.round(f.size / 1024)} KB` : '' };
  }
  if (!all.dspico.size) all.dspico = all.flashcart;
  return all;
}

const day = (date) =>
  new Date(date + 'T00:00:00Z').toLocaleDateString('en-GB', { day: 'numeric', month: 'long', year: 'numeric', timeZone: 'UTC' });

// What a link to this page looks like in a chat or on social media.
const head = (origin) => html`<meta name="description" content="${ABOUT}">
<link rel="canonical" href="${origin}/">
<meta property="og:type" content="website">
<meta property="og:site_name" content="DS Medic">
<meta property="og:title" content="Health check and repair for your DSi and DS">
<meta property="og:description" content="${ABOUT}">
<meta property="og:url" content="${origin}/">
<meta property="og:image" content="${origin}/social.png">
<meta property="og:image:width" content="1200">
<meta property="og:image:height" content="630">
<meta property="og:image:alt" content="DS Medic on a DSi: overall health 99 out of 100, EXCELLENT">
<meta name="twitter:card" content="summary_large_image">
`;

// Text from the admin page: its https:// links work, the rest stays text.
const linked = (text) =>
  text.split(/(https:\/\/[^\s<>"']*[^\s<>"'.,;:!?)])/).map((x, i) => (i % 2 ? html`<a href="${x}" rel="nofollow noopener">${x}</a>` : x));

const isoDay = (ms) => new Date(ms).toISOString().slice(0, 10);
const size = (n) => (n < 1024 * 1024 ? `${Math.ceil(n / 1024)} KB` : `${(n / 1024 / 1024).toFixed(1)} MB`);

// The three ways to get started. Each has the file that fits, so nobody has to
// know what the builds are. The last one: the file for a flashcart, where only
// the DSpico is compatible, or its own file for a DSpico in a DS.
const start = ({ twl, dspico, flashcart }) => [
  ['DSi or DSi XL', 'With TWiLight Menu++ or Unlaunch, DS Medic checks everything, also the NAND and the cameras.', twl,
    ['Copy it to the SD card, for example into <b>roms/nds</b>.', 'Start it from TWiLight Menu++.'],
    html`No homebrew yet? The <a href="https://dsi.cfw.guide/">DSi guide</a> shows how.`, ONLY_PICO, dspico],
  ['DS or DS Lite', dspico === flashcart ? 'With a flashcart: an R4, Acekard, DSTT, DSpico, SuperCard, EZ-Flash or one of 40 more.'
    : 'With a flashcart: an R4, Acekard, DSTT, SuperCard, EZ-Flash or one of 40 more.', flashcart,
    ["Copy it to the flashcart's microSD card.", "Start it from the card's menu."],
    'You get the Basic Health Check, with every test that works on a DS.', ...(dspico === flashcart ? [] : [OWN_PICO, dspico])],
  ['3DS or 2DS', 'With TWiLight Menu++, which starts DS Medic in DSi mode.', twl,
    ['Copy it to the SD card, for example into <b>roms/nds</b>.', 'Start it from TWiLight Menu++.'],
    'It checks everything except the NAND, which is different on a 3DS.', ONLY_PICO, dspico],
];
const ONLY_PICO = html`<h4>On a flashcart</h4>
<p class="quiet">Only compatible with the <b>DSpico</b>. Copy it to its microSD card and start it from its menu.</p>`;
const OWN_PICO = html`<h4>On a DSpico</h4>
<p class="quiet">This card has a file of its own, which checks the card's menu files too.</p>`;
const button = (file, look = 'button') => html`<a class="${look}" href="${file.url}" rel="nofollow">Download <span>${file.name}${file.size && `, ${file.size}`}</span></a>`;

const questions = (three) => [
  ['Can it brick my console?', html`The checks only read. A repair writes, but only after you confirm it, with a backup and a charged battery, and it is undone if
something fails. Writing to the NAND is never free of risk all the same, so DS Medic warns you each time and leaves the choice to you.`],
  ['Why does my DSi get the Basic Health Check?', html`It runs in DS mode, where no app can reach the NAND, the SD card slot or the cameras${three ? ', or it runs the file for flashcarts, which leaves them out' : ''}.
Start <b>DSMedic_TWL.nds</b> from TWiLight Menu++ or Unlaunch for the full check.`],
  ['Which flashcarts work?', html`On a DS or DS Lite, more than 40: R4, Acekard, DSTT, DSpico, SuperCard, EZ-Flash and others. On a DSi, DSi XL, 3DS or 2DS, DS Medic is
only compatible with the <b>DSpico</b> as a flashcart. With any other card, use TWiLight Menu++ on the SD card of the console.`],
  ['Do I need the internet?', html`No. Only updates, tools, new tips, unlocked features, reports and feedback use it, over the Wi-Fi settings that are saved on
your console.`],
  ['How do I update?', html`Choose <b>Check for Updates</b> in the app. If version 1.3.0 or 1.3.1 says that the server did not answer, copy the new file to your card
once: later versions update from the app again. <a href="${PROJECT}/releases">All versions</a> are on GitHub.`],
  ['What are unlocked features?', html`New things that a few testers try before everybody gets them. The people who run DS Medic unlock them for a console, and from
version 1.3.3 on the app looks for them when it goes online. If you want to help testing, send a report from the app and write its ID (it looks like
DM-7K3F-9QXC) in an <a href="${PROJECT}/issues">issue on GitHub</a>. Please do not post your serial number there.`],
  ['It found a problem. Who can help?', html`Repair Mode has a repair or a tip for most problems, and <b>Search online</b> opens a search on your phone. You can also
<a href="${PROJECT}/issues">ask on GitHub</a> with the report that DS Medic saved on your card.`],
];

// origin: this server's own address. release: the newest version that is out.
// downloads: the counter. Both are null when not known. news and files: from
// the admin page (all of it: store.js, front).
export function home(origin, { release, downloads, news = [], files: more = [] }) {
  const all = files(release);
  const { twl, dspico, flashcart } = all;
  const three = dspico !== flashcart;
  const changes = release?.notes.length > 0; // the same words that DS Medic shows before it updates itself
  const version = release && `Version ${release.version}`;
  return page('DS Medic: health check and repair for Nintendo DSi and DS', html`<div class="hero">
<div>
<h1>Health check and repair for your DSi and DS</h1>
<p class="lead">DS Medic is a free homebrew app for the Nintendo DSi, DSi XL, DS and DS Lite. It tests your console from the
battery to the cameras, gives it a score out of 100, and repairs many of the problems it finds.</p>
<p class="get"><a class="button" href="${twl.url}" rel="nofollow">Download for TWiLight Menu++ <span>DSi, DSi XL, 3DS and 2DS</span></a>
${three && html`<a class="button" href="${dspico.url}" rel="nofollow">Download for DSpico <span>DSi, DSi XL, DS, DS Lite, 3DS and 2DS</span></a>
`}<a class="button" href="${flashcart.url}" rel="nofollow">Download for flashcarts <span>DS and DS Lite${three ? '' : '. DSi, 3DS, 2DS: DSpico only'}</span></a></p>
<p class="quiet under">${release && html`${release.github ? html`<a href="${PROJECT}/releases/tag/v${release.version}">${version}</a>` : version}, ${day(release.date)}. `}${changes
&& html`<a href="#new">What's new?</a> `}<a href="#download">Which file do I need?</a></p>
${counterRow(downloads)}
</div>
<div class="ds">
<div class="half"><img src="${shot('02_quick_health_check')}" width="256" height="192"
alt="DS Medic on a DSi. Overall health: 99 out of 100, EXCELLENT. Below it, a score for each part of the console."></div>
<div class="hinge"></div>
<div class="half"><img src="${shot('02_quick_health_check')}" width="256" height="192" alt=""></div>
</div>
</div>
${news.length > 0 && html`
<h2 id="news">News</h2>
${news.map((x) => html`<article class="card"><h3>${x.title} <span class="quiet">${day(isoDay(x.at))}</span></h3>
<p class="said">${linked(x.text)}</p></article>
`)}`}
<h2 id="download">Which console do you have?</h2>
<div class="two ways">
${start(all).map(([console, about, file, steps, note, also, other]) => html`<section class="card">
<h3>${console}</h3>
<p class="quiet">${about}</p>
<ol>
<li>${button(file)}</li>
${steps.map((x) => html`<li>${x.split(/<b>(.*?)<\/b>/).map((part, i) => (i % 2 ? html`<b>${part}</b>` : part))}</li>
`)}</ol>
<p class="quiet small">${note}</p>${also && html`
<div class="also">${also}
${button(other, 'button plain')}</div>`}
</section>
`)}</div>
${more.length > 0 && html`
<h2 id="files">More downloads</h2>
<div class="card"><table class="more">${more.map((f) => html`<tr><td><a href="/files/${f.name}" rel="nofollow">${f.name}</a> <span class="quiet">${size(f.size)}</span></td>
<td>${f.about}</td></tr>
`)}</table></div>
`}
<h2 id="features">What it does</h2>
<ul class="shots">
${FEATURES.map(([name, alt, title, text]) => html`<li><img src="${shot(name)}" width="256" height="390" loading="lazy" alt="${alt}">
<h3>${title}</h3>
<p>${text}</p></li>
`)}</ul>

${changes && html`<h2 id="new">New in ${release.version}</h2>
<ul class="news">
${release.notes.map((what) => html`<li>${what}</li>
`)}</ul>
${release.github && html`<p class="quiet">The <a href="${PROJECT}/releases/tag/v${release.version}">release notes</a> have the details.</p>
`}
`}<h2 id="checks">Everything it checks</h2>
<ul class="checks">
${CHECKS.map(([what, about]) => html`<li><b>${what}</b> <span class="quiet">${about}</span></li>
`)}</ul>

<h2 id="safe">Safe for your console and your data</h2>
<div class="two">
<section class="card">
<h3>Your console</h3>
<ul>
<li>The checks never write to the NAND or the firmware. Only a repair does, after you confirm it.</li>
<li>Those repairs need a backup first, and are undone if a write fails.</li>
<li>Writing to the NAND is never free of risk, and you do it at your own risk. DS Medic warns you each time.</li>
<li>DS Medic checks every update and tool, byte for byte, before it uses it.</li>
</ul>
</section>
<section class="card">
<h3>Your data</h3>
<ul>
<li>No report is sent unless you agree on the console, and you can look at it before it goes.</li>
<li>What you send is encrypted on the console, for this server only.</li>
<li>It is never shared or used against you. After ${LIMITS.keepDays} days it is deleted.</li>
<li>You can delete it yourself at any time, from the console. <a href="/privacy">Your data and privacy</a> has the rest.</li>
</ul>
</section>
</div>

<h2 id="questions">Questions</h2>
${questions(three).map(([q, a]) => html`<details class="card"><summary>${q}</summary>
<p>${a}</p></details>
`)}
<h2 id="made">Made with the help of AI, and made well</h2>
<p>Some of DS Medic was made with Claude, an AI assistant, and so was some of this website. Both are really well made, and you can check that for yourself:</p>
<ul class="news">
<li>More than 11,000 automatic checks run before a version comes out: on a computer, on simulated consoles, and with the real files in an emulator.</li>
<li>The tests of the repairs cut the power at every single write. Afterwards everything has to be repaired, or exactly as it was.</li>
<li>All of it is open: the app, this website and its server. Anybody can read <a href="${PROJECT}">the source code</a> and <a href="${PROJECT}#testing">how it is tested</a>.</li>
</ul>`, { headers: { 'Cache-Control': 'no-cache' }, nav: NAV, head: head(origin), foot: FOOT }); // no-cache: the counter goes on
}
