// DS Medic server - the style sheet of all pages, and the icon of the website.
// The parts of the style sheet are in the folder style/.
// SPDX-License-Identifier: MIT
import { BASE, FONT_URL } from './style/base.js';
import { PRIVATE } from './style/private.js';
import { VISITORS } from './style/visitors.js';

export { FONT_URL };
export const STYLE = BASE + VISITORS + PRIVATE;

// The logo: a green square with a white cross and a heartbeat, as in the app (tools/gen_assets.py).
export const ICON = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32">
<rect x="1" y="1" width="30" height="30" rx="7" fill="#088656"/>
<path d="M13 5h6v7h7v6h-7v7h-6v-7H6v-6h7z" fill="#fff"/>
<path d="M4 26h8l2-4 3 6 2-2h9" fill="none" stroke="#bfe6d4" stroke-width="2" stroke-linejoin="round"/></svg>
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
