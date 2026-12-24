// DS Medic server - HTML made safe: every value put into html`...` is
// escaped, unless it is itself a piece made with html`...`.
// SPDX-License-Identifier: MIT
import { STYLE_URL } from './style.js';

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
    "default-src 'none'; style-src 'self'; img-src 'self'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'",
  'X-Content-Type-Options': 'nosniff',
  'X-Frame-Options': 'DENY',
  // not no-referrer: with that, browsers do not say which site a form is from
  'Referrer-Policy': 'same-origin',
  'Permissions-Policy': 'camera=(), microphone=(), geolocation=()',
  'Strict-Transport-Security': 'max-age=31536000',
};

export function page(title, body, { status = 200, headers = {}, nav = '', head = '', foot = '' } = {}) {
  const doc = html`<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="theme-color" content="#f2f9f5">
<title>${title}</title>
<link rel="icon" href="/icon.svg" type="image/svg+xml">
<link rel="stylesheet" href="${STYLE_URL}">
${head}</head>
<body>
<header><a class="brand" href="/"><img src="/icon.svg" alt="" width="28" height="28">DS Medic</a>${nav}</header>
<main>
${body}
</main>
${foot}</body>
</html>
`;
  return new Response(String(doc), { status, headers: { ...PAGE_HEADERS, ...headers } });
}
