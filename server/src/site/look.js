// DS Medic server - light or dark. The pages follow the visitor's device until
// they press the button at the top. Then their browser keeps the choice in a
// cookie, which holds one word and nothing else.
//
// All of this works without a script. The pages are the same for everybody.
// Only the small style sheet /look.css, which browsers ask for anew with each
// page, is not.
// SPDX-License-Identifier: MIT
import { fromHere, pageBefore } from '../shared/forms.js';

export const LOOK_URL = '/look.css';
const YEAR = 365 * 24 * 60 * 60;

// What replaces the light colours of style/base.js. The button then offers the other look.
export const DARK = `
:root { color-scheme: dark;
  --bg: #0b1626; --card: #13233a; --soft: #1c3252; --line: #2b4464; --here: #1d4a70; --text: #e6eefa; --quiet: #a9bcd6;
  --accent: #86bcfb; --button: #2068c4; --press: #2973d2; --field: #6e8aae; --hint: #93a8c4;
  --pass: #1f7d3c; --warn: #9a5b00; --fail: #c9382c; --info: #0f7088; --none: #58687e; --star: #f0b45c; --chart: #5b9bea;
  --note: #173354; --note-bad: #43211f; --note-good: #173a28;
  --bar: #0d1f3c; --bar-end: #123f7c; --on-bar-quiet: #b8cbe6; --shade: #0006;
  --shell: #e9eff7; --edge: #5f7694; --hinge: #a9bbd2; --frame: #060d18; }
.look .to-dark { display: none; }
.look .to-light { display: inline-flex; }
`;

const BY_COOKIE = { dark: DARK, light: '' };
const BY_DEVICE = `@media (prefers-color-scheme: dark) {${DARK}}`;

export function lookStyle(request) {
  const chosen = /(?:^|;\s*)look=(dark|light)(?:;|$)/.exec(request.headers.get('Cookie') || '')?.[1];
  return new Response(chosen ? BY_COOKIE[chosen] : BY_DEVICE,
    { headers: { 'Content-Type': 'text/css; charset=utf-8', 'X-Content-Type-Options': 'nosniff', 'Cache-Control': 'no-store' } });
}

// After a press of the button: keeps the choice and goes back to the page it was on.
export function chooseLook(request, url, look) {
  const from = pageBefore(request, url);
  // the whole address: a path that starts with // would lead to another site
  const headers = { Location: from ? from.href : url.origin + '/', 'Cache-Control': 'no-store' };
  if (fromHere(request, url)) headers['Set-Cookie'] = `look=${look}; Path=/; Max-Age=${YEAR}; Secure; HttpOnly; SameSite=Lax`;
  return new Response(null, { status: 303, headers });
}
