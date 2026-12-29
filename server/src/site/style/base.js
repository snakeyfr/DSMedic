// DS Medic server - how every page looks: colours, letters, buttons, forms and
// tables. visitors.js and private.js add what only some pages need, and
// ../look.js has the dark colours.
// SPDX-License-Identifier: MIT

export const FONT_URL = '/fonts/nunito.woff2';

export const BASE = `
@font-face { font-family: Nunito; src: url("${FONT_URL}") format("woff2"); font-weight: 200 1000; font-display: swap; }

/* the same blue as in the app (src/app/ui/theme.c, "Ocean") */
:root { color-scheme: light;
  --bg: #ecf3fa; --card: #fff; --soft: #dfeaf6; --line: #c5d5e8; --here: #c2e6f5; --text: #12223c; --quiet: #43577a;
  --accent: #0c5cbc; --button: #0c5cbc; --press: #0a3c80; --field: #7088a8; --hint: #5a6d8a;
  --pass: #0c742c; --warn: #925200; --fail: #bc2018; --info: #08647c; --none: #586474; --star: #9c5c00; --chart: #0c5cbc;
  --note: #d9ebf9; --note-bad: #fbe6e3; --note-good: #dcf2e1;
  --bar: #122e58; --bar-end: #0c5cbc; --on-bar: #fff; --on-bar-quiet: #cfe1f7; --shade: #12305a1f;
  --shell: #fbfdff; --edge: #9cb2cf; --hinge: #c8d8ea; --pad: #9aa9c0; --frame: #1b2a44; }

* { box-sizing: border-box; }
html { -webkit-text-size-adjust: 100%; }
body { margin: 0; background: var(--bg); color: var(--text); font: 500 17px/1.6 Nunito, system-ui, sans-serif; overflow-wrap: break-word; }
h1, h2, h3, h4 { font-weight: 800; line-height: 1.25; text-wrap: balance; }
h1 { font-size: 32px; margin: 0 0 14px; }
h2 { font-size: 25px; margin: 44px 0 14px; }
h3 { font-size: 18px; margin: 0 0 8px; }
h4 { font-size: 16px; margin: 0 0 6px; }
b, th, summary, legend, label { font-weight: 700; }
p, ul, ol { margin: 0 0 14px; text-wrap: pretty; }
ul, ol { padding-left: 24px; }
li { margin-bottom: 6px; }
code { word-break: break-all; font-size: 0.92em; }
a { color: var(--accent); }
.in > :first-child { margin-top: 0; }
.quiet { color: var(--quiet); }
.small, small { font-size: 15px; }
/* in a table, a word without an end would make the whole page wider: texts from elsewhere, and names */
.long, .lines td:last-child { overflow-wrap: anywhere; }
.i { width: 1.25em; height: 1.25em; flex: none; vertical-align: -0.25em; }
a:focus-visible, button:focus-visible, input:focus-visible, select:focus-visible, textarea:focus-visible, summary:focus-visible {
  outline: 3px solid var(--accent); outline-offset: 2px; border-radius: 6px; }

/* the bar at the top of every page */
header { background: var(--bar); color: var(--on-bar); }
header > div { display: flex; flex-wrap: wrap; align-items: center; gap: 0 18px; max-width: 1140px; min-height: 62px; margin: 0 auto; padding: 0 20px; }
header a:focus-visible, header button:focus-visible, .top a:focus-visible { outline-color: #fff; }
.brand { display: inline-flex; align-items: center; gap: 11px; margin-right: auto; font-size: 21px; font-weight: 900; color: inherit; text-decoration: none; }
.brand img { border-radius: 8px; }
.look button { display: inline-flex; align-items: center; gap: 7px; margin: 0; padding: 6px 13px; font-size: 15px; font-weight: 600; color: var(--on-bar-quiet);
  background: #ffffff1c; border: 0; border-radius: 99px; box-shadow: none; }
.look button:hover { color: #fff; background: #ffffff33; }
.look .to-light { display: none; }

/* cards and notes */
.card { background: var(--card); border: 1px solid var(--line); border-radius: 16px; padding: 18px 20px; margin: 0 0 14px; box-shadow: 0 1px 2px var(--shade); }
.card > :last-child { margin-bottom: 0; }
.note { background: var(--note); border-left: 5px solid var(--accent); border-radius: 10px; padding: 11px 16px; }
.note.bad { background: var(--note-bad); border-color: var(--fail); }
.note.good { background: var(--note-good); border-color: var(--pass); }
.badge { display: inline-block; min-width: 30px; padding: 1px 9px; border-radius: 99px; font-size: 13px; font-weight: 800; line-height: 1.6;
  text-align: center; white-space: nowrap; color: #fff; background: var(--none); }
.badge.pass { background: var(--pass); } .badge.warn { background: var(--warn); } .badge.fail { background: var(--fail); }
.badge.info, .badge.new { background: var(--button); }
.badge + .badge { margin-left: 4px; }
h2 .badge, .big .badge { vertical-align: 3px; }

/* buttons */
button, .button { display: inline-block; font: inherit; font-weight: 800; line-height: 1.35; color: #fff; background: var(--button); border: 2px solid var(--button);
  border-radius: 12px; padding: 9px 18px; margin: 4px 0; text-align: center; text-decoration: none; cursor: pointer; }
button:hover, .button:hover { background: var(--press); border-color: var(--press); }
button.plain, .button.plain { color: var(--accent); background: var(--card); border-color: var(--line); }
button.plain:hover, .button.plain:hover { background: var(--soft); border-color: var(--accent); }
button.bad { background: var(--fail); border-color: var(--fail); }
button.bad:hover { filter: brightness(0.86); }
button.small, .button.small { padding: 4px 13px; margin: 0; font-size: 15px; border-radius: 10px; }

/* forms */
label { display: block; margin: 0 0 6px; }
input:where(:not([type=checkbox], [type=radio], [type=hidden], [type=file])), select, textarea { font: inherit; color: var(--text); background: var(--card);
  border: 1px solid var(--field); border-radius: 10px; padding: 9px 13px; width: 100%; max-width: 440px; }
input[type=file] { font: inherit; font-size: 15px; max-width: 100%; }
textarea { max-width: none; resize: vertical; }
::placeholder { color: var(--hint); opacity: 1; }
input[type=checkbox], input[type=radio] { width: 18px; height: 18px; flex: none; accent-color: var(--accent); transform: translateY(3px); margin: 0; }
.form { padding: 22px 24px; }
.form > p:last-child { margin: 14px 0 0; }
.field { margin: 0 0 16px; }
.field small, .card small { display: block; margin-top: 5px; font-weight: 500; color: var(--quiet); }
.check { display: flex; gap: 11px; align-items: baseline; margin: 10px 0; font-weight: 500; }
.check.deeper { margin-left: 28px; }
fieldset { border: 1px solid var(--line); border-radius: 12px; padding: 4px 18px 12px; margin: 0 0 18px; min-width: 0; }
legend { padding: 0 8px; margin-left: -8px; }
.apart { position: absolute; left: -5000px; width: 300px; } /* for robots only */

/* tables, and texts that open */
table { border-collapse: collapse; width: 100%; }
th, td { text-align: left; padding: 9px 10px; border-bottom: 1px solid var(--line); vertical-align: top; }
thead th { color: var(--quiet); }
tr:last-child > td, tr:last-child > th { border-bottom: 0; }
.facts th { width: 230px; padding-left: 0; color: var(--quiet); }
summary { cursor: pointer; }
details .lines { margin-top: 10px; }
details.card { padding: 0; }
details.card > summary { padding: 14px 20px; border-radius: 16px; }
details.card > p { margin: 0; padding: 0 20px 18px; }
details.card > table { margin: 0 20px 14px; width: calc(100% - 40px); }
.said { white-space: pre-line; overflow-wrap: anywhere; }
.big { font-size: 27px; font-weight: 900; line-height: 1.25; margin: 0 0 4px; }

@media (max-width: 560px) { .facts th { width: 110px; } th, td { padding: 8px 6px; } }
@media (prefers-reduced-motion: no-preference) {
  html { scroll-behavior: smooth; }
  a, button, .button, .card { transition: background-color 0.15s, border-color 0.15s, color 0.15s; }
}
`;
