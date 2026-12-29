// DS Medic server - how the private pages look, on top of base.js.
// SPDX-License-Identifier: MIT

export const PRIVATE = `
.private { display: grid; grid-template-columns: 216px minmax(0, 1fr); grid-template-rows: auto 1fr; min-height: 100vh; font-size: 16px; }
.private header { grid-column: 1 / -1; }
.private header > div { max-width: none; }
.private header + main { grid-column: 1 / -1; } /* before the password, there is no menu */
.private .in { max-width: 1120px; margin: 0; padding: 26px 30px 60px; }
.private header + main .in { max-width: 560px; margin: 0 auto; }
.private h1 { font-size: 29px; }
.private h2 { font-size: 21px; margin: 34px 0 12px; }
.private .note { margin: 0 0 12px; }

/* the search field in the bar, and the menu at the side */
.find { flex: 1 1 260px; max-width: 440px; }
.find input { max-width: none; padding: 7px 16px; border: 1px solid #ffffff55; border-radius: 99px; color: #fff; background: #ffffff1c; }
.find input::placeholder { color: var(--on-bar-quiet); }
.find input:focus-visible { outline-color: #fff; border-radius: 99px; }
.side { display: flex; flex-direction: column; gap: 3px; padding: 20px 12px; background: var(--card); border-right: 1px solid var(--line); }
.side a { display: flex; align-items: center; gap: 11px; padding: 9px 13px; border-radius: 11px; font-weight: 700; color: var(--quiet); text-decoration: none; }
.side a:hover { color: var(--text); background: var(--soft); }
.side a[aria-current] { color: var(--text); background: var(--here); }
.side a[aria-current] .i { color: var(--accent); }
.open { margin-left: auto; padding: 0 9px; border-radius: 99px; font-size: 13.5px; font-weight: 800; color: #fff; background: var(--button); }

/* numbers, shortcuts, charts */
.tiles { display: grid; grid-template-columns: repeat(auto-fit, minmax(210px, 1fr)); gap: 14px; margin: 0 0 14px; }
.tiles.three { grid-template-columns: repeat(3, minmax(0, 1fr)); }
.tiles .card { margin: 0; line-height: 1.45; color: var(--quiet); }
.tiles .card > b { display: block; font-size: 29px; font-weight: 900; line-height: 1.25; color: var(--text); }
.tiles h3 { color: var(--text); }
.tiles .do { text-decoration: none; }
.tiles .do:hover { border-color: var(--accent); }
.tiles .do > b { font-size: 18px; color: var(--accent); }
.charts { display: grid; grid-template-columns: repeat(auto-fit, minmax(300px, 1fr)); gap: 14px; margin: 0 0 14px; }
.chart { margin: 0; }
.chart p { margin: 0 0 6px; }
.chart p b { font-size: 24px; font-weight: 900; color: var(--text); }
.chart svg { display: block; width: 100%; height: auto; overflow: visible; }
.chart text { font: 600 10.5px Nunito, system-ui, sans-serif; fill: var(--quiet); }
.chart .most { font-weight: 800; fill: var(--text); }
.grid { stroke: var(--line); stroke-width: 1; }
.axis { stroke: var(--field); stroke-width: 1; }
.bar rect { fill: transparent; }
.bar path, .meter .full { fill: var(--chart); }
.bar:hover rect { fill: var(--soft); }
.chart details { margin-top: 10px; font-size: 15px; }
.chart summary { font-weight: 600; color: var(--quiet); }
.meter { display: block; margin-top: 5px; fill: var(--soft); }
.meter.warn .full { fill: var(--warn); }
.meter.fail .full { fill: var(--fail); }
.share td { padding: 6px 0; }
.share td:last-child { width: 1%; padding-left: 16px; text-align: right; font-weight: 700; font-variant-numeric: tabular-nums; }

/* lists: a table with a line for each, or a card for each on a phone */
.rows { margin: 0 0 14px; background: var(--card); border: 1px solid var(--line); border-radius: 16px; border-spacing: 0; border-collapse: separate; overflow: hidden; }
.rows th, .rows td { padding: 10px 14px; }
.rows thead { font-size: 15px; background: var(--soft); }
.rows tbody tr:hover { background: var(--bg); }
.rows .more { display: block; font-size: 14.5px; }
.rows code { word-break: normal; }
.lines td { padding: 6px 0; }
.lines td:first-child { width: 74px; }
.name, .tester { display: inline-block; max-width: 230px; }
.tester { font-weight: 700; }
.tester::before { content: "\\2605\\00a0"; color: var(--star); }
.stars { color: var(--star); }
.pick { display: flex; gap: 14px; }
.under-rows { margin: 0 0 14px; }
.done { list-style: none; padding: 0; }
.done li { margin: 0; padding: 7px 0; border-bottom: 1px solid var(--line); }
.done li:last-child { border: 0; }
.dealt-with { background: none; box-shadow: none; }
.own-note { padding: 9px 14px; border-radius: 10px; background: var(--soft); }
.address { user-select: all; -webkit-user-select: all; overflow-wrap: anywhere; }

/* what can be done */
.tabs { display: flex; flex-wrap: wrap; gap: 6px; }
.tabs a { padding: 5px 15px; border: 1px solid var(--line); border-radius: 99px; font-weight: 700; color: var(--quiet); background: var(--card); text-decoration: none; }
.tabs a:hover { border-color: var(--accent); }
.tabs a[aria-current] { color: var(--text); background: var(--here); border-color: var(--here); }
.search { display: flex; flex-wrap: wrap; gap: 8px; margin: 0 0 14px; }
.search input:not([type=hidden]) { flex: 1 1 240px; max-width: none; }
.search button { margin: 0; }
.card .form { padding: 0; }
.choices { display: flex; flex-wrap: wrap; gap: 8px; }
.choices button, .choices .button { margin: 0; }
.chosen { background: var(--pass); border-color: var(--pass); }
.inline { display: inline; }
.acts { margin: 14px 0; }
.acts > div + div { margin-top: 10px; }
.feature { display: flex; flex-wrap: wrap; justify-content: space-between; align-items: center; gap: 6px 20px; padding: 12px 0; border-bottom: 1px solid var(--line); }
.feature:last-child { border: 0; }
.feature p { flex: 1 1 300px; margin: 0; }
.switches > div { display: flex; align-items: center; gap: 4px 12px; margin: 0 0 10px; }
.switches form { margin-left: auto; white-space: nowrap; }
.row { margin: 14px 0 0; }
.row input:not([type=hidden]) { width: 200px; }
.login { max-width: 460px; }
.login button { margin-top: 16px; }

@media (max-width: 860px) {
  .private { display: block; }
  .private .in { padding: 18px 16px 50px; }
  .private header > div { padding-bottom: 10px; }
  .find { order: 1; flex-basis: 100%; max-width: none; margin-top: 8px; }
  /* one row to swipe through */
  .side { flex-direction: row; gap: 4px; padding: 8px 12px; overflow-x: auto; border-right: 0; border-bottom: 1px solid var(--line); }
  .side a { flex: none; gap: 7px; padding: 7px 12px; }
  .rows, .rows tbody { display: block; border: 0; border-radius: 0; background: none; }
  .rows thead { display: none; }
  .rows tr { display: block; background: var(--card); border: 1px solid var(--line); border-radius: 14px; padding: 8px 14px; margin: 0 0 10px; }
  .rows td { display: flex; justify-content: space-between; gap: 14px; padding: 5px 0; border: 0; overflow-wrap: anywhere; }
  .rows td::before { content: attr(data-th); flex: none; color: var(--quiet); }
  .rows td > div { text-align: right; }
  .rows td[data-th=""] > div { text-align: left; }
  .rows td[data-th=""]::before { display: none; }
  .rows td:first-child { font-size: 17px; }
  .rows td:not(:first-child) .more { display: inline; }
  .tiles, .tiles.three { grid-template-columns: repeat(2, minmax(0, 1fr)); gap: 10px; }
  .tiles .card { padding: 13px 14px; font-size: 15px; }
  .tiles .card > b { font-size: 25px; }
  .tiles .do > b { font-size: 17px; }
  .form { padding: 18px 16px; }
}
`;
