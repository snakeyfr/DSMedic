// DS Medic server - how every page looks, and its icon. look.js has the dark colours.
// SPDX-License-Identifier: MIT

export const STYLE = `
/* the same light green as in the app (src/app/ui/ui.c) */
:root { color-scheme: light; --bg: #f2f9f5; --card: #fff; --line: #c3dcd0; --here: #d6eae0; --text: #182b24; --quiet: #465e54;
  --accent: #076b46; --button: #07794d; --pass: #0c742c; --warn: #925200; --fail: #bc2018; --none: #54655d; --field: #718a7e; --hint: #5e746a; --star: #9c5c00;
  --note: #e0f1e8; --note-bad: #fbe6e3; --note-good: #ddf3e1;
  --shell: #d6eae0; --edge: #a8ccbc; --hinge: #bfdccf; --holes: #7a9c8d; --pad: #182b24; --frame: #20342c; }
* { box-sizing: border-box; }
body { margin: 0; background: var(--bg); color: var(--text); font: 16px/1.55 system-ui, sans-serif; overflow-wrap: break-word; }
header, main { max-width: 1000px; margin: 0 auto; padding: 0 16px; }
header { display: flex; flex-wrap: wrap; align-items: center; gap: 8px 20px; padding-top: 14px; padding-bottom: 10px; }
main { padding-bottom: 60px; }
.brand { display: inline-flex; align-items: center; gap: 10px; font-weight: 700; font-size: 18px; color: var(--text); text-decoration: none; }
nav { display: flex; flex-wrap: wrap; gap: 4px; }
nav a, .tabs a { padding: 8px 12px; border-radius: 8px; color: var(--quiet); text-decoration: none; }
/* the button for the other look (look.js) */
.look button { display: inline-flex; align-items: center; gap: 7px; margin: 0; padding: 5px 12px; font-size: 14px; font-weight: 400; color: var(--quiet);
  background: none; border: 1px solid var(--line); border-radius: 99px; }
.look button:hover { color: var(--text); filter: none; }
.look .to-light { display: none; }
nav a[aria-current], .tabs a[aria-current] { background: var(--here); color: var(--text); }
.tabs { display: flex; flex-wrap: wrap; gap: 4px; }
a { color: var(--accent); }
a:focus-visible, button:focus-visible, input:focus-visible, select:focus-visible, textarea:focus-visible, summary:focus-visible {
  outline: 3px solid var(--accent); outline-offset: 2px; }
h1 { font-size: 28px; line-height: 1.2; margin: 22px 0 14px; }
h2 { font-size: 20px; margin: 32px 0 10px; }
h3 { font-size: 16px; margin: 0 0 8px; }
p, ul, ol { margin: 0 0 14px; }
code { word-break: break-all; }
/* in a table, a word without an end would make the whole page wider: texts from elsewhere, and names */
.long, .lines td:last-child { overflow-wrap: anywhere; }
.name, .tester { display: inline-block; max-width: 230px; }
.quiet { color: var(--quiet); }
.card { background: var(--card); border: 1px solid var(--line); border-radius: 12px; padding: 16px; margin: 0 0 14px; }
.card > :last-child { margin-bottom: 0; }
.note { background: var(--note); border-left: 4px solid var(--accent); border-radius: 6px; padding: 10px 14px; }
.note.bad { background: var(--note-bad); border-color: var(--fail); }
.note.good { background: var(--note-good); border-color: var(--pass); }
.tiles { display: grid; grid-template-columns: repeat(auto-fit, minmax(180px, 1fr)); gap: 12px; }
.tiles.three { grid-template-columns: repeat(3, minmax(0, 1fr)); }
.tiles .card { margin: 0; color: var(--quiet); }
.tiles .card > b { display: block; font-size: 26px; color: var(--text); }
.tiles h3 { color: var(--text); }
table { border-collapse: collapse; width: 100%; }
th, td { text-align: left; padding: 8px 10px; border-bottom: 1px solid var(--line); vertical-align: top; }
thead th { color: var(--quiet); font-weight: 600; }
.share td, .lines td { padding: 5px 0; }
.share td:last-child { text-align: right; }
.lines td:first-child { width: 70px; }
.facts th { width: 150px; padding-left: 0; color: var(--quiet); font-weight: 600; }
tr:last-child > td, tr:last-child > th { border-bottom: 0; }
.badge { display: inline-block; min-width: 30px; padding: 1px 8px; border-radius: 6px; font-size: 13px; font-weight: 700;
  text-align: center; color: #fff; background: var(--none); }
.badge.pass { background: var(--pass); } .badge.warn { background: var(--warn); } .badge.fail { background: var(--fail); }
.badge.info { background: var(--button); }
.badge + .badge { margin-left: 4px; }
.stars { color: var(--star); }
summary { cursor: pointer; }
details .lines { margin-top: 10px; }
label { display: block; margin: 0 0 6px; }
input:where(:not([type=checkbox], [type=radio], [type=hidden])), select, textarea { font: inherit; color: var(--text); background: var(--bg);
  border: 1px solid var(--field); border-radius: 8px; padding: 9px 12px; width: 100%; max-width: 420px; }
textarea { max-width: none; resize: vertical; }
::placeholder { color: var(--hint); }
.row { margin: 14px 0 0; }
.row input:not([type=hidden]) { width: 200px; }
button, .button { display: inline-block; font: inherit; font-weight: 600; color: #fff; background: var(--button); border: 0;
  border-radius: 8px; padding: 9px 16px; text-decoration: none; cursor: pointer; margin: 4px 0; }
button.plain, .button.plain { background: var(--none); }
button.bad { background: var(--fail); }
button.small, .button.small { padding: 4px 12px; margin: 0; font-size: 15px; }
.inline { display: inline; }
.login { max-width: 460px; }
.login button { margin-top: 14px; }
@media (max-width: 560px) { .facts th { width: 110px; } th, td { padding: 7px 6px; } nav { gap: 0; } nav a { padding: 8px 9px; } }

/* the private pages */
.admin { margin-left: auto; }
.search { display: flex; flex-wrap: wrap; gap: 8px; margin: 0 0 10px; }
.search input:not([type=hidden]) { flex: 1 1 240px; max-width: none; }
.search button { margin: 0; }
.tabs a { padding: 6px 12px; }
.do { display: block; text-decoration: none; }
.do:hover { border-color: var(--accent); }
.tiles .do > b { font-size: 18px; color: var(--accent); }
.big { font-size: 30px; font-weight: 700; line-height: 1.2; margin: 0 0 4px; }
.said { white-space: pre-line; overflow-wrap: anywhere; }
.under-rows { margin: 0 0 14px; }
.tester { font-weight: 600; }
.tester::before { content: "\\2605\\00a0"; color: var(--star); }
.acts { list-style: none; padding: 0; }
.acts li { padding: 4px 0; }
.rows { margin: 0 0 14px; }
.rows .more { display: block; font-size: 14px; }
.pick { display: flex; gap: 14px; }
.rows code { word-break: normal; }
.form { padding: 18px 20px; }
.form > p:last-child { margin: 14px 0 0; }
.apart { position: absolute; left: -5000px; width: 300px; } /* for robots only */
.field { margin: 0 0 14px; }
.field label { font-weight: 600; }
.field small, .card small { display: block; margin-top: 5px; color: var(--quiet); font-size: 14px; }
.check { display: flex; gap: 10px; align-items: baseline; margin: 10px 0; }
.check.deeper { margin-left: 28px; }
input[type=checkbox], input[type=radio] { width: 17px; height: 17px; flex: none; accent-color: var(--accent); transform: translateY(2px); margin: 0; }
fieldset { border: 1px solid var(--line); border-radius: 10px; padding: 4px 16px 14px; margin: 0 0 16px; min-width: 0; }
legend { padding: 0 8px; font-weight: 600; }
.feature { display: flex; flex-wrap: wrap; justify-content: space-between; align-items: center; gap: 4px 20px; padding: 10px 0; border-bottom: 1px solid var(--line); }
.feature:last-child { border: 0; }
.feature p { flex: 1 1 300px; margin: 0; }
.choices { display: flex; flex-wrap: wrap; gap: 6px; }
.choices button { margin: 0; }
.chosen { background: var(--pass); }
.switches > div { display: flex; align-items: center; gap: 4px 12px; margin: 0 0 10px; }
.switches form { margin-left: auto; white-space: nowrap; }
.acts { margin: 0 0 14px; }
.pick { user-select: all; -webkit-user-select: all; overflow-wrap: anywhere; font-size: 15px; }
.acts.card { margin: 14px 0; padding: 14px 16px; }
.acts > div + div { margin-top: 10px; }
@media (max-width: 860px) {
  /* each row becomes a card of its own */
  .rows, .rows tbody { display: block; }
  .rows thead { display: none; }
  .rows tr { display: block; background: var(--card); border: 1px solid var(--line); border-radius: 12px; padding: 8px 14px; margin: 0 0 10px; }
  .rows td { display: flex; justify-content: space-between; gap: 14px; padding: 5px 0; border: 0; overflow-wrap: anywhere; }
  .rows td::before { content: attr(data-th); flex: none; color: var(--quiet); }
  .rows td > div { text-align: right; }
  .rows td[data-th=""] > div { text-align: left; }
  .rows td[data-th=""]::before { display: none; }
  .rows td:first-child { font-size: 17px; }
  .rows td:not(:first-child) .more { display: inline; }
  .tiles, .tiles.three { grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 10px; }
  .tiles .card { padding: 12px 14px; font-size: 15px; }
  .admin a { padding: 6px 8px; font-size: 15px; }
  .form { padding: 16px 14px; }
}

/* the pages for visitors */
.button:hover, button:hover { filter: brightness(0.88); }
nav a:hover { color: var(--text); }
.site { margin: 0 -12px 0 auto; }
.small { font-size: 15px; }
footer { max-width: 1000px; margin: 0 auto; padding: 22px 16px 50px; border-top: 1px solid var(--line); }
footer p:first-child a { margin-right: 18px; white-space: nowrap; }
:target { scroll-margin-top: 16px; }

.hero { display: grid; grid-template-columns: minmax(0, 1fr) auto; gap: 20px 48px; align-items: center; padding: 26px 0 18px; }
.hero h1 { font-size: 42px; line-height: 1.12; letter-spacing: -0.015em; margin: 0 0 16px; text-wrap: balance; }
.lead { font-size: 18px; }
.get { display: grid; justify-content: start; gap: 10px; margin: 24px 0 16px; }
.get .button { font-size: 17px; line-height: 1.35; padding: 11px 20px 12px; margin: 0; }
.get span, .ways .button span { display: block; font-size: 14px; font-weight: 400; color: #e6f6ee; }
.under a[href^="#"] { white-space: nowrap; margin-right: 12px; }
.notice { max-width: 560px; margin: 18px 0 0; padding: 9px 14px; border: 1px solid var(--line); border-radius: 10px; color: var(--quiet); font-size: 15px; }
.notice b { color: var(--text); }

/* the download counter: the number above, what it counts below */
.count { display: flex; flex-wrap: wrap; gap: 14px 0; margin: 24px 0 0; }
.count div { display: flex; flex-direction: column-reverse; justify-content: flex-end; padding: 0 16px; border-left: 1px solid var(--line); }
.count div:first-child { padding-left: 0; border: 0; }
.count dt { color: var(--quiet); font-size: 14px; line-height: 1.35; white-space: nowrap; }
.count dd { margin: 0; font-size: 26px; font-weight: 700; line-height: 1.25; font-variant-numeric: tabular-nums; }
.count div:first-child dd { color: var(--accent); }

/* an open DS. Its two screens are the halves of one screenshot. */
.ds { width: 448px; }
.half { display: grid; grid-template-columns: 1fr 256px 1fr; align-items: center; justify-items: center; padding: 24px 0;
  background: var(--shell); border: 1px solid var(--edge); border-radius: 30px 30px 6px 6px; }
.half img { display: block; width: 256px; height: 192px; object-fit: cover; object-position: top; outline: 8px solid var(--frame); }
.hinge + .half { border-radius: 6px 6px 30px 30px; }
.hinge + .half img { object-position: bottom; }
.hinge { height: 14px; margin: 0 44px; background: var(--hinge); border: solid var(--edge); border-width: 0 1px; }
.half::before, .half::after { content: ""; width: 38px; height: 38px;
  background: radial-gradient(circle, var(--holes) 2px, transparent 2.6px) 0 0 / 9.5px 9.5px; }
.hinge + .half::before { width: 54px; height: 54px; background: linear-gradient(var(--pad), var(--pad)) center / 18px 54px no-repeat,
  linear-gradient(var(--pad), var(--pad)) center / 54px 18px no-repeat; }
.hinge + .half::after { width: 60px; height: 60px; background: radial-gradient(circle at 50% 15%, var(--accent) 8px, transparent 8.7px),
  radial-gradient(circle at 15% 50%, var(--accent) 8px, transparent 8.7px), radial-gradient(circle at 85% 50%, var(--accent) 8px, transparent 8.7px),
  radial-gradient(circle at 50% 85%, var(--accent) 8px, transparent 8.7px); }

.shots, .checks { list-style: none; padding: 0; }
.shots { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 30px 34px; margin: 18px 0 0; }
.shots img { display: block; width: 256px; height: 390px; border: 1px solid var(--line); border-radius: 10px; }
.shots h3 { font-size: 18px; margin: 14px 0 4px; }
.shots p { color: var(--quiet); margin: 0; }
.hero ~ h2 { font-size: 26px; margin: 58px 0 12px; }
.two { display: grid; grid-template-columns: repeat(auto-fit, minmax(290px, 1fr)); gap: 16px; margin: 0 0 14px; }
.three { grid-template-columns: repeat(auto-fit, minmax(210px, 1fr)); }
.two .card { margin: 0; padding: 20px 22px; }
.two h2, .two h3 { font-size: 18px; margin: 0 0 8px; }
.two ol, .two ul { padding-left: 22px; }
.two li { margin-bottom: 8px; }
.two .small { margin-top: auto; }
section.card { display: flex; flex-direction: column; }
.ways li:first-child { list-style: none; margin: 0 0 14px -22px; }
.ways .button { display: block; line-height: 1.35; padding: 10px 16px 11px; margin: 0; }
.ways ol { margin: 14px 0; counter-reset: list-item 0; }
.ways li:first-child { counter-increment: list-item 0; }
@supports (grid-template-rows: subgrid) {
  .ways section { display: grid; grid-row: span 5; grid-template-rows: subgrid; row-gap: 0; }
}
.also { border-top: 1px solid var(--line); margin-top: 14px; padding-top: 14px; }
.also h4 { font-size: 16px; margin: 0 0 4px; }
.also p { font-size: 15px; margin: 0 0 12px; }
details.card { padding: 0; }
details.card > summary { padding: 13px 18px; font-weight: 600; }
details.card > p { margin: 0; padding: 0 18px 16px; }
details.card > table { margin: 0 18px 14px; width: calc(100% - 36px); }
article h3 span { font-weight: 400; font-size: 14px; margin-left: 6px; }
.more td { padding: 9px 12px 9px 0; }
.more td:last-child { overflow-wrap: anywhere; }
.news { max-width: 740px; padding-left: 22px; }
.news li { margin-bottom: 6px; }
.checks { display: grid; grid-template-columns: repeat(auto-fit, minmax(280px, 1fr)); gap: 14px 28px; }
.checks span { display: block; font-size: 15px; line-height: 1.45; }
.checks li { position: relative; padding-left: 28px; }
.checks li::before { content: ""; position: absolute; left: 4px; top: 4px; width: 7px; height: 13px; border: solid var(--button);
  border-width: 0 3px 3px 0; transform: rotate(42deg); }

@media (max-width: 900px) {
  .ds { width: 294px; }
  .half { grid-template-columns: 256px; justify-content: center; padding: 18px 0; border-radius: 24px 24px 6px 6px; }
  .hinge + .half { border-radius: 6px 6px 24px 24px; }
  .half::before, .half::after { display: none; }
  .shots { grid-template-columns: repeat(2, minmax(0, 1fr)); }
}
@media (max-width: 660px) {
  .hero { grid-template-columns: minmax(0, 1fr); padding-top: 10px; }
  .hero h1 { font-size: 32px; }
  .lead { font-size: 17px; }
  .get { justify-content: stretch; }
  .get .button { text-align: center; }
  /* the sum on a line of its own, the three others side by side */
  .count { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 8px 0; }
  .count div { padding: 0 12px; }
  .count div:first-child { grid-column: 1 / -1; flex-direction: row-reverse; align-items: baseline; gap: 8px; }
  .count div:nth-child(2) { padding-left: 0; border: 0; }
  .count dt { white-space: normal; }
  .count div:first-child dt { font-size: 17px; }
  .count div:not(:first-child) dd { font-size: 22px; }
  header { column-gap: 8px; }
  .wide { display: none; }
  .site a { font-size: 15px; padding: 8px 6px; }
  .two .card { padding: 18px 16px; }
  .two .button { padding: 9px 12px; }
  .ds { width: min(294px, 100%); margin: 10px auto 0; }
  .hero ~ h2 { font-size: 23px; margin-top: 44px; }
  /* one row to swipe through */
  .shots { display: flex; gap: 18px; overflow-x: auto; scroll-snap-type: x proximity; margin: 14px -16px 0; padding: 0 16px 14px; }
  .shots li { flex: 0 0 258px; scroll-snap-align: center; }
}
@media (max-width: 860px) {
  /* the menu gets a row of its own, below the name and the button for light and dark */
  header { row-gap: 2px; }
  header form { margin-left: auto; }
  .admin, .site { order: 1; flex-basis: 100%; margin: 0 -8px; }
}
/* the buttons right below say the same */
@media (max-width: 370px) { .site a:first-child { display: none; } }
@media (prefers-reduced-motion: no-preference) { html { scroll-behavior: smooth; } }
`;

export const ICON = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32">
<rect x="1" y="1" width="30" height="30" rx="7" fill="#088656"/>
<path d="M13 5h6v7h7v6h-7v7h-6v-7H6v-6h7z" fill="#fff"/>
<path d="M4 26h8l2-4 3 6 2-2h9" fill="none" stroke="#bfe6d4" stroke-width="2" stroke-linejoin="round"/></svg>
`;

// What changes gets a new address. Browsers keep the old one for a while, and
// would show a new page with it.
function sum(text) {
  let n = 0x811c9dc5;
  for (let i = 0; i < text.length; i++) n = Math.imul(n ^ text.charCodeAt(i), 0x01000193) >>> 0;
  return n.toString(16);
}
export const STYLE_URL = `/style.css?v=${sum(STYLE)}`;
export const ICON_URL = `/icon.svg?v=${sum(ICON)}`;
