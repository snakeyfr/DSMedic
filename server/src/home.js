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

// The two files. Their addresses are the server's own, so that it can count
// the downloads. GitHub gives the file (index.js).
function files(release) {
  return Object.entries(BUTTONS).map(([name, edition]) => {
    const f = release?.files.find((x) => x.edition === edition);
    return { name, url: `/get/${name}`, size: f ? `${Math.round(f.size / 1024)} KB` : '' };
  });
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

// origin: this server's own address. release: the newest one that is out
// (lists.js). downloads: the counter (store.js). Both are null when not known.
export function home(origin, { release, downloads }) {
  const [twl, cart] = files(release);
  const news = release?.notes.length > 0; // the same words that DS Medic shows before it updates itself
  return page('DS Medic: health check and repair for Nintendo DSi and DS', html`<div class="hero">
<div>
<h1>Health check and repair for your DSi and DS</h1>
<p class="lead">DS Medic is a free homebrew app for the Nintendo DSi, DSi XL, DS and DS Lite. It tests the battery,
memory, storage, screens, buttons, sound, cameras and Wi-Fi, gives you a score out of 100, and repairs many of the
problems it finds.</p>
<p class="get"><a class="button" href="${twl.url}" rel="nofollow">Download for TWiLight Menu++ <span>DSi, DSi XL, 3DS and 2DS</span></a>
<a class="button" href="${cart.url}" rel="nofollow">Download for flashcarts <span>DS, DS Lite and others</span></a></p>
<p class="quiet under">${release && html`<a href="${PROJECT}/releases/tag/v${release.version}">Version ${release.version}</a>, ${day(release.date)}. `}${news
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

<h2 id="features">What it does</h2>
<ul class="shots">
${FEATURES.map(([name, alt, title, text]) => html`<li><img src="${shot(name)}" width="256" height="390" loading="lazy" alt="${alt}">
<h3>${title}</h3>
<p>${text}</p></li>
`)}</ul>

<h2 id="download">Which file do I need?</h2>
<p>Both work on every model, so take the one that fits how you start homebrew. If your console can't start homebrew yet,
follow the <a href="https://dsi.cfw.guide/">DSi guide</a> first, or get a flashcart.</p>
<div class="two">
<section class="card">
<h3>TWiLight Menu++ or Unlaunch</h3>
<p class="quiet">For a DSi, DSi XL, 3DS or 2DS. This one gives a DSi the full check.</p>
<ol>
<li><a class="button" href="${twl.url}" rel="nofollow">Download ${twl.name}</a> <span class="quiet">${twl.size}</span></li>
<li>Copy it to the SD card, for example into <b>roms/nds</b>.</li>
<li>Start it from TWiLight Menu++.</li>
</ol>
</section>
<section class="card">
<h3>Flashcart</h3>
<p class="quiet">For a DS or DS Lite, and any other console with an R4, Acekard, DSTT, DSpico, SuperCard or one of 40 more.</p>
<ol>
<li><a class="button" href="${cart.url}" rel="nofollow">Download ${cart.name}</a> <span class="quiet">${cart.size}</span></li>
<li>Copy it to the flashcart's microSD card.</li>
<li>Start it from the card's menu.</li>
</ol>
</section>
</div>
<p class="quiet">Most flashcarts run in DS mode, where no app can reach a DSi's NAND, SD card slot or cameras. Already have
DS Medic 1.3.0 or newer? <b>Check for Updates</b> in the app gets the next one. If that fails in 1.3.0 or 1.3.1, wait 6
minutes at <b>Update available</b> before you choose Update, or copy the new file to your card.
<a href="${PROJECT}/releases">All versions</a> are on GitHub.</p>

${news && html`<h2 id="new">New in ${release.version}</h2>
<ul class="news">
${release.notes.map((what) => html`<li>${what}</li>
`)}</ul>
<p class="quiet">The <a href="${PROJECT}/releases/tag/v${release.version}">release notes</a> have the details.</p>

`}<h2 id="checks">Everything it checks</h2>
<ul class="checks">
${CHECKS.map(([what, more]) => html`<li><b>${what}</b> <span class="quiet">${more}</span></li>
`)}</ul>

<h2 id="safe">Safe for your console and your data</h2>
<div class="two">
<section class="card">
<h3>Your console</h3>
<ul>
<li>The checks never write to the NAND or the firmware. Only a repair does, after you confirm it.</li>
<li>Those repairs need a backup first, and are undone if a write fails.</li>
<li>Writing to the NAND is never free of risk, and you do it at your own risk. DS Medic warns you each time.</li>
<li>Updates and tools are official releases. DS Medic checks each one before it uses it.</li>
</ul>
</section>
<section class="card">
<h3>Your data</h3>
<ul>
<li>Nothing is sent unless you agree on the console, and you can look at a report before it goes.</li>
<li>What you send is encrypted on the console, for this server only.</li>
<li>It is never shared or used against you. After ${LIMITS.keepDays} days it is deleted.</li>
<li>You can delete it yourself at any time, from the console. <a href="/privacy">Your data and privacy</a> has the rest.</li>
</ul>
</section>
</div>`, { headers: { 'Cache-Control': 'no-cache' }, nav: NAV, head: head(origin), foot: FOOT }); // no-cache: the counter goes on
}
