// DS Medic server - the download counter: a row of numbers for the home page,
// and a picture of the same numbers that GitHub shows on the project's page.
//
// downloads is what store.js counted: { github, website, console }, with null
// for GitHub's number when GitHub has not told it yet.
// SPDX-License-Identifier: MIT
import { html } from '../shared/html.js';

const num = (n) => (n === null ? '-' : n.toLocaleString('en-US'));

function cells({ github, website, console }, site) {
  const all = github === null ? null : github + website + console;
  const one = (n, single, more) => (n === 1 ? single : more);
  return [
    [num(all), one(all, 'download', 'downloads')],
    [num(github), 'on GitHub'],
    [num(website), site],
    [num(console), one(console, 'update on a DS', 'updates on a DS')],
  ];
}

export const counterRow = (downloads) =>
  downloads && html`<dl class="count">${cells(downloads, 'on this website').map(([n, what]) => html`<div><dt>${what}</dt><dd>${n}</dd></div>`)}</dl>`;

const CELL = 112;
const FONT = "system-ui, -apple-system, 'Segoe UI', Roboto, Helvetica, Arial, sans-serif";

export function counterPicture(downloads) {
  const all = cells(downloads || { github: null, website: null, console: null }, 'on the website');
  const width = CELL * all.length;
  const svg = html`<svg xmlns="http://www.w3.org/2000/svg" width="${width}" height="62" viewBox="0 0 ${width} 62" role="img" font-family="${FONT}" text-anchor="middle">
<title>DS Medic: ${all.map(([n, what]) => `${n} ${what}`).join(', ')}</title>
<rect x=".5" y=".5" width="${width - 1}" height="61" rx="11.5" fill="#fff" stroke="#b2c8e0"/>
<path d="M${CELL} 0H12A12 12 0 0 0 0 12V50A12 12 0 0 0 12 62H${CELL}z" fill="#0c5cbc"/>
${all.map(([n, what], i) => html`<g transform="translate(${i * CELL + CELL / 2})">
<text y="31" font-size="23" font-weight="700" fill="${i ? '#12223c' : '#fff'}">${n}</text><text y="49" font-size="12.5" fill="${i ? '#43577a' : '#e3eefb'}">${what}</text></g>
${i > 1 && html`<path d="M${i * CELL + 0.5} 14v34" stroke="#c5d5e8"/>
`}`)}</svg>
`;
  return new Response(String(svg), {
    headers: {
      'Content-Type': 'image/svg+xml; charset=utf-8',
      'X-Content-Type-Options': 'nosniff',
      // GitHub keeps pictures as long as this says
      'Cache-Control': `public, max-age=${downloads?.github == null ? 60 : 300}`,
    },
  });
}
