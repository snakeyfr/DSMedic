// DS Medic server - what consoles send and ask, after their request was opened
// (PROTOCOL.md). Each operation gets the text of the request, and { e, address, now, version }:
// the request's one-time key, the sender's address for the limits, the time, and the version of
// the DS Medic that asks, when it is known.
//
// What it returns is the answer: a list as text, or an object that becomes
// JSON. A Refused is an answer too, with a sentence that DS Medic shows.
// SPDX-License-Identifier: MIT
import { hex, unhex } from '../shared/bytes.js';
import { Refused, checkFeedback } from '../shared/check.js';
import { LIMITS } from '../shared/limits.js';
import { applyFromApp, forgetApplicant } from './applicants.js';
import { forgetTries } from './blocked.js';
import { deviceOf } from './consoles.js';
import { fixesFor, someTools, toolsFor } from './extras.js';
import { deleteReports, keepFeedback, keepReport } from './inbox.js';
import { hasMessages, idWithNote, refuseUpdates } from './outdated.js';
import { updateText } from './pushed.js';
import { forgetSeen, getsTests, hello } from './testers.js';

const NOT_YET = 'The server is still getting its files. Try again in a few minutes.';

const OPERATIONS = {
  upload: sendReport,
  feedback: sendFeedback,
  async apply(store, text, { address, now }) { // to be a tester
    await applyFromApp(store, text, address, now);
    return { ok: true };
  },
  forget,
  updated,
  hello(store, text, { address, now }) {
    store.db.countLater('hello', now);
    return hello(store, text, address, now);
  },
  'get fixes.txt'(store, text, { now }) {
    store.db.countLater('get.fixes', now);
    return fixesFor(store);
  },
  'get tools.txt': toolsList,
  // Main. The first 1.4.0 knows no branches: a tester's says who it is, and gets test versions here
  async 'get update.txt'(store, text, { now, version }) {
    refuseUpdates(version);
    return updateList(store, now, (await getsTests(store, text, now)) ? 'tester' : 'main');
  },
  'get beta.txt': (store, text, { now }) => updateList(store, now, 'beta'),
  async 'get tester.txt'(store, text, { now }) {
    if (!(await getsTests(store, text, now))) throw new Refused(403, "This console is not on the testers' list.");
    return updateList(store, now, 'tester');
  },
};

export async function handle(store, op, text, from) {
  if (!Object.hasOwn(OPERATIONS, op)) throw new Refused(404, 'This server does not know that. Is there a newer DS Medic?');
  return OPERATIONS[op](store, text, from);
}

// ---- what consoles send --------------------------------------------------------------------------

async function sendReport(store, json, { address, now, version }) {
  if (!store.db.on('reports')) throw new Refused(503, 'The server is not taking reports right now.');
  if (!store.limiter.take('upload', address, now)) throw new Refused(429, 'Too many reports. Try again in an hour.');
  const id = await keepReport(store, json, now);
  return { ok: true, id: hasMessages(version) ? id : idWithNote(store, id, version) };
}

function sendFeedback(store, json, { e, address, now, version }) {
  if (!store.db.on('feedback')) throw new Refused(503, 'The server is not taking feedback right now.');
  if (!store.limiter.take('feedback', address, now)) throw new Refused(429, 'Too much feedback at once. Try again in an hour.');
  const id = keepFeedback(store, checkFeedback(json), hex(e), 'feedback', LIMITS.feedbackDay, now);
  return { ok: true, id: idWithNote(store, id, version) };
}

// "Delete my data": the console sends its token, the server works out the ID
// that its reports have, and deletes them.
async function forget(store, text, { e, address, now }) {
  if (!store.limiter.take('forget', address, now)) throw new Refused(429, 'Too many requests. Try again in an hour.');
  const token = text.trim();
  if (!/^[0-9a-f]{64}$/.test(token)) throw new Refused(400, 'The message is damaged.');
  const device = await deviceOf(unhex(token));
  // a copy that somebody sends again later must not delete the reports of that time
  if (!firstTime(store, e, now)) return { ok: true, deleted: 0 };
  const deleted = deleteReports(store, 'device = ?', device);
  forgetSeen(store, device);
  forgetTries(store, device);
  forgetApplicant(store, device);
  store.db.count('forget', now);
  return { ok: true, deleted };
}

// A console has installed an update. It says which version and edition it has
// now, and nothing about itself.
function updated(store, text, { e, address, now }) {
  const [version, edition] = text.split(' ');
  const f = store.releases.versions().find((x) => x.version === version)?.files.find((x) => x.edition === edition);
  if (!f) throw new Refused(400, 'There is no such version.');
  if (firstTime(store, e, now)) store.counter.count('console', f.name, address, now);
  return { ok: true };
}

// Whether this message was not here before. For what must work only once.
function firstTime(store, e, now) {
  if (store.db.one('SELECT 1 AS x FROM used WHERE e = ?', hex(e))) return false;
  store.db.run('INSERT INTO used VALUES (?, ?)', hex(e), now);
  return true;
}

// ---- the lists that consoles ask for -------------------------------------------------------------

async function updateList(store, now, branch) {
  store.db.countLater('get.update', now);
  const { releases } = store;
  if (store.db.on('updates')) {
    await releases.freshen(now, releases.offered(branch));
    const u = releases.offered(branch);
    if (u) return updateText(u);
    if (releases.looking || releases.newest(branch)) throw new Refused(503, NOT_YET);
  }
  throw new Refused(404, 'The server has no update to offer.');
}

async function toolsList(store, text, { now, version }) {
  store.db.countLater('get.tools', now);
  if (!store.db.on('tools')) throw new Refused(404, 'The server offers no tools right now.');
  await store.releases.freshen(now, someTools(store));
  if (!someTools(store)) throw new Refused(503, NOT_YET);
  return toolsFor(store, version);
}
