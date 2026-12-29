// DS Medic server - people who would like to be testers.
//
// They ask in the app, under Settings, or with the form of the website (site/apply.js). Whoever runs the
// server says yes or no on the admin page (admin/applicants.js), or asks something back first, and the console
// gets that as a message. To answer, people send their request again.
//
// A request goes by the DS Medic ID. The app proves that it is its own, with the token. On the website anybody
// can type one, so such a request never takes the place of one from the app.
//
// This is all that is kept about a console that is not on the testers' list, and only because somebody asks for
// it. It is gone after the answer, after "Delete my data", and after LIMITS.keepDays days.
// SPDX-License-Identifier: MIT
import { Refused, SERIAL, checkApplication, refuse } from '../shared/check.js';
import { LIMITS } from '../shared/limits.js';
import { withoutNote } from '../shared/text.js';
import { blockedLine, refuseBlocked } from './blocked.js';
import { IN, putCard, setCard } from './cards.js';
import { codeOf, isSerial, ownerOf, readIdentity, senderOf, whoIs } from './consoles.js';
import { checkMessage, fits, writeLetter } from './letters.js';
import { putTester } from './testers.js';

const OFF = 'DS Medic is not looking for testers right now. Please try again another time.';
const ENOUGH = 'There are enough requests for now. Please try again another day.';

export const applicants = (store) => store.db.all('SELECT * FROM applicants ORDER BY at, device');
// What was written back to a request, and has no answer yet.
export const questionsTo = (store, a) => store.db.all('SELECT at, sent, text FROM letters WHERE who = ? AND at >= ? ORDER BY id', a.device, a.at)
  .map((x) => ({ ...x, words: x.text.replace(`\n\n${QUESTION.below}`, '').replace(`\n\n${QUESTION_SITE.below}`, '') }));
// How many wait for an answer. One that was asked something back does not, until the person writes again.
export const howManyWait = (store) => store.db.one(`SELECT count(*) AS n FROM applicants AS a
  WHERE NOT EXISTS (SELECT 1 FROM letters WHERE who = a.device AND at >= a.at)`).n;
export const applicant = (store, device) => store.db.one('SELECT * FROM applicants WHERE device = ?', device);
export const forgetApplicant = (store, device) => store.db.run('DELETE FROM applicants WHERE device = ?', device);

// What the testers' list has it under, or will have.
export const nameOfConsole = (store, a) => a.serial || ownerOf(store, a.device);
export const testerLineOf = (store, a) => store.db.one('SELECT * FROM testers WHERE who IN (?, ?)', nameOfConsole(store, a), a.device);
// Whether this console gets what testers get, with this memory card.
const isIn = (store, a) => {
  const t = testerLineOf(store, a);
  return Boolean(t) && (!isSerial(t.who) || Boolean(store.db.one('SELECT 1 AS x FROM cards WHERE who = ? AND device = ? AND state = ?', t.who, a.device, IN)));
};

function needRoom(store, now) {
  if (!store.db.on('applicants')) throw new Refused(503, OFF);
  const { n } = store.db.one('SELECT count(*) AS n FROM applicants');
  if (n >= LIMITS.applicants || store.db.counted('applicants', now) >= LIMITS.applicantsDay) throw new Refused(503, ENOUGH);
}

const TALK = 4000; // characters of a request with questions and answers

// A new request takes the place of the one before. When that one was asked something, this is the answer, and
// goes below what was said so far.
function wordsOf(store, a) {
  const before = applicant(store, a.device);
  const asked = before ? questionsTo(store, before) : [];
  if (!asked.length) return a.text;
  return [before.text, ...asked.map((x) => `You wrote: ${x.words}`), a.text].join('\n\n').slice(-TALK);
}

function keep(store, a, now) {
  const words = wordsOf(store, a);
  store.db.run(
    `INSERT INTO applicants (device, at, serial, name, text, model, version, edition, site) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
     ON CONFLICT (device) DO UPDATE SET at = excluded.at, serial = excluded.serial, name = excluded.name, text = excluded.text,
       model = excluded.model, version = excluded.version, edition = excluded.edition, site = excluded.site
     WHERE applicants.site = 1 OR excluded.site = 0`,
    a.device, now, a.serial, a.name, words, a.model, a.version, a.edition, a.site);
  store.db.count('applicants', now);
}

// From the app: what it says about itself in a hello, with the serial number and what was typed.
export async function applyFromApp(store, body, address, now) {
  if (!store.limiter.take('apply', address, now)) throw new Refused(429, 'Too many requests. Try again in an hour.');
  const get = (k) => new RegExp(`^${k} = (.*)$`, 'm').exec(body)?.[1] ?? '';
  const me = await readIdentity(body);
  const typed = checkApplication({ name: get('name'), text: get('text'), model: get('model') });
  const number = SERIAL.test(get('number')) && (await codeOf(get('number'))) === me.code ? get('number') : null;
  // no waiting from here on, so that nothing comes in between
  refuseBlocked(store, me, now);
  const a = { ...typed, device: me.device, serial: number, version: me.version, edition: me.edition, site: 0 };
  if (isIn(store, a)) throw new Refused(409, "This console is on the testers' list already.");
  needRoom(store, now);
  keep(store, a, now);
}

// From the website. It says nothing about the console that belongs to the ID, because anybody can type one.
export function applyFromSite(store, form, now) {
  const typed = checkApplication(form);
  const report = senderOf(store, withoutNote(form.id).trim().toUpperCase()); // the ID of a report means its console
  const device = report ? report.device : whoIs(store, form.id);
  if (!device) refuse('That is not a DS Medic ID. It looks like 1A2B-3C4D-5E6F-7081, and the app shows it.');
  if (isSerial(device)) refuse('That is a serial number. Please take the DS Medic ID, which is on the same page in the app.');
  needRoom(store, now);
  const serial = ownerOf(store, device);
  const a = { ...typed, device, serial: isSerial(serial) ? serial : null, version: null, edition: null, site: 1 };
  if (!isIn(store, a) && !blockedLine(store, device) && !blockedLine(store, serial)) keep(store, a, now);
}

// ---- the answer ----------------------------------------------------------------------------------

// text: what goes out when whoever answers typed nothing. below: what stands under their own words, when it fits.
const YES = {
  title: 'You are a tester now',
  text: `Thank you for helping! New tools are unlocked for this console, and test versions are under More > Updates > Tester.

Please say how they do with Send Feedback.`,
  below: 'Test versions: More > Updates > Tester.',
};
const NO = {
  title: 'About being a tester',
  text: `Thank you for asking to be a tester. It does not work out right now, sorry.

You can ask again later.`,
};
const QUESTION = { title: 'About your request', below: 'To answer: Settings > Ask to be a tester.' };
const QUESTION_SITE = { title: 'About your request', below: 'To answer, send the form on the website again.' };

const waiting = (store, device) => applicant(store, device) || refuse('This request is not here any more.');

// The text of the message, checked, so that nothing is done yet when it does not fit.
function letterText({ title, text, below }, words) {
  if (!words && !text) refuse('Please write your message first.');
  const both = `${words}\n\n${below}`;
  const all = !words ? text : below && fits(both) ? both : words;
  checkMessage(title, all);
  return all;
}

// Puts the console on the testers' list and returns its line there. words: what to say with it, or ''.
export async function accept(store, device, words, now) {
  const a = waiting(store, device);
  const who = nameOfConsole(store, a);
  if (blockedLine(store, who) || blockedLine(store, device)) refuse(`${who} is blocked. Unblock it first, under Blocked.`);
  const text = letterText(YES, words);
  if (!testerLineOf(store, a)) await putTester(store, who, a.name, now, device);
  const t = testerLineOf(store, a);
  if (isSerial(t.who)) { // a tester's other memory card, too
    putCard(store, t.who, device, await codeOf(t.who), now);
    setCard(store, t.who, device, IN);
  }
  writeLetter(store, device, YES.title, text, now);
  forgetApplicant(store, device);
  return t;
}

export function decline(store, device, words, now) {
  const a = waiting(store, device);
  writeLetter(store, device, NO.title, letterText(NO, words), now);
  forgetApplicant(store, device);
  return a;
}

// Asks or tells something, and the request stays.
export function writeBack(store, device, words, now) {
  const a = waiting(store, device);
  const kind = a.site ? QUESTION_SITE : QUESTION;
  writeLetter(store, device, kind.title, letterText(kind, words), now);
  return a;
}

