// DS Medic server, private pages: the server looks at itself. Each check does
// the real thing, for example it seals a message like a console does, and opens it.
// SPDX-License-Identifier: MIT
import { utf8 } from '../shared/bytes.js';
import { html } from '../shared/html.js';
import { DAY, HOUR, LIMITS, day } from '../shared/limits.js';
import { openAnswer, openBox, sealAnswer, sealBox } from '../shared/seal.js';
import { STEPS } from '../store/database.js';
import { fixesFor, readTips, toolsFor } from '../store/extras.js';
import { tools } from '../store/lists.js';
import { ago, badge, many, num, show, size, table, when } from './pieces.js';

const [GOOD, LOOK, BAD] = [['pass', 'Good'], ['warn', 'Look'], ['fail', 'Broken']];

// ---- the checks: each returns [how it is, what it says] ----------------------------------------------

function database({ store }) {
  const steps = Number(store.db.meta('steps'));
  if (steps !== STEPS.length) return [BAD, `Its tables are at step ${steps} of ${STEPS.length}.`];
  const said = store.db.all('PRAGMA quick_check').map((r) => Object.values(r)[0]);
  return said.join() === 'ok' ? [GOOD, 'All tables are there, and SQLite finds no damage.'] : [BAD, said.slice(0, 5).join('; ')];
}

function storage({ store }) {
  const full = store.db.size / LIMITS.storage;
  return [full >= 1 ? BAD : full > 0.8 ? LOOK : GOOD, `${size(store.db.size)} of ${size(LIMITS.storage)} used.`];
}

// A message there and an answer back, as with a console.
async function sealing({ store }) {
  const sent = await sealBox(store.keys.pub, 'test', 'Is anybody there?');
  const got = await openBox(store.keys, sent.box);
  const answer = got && openAnswer(sent.answer, sealAnswer(got.answer, 200, got.body));
  return answer?.body === 'Is anybody there?' ? [GOOD, 'A message sealed for this server could be opened, and the answer too.'] : [BAD, 'A message sealed for this server could not be opened.'];
}

async function signing({ store }) {
  const text = 'tester = yes';
  const key = await crypto.subtle.importKey('raw', store.signer.pub, { name: 'Ed25519' }, false, ['verify']);
  const [right, other] = await Promise.all([text, 'tester = no'].map(async (x) => crypto.subtle.verify('Ed25519', key, await store.signer.sign(text), utf8(x))));
  return right && !other ? [GOOD, 'What the server signs can be checked, and a changed text is found.'] : [BAD, 'The signatures are wrong: consoles would not believe what is unlocked for them.'];
}

const seed = ({ store }) => (store.seedFrom === 'bad-secret' ? [BAD, 'The secret SERVER_SEED is not 64 hex digits, so it is not used.']
  : [GOOD, store.seedFrom === 'secret' ? 'It comes from the secret SERVER_SEED.' : 'The server made it and keeps it in its storage.']);

async function cleaning({ store, now }) {
  const next = await store.ctx.storage.getAlarm();
  return next && next < now + 2 * DAY ? [GOOD, `The next one is on ${when(next)} UTC. It deletes what is older than ${LIMITS.keepDays} days.`] : [BAD, 'No clean-up is planned.'];
}

function gitHub({ store, now }) {
  const at = Number(store.db.meta('github.answered'));
  if (!at) return [LOOK, 'It has not answered yet.'];
  return [now - at < HOUR ? GOOD : LOOK, html`It answered ${ago(at, now)}.`];
}

// Reads every file again. The ones of the website can be many, so after 60 MB
// only their size is looked at.
async function files({ store }) {
  const wanted = [...['main', 'beta', 'tester'].flatMap((b) => store.releases.offered(b)?.files || []), ...(store.db.on('tools') ? tools : []),
    ...store.db.all('SELECT name, size, sha1 FROM uploads')];
  const all = [...new Map(wanted.map((f) => [f.sha1, f])).values()];
  let [left, bad] = [60 * 1024 * 1024, []];
  for (const f of all) {
    left -= f.size;
    if (!(left > 0 ? await store.files.sound(f) : store.files.has(f))) bad.push(f.name);
  }
  return bad.length ? [LOOK, `Missing or damaged: ${bad.join(', ')}.`] : [GOOD, `${many(all.length, 'file')} for consoles and the website, all there.`];
}

// DS Medic has room for so many (src/core/online/fixes.h and tools.h).
function lists({ store }) {
  const [tips, offered] = [readTips(fixesFor(store)).length, toolsFor(store).split('[tool]').length - 1];
  return [tips > 128 || offered > 24 ? BAD : GOOD, `${num(tips)} tips of 128, and ${num(offered)} tools of 24 that DS Medic can take.`];
}

const CHECKS = [
  ['Database', database], ['Storage', storage], ["The server's key", seed], ['Messages from consoles', sealing], ['Signatures', signing],
  ['Files', files], ['Lists for consoles', lists], ['Daily clean-up', cleaning], ['GitHub', gitHub],
];

// ---- what went wrong ---------------------------------------------------------------------------------

const WRONG = {
  box: 'A message from a console could not be handled',
  look: 'The look for new versions failed',
  github: 'Neither GitHub nor Shields.io told the number of downloads',
  password: 'Somebody tried a wrong password for this page',
};
const wrongText = (what) => WRONG[what] || `${what.replace(/^file /, '')} could not be fetched from its project, or was not the right file`;

export function whatWentWrong({ store, now }) {
  const rows = store.db.all(
    `SELECT substr(what, 7) AS what, sum(n) AS n, max(day) AS last FROM counts WHERE what LIKE 'wrong %' AND day >= ?
     GROUP BY what ORDER BY last DESC, what LIMIT 25`, day(now - 30 * DAY));
  return html`${table(['What went wrong', 'Times', 'Last'], rows.map((w) => [wrongText(w.what), num(w.n), w.last]), 'Nothing went wrong in the last 30 days.')}
<p><a href="/admin/settings/check">Let the server check itself</a></p>`;
}

async function checkPage(c) {
  await c.store.releases.freshen(c.now, true);
  const rows = [];
  for (const [name, check] of CHECKS) {
    const [how, says] = await Promise.resolve(c).then(check).catch((e) => [BAD, `The check itself failed: ${e.message}`]);
    rows.push([html`<b>${name}</b>`, badge(...how), says]);
  }
  return show('Check of the server', html`<h1>Check of the server</h1>
<p>Just done, on ${when(c.now)} UTC. Load the page again to repeat it.</p>
${table(['What', 'How it is', ''], rows, '')}
<p>Visitors have a page of their own: <a href="/status">Is the server working?</a></p>
<p><a href="/admin/settings">Settings</a></p>`, { ...c, here: '/settings' });
}

export const pages = { '/settings/check': checkPage };
