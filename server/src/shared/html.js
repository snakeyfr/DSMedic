// DS Medic server - HTML made safe: every value put into html`...` is
// escaped, unless it is itself a piece made with html`...`.
// SPDX-License-Identifier: MIT
import { LOOK_URL } from '../site/look.js';
import { FONT_URL, ICON_URL, STYLE_URL } from '../site/style.js';

class Piece {
  constructor(s) {
    this.s = s;
  }
  toString() {
    return this.s;
  }
}

const MAP = { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' };
const escape = (v) => String(v).replace(/[&<>"']/g, (c) => MAP[c]);

function put(v) {
  if (v === null || v === undefined || v === false || v === true) return '';
  if (v instanceof Piece) return v.s;
  if (Array.isArray(v)) return v.map(put).join('');
  return escape(v);
}

export function html(strings, ...values) {
  let out = strings[0];
  for (let i = 0; i < values.length; i++) out += put(values[i]) + strings[i + 1];
  return new Piece(out);
}

// What every page is sent with: no scripts at all, nothing from elsewhere,
// not inside another page's frame.
export const PAGE_HEADERS = {
  'Content-Type': 'text/html; charset=utf-8',
  'Content-Security-Policy':
    "default-src 'none'; style-src 'self'; img-src 'self'; font-src 'self'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'",
  'X-Content-Type-Options': 'nosniff',
  'X-Frame-Options': 'DENY',
  // not no-referrer: with that, browsers do not say which site a form is from
  'Referrer-Policy': 'same-origin',
  'Permissions-Policy': 'camera=(), microphone=(), geolocation=()',
  'Strict-Transport-Security': 'max-age=31536000',
};

const picture = (inside) => html`<svg viewBox="0 0 24 24" width="16" height="16" aria-hidden="true">${inside}</svg>`;
const MOON = picture(html`<path fill="currentColor" d="M20 14.5A8.5 8.5 0 0 1 9.5 4 8.5 8.5 0 1 0 20 14.5z"></path>`);
const SUN = picture(html`<circle cx="12" cy="12" r="4.5" fill="currentColor"></circle><path stroke="currentColor" stroke-width="2" stroke-linecap="round"
d="M12 2v3M12 19v3M2 12h3M19 12h3M4.9 4.9 7 7M17 17l2.1 2.1M4.9 19.1 7 17M17 7l2.1-2.1"></path>`);
// Light or dark (look.js). Both buttons are in every page, and the style sheet shows the one for the other look.
const LOOK = html`<form class="look" method="post"><button class="to-dark" formaction="/look/dark">${MOON}Dark mode</button><button
class="to-light" formaction="/look/light">${SUN}Light mode</button></form>`;

// look: a class for the whole page. nav: the menu at the top, side: a second one
// next to the page. top: the blue part, with the title. head: more for the head,
// foot: what stands below.
export function page(title, body, { status = 200, headers = {}, look = '', nav = '', side = '', top = '', head = '', foot = '' } = {}) {
  const doc = html`<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="theme-color" content="#122e58">
<title>${title}</title>
<link rel="icon" href="${ICON_URL}" type="image/svg+xml">
<link rel="preload" href="${FONT_URL}" as="font" type="font/woff2" crossorigin>
<link rel="stylesheet" href="${STYLE_URL}">
<link rel="stylesheet" href="${LOOK_URL}">
${head}</head>
<body${look && html` class="${look}"`}>
<header><div><a class="brand" href="/"><img src="${ICON_URL}" alt="" width="34" height="34">DS Medic</a>${nav}${LOOK}</div></header>
${side}<main>${top && html`<div class="top"><div>${top}</div></div>`}<div class="in">
${body}
</div></main>
${foot}</body>
</html>
`;
  return new Response(String(doc), { status, headers: { ...PAGE_HEADERS, ...headers } });
}
