// How the pages look: light and dark, whether every text can be read, and the letters.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { after, before, test } from 'node:test';
import { DARK } from '../src/site/look.js';
import { BASE, FONT_URL } from '../src/site/style/base.js';
import { ROOT, browser, start } from './harness.mjs';

let s;
before(async () => {
  s = await start();
});
after(() => s?.stop());

test('light or dark: as the device is set, until somebody chooses', async () => {
  const b = browser(s);
  const css = async () => (await b.get('/look.css')).text;
  assert.match(await css(), /^@media \(prefers-color-scheme: dark\) \{\s*:root \{ color-scheme: dark;\s+--bg: #/);
  const press = (look, headers) => b.post('/look/' + look, {}, headers);
  const dark = await press('dark', { Referer: 'https://ds.example/feedback?sent=DM-2345-6789' });
  assert.deepEqual([dark.status, dark.where], [303, 'https://ds.example/feedback?sent=DM-2345-6789'], 'back to the same page');
  assert.match(dark.set, /^look=dark; Path=\/; Max-Age=31536000; Secure; HttpOnly; SameSite=Lax$/);
  assert.match(await css(), /^\s*:root \{ color-scheme: dark;\s+--bg: #/);
  assert.equal((await press('light')).where, 'https://ds.example/');
  assert.equal(await css(), '', 'light is what style.css has');
  const r = await b.get('/look.css');
  assert.deepEqual([r.headers.get('Cache-Control'), r.headers.get('Content-Type')], ['no-store', 'text/css; charset=utf-8']);
  // only from a page of this site, and only to one
  assert.equal((await press('dark', { Referer: 'https://evil.example/x' })).where, 'https://ds.example/');
  assert.equal((await press('dark', { Referer: 'https://ds.example//evil.example/' })).where, 'https://ds.example//evil.example/');
  assert.equal((await press('dark', { Origin: 'https://evil.example', 'Sec-Fetch-Site': 'cross-site' })).set, null);
  assert.equal((await b.get('/look/dark')).status, 404);
  assert.equal((await press('pink')).status, 404);
  b.cookie = 'look=dark';
  for (const page of ['/', '/privacy', '/ai', '/beta', '/feedback', '/nothing', '/admin/login'])
    assert.match((await b.get(page)).text, /<link rel="stylesheet" href="\/look\.css">[^]*formaction="\/look\/dark"[^]*formaction="\/look\/light"/, page);
});

// name -> colour, as six hex digits
const colours = (style) => Object.fromEntries([...style.matchAll(/--([\w-]+): #([0-9a-f]{6}|[0-9a-f]{3})(?=[;\s])/g)]
  .map(([, name, c]) => [name, c.length === 3 ? c.replace(/./g, '$&$&') : c]));
const LIGHT_ONES = colours(BASE);
const DARK_ONES = { ...LIGHT_ONES, ...colours(DARK) };

// https://www.w3.org/TR/WCAG22/#dfn-contrast-ratio
function contrast(a, b) {
  const light = (c) => {
    const [r, g, blue] = c.match(/../g).map((x) => parseInt(x, 16) / 255).map((x) => (x <= 0.04045 ? x / 12.92 : ((x + 0.055) / 1.055) ** 2.4));
    return 0.2126 * r + 0.7152 * g + 0.0722 * blue;
  };
  const [x, y] = [light(a), light(b)].sort((m, n) => n - m);
  return (x + 0.05) / (y + 0.05);
}

// what is written on what
const TEXTS = {
  text: ['bg', 'card', 'soft', 'here', 'note', 'note-bad', 'note-good'], quiet: ['bg', 'card', 'soft'],
  accent: ['bg', 'card', 'soft', 'note', 'note-bad', 'note-good'], hint: ['card'],
  'on-bar': ['bar', 'bar-end'], 'on-bar-quiet': ['bar', 'bar-end'],
  white: ['button', 'press', 'pass', 'warn', 'fail', 'info', 'none', 'bar', 'bar-end'],
};
// borders and signs that have to be seen
const SIGNS = { field: ['card'], star: ['card', 'bg'], chart: ['card'], accent: ['here'] };

for (const [name, look] of Object.entries({ light: LIGHT_ONES, dark: DARK_ONES })) {
  test(`every text can be read in the ${name} look`, () => {
    const all = { ...look, white: 'ffffff' };
    const bad = [];
    for (const [pairs, least] of [[TEXTS, 4.5], [SIGNS, 3]]) // AA in WCAG 2.2, 1.4.3 and 1.4.11
      for (const [front, backs] of Object.entries(pairs))
        for (const back of backs) {
          assert.ok(all[front] && all[back], `${front} on ${back}`);
          const n = contrast(all[front], all[back]);
          if (n < least) bad.push(`${front} on ${back}: ${n.toFixed(2)}, not ${least}`);
        }
    assert.deepEqual(bad, []);
  });
}

test('every light colour has a dark one, or is named here', () => {
  const dark = colours(DARK);
  assert.deepEqual(Object.keys(LIGHT_ONES).filter((x) => !dark[x]), ['on-bar', 'pad'], 'the same in both');
  assert.deepEqual(Object.keys(dark).filter((x) => !LIGHT_ONES[x]), []);
  assert.ok(Math.abs(contrast('ffffff', '000000') - 21) < 0.01 && Math.abs(contrast('777777', 'ffffff') - 4.48) < 0.01, 'as WCAG has it');
});

test('the letters come from this server, and a browser keeps them', async () => {
  const r = await s.get(FONT_URL);
  assert.deepEqual([r.status, r.headers.get('Content-Type'), r.headers.get('Cache-Control')], [200, 'font/woff2', 'public, max-age=31536000, immutable']);
  assert.ok(Buffer.from(await r.arrayBuffer()).equals(readFileSync(join(ROOT, 'docs', FONT_URL))));
  const page = await s.get('/');
  assert.match(page.headers.get('Content-Security-Policy'), /font-src 'self'/);
  assert.ok((await page.text()).includes(`<link rel="preload" href="${FONT_URL}" as="font" type="font/woff2" crossorigin>`));
  assert.match(await (await s.get('/fonts/Nunito-OFL.txt')).text(), /SIL OPEN FONT LICENSE Version 1\.1/, 'its licence is next to it');
});
