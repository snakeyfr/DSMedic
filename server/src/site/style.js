// DS Medic server - the style sheet of all pages, and the icon of the website.
// The parts of the style sheet are in the folder style/.
// SPDX-License-Identifier: MIT
import { BASE, FONT_URL } from './style/base.js';
import { PRIVATE } from './style/private.js';
import { VISITORS } from './style/visitors.js';

export { FONT_URL };
export const STYLE = BASE + VISITORS + PRIVATE;

// An open DS with a cross and a heartbeat, as in the app (tools/gen_assets.py).
export const ICON = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 36 36">
<defs><linearGradient id="a" x2="0" y2="1"><stop stop-color="#2f7fe0"/><stop offset="1" stop-color="#0c4aa0"/></linearGradient>
<linearGradient id="b" x2="0" y2="1"><stop stop-color="#1f5fb4"/><stop offset="1" stop-color="#0e2654"/></linearGradient></defs>
<rect width="36" height="36" rx="8.5" fill="url(#a)"/>
<g transform="translate(4 2)">
<rect x="3.6" y="13.8" width="20.8" height="4.4" rx="1" fill="#bedcff"/>
<rect width="28" height="15" rx="3.4" fill="#fff"/><rect y="17" width="28" height="15" rx="3.4" fill="#fff"/>
<rect x="5.4" y="3.4" width="17.2" height="8.6" rx=".8" fill="url(#b)"/><rect x="5.4" y="20.4" width="17.2" height="8.6" rx=".8" fill="url(#b)"/>
<path d="M12.7 4.1h2.6v2.3h2.3V9h-2.3v2.3h-2.6V9h-2.3V6.4h2.3z" fill="#fff"/>
<path d="M6.2 25h3.4l1.6-2.8 2.4 5.4 2-5 1.4 2.4h4.8" fill="none" stroke="#8ce0ff" stroke-width="1.2" stroke-linejoin="round" stroke-linecap="round"/>
</g></svg>
`;

// What changes gets a new address. Browsers keep the old one for a while, and
// would show a new page with it.
function sum(text) {
  let n = 0x811c9dc5;
  for (let i = 0; i < text.length; i++) n = Math.imul(n ^ text.charCodeAt(i), 0x01000193) >>> 0;
  return n.toString(16);
}
export const STYLE_URL = `/style.css?v=${sum(STYLE)}`;
export const ICON_URL = `/icon.svg?v=${sum(ICON)}`;
