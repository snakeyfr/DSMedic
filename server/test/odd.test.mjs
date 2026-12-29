// Odd input: what no console and no browser sends, to every address, every
// kind of sealed message and every button of the admin page. The server may
// refuse it, but it must not fail over it, and never give back what somebody
// typed as part of a page.
//
// The input is random, but the same each time. ODD=<number> tries another one.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { after, before, test } from 'node:test';
import { FEATURES } from '../src/store/testers.js';
import { browser, deviceId, feedback, report, start, token, wrongTags } from './harness.mjs';

let seed = Number(process.env.ODD || 1);
function random(n) {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) % n;
}
const pick = (list) => list[random(list.length)];
const some = (n, make) => Array.from({ length: n }, make);

const MARK = `<x7 y="'>&`; // has to be escaped wherever it comes back
const ODD = [
  '', ' ', '0', '-1', '1', '1e99', 'NaN', '99999999999999999999', 'null', 'undefined', 'true', '[]', '{}', '%', '%00', '%zz', '\0', '\n', '\r\n',
  MARK, `${MARK}${MARK}`, '__proto__', 'constructor', 'toString', 'hasOwnProperty', "' OR 1=1 --", '"; DROP TABLE reports; --', '../../../etc/passwd',
  '/', '//', '\\', 'ü'.repeat(70), '😀', '\ud800', '\u202e', '‘–’', 'x'.repeat(5000), 'a b c '.repeat(300), 'one\n\n[fix]\nsection = *\ntitle = x',
  '1.3.2', '1.4.0', '9.9.9.9', '1.', 'TW1234567890', '1A2B-3C4D-5E6F-7081', 'DM-2345-6789', 'DSMedic_TWL.nds', 'twl', 'testers', 'everyone', 'nobody', 'all',
  'off', 'save', 'website', 'updates', 'storage', '*', 'DELETE', 'reports', 'csv', 'json', '2026-12-23', '/roms/nds/x.nds', '/sys/HWINFO_S.dat',
];
const odd = () => (random(4) ? pick(ODD) : pick(ODD) + pick(ODD));
const bytes = (n) => Uint8Array.from({ length: n }, () => random(256));

const failed = (status) => status >= 500 && status !== 502; // 502: the stand-in for GitHub has nothing
const isPage = (headers) => /^text\/html/.test(headers.get('Content-Type') || '');

let s;
before(async () => {
  s = await start();
});
after(() => s?.stop());

// How often something went wrong inside, as the store counts it.
async function mistakes() {
  const me = browser(s);
  await me.login();
  const page = (await me.get('/admin')).text;
  return /A message from a console could not be handled/.test(page);
}

function checkPage(what, headers, text) {
  assert.ok(!text.includes('<x7'), `${what}: what was typed is part of the page`);
  if (!isPage(headers)) return;
  assert.match(headers.get('Content-Security-Policy') || '', /default-src 'none'/, what);
  assert.deepEqual(wrongTags(text), [], what);
}

test('odd requests to every address get an answer', async () => {
  const PATHS = ['/', '/feedback', '/privacy', '/ai', '/downloads.svg', '/key', '/sign-key', '/style.css', '/icon.svg', '/robots.txt', '/box', '/upload', '/fixes.txt',
    '/tools.txt', '/update.txt', '/get/DSMedic_TWL.nds', '/get/', '/files/', '/files/x', '/tools/', '/tools/nds-bootstrap.zip', '/update/', '/update/1.3.2/x.nds',
    '/test/', `/test/${'0'.repeat(24)}`, `/test/${'0'.repeat(24)}/DSMedic_TWL.nds`, '/admin', '/admin/', '/admin/login', '/admin/do', '/admin/upload', '/admin/reports/x'];
  const HEADERS = ['Range', 'Cookie', 'Origin', 'Referer', 'Sec-Fetch-Site', 'Sec-Fetch-Dest', 'Purpose', 'User-Agent', 'CF-Connecting-IP', 'If-None-Match', 'Accept-Language'];
  const TYPES = ['application/x-www-form-urlencoded', 'multipart/form-data', 'multipart/form-data; boundary=x', 'application/json', 'text/plain', '', 'x'];
  const latin = (v) => v.replace(/[^\x20-\x7e]/g, '?').slice(0, 900); // what a header can hold
  const ask = async (_, i) => {
    let path = pick(PATHS);
    if (!random(3)) path += encodeURI(odd().toWellFormed()).slice(0, 2000).replace(/^(?=[^/])/, () => pick(['', '/', '?', '?q=', '?sent=', '?about=']));
    const method = pick(['GET', 'GET', 'GET', 'HEAD', 'POST', 'POST', 'PUT', 'DELETE', 'OPTIONS', 'PATCH']);
    const headers = { 'CF-Connecting-IP': `198.51.${i >> 8}.${i & 255}` };
    for (let k = random(3); k; k--) headers[pick(HEADERS)] = latin(odd());
    let body;
    if (method !== 'GET' && method !== 'HEAD') {
      headers['Content-Type'] = pick(TYPES);
      body = pick([() => bytes(random(300)), () => new URLSearchParams(some(random(8), () => [pick(['kind', 'text', 'once', 'console', 'version', 'website', 'password', 'token', odd()]), odd()])).toString(),
        () => odd().toWellFormed(), () => ''])();
    }
    const what = `${method} ${path.slice(0, 100)} ${JSON.stringify(headers).slice(0, 200)}`;
    const r = await s.get(path.startsWith('/') ? path : '/' + path, { method, headers, body });
    const text = await r.text();
    assert.ok(!failed(r.status), `${r.status} for ${what}: ${text.slice(0, 200)}`);
    checkPage(what, r.headers, text);
  };
  for (let i = 0; i < 40; i++) await Promise.all(some(15, (_, k) => ask(_, i * 15 + k)));
});

test('odd messages in the form of the website: kept, or still there to correct', async () => {
  for (let i = 0; i < 120; i++) {
    const typed = {
      kind: random(3) ? pick(['problem', 'idea']) : odd(), text: odd(), console: random(2) ? 'Nintendo DSi' : odd(), version: random(2) ? '1.3.2' : odd(),
      once: random(5) ? Buffer.from(bytes(16)).toString('hex') : odd(), website: random(5) ? '' : odd(),
    };
    for (const k of Object.keys(typed)) if (random(12)) typed[k] = typed[k].toWellFormed(); else delete typed[k];
    const r = await s.get('/feedback', { method: 'POST', body: new URLSearchParams(typed), headers: { 'CF-Connecting-IP': `198.50.0.${i}`, Origin: 'https://ds.example', 'Sec-Fetch-Site': 'same-origin' } });
    const text = await r.text();
    const what = JSON.stringify(typed).slice(0, 300);
    assert.ok([303, 400].includes(r.status), `${r.status} for ${what}`);
    checkPage(what, r.headers, text);
    if (r.status === 400 && /^\w+$/.test(typed.text || '')) assert.ok(text.includes(`>${typed.text}</textarea>`), `the message is gone: ${what}`);
  }
});

test('odd messages from consoles get a sealed answer', async () => {
  const tok = token();
  const docs = await Promise.all(some(20, async () => report(await deviceId(token()), {
    errors: ['Something failed'], repairs: [['PASS', 'Repaired']],
    results: ['nand', 'power'].map((id) => ({ id, title: id, status: 'WARN', ms: 9, pass: 3, warn: 1, fail: 0, summary: '1 warning', lines: [['PASS', 'Fine'], ['WARN', 'Not fine']], cut: 0 })),
  })));
  // the ways to every place in a message, and the message with something else there
  const ways = (at) => Object.keys(at).flatMap((k) => [[k], ...(at[k] && typeof at[k] === 'object' ? ways(at[k]).map((w) => [k, ...w]) : [])]);
  const put = (from, way, value) => {
    const all = structuredClone(from);
    way.slice(0, -1).reduce((at, k) => at[k], all)[way.at(-1)] = value;
    return all;
  };
  const broken = (from) => {
    for (let k = 1 + random(3); k; k--)
      from = put(from, pick(ways(from)), pick([odd, () => null, () => random(1e9) - 5e8, () => 1.5, () => true, () => [], () => ({}), () => some(70, odd), () => [[odd(), odd()]], () => ({ [odd()]: odd() })])());
    return from;
  };
  const lines = () => some(random(7), () => `${pick(['version', 'edition', 'token', 'serial', odd()])} = ${pick([odd(), tok.toString('hex'), '1.4.0', 'twl', '0'.repeat(32)])}`).join('\n');
  // first every place with every kind of wrong value, then at random
  const each = [['upload', docs[0]], ['feedback', feedback('x')]].flatMap(([op, from]) => ways(from).flatMap((w) => [null, [], {}, 5, 'x', true].map((v) => [op, put(from, w, v)])));
  const ask = async (_, i) => {
    let op = pick(['upload', 'upload', 'upload', 'feedback', 'feedback', 'forget', 'updated', 'hello', 'hello', 'get fixes.txt', 'get tools.txt', 'get update.txt', odd().toWellFormed().slice(0, 40)]);
    const usual = op === 'upload' ? () => broken(pick(docs)) : op === 'feedback' ? () => broken(feedback(odd())) : lines;
    let body = (random(5) ? usual : pick([lines, () => bytes(random(400)), () => odd().toWellFormed(), () => pick(docs)]))();
    if (each[i]) [op, body] = each[i];
    const r = await s.ask(op, body, { ip: `198.52.${i >> 8}.${i & 255}` });
    const what = `${op.slice(0, 40)}: ${JSON.stringify(body).slice(0, 300)}`;
    if (!r.sealed) {
      // the first line says what is asked for: nothing known has more than 64 bytes
      assert.equal(r.http, 421, what);
      assert.ok(Buffer.byteLength(op.split('\n')[0]) > 64 || (!op && !body.length), `no sealed answer to ${what} (${r.http} ${r.text})`);
      return;
    }
    assert.ok(!failed(r.status) || (r.status === 503 && /still getting its files/.test(r.text)), `${r.status} for ${what}: ${r.text.slice(0, 200)}`);
  };
  for (let i = 0; i < each.length + 450; i += 15) await Promise.all(some(15, (_, k) => ask(_, i + k)));
  assert.ok(!(await mistakes()), 'the admin page says that a message could not be handled');
});

test('whatever was kept of it can be looked at and copied', async () => {
  const me = browser(s);
  await me.login();
  let [next, seen] = ['/admin/reports', 0];
  while (next) {
    const list = await me.get(next);
    assert.equal(list.status, 200, next);
    checkPage(next, list.headers, list.text);
    for (const [, who] of list.text.matchAll(/<a class="name" href="(\/admin\/consoles\/[^"]+)"/g)) {
      const its = await me.get(who);
      assert.equal(its.status, 200, who);
      checkPage(who, its.headers, its.text);
      for (const [, where] of its.text.matchAll(/<a class="name" href="(\/admin\/reports\/DM-[^"]+)"/g)) {
        const one = await me.get(where);
        assert.equal(one.status, 200, where);
        checkPage(where, one.headers, one.text);
        seen++;
      }
    }
    next = /<a class="button" href="([^"]+)">Older ones/.exec(list.text)?.[1].replaceAll('&amp;', '&');
  }
  assert.ok(seen > 40, `${seen} reports`);
  for (const what of ['reports', 'feedback'])
    for (const as of ['csv', 'json']) {
      const r = await me.act({ act: 'export', what, as });
      assert.equal(r.status, 200, `${what} as ${as}`);
      const lines = r.text.trim().split('\n');
      assert.ok(lines.length > 50, `${lines.length} lines of ${what}`);
      if (as === 'json') lines.forEach((x) => JSON.parse(x));
    }
});

test('odd forms on the admin page: refused with a word, and every page still opens', async () => {
  const me = browser(s);
  await me.login();
  const t = await me.token();
  for (let i = 0; i < 6; i++) await s.ask('upload', report(await deviceId(token()), { serial: null, model: odd().toWellFormed().slice(0, 40) || 'x' }), { ip: `198.53.0.${i}` });
  const ACTS = ['tester-add', 'tester-link', 'tester-save', 'tester-remove', 'feature', 'look', 'version-github', 'version', 'version-again', 'version-back', 'version-delete',
    'news-save', 'news-save', 'news-delete', 'tip-save', 'tip-save', 'tip-delete', 'file-delete', 'delete-report', 'delete-chosen', 'delete-console', 'delete-feedback',
    'delete-site-feedback', 'delete-old', 'export', 'switch', '__proto__', 'x'];
  const FIELDS = ['id', 'who', 'name', 'all', 'gets', 'to', 'version', 'notes', 'title', 'text', 'site', 'app', 'section', 'words', 'what', 'as', 'days', 'sure', 'device'];
  const PAGES = ['', '/reports', '/feedback', '/testers', '/updates', '/website', '/website/files', '/website/tips', '/data', '/settings'];
  for (let i = 0; i < 260; i++) {
    const act = pick(ACTS);
    const fields = [['token', t], ['act', act], ...FIELDS.filter(() => random(2)).map((k) => [k, k === 'id' && !random(3) ? pick(Object.keys(FEATURES)) : odd().toWellFormed()])];
    const r = await me.act(fields);
    const what = JSON.stringify(fields.slice(1)).slice(0, 400);
    assert.ok([200, 303, 400, 413].includes(r.status), `${r.status} for ${what}: ${r.text.slice(0, 200)}`);
    if (r.status !== 303) continue;
    const next = await me.get(r.where);
    assert.ok([200, 404].includes(next.status), `${next.status} at ${r.where} after ${what}`);
    checkPage(`${r.where} after ${what}`, next.headers, next.text);
  }
  for (const path of PAGES) {
    const r = await me.get('/admin' + path);
    assert.equal(r.status, 200, path);
    checkPage(path, r.headers, r.text);
  }
  for (let i = 0; i < 80; i++) {
    const path = `/admin${pick([...PAGES, '/reports/x', '/testers/x', '/updates/x', '/' + encodeURIComponent(odd().toWellFormed()).slice(0, 60)])}?${
      new URLSearchParams(some(1 + random(3), () => [pick(['q', 'problem', 'only', 'before', 'kind', 'edit', 'section', 'words']), odd().toWellFormed()]))}`;
    const r = await me.get(path);
    assert.ok(r.status < 500, `${r.status} for ${path.slice(0, 200)}: ${r.text.slice(0, 200)}`);
    checkPage(path.slice(0, 200), r.headers, r.text);
  }
});
