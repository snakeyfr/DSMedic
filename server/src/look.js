// DS Medic server - light or dark. The pages follow the visitor's device until
// they press the button at the top. Then their browser keeps the choice in a
// cookie, which holds one word and nothing else.
//
// All of this works without a script. The pages are the same for everybody.
// Only the small style sheet /look.css, which browsers ask for anew with each
// page, is not.
// SPDX-License-Identifier: MIT
import { fromHere, pageBefore } from './forms.js';

export const LOOK_URL = '/look.css';
const YEAR = 365 * 24 * 60 * 60;

// What replaces the light colours in style.js. The button then offers the other look.
const DARK = `
:root { color-scheme: dark; --bg: #101a16; --card: #18251f; --line: #2f463b; --here: #243c31; --text: #e4f0ea; --quiet: #a6bcb1;
  --accent: #62d3a3; --button: #0a7c50; --none: #56695f; --field: #6d877b; --hint: #93aa9e; --star: #e9b44c;
  --note: #1a3329; --note-bad: #40201d; --note-good: #1a3622;
  --shell: #22352c; --edge: #3a5548; --hinge: #1b2b24; --holes: #5f7f71; --pad: #b9cfc4; --frame: #060b09; }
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
