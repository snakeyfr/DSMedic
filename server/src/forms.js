// DS Medic server - reading a form that a page of this server sent.
// SPDX-License-Identifier: MIT
import { fromUtf8, readBytes } from './bytes.js';

// Whether a page of this site sent it, and not another one.
export function fromHere(request, url) {
  const site = request.headers.get('Sec-Fetch-Site');
  const origin = request.headers.get('Origin');
  return (!site || site === 'same-origin') && (!origin || origin === url.origin);
}

// The page of this site that the visitor was on, or null when the browser does not say.
export function pageBefore(request, url) {
  const from = request.headers.get('Referer');
  const page = URL.canParse(from) ? new URL(from) : null;
  return page?.origin === url.origin ? page : null;
}

// The form's fields, or null when it is too big to be from here.
export async function fields(request, most) {
  const bytes = await readBytes(request, most);
  return bytes && new URLSearchParams(fromUtf8(bytes));
}
