// DS Medic server - how every page looks.
// SPDX-License-Identifier: MIT

export const STYLE = `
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

/* the pages for visitors */
.button:hover, button:hover { filter: brightness(1.15); }
nav a:hover { color: var(--text); }
.site { margin: 0 -12px 0 auto; }
footer { max-width: 1000px; margin: 0 auto; padding: 22px 16px 50px; border-top: 1px solid var(--line); }
footer a { margin-right: 18px; }
:target { scroll-margin-top: 16px; }

.hero { display: grid; grid-template-columns: minmax(0, 1fr) auto; gap: 20px 48px; align-items: center; padding: 26px 0 18px; }
.hero h1 { font-size: 42px; line-height: 1.12; letter-spacing: -0.015em; margin: 0 0 16px; text-wrap: balance; }
.lead { font-size: 18px; }
.get { display: grid; justify-content: start; gap: 10px; margin: 24px 0 16px; }
.get .button { font-size: 17px; line-height: 1.35; padding: 11px 20px 12px; margin: 0; }
.get span { display: block; font-size: 14px; font-weight: 400; color: #dbe8ff; }
.under a[href^="#"] { white-space: nowrap; margin-right: 12px; }

/* the download counter: the number above, what it counts below */
.count { display: flex; flex-wrap: wrap; gap: 14px 0; margin: 24px 0 0; }
.count div { display: flex; flex-direction: column-reverse; justify-content: flex-end; padding: 0 16px; border-left: 1px solid var(--line); }
.count div:first-child { padding-left: 0; border: 0; }
.count dt { color: var(--quiet); font-size: 14px; line-height: 1.35; white-space: nowrap; }
.count dd { margin: 0; font-size: 26px; font-weight: 700; line-height: 1.25; font-variant-numeric: tabular-nums; }
.count div:first-child dd { color: var(--accent); }

/* an open DS. Its two screens are the halves of one screenshot. */
.ds { --shell: #24355a; --edge: #3f578c; width: 448px; }
.half { display: grid; grid-template-columns: 1fr 256px 1fr; align-items: center; justify-items: center; padding: 24px 0;
  background: var(--shell); border: 1px solid var(--edge); border-radius: 30px 30px 6px 6px; }
.half img { display: block; width: 256px; height: 192px; object-fit: cover; object-position: top; outline: 8px solid #0a0f1b; }
.hinge + .half { border-radius: 6px 6px 30px 30px; }
.hinge + .half img { object-position: bottom; }
.hinge { height: 14px; margin: 0 44px; background: #182541; border: solid var(--edge); border-width: 0 1px; }
.half::before, .half::after { content: ""; width: 38px; height: 38px;
  background: radial-gradient(circle, #101a30 2px, transparent 2.6px) 0 0 / 9.5px 9.5px; }
.hinge + .half::before { width: 54px; height: 54px; background: linear-gradient(var(--text), var(--text)) center / 18px 54px no-repeat,
  linear-gradient(var(--text), var(--text)) center / 54px 18px no-repeat; }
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
.two .card { margin: 0; padding: 20px 22px; }
.two h3 { font-size: 18px; }
.two ol, .two ul { padding-left: 22px; }
.two li { margin-bottom: 8px; }
.news { max-width: 740px; padding-left: 22px; }
.news li { margin-bottom: 6px; }
.checks { display: grid; grid-template-columns: repeat(auto-fit, minmax(280px, 1fr)); gap: 14px 28px; }
.checks span { display: block; font-size: 15px; line-height: 1.45; }
.checks li { position: relative; padding-left: 28px; }
.checks li::before { content: ""; position: absolute; left: 4px; top: 4px; width: 7px; height: 13px; border: solid #4ade80;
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
  .site { margin-right: -6px; }
  .site a { font-size: 15px; padding: 8px 6px; }
  .two .card { padding: 18px 16px; }
  .two .button { font-size: 15px; padding: 9px 12px; }
  .ds { width: min(294px, 100%); margin: 10px auto 0; }
  .hero ~ h2 { font-size: 23px; margin-top: 44px; }
  /* one row to swipe through */
  .shots { display: flex; gap: 18px; overflow-x: auto; scroll-snap-type: x proximity; margin: 14px -16px 0; padding: 0 16px 14px; }
  .shots li { flex: 0 0 258px; scroll-snap-align: center; }
}
/* the buttons right below say the same */
@media (max-width: 380px) { .site a:first-child { display: none; } }
@media (prefers-reduced-motion: no-preference) { html { scroll-behavior: smooth; } }
`;

// A new look gets a new address. Browsers keep the old one for a while, and
// would show a new page with it.
let sum = 0x811c9dc5;
for (let i = 0; i < STYLE.length; i++) sum = Math.imul(sum ^ STYLE.charCodeAt(i), 0x01000193) >>> 0;
export const STYLE_URL = `/style.css?v=${sum.toString(16)}`;
