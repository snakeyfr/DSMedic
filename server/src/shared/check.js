// DS Medic server - what a report, a feedback message and a password may be.
//
// Nothing that arrives is stored as it is. Both are built anew here from the
// fields DS Medic is known to send: anything else is left out, every text is
// cut to its length and cleaned a second time (the console already did it),
// so that no address or e-mail gets stored even if somebody sends one.
// SPDX-License-Identifier: MIT
import { versionFrom } from './text.js';

// An answer that says no, with a status like the ones of HTTP and a sentence for people.
export class Refused extends Error {
  constructor(status, message) {
    super(message);
    this.status = status;
  }
}
export const refuse = (why, status = 400) => {
  throw new Refused(status, why);
};

const STATUS = ['PASS', 'INFO', 'WARN', 'FAIL', 'SKIP'];
const HIDDEN = '(hidden)';

// Takes out what looks like a MAC address, an IP address, an e-mail address
// or a long hardware ID.
export function scrub(s) {
  if (s.includes('@')) s = s.replace(/[^\s@"'<>()]+@[^\s@"'<>()]+\.[^\s@"'<>()]*[^\s@"'<>(),.;:!?]/g, HIDDEN);
  return s
    .replace(/(?<![0-9a-z])[0-9a-f]{2}(?:[:-][0-9a-f]{2}){5}(?![0-9a-z])/gi, HIDDEN)
    .replace(/(?<![0-9]|[0-9]\.)\d{1,3}(?:\.\d{1,3}){3}(?!\.?\d)/g, HIDDEN)
    .replace(/(?<![0-9a-z:])(?:[0-9a-f]{0,4}:){3,7}[0-9a-f]{0,4}(?![0-9a-z:])/gi, HIDDEN)
    .replace(/(?<![0-9a-z])[0-9a-f]{12,}(?![0-9a-z])/gi, HIDDEN);
}

// One line of plain characters, cleaned and not longer than max; null when
// there is nothing.
function text(v, max) {
  if (typeof v !== 'string') return null;
  const s = v.slice(0, max + 64).replace(/[\t\r\n]+/g, ' ').replace(/[^\x20-\x7e]/g, '');
  return scrub(s).slice(0, max).trim() || null;
}
// A text that has to look a certain way, or null.
const like = (v, re) => (typeof v === 'string' && re.test(v) ? v : null);
const oneOf = (v, list) => (list.includes(v) ? v : null);
const int = (v, min, max) => (Number.isInteger(v) && v >= min && v <= max ? v : null);
const bool = (v) => (typeof v === 'boolean' ? v : null);
const list = (v, max) => (Array.isArray(v) ? v.slice(0, max) : []);
const obj = (v) => (v && typeof v === 'object' && !Array.isArray(v) ? v : {});

export const VERSION = /^\d{1,4}(\.\d{1,4}){1,3}$/;
const NAME = /^[A-Za-z0-9][A-Za-z0-9 _.:\-]{0,31}$/;
const SECTION = /^[a-z0-9_]{1,15}$/;
export const DEVICE_ID = /^[0-9A-F]{4}(-[0-9A-F]{4}){3}$/;
export const SERIAL = /^[A-Z]{1,3}[0-9]{6,12}$/;

function app(v) {
  const a = obj(v);
  const out = { version: like(a.version, VERSION), edition: like(a.edition, NAME) };
  if (!out.version) throw new Refused(400, 'This is not from DS Medic.');
  return out;
}

const statusLine = (v) =>
  Array.isArray(v) && typeof v[1] === 'string' ? [oneOf(v[0], STATUS) || '', text(v[1], 200) || ''] : null;

function parse(json, schema) {
  let doc;
  try {
    doc = JSON.parse(json);
  } catch {
    throw new Refused(400, 'The message is damaged.');
  }
  if (obj(doc).schema !== schema) throw new Refused(400, 'This DS Medic version is not supported here.');
  return doc;
}

// Up to version 1.3.2 the app also sent scores out of 100. They were made up,
// so they are not kept.
export function checkReport(json) {
  const doc = parse(json, 'dsmedic-diag/1');
  const up = obj(doc.upload);
  const d = obj(doc.device);
  const all = obj(doc.overall);
  const id = like(d.id, DEVICE_ID);
  const model = text(d.model, 40);
  const pct = int(d.battery_pct, 0, 100);
  if (!id || !model) throw new Refused(400, 'The report is not complete.');
  const out = {
    schema: 'dsmedic-diag/1',
    app: app(doc.app),
    upload: {
      trigger: like(up.trigger, NAME),
      session: like(up.session, /^[0-9A-F]{8}$/),
      seq: int(up.seq, 0, 1e6),
      uptime_s: int(up.uptime_s, 0, 1e9),
      console_time: like(up.console_time, /^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d$/),
    },
    device: {
      id,
      serial: like(d.serial, SERIAL),
      model,
      model_no: like(d.model_no, /^[A-Z]{3}-\d{3}$/),
      board: text(d.board, 40),
      board_sure: text(d.board_sure, 16),
      mode: oneOf(d.mode, ['DSi', 'DS']),
      basic: bool(d.basic),
      unit: text(d.unit, 16),
      emulator: text(d.emulator, 24),
      region: text(d.region, 24),
      language: text(d.language, 24),
      system_version: like(d.system_version, /^\d\.\d(\.\d)?[A-Z]?$/),
      firmware: text(d.firmware, 40),
      console_type: like(d.console_type, /^[0-9A-F]{2}$/),
      ram_mb: int(d.ram_mb, 0, 256),
      storage: text(d.storage, 40),
      flashcart: text(d.flashcart, 48),
      battery: text(d.battery, 32) ?? (pct === null ? null : `${pct}%`), // up to 1.3.2 a number
      charging: bool(d.charging),
      heap_free_kb: int(d.heap_free_kb, 0, 1e6),
      fifo_errors: int(d.fifo_errors, 0, 0xffffffff),
    },
    // checks with a problem, with a warning, and without either
    overall: { fails: int(all.fails, 0, 1000), warns: int(all.warns, 0, 1000), good: int(all.good, 0, 1000) },
    results: [],
    repairs: list(doc.repairs, 40).map(statusLine).filter(Boolean),
    errors: list(doc.errors, 32).map((x) => text(x, 200)).filter(Boolean),
  };
  for (const r of list(doc.results, 40)) {
    const sec = like(obj(r).id, SECTION);
    if (!sec) continue;
    out.results.push({
      id: sec,
      title: text(r.title, 40),
      status: oneOf(r.status, STATUS),
      ms: int(r.ms, 0, 1e9),
      pass: int(r.pass, 0, 1000),
      warn: int(r.warn, 0, 1000),
      fail: int(r.fail, 0, 1000),
      summary: text(r.summary, 64),
      lines: list(r.lines, 60).map(statusLine).filter(Boolean),
      cut: int(r.cut, 0, 10000),
    });
  }
  return out;
}

// A line with every number as #, also the ones like 0x02FF4A10. The same problem
// on two consoles has other numbers, and still counts as one.
export const withoutNumbers = (line) => line.replace(/\b0x[0-9a-f]+\b|\d+(?:[.,:]\d+)*/gi, '#');

// The problems in a report: [section, status, text].
export function problemsOf(report) {
  const out = [];
  for (const r of report.results)
    for (const [status, line] of r.lines)
      if ((status === 'WARN' || status === 'FAIL') && out.length < 60) out.push([r.id, status, withoutNumbers(line)]);
  return out;
}

export const KINDS = ['problem', 'idea', 'confusing', 'praise']; // of feedback

export function checkFeedback(json) {
  const doc = parse(json, 'dsmedic-feedback/1');
  const f = obj(doc.feedback);
  const d = obj(doc.device);
  const kind = oneOf(f.kind, KINDS);
  if (!kind) throw new Refused(400, 'The feedback is not complete.');
  const out = {
    schema: 'dsmedic-feedback/1',
    app: app(doc.app),
    feedback: { kind, rating: int(f.rating, 1, 5), text: text(f.text, 280) },
    device: {
      model: text(d.model, 40),
      system_version: like(d.system_version, /^\d\.\d(\.\d)?[A-Z]?$/),
      mode: oneOf(d.mode, ['DSi', 'DS']),
      flashcart: text(d.flashcart, 48),
    },
    results: null,
  };
  if (Array.isArray(doc.results))
    out.results = list(doc.results, 40)
      .map((r) => ({ id: like(obj(r).id, SECTION), status: oneOf(obj(r).status, STATUS) }))
      .filter((r) => r.id);
  if (!out.feedback.text && !out.feedback.rating) throw new Refused(400, 'The feedback is empty.');
  return out;
}

// What somebody wrote on the website: in any language, and in several lines.
// Characters that nobody sees go, also the ones that turn text around.
const written = (v) =>
  scrub(String(v ?? '').toWellFormed().replace(/\r\n?/g, '\n').replace(/\t/g, ' ')
    .replace(/(?!\n)\p{Cc}|[\u200b\u200e\u200f\u2028-\u202e\u2060-\u206f\ufeff\ufffd]/gu, '')
    .replace(/ +\n/g, '\n').replace(/\n{3,}/g, '\n\n').trim());

export const SITE_TEXT = 2000; // characters of a message from the website

// A form of the website has a field that only robots see.
export function checkSiteForm(form) {
  if (form.website) throw new Refused(400, 'There was something in the field that has to stay empty. Only robots fill it in.');
}

// Feedback from the website's form (feedback.js), stored like a console's.
export function checkSiteFeedback(form) {
  checkSiteForm(form);
  if (!/^[0-9a-f]{32}$/.test(form.once)) throw new Refused(400, 'Please send it once more.');
  const kind = oneOf(form.kind, KINDS);
  if (!kind) throw new Refused(400, 'Please choose what it is about.');
  const words = written(form.text);
  if (!words) throw new Refused(400, 'Please write a message first.');
  if (words.length > SITE_TEXT) throw new Refused(400, `That is too long: ${SITE_TEXT} characters fit here.`);
  return {
    schema: 'dsmedic-feedback/1',
    from: 'website',
    app: { version: versionFrom(form.version), edition: null },
    feedback: { kind, rating: null, text: words },
    device: { model: text(form.console, 40), system_version: null, mode: null, flashcart: null },
    results: null,
  };
}

export const APPLICATION = { name: 40, text: 1000 }; // characters

// What somebody typed who would like to be a tester, on a console or on the website.
export function checkApplication(typed) {
  const [name, words] = [written(typed.name).replace(/\s+/g, ' '), written(typed.text)];
  if (!name) throw new Refused(400, 'Please write a name first. A nickname is fine.');
  if (!words) throw new Refused(400, 'Please write a few words first.');
  if (name.length > APPLICATION.name) throw new Refused(400, `The name is too long: ${APPLICATION.name} characters fit here.`);
  if (words.length > APPLICATION.text) throw new Refused(400, `That is too long: ${APPLICATION.text} characters fit here.`);
  return { name, text: words, model: text(typed.model, 40) };
}

// Why a password is not good enough for the admin page, or null.
export function passwordProblem(pw) {
  if (!pw) return 'There is no ADMIN_PASSWORD yet.';
  if (pw.length < 12) return 'ADMIN_PASSWORD is too short: it needs at least 12 characters.';
  if (new Set(pw).size < 6 || /^(password|dsmedic|qwerty|12345)/i.test(pw)) return 'ADMIN_PASSWORD is too easy to guess.';
  return null;
}
