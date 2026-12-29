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
    'Quick Health Check', 'Checks the settings, battery, clock, memory, card and, on a DSi, every block of the NAND. It says what is fine, what is not, and what you can do about it.'],
  ['08_nand_map', 'top', 'A map with a small square for each block of the NAND. Two of them are red',
    'NAND Health', "Reads every block of a DSi's NAND, says how many are bad and which files they hit, and checks the system files. One or two bad blocks are normal."],
  ['10_screen_lab', 'top', 'A test picture with 32 steps from black to white',
    'Screen Lab', 'Test pictures as monitor testers use them: black and white level, grey steps, fine lines, flicker and motion.', NEW],
  ['11_sound_lab', 'top', 'How loud each speaker is from 125 to 6300 Hz. The lines for left and right lie on each other',
    'Sound Lab', 'Shows what the microphone hears as a live picture, plays any tone, and measures the range of both speakers.', NEW],
  ['12_chip_test', 'bottom', 'The Chip Test: all parts of the main chip are good',
    'Chip Test and Memory Test', 'Gives the hidden parts of the main chip work whose result is known, and writes seven patterns through the memory.', NEW],
  ['09_buttons', 'both', 'The buttons test. A drawing of the DSi shows the pressed buttons in green, and a list counts each press. Button A made a double contact',
    'Buttons, touch screen, sound, cameras', 'You press, touch and listen, and DS Medic measures: worn buttons that bounce, spots that do not answer, a camera that is slow.'],
  ['14_stress_test', 'top', 'The Stress Test in its ninth round, without an error',
    'Stress Test', 'Repeats the checks for minutes or hours and counts every error, to find faults that come and go.', NEW],
  ['16_battery_test', 'top', 'The Battery Test. Last test: 5 h 45 min until the battery was low, 7 h until the console was off',
    'Battery Test', 'Measures how long a full battery lasts, and puts the hours next to those of a new one. It takes hours: no chip in these consoles knows how worn the battery is.'],
  ['04_repair', 'bottom', 'Repair Mode, with what was found and tools below it',
    'Repair Mode', 'A repair or a tip for each problem. You see every change before it is made. Repairs that could do harm are experimental, and hidden until you turn them on.'],
  ['17_updates', 'bottom', 'Updates, with the branches Main and Beta and a list of all versions',
    'Updates over Wi-Fi', 'Gets new versions from the Main or the Beta branch, and checks each file before it uses it. You can go back at any time.'],
  ['18_experimental', 'top', 'The switch for the experimental tools. It says that they were not tested on real hardware as of December 23, 2026',
    'Risky tools stay hidden', 'Every repair that writes to the NAND, to the file system of a card or to the firmware is behind one switch. It is off, and it says why.'],
  ['15_ds_lite_melonDS', 'both', 'The Basic Health Check on a DS Lite: nothing wrong was found',
    'DS and DS Lite too', 'They get the Basic Health Check, with every test that works on them. DS Medic follows the language of the console: English, French, German, Italian or Spanish.'],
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
const button = (file, look = 'button') => html`<a class="${look}" href="${file.url}" rel="nofollow">Download ${file.version} <span>${file.name}${file.size && `, ${file.size}`}</span></a>`;
export const ways = (all) => html`<div class="two ways">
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
`)}</div>`;

const questions = (three) => [
  ['Can it brick my console?', html`The checks cannot: they only read. The repairs that write to the NAND could. They are <b>experimental</b>: as of December 23, 2026 they
have only been tried on simulated consoles and in an emulator, not on a real one. That is why they are off until you turn them on in the settings, and why we recommend
leaving them off.`],
  ['It says that the System Menu is damaged ("TMD damaged"), but my DSi works', html`That was a mistake of versions up to 1.3.2: they took the files of a newer
Unlaunch installer for damage. DS Medic knows them since 1.4.0.`],
  ['How worn is my battery?', html`No chip in these consoles says that. The slow way works: the <b>Battery Test</b> lets a full battery run until the console switches off,
and puts the hours next to those that Nintendo gives for a new one. The quick test of older versions was a guess, so it is gone.`],
  ['Why does my DSi get the Basic Health Check?', html`It runs in DS mode, where no app can reach the NAND, the SD card slot or the cameras${three ? ', or it runs the file for flashcarts, which leaves them out' : ''}.
Start <b>DSMedic_TWL.nds</b> from TWiLight Menu++ or Unlaunch for the full check.`],
  ['Which flashcarts work?', html`On a DS or DS Lite, more than 40: R4, Acekard, DSTT, DSpico, SuperCard, EZ-Flash and others. On a DSi, DSi XL, 3DS or 2DS, DS Medic is
only compatible with the <b>DSpico</b> as a flashcart. With any other card, use TWiLight Menu++ on the SD card of the console.`],
  ['Do I need the internet?', html`No. Only updates, tools, new tips, unlocked features, reports and feedback use it, over the Wi-Fi settings that are saved on
your console.`],
  ['How do I update?', html`In the app, choose <b>More</b>, then <b>Updates</b>, then <b>Main</b> or <b>Beta</b>. If version 1.3.0 or 1.3.1 says that the server did not answer, copy the new file to your card
once: later versions update from the app again. <a href="${PROJECT}/releases">All versions</a> are on GitHub.`],
  ['Where are its files?', html`Reports, settings and backups are in the folder <b>DSMedic</b> on your card. A check runs anew each time you start it, so there is
nothing old that could get stuck.`],
  ['Does it speak my language?', html`English, French, German, Italian and Spanish: it follows the language of the console. The translations were made with the help of AI.
If something sounds wrong, <a href="${PROJECT}/blob/main/lang/README.md">you can correct it</a>.`],
  ['My DSi does not start. What does the error mean?', html`<b>1-2435-8325</b>: the partition table or a file that the DSi needs to start is damaged. <b>2-2435-8325</b>: the
NAND could not be read, or the System Menu is damaged. "An error has occurred. Press and hold the Power Button": the System Menu started, but a system file is missing or damaged. The
<a href="${PROJECT}#when-a-dsi-does-not-start">project page</a> has more.`],
  ['What are Main, Beta and Tester?', html`The three branches that versions come out on. <b>Main</b> has the finished ones and is right for most people. <b>Beta</b> has
what comes next, for everybody who wants to try it. <b>Tester</b> is for the few consoles on the testers' list, and only they see it in the app. You can
go back to Main at any time.`],
  ['What are unlocked features?', html`New things that a few testers try before everybody gets them. The people who run DS Medic unlock them for one console, and they
work only there. The app looks for them when it goes online.`],
  ['How do I become a tester?', html`<a href="/tester">Ask here</a>, with the DS Medic ID that the app shows in its settings. From version 2.0 on, the app can ask by itself:
<b>More &gt; Settings &gt; Ask to be a tester</b>.`],
  ['It found a problem. Who can help?', html`Repair Mode has a repair or a tip for most problems, and <b>Search online</b> opens a search on your phone. You can also
<a href="${PROJECT}/issues">ask on GitHub</a> with the report that DS Medic saved on your card.`],
];

// The way to the beta builds. The page behind it also says when there is none that is newer than Main.
const betaCard = (beta) => html`<div class="card beta">
<div><h2 id="beta">Want new things sooner?</h2>
<p>The files above are finished versions: the <b>Main</b> branch. The <b>Beta</b> branch has what comes next, tried by fewer people. Everybody
can use it: choose <b>Beta</b> under <b>More &gt; Updates</b> in the app, and go back to <b>Main</b> at any time.</p>
${!beta && html`<p class="quiet">There is no beta right now: Main has the newest version.</p>
`}<p><a class="button" href="/beta">${beta ? html`Get the beta <span>DS Medic ${beta.name}</span>` : 'Go to the beta builds'}</a>
<a class="button plain" href="/tester">Become a tester</a></p></div>
<img src="${shot('03_tests')}" width="256" height="390" loading="lazy" alt="All Tests, the second tab of DS Medic: a tile for each part of the console">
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
<p class="lead">DS Medic is a free homebrew app for the Nintendo DSi, DSi XL, DS and DS Lite. It tests your console from the
memory to the cameras, says in plain words what it found, and helps you to fix it.</p>
<p class="get"><a class="button" href="${twl.url}" rel="nofollow">Download ${number}for TWiLight Menu++ <span>DSi, DSi XL, 3DS and 2DS</span></a>
${three && html`<a class="button" href="${dspico.url}" rel="nofollow">Download ${number}for DSpico <span>All DS, DSi and 3DS models</span></a>
`}<a class="button" href="${flashcart.url}" rel="nofollow">Download ${number}for flashcarts <span>DS and DS Lite${three ? '' : '. DSi, 3DS, 2DS: DSpico only'}</span></a>
<a class="button betas" href="/beta">Beta builds <span>${beta ? `DS Medic ${beta.name}` : 'What comes next, before it is finished'}</span></a></p>
<p class="under">${release && html`${release.tag ? html`<a href="${PROJECT}/releases/tag/${release.tag}">${version}</a>` : version}, ${day(release.date)}. `}${changes
&& html`<a href="#new">What's new?</a> `}<a href="#download">Which file do I need?</a></p>
<p class="notice"><b>AI notice:</b> DS Medic was made with the help of AI. <a href="/ai">How it is checked, and what that means for you</a></p>
</div>
<div>${openDS}
<p class="hint">Press the tabs on the lower screen to look around.${ahead && html` This is version 2.0, which comes out as a <a href="#beta">beta</a> first.`}</p>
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
${ahead && html`<p class="quiet text">The pictures show version 2.0, with its new look. The finished version looks different and does not have what is marked as new yet.</p>
`}${gallery(ahead)}

${changes && html`<h2 id="new">New in ${release.version}</h2>
<ul class="news">
${release.notes.map((what) => html`<li>${what}</li>
`)}</ul>
${release.tag && html`<p class="quiet">The <a href="${PROJECT}/releases/tag/${release.tag}">release notes</a> have the details.</p>
`}
`}<h2 id="checks">Everything it checks</h2>
${list(CHECKS, ahead)}

<h2 id="tools">Tools that come with it</h2>
${list(TOOLS, ahead)}

<h2 id="safe">Your console and your data</h2>
<div class="two">
<section class="card">
<h3>Your console</h3>
<ul>
<li>The checks only read. They never write to the NAND or the firmware.</li>
<li>Everything that does is <b>experimental</b> and off until you turn it on. It has not been tried on a real console yet, and you do it at your own risk.</li>
<li>If you turn it on: a repair of the NAND needs a charged battery and a checked backup, and is undone if a write fails.</li>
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
<div class="questions">
${questions(three).map(([q, a]) => html`<details class="card"><summary>${q}</summary>
<p>${a}</p></details>
`)}</div>
<h2 id="made">How it is made</h2>
<ul class="news">
<li>Claude, an AI assistant, helped write the code, the tests, and the website. A person decides what DS Medic does, and puts out every version.
<a href="/ai">More about that</a></li>
<li>More than 11,000 automatic checks run before a version comes out: on a computer, on simulated consoles, and with the real files in an emulator.</li>
<li>The tests of the repairs cut the power at every single write. Afterwards everything has to be repaired, or exactly as it was. In an emulated DSi, the
NAND repairs also fixed 11 kinds of damage in copies of a NAND, and the DSi's own menu started from every copy.</li>
<li>Every check names the public documentation that it rests on, and <a href="${PROJECT}/blob/main/SOURCES.md">the list of sources</a> also says what was not tested.</li>
<li>All of it is open: the app, this website and its server. <a href="${PROJECT}/blob/main/src/README.md">A map of the code</a> says where everything is, and
<a href="${PROJECT}/blob/main/BUILDING.md">you can build the files yourself</a>.</li>
</ul>

<h2 id="help">It keeps getting better</h2>
<div class="text"><p>What people find on their own consoles gets fixed first. A developer who read the code said that the scores and the quick battery test were guesses: they are
gone. Testers found wrong motherboard names and a false alarm in the NAND check. Thank you.</p>
<p><a class="button" href="/feedback">Send feedback</a> <a class="button plain" href="${PROJECT}/issues">Open an issue on GitHub</a></p></div>`,
  { headers: { 'Cache-Control': 'no-cache' }, nav: NAV, top, foot: FOOT, // no-cache: the counter goes on
    head: preview(origin, '/', 'A health check for your DSi and DS', ABOUT, PICTURE) });
}
