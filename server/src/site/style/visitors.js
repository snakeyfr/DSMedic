// DS Medic server - how the pages for visitors look, on top of base.js.
// SPDX-License-Identifier: MIT

export const VISITORS = `
/* the menu in the bar */
.site { display: flex; flex-wrap: wrap; gap: 2px; }
.site a { padding: 8px 12px; border-radius: 10px; font-size: 16px; font-weight: 700; color: var(--on-bar-quiet); text-decoration: none; }
.site a:hover { color: #fff; background: #ffffff1c; }

/* the blue part below it, with a fine pattern as on the console */
.top { color: var(--on-bar); background: radial-gradient(#ffffff17 1px, transparent 1.5px) 0 0 / 8px 8px, linear-gradient(165deg, var(--bar) 15%, var(--bar-end)); }
.top > div { max-width: 1140px; margin: 0 auto; padding: 36px 20px 40px; }
.top :last-child { margin-bottom: 0; }
.top a { color: inherit; }
.lead { font-size: 20px; line-height: 1.5; }
.top .lead { max-width: 760px; color: var(--on-bar-quiet); }
.in { max-width: 1140px; margin: 0 auto; padding: 34px 20px 70px; }
.text > * { max-width: 780px; }
:target { scroll-margin-top: 82px; }

/* the home page: what it is, and an open DS whose tabs can be pressed */
.hero { display: grid; grid-template-columns: minmax(0, 1fr) 470px; gap: 28px 56px; align-items: center; padding: 14px 0 34px; }
.hero h1 { font-size: 48px; font-weight: 900; line-height: 1.08; letter-spacing: -0.02em; margin: 0 0 18px; }
.pill { display: inline-flex; align-items: center; gap: 8px; margin: 0 0 18px; padding: 5px 16px; border: 1px solid #ffffff55; border-radius: 99px;
  font-size: 16px; font-weight: 800; background: #ffffff1c; text-decoration: none; }
.pill:hover { background: #ffffff33; }
.get { display: grid; grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 10px; max-width: 540px; margin: 26px 0 16px; }
.get .button { margin: 0; padding: 10px 8px 11px; font-size: 15.5px; color: #fff; background: #ffffff1c; border-color: #ffffff55; }
.get .button:hover { background: #ffffff33; }
.get .button:first-child { grid-column: 1 / -1; padding: 13px 18px 14px; font-size: 20px; color: #0a3c80; background: #fff; border-color: #fff; }
.get .button:first-child:hover { background: #dcebfb; border-color: #dcebfb; }
.get .betas { grid-column: 1 / -1; background: none; }
.get span, .ways .button span, .beta .button span { display: block; font-size: 14.5px; font-weight: 600; }
.under { color: var(--on-bar-quiet); }
.under a[href^="#"] { white-space: nowrap; margin-right: 12px; }
.notice { max-width: 540px; margin: 20px 0 0; padding: 10px 16px; border: 1px solid #ffffff40; border-radius: 12px; font-size: 16px; color: var(--on-bar-quiet); }
.notice b { color: #fff; }
.hint { max-width: 470px; margin: 16px 0 0; text-align: center; font-size: 15.5px; color: var(--on-bar-quiet); }

.half { display: grid; grid-template-columns: 1fr 256px 1fr; align-items: center; justify-items: center; padding: 24px 0;
  background: var(--shell); border: 1px solid var(--edge); border-radius: 34px 34px 10px 10px; }
.lower { border-radius: 10px 10px 34px 34px; box-shadow: 0 26px 50px -18px #00000070; }
.hinge { height: 15px; margin: 0 50px; background: var(--hinge); border: solid var(--edge); border-width: 0 1px; }
.half::before, .half::after { content: ""; width: 26px; height: 20px; background: linear-gradient(var(--pad) 4px, transparent 0 9px, var(--pad) 0 13px, transparent 0) no-repeat; }
.lower::before { width: 58px; height: 58px; background: linear-gradient(var(--pad), var(--pad)) center / 19px 58px no-repeat,
  linear-gradient(var(--pad), var(--pad)) center / 58px 19px no-repeat; border-radius: 6px; }
.lower::after { width: 66px; height: 66px; background: radial-gradient(circle at 50% 14%, var(--pad) 9px, transparent 9.8px),
  radial-gradient(circle at 14% 50%, var(--pad) 9px, transparent 9.8px), radial-gradient(circle at 86% 50%, var(--pad) 9px, transparent 9.8px),
  radial-gradient(circle at 50% 86%, var(--pad) 9px, transparent 9.8px); }
.screen { position: relative; width: 256px; height: 192px; background: var(--frame); outline: 9px solid var(--frame); border-radius: 1px; }
.screen img { position: absolute; inset: 0; width: 256px; height: 192px; object-fit: cover; object-position: top; opacity: 0; }
.lower .screen img { object-position: bottom; }
.ds > input { position: absolute; opacity: 0; pointer-events: none; }
.ds label { position: absolute; bottom: 0; width: 20%; height: 29px; margin: 0; border-radius: 4px; font-size: 0; cursor: pointer; }
.ds label:hover { box-shadow: inset 0 0 0 2px var(--accent); }
${[1, 2, 3, 4, 5].map((n) => `#tab${n}:checked ~ .half img:nth-of-type(${n}) { opacity: 1; }
.ds label:nth-of-type(${n}) { left: ${(n - 1) * 20}%; }
#tab${n}:focus-visible ~ .lower label:nth-of-type(${n}) { box-shadow: inset 0 0 0 3px var(--fail); }`).join('\n')}

/* the download counter, half on the blue: the number above, what it counts below */
.in > .count { margin-top: -78px; }
.count { display: grid; grid-template-columns: repeat(4, minmax(0, 1fr)); margin: 0; padding: 16px 6px; background: var(--card); border: 1px solid var(--line);
  border-radius: 18px; box-shadow: 0 8px 24px -10px var(--shade); }
.count div { display: flex; flex-direction: column-reverse; justify-content: flex-end; text-align: center; padding: 0 10px; border-left: 1px solid var(--line); }
.count div:first-child { border: 0; }
.count dt { color: var(--quiet); font-size: 15.5px; line-height: 1.35; }
.count dd { margin: 0; font-size: 31px; font-weight: 900; line-height: 1.2; font-variant-numeric: tabular-nums; }
.count div:first-child dd { color: var(--accent); }

/* three things to know first */
.know { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 18px 34px; list-style: none; margin: 34px 0 0; padding: 0; }
.know li, .checks li { display: grid; grid-template-columns: auto minmax(0, 1fr); grid-template-rows: auto 1fr; gap: 0 14px; margin: 0; line-height: 1.45; }
.know .i, .checks .i { grid-row: span 2; width: 44px; height: 44px; padding: 9px; border-radius: 12px; color: var(--accent); background: var(--soft); }
.know li > span, .checks li > span { font-size: 15.5px; color: var(--quiet); }
.checks { display: grid; grid-template-columns: repeat(auto-fill, minmax(300px, 1fr)); gap: 20px 30px; list-style: none; margin: 18px 0 0; padding: 0; }
.checks b .badge, .shots h3 .badge { margin-left: 6px; vertical-align: 2px; }

/* the files */
.two { display: grid; grid-template-columns: repeat(auto-fit, minmax(290px, 1fr)); gap: 18px; margin: 0 0 18px; }
.two .card { margin: 0; padding: 22px 24px; }
.two .small { margin-top: auto; }
section.card { display: flex; flex-direction: column; }
.ways h3 { font-size: 22px; font-weight: 900; }
.ways ol { margin: 14px 0; counter-reset: list-item 0; }
.ways li:first-child { list-style: none; margin: 0 0 14px -24px; counter-increment: list-item 0; }
.ways .button { display: block; padding: 11px 16px 12px; margin: 0; }
@supports (grid-template-rows: subgrid) {
  .ways section { display: grid; grid-row: span 5; grid-template-rows: subgrid; row-gap: 0; }
}
.also { border-top: 1px solid var(--line); margin-top: 14px; padding-top: 16px; }
.also p { margin: 0 0 12px; font-size: 16px; }
.more td { padding: 10px 12px 10px 0; }
.more td:last-child { overflow-wrap: anywhere; }
.card.beta { display: grid; grid-template-columns: minmax(0, 1fr) auto; gap: 16px 40px; align-items: center; margin: 18px 0 0; padding: 26px 30px; }
.beta h2 { margin: 0 0 10px; }
.beta p:last-child { margin: 0; }
.beta p { max-width: 640px; }
.beta img { width: 200px; height: 305px; border: 5px solid var(--frame); border-radius: 12px; background: var(--frame); }

/* pictures of it, cut to the upper or the lower screen */
.shots { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 20px; list-style: none; margin: 18px 0 0; padding: 0; }
.shots li { display: flex; flex-direction: column; margin: 0; overflow: hidden; background: var(--card); border: 1px solid var(--line); border-radius: 16px; box-shadow: 0 1px 2px var(--shade); }
.shots .wide { grid-column: span 2; }
.shots .pictures { display: flex; gap: 3px; background: var(--frame); border-bottom: 1px solid var(--line); }
.shots img { display: block; flex: 1 1 0; min-width: 0; width: 100%; height: auto; aspect-ratio: 4 / 3; object-fit: cover; object-position: top; }
.shots img.down { object-position: bottom; }
.shots h3 { margin: 15px 18px 4px; font-size: 19px; }
.shots p { margin: 0 18px 17px; font-size: 16px; line-height: 1.5; color: var(--quiet); }

.news { max-width: 820px; }
article h3 span { font-weight: 500; font-size: 15px; margin-left: 6px; }
.questions { max-width: 860px; }
.questions details { margin-bottom: 10px; }

footer { background: var(--bar); color: var(--on-bar-quiet); }
footer > div { max-width: 1140px; margin: 0 auto; padding: 28px 20px 44px; }
footer a { color: #fff; }
footer p { max-width: 760px; margin: 0; }
footer p:first-child { margin-bottom: 12px; font-weight: 700; }
footer p:first-child a { margin-right: 20px; white-space: nowrap; }

@media (min-width: 861px) { body:not(.private) header { position: sticky; top: 0; z-index: 5; } }
@media (max-width: 1060px) {
  .hero { grid-template-columns: minmax(0, 1fr) 304px; gap: 28px 40px; }
  .hero h1 { font-size: 40px; }
  .half { grid-template-columns: 256px; justify-content: center; padding: 20px 0; border-radius: 26px 26px 8px 8px; }
  .lower { border-radius: 8px 8px 26px 26px; }
  .half::before, .half::after { display: none; }
  .shots { grid-template-columns: repeat(2, minmax(0, 1fr)); }
}
@media (max-width: 860px) {
  /* the menu gets a row of its own, below the name and the button for light and dark */
  header > div { min-height: 0; padding-top: 10px; padding-bottom: 4px; }
  .site { order: 1; flex-basis: 100%; margin: 2px -10px 0; }
  .site a { padding: 7px 10px; }
  .know { grid-template-columns: minmax(0, 1fr); }
}
@media (max-width: 720px) {
  body { font-size: 16.5px; }
  h2 { font-size: 23px; margin-top: 38px; }
  .top > div { padding-top: 26px; }
  .hero { grid-template-columns: minmax(0, 1fr); }
  .hero h1 { font-size: 36px; }
  .lead { font-size: 18px; }
  .ds, .hint { width: min(304px, 100%); margin-left: auto; margin-right: auto; }
  .count { grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 12px 0; padding: 14px 4px; }
  .count div:first-child { grid-column: 1 / -1; flex-direction: row-reverse; justify-content: center; align-items: baseline; gap: 8px; }
  .count div:nth-child(2) { border: 0; }
  .count dt { font-size: 14.5px; }
  .count div:first-child dt { font-size: 18px; }
  .count div:not(:first-child) dd { font-size: 23px; }
  .card.beta { grid-template-columns: minmax(0, 1fr); padding: 22px 20px; }
  .beta img { justify-self: center; }
  .shots { grid-template-columns: minmax(0, 1fr); }
  .shots .wide { grid-column: auto; }
  .shots .wide .pictures { flex-direction: column; }
  .wide-only { display: none; }
}
@media (max-width: 420px) { .get { grid-template-columns: minmax(0, 1fr); } .site a { padding: 7px 8px; font-size: 15.5px; } }
`;
