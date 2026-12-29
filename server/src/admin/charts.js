// DS Medic server - the charts of the private pages: plain SVG, because these
// pages run no scripts. The browser shows the exact number of a column when the
// mouse rests on it, and each chart has all its numbers in a table below it.
// SPDX-License-Identifier: MIT
import { html } from '../shared/html.js';
import { num } from './pieces.js';

const [WIDTH, HEIGHT] = [320, 104];
const [LEFT, TOP, BOTTOM] = [30, 14, 16]; // room for the scale, the highest number and the days
const PLOT = HEIGHT - TOP - BOTTOM;

// The top of the scale: 2, 4, 10, 20, 40, 100 ... so that its half is a whole number too.
export function niceTop(most) {
  for (let ten = 1; ; ten *= 10)
    for (const x of [2, 4, 10]) if (x * ten >= most) return x * ten;
}

const short = (n) => (n >= 10_000 ? `${n / 1000}K` : num(n));

// A column with round corners at the top.
function column(x, width, tall) {
  const [y, foot] = [TOP + PLOT - tall, TOP + PLOT];
  const r = Math.min(3, width / 2, tall);
  return `M${x} ${foot}V${y + r}Q${x} ${y} ${x + r} ${y}H${x + width - r}Q${x + width} ${y} ${x + width} ${y + r}V${foot}Z`;
}

// points: [{ label, n }], the oldest first. what: what is counted, for a sentence.
export function columns(title, what, points) {
  const most = Math.max(...points.map((p) => p.n));
  const sum = points.reduce((all, p) => all + p.n, 0);
  const top = niceTop(most);
  const slot = (WIDTH - LEFT) / points.length;
  const width = Math.min(24, slot - 2);
  const highest = points.findIndex((p) => p.n === most);
  const line = (n) => {
    const y = TOP + PLOT - (n / top) * PLOT;
    return html`<path class="grid" d="M${LEFT} ${y}H${WIDTH}"></path><text x="${LEFT - 5}" y="${y + 3}" text-anchor="end">${short(n)}</text>`;
  };
  const bars = points.map((p, i) => {
    const x = LEFT + i * slot;
    return html`<g class="bar"><title>${p.label}: ${num(p.n)}</title><rect x="${x}" y="${TOP}" width="${slot}" height="${PLOT}"></rect>${
      p.n > 0 && html`<path d="${column(x + (slot - width) / 2, width, Math.max(1, (p.n / top) * PLOT))}"></path>`}</g>`;
  });
  const middle = LEFT + (highest + 0.5) * slot;
  const [first, last] = [points[0].label, points[points.length - 1].label];
  return html`<section class="card chart"><h3>${title}</h3><p class="quiet"><b>${num(sum)}</b> ${what}</p>
<svg viewBox="0 0 ${WIDTH} ${HEIGHT}" role="img" aria-label="${title}: ${num(sum)} from ${first} to ${last}">
${most > 0 && [line(top), line(top / 2)]}${bars}<path class="axis" d="M${LEFT} ${TOP + PLOT}H${WIDTH}"></path>
${most > 0 && html`<text class="most" x="${Math.min(WIDTH - 10, Math.max(LEFT + 8, middle))}" y="${TOP + PLOT - (most / top) * PLOT - 4}" text-anchor="middle">${num(most)}</text>`}
<text x="${LEFT}" y="${HEIGHT - 3}">${first}</text><text x="${WIDTH}" y="${HEIGHT - 3}" text-anchor="end">${last}</text></svg>
<details><summary>All numbers</summary><table class="share">${[...points].reverse().map((p) => html`<tr><td>${p.label}</td><td>${num(p.n)}</td></tr>`)}</table></details></section>`;
}

// A thin bar for a share between 0 and 1.
export const meter = (share, look = '') => html`<svg class="meter ${look}" width="100%" height="6" aria-hidden="true"><rect width="100%" height="6" rx="3"></rect>${
  share > 0 && html`<rect class="full" width="${Math.max(2, Math.round(share * 100))}%" height="6" rx="3"></rect>`}</svg>`;

// Names with how many there are of each, the most common first. rows: [{ name, c }].
export function shares(title, rows) {
  const most = Math.max(1, ...rows.map((r) => r.c));
  return html`<section class="card"><h3>${title}</h3>${rows.length
    ? html`<table class="share">${rows.map((r) => html`<tr><td>${r.name}${meter(r.c / most)}</td><td>${num(r.c)}</td></tr>`)}</table>`
    : html`<p class="quiet">None yet</p>`}</section>`;
}
