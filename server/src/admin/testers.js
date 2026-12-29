// DS Medic server, private pages: the testers' list, what each one gets, and
// the features that can be switched on.
// SPDX-License-Identifier: MIT
import { refuse } from '../shared/check.js';
import { html } from '../shared/html.js';
import { day } from '../shared/limits.js';
import { blockedLine } from '../store/blocked.js';
import { IN, OUT, WAITING, cardsOf, setCard } from '../store/cards.js';
import { isSerial, senderOf, whoIs } from '../store/consoles.js';
import { EDITIONS } from '../store/rom.js';
import { FEATURES, STATES, changeTester, linkOf, newLink, putTester, removeTester, stateOf } from '../store/testers.js';
import { letterPart } from './consoles.js';
import { ago, badge, button, facts, field, form, hidden, many, notHere, show, table, whoField } from './pieces.js';

// The console that was typed or chosen.
export const whichConsole = (store, given) => whoIs(store, given)
  || refuse(`${given ? `"${given}" is not` : 'Type'} a serial number like TW1234567890, a DS Medic ID like 1A2B-3C4D-5E6F-7081, or the ID of a report that is still here.`);

// The testers whose serial number another console named as well.
export const waitingFor = (store) => store.db.all('SELECT DISTINCT t.who, t.name FROM cards c JOIN testers t ON t.who = c.who WHERE c.state = ? ORDER BY t.who', WAITING);

// The states that a feature can have: the Tester branch is for testers only.
const statesOf = (f) => (f.most === 'testers' ? ['off', 'testers'] : Object.keys(STATES));

const givenTo = (t) => (t.gets === null ? 'Everything' : t.gets.split(' ').filter(Boolean).map((id) => FEATURES[id]?.name || id).join(', ') || 'Nothing');

// ---- the list ----------------------------------------------------------------------------------------

function featureRow(c, [id, f]) {
  const state = stateOf(c.store, id);
  const choice = (k) => html`<button name="to" value="${k}" class="small ${state === k ? 'chosen' : 'plain'}"${state === k ? html` aria-pressed="true"` : ''}>${STATES[k]}</button>`;
  return html`<div class="feature"><p><b>${f.name}</b><br><span class="quiet">${f.about}</span></p>
${form(c, 'feature', html`${hidden({ id })}${statesOf(f).map(choice)}`, 'choices')}</div>`;
}

function listPage(c) {
  const { store } = c;
  const all = store.db.all('SELECT * FROM testers ORDER BY at DESC, who');
  const waiting = new Set(waitingFor(store).map((x) => x.who));
  const seen = (t) => html`${t.seen ? html`${ago(t.seen, c.now)} <span class="quiet more">${t.version}</span>`
    : html`<span class="quiet">not yet</span> <a class="more" href="/admin/testers/${t.who}#page">Download page</a>`}${
    waiting.has(t.who) && html` <a class="more" href="/admin/testers/${t.who}#cards">Another one waits</a>`}`;
  const rows = (list) => list.map((t) => [
    html`<a class="name" href="/admin/testers/${t.who}"><b>${t.name || 'No name yet'}</b></a>`, html`<code>${t.who}</code>`, givenTo(t), seen(t),
    button(c, 'tester-remove', 'Revoke', { who: t.who }, 'small bad')]);
  const head = (kind) => ['Name', kind, 'Gets', 'Last online', ''];
  const [dsi, ds] = [all.filter((t) => isSerial(t.who)), all.filter((t) => !isSerial(t.who))];
  return show('Testers', html`<h1>Testers</h1>
<p>Consoles on this list get features and versions before everybody else. DS Medic asks each time it goes online, so what you change here
reaches a console the next time it connects.</p>
<h2>Add a tester</h2>
${form(c, 'tester-add', html`
${whoField(c)}
${field(c, 'name', 'Name', { maxlength: 60, autocomplete: 'off', hint: 'Only you see it.' })}
<button>Add tester</button>
<p class="quiet"><b>DSi and DSi XL:</b> the serial number on the label of the console. <b>DS and DS Lite:</b> no program can read their serial number,
so take the DS Medic ID. Both are in the app under <b>Settings &gt; Unlocked features</b>. If the console sent a report, choose
<b>Make tester</b> in <a href="/admin/reports">Reports</a>.</p>`, 'card form')}
<h2>DSi and DSi XL</h2>
${table(head('Serial number'), rows(dsi), 'No DSi on the list yet.')}
<h2>DS and DS Lite</h2>
${table(head('DS Medic ID'), rows(ds), 'No DS on the list yet.')}
<h2 id="features">Push a feature</h2>
<p>These are in the app already, but hidden. Choose who gets each one: <b>Tester</b> is this list, <b>Beta</b> is everyone who chose the Beta branch
under Updates in the app, and the testers, and <b>Main</b> is everyone.</p>
<div class="card">${Object.entries(FEATURES).map((f) => featureRow(c, f))}
</div>
<p class="quiet">In the app, <b>Settings &gt; Unlocked features</b> turns them off for people who do not want them.</p>`, { ...c, here: '/testers' });
}

// ---- one tester --------------------------------------------------------------------------------------

const CARD = { [IN]: ['pass', 'Is in'], [WAITING]: ['warn', 'Waits'], [OUT]: ['none', 'Kept out'] };

// The consoles that named a tester's serial number.
function cardsPart(c, who) {
  const move = (x, act, text, look) => button(c, act, text, { who, device: x.device }, 'small ' + look);
  const rows = cardsOf(c.store, who).map((x) => [
    html`<a href="/admin/consoles/${x.device}"><code>${x.device}</code></a>`, badge(...CARD[x.state]),
    x.seen ? html`${ago(x.seen, c.now)} <span class="quiet more">${x.version}</span>` : html`<span class="quiet">not yet</span>`,
    html`<div class="choices">${x.state !== IN && move(x, 'card-in', 'Let in', 'plain')}${x.state !== OUT && move(x, 'card-out', 'Keep out', 'bad')}</div>`]);
  return html`<h2 id="cards">Locked to its console</h2>
<p>A serial number is no secret, because it is on the label. So it only works for one console, and any other one that uses it gets nothing until you let
it in here.</p>
${table(['DS Medic ID', '', 'Last online', ''], rows, 'None yet. The first console that goes online with this serial number is in.')}
<p class="quiet">The DS Medic ID belongs to a console and its memory card, so a tester with a new or formatted card has a new one. Before you let one in, ask
the tester which ID is on their screen, under <b>Settings &gt; Unlocked features &gt; Serial number and ID</b>.</p>`;
}

function getsPart(c, t) {
  const gets = (id) => t.gets === null || t.gets.split(' ').includes(id);
  const which = (v, label, on) => html`<label class="check"><input type="radio" name="all" value="${v}"${on ? html` checked` : ''}> ${label}</label>`;
  return form(c, 'tester-save', html`${hidden({ who: t.who })}
${field(c, 'name', 'Name', { or: t.name, maxlength: 60, autocomplete: 'off', hint: 'Only you see it.' })}
<fieldset><legend>What this console gets</legend>
${which(1, 'Everything that testers get, also what comes later', t.gets === null)}
${which(0, 'Only what is chosen here:', t.gets !== null)}
${Object.entries(FEATURES).map(([id, f]) => html`<label class="check deeper"><input type="checkbox" name="gets" value="${id}"${gets(id) ? html` checked` : ''}> ${f.name}</label>`)}
</fieldset>
<button>Save</button>`, 'card form');
}

function testerPage(c, who) {
  const { store } = c;
  const t = store.db.one('SELECT * FROM testers WHERE who = ?', who);
  if (!t) return notHere(c, html`${who} is not on the list. <a href="/admin/testers">All testers</a>`);
  const reports = store.db.one('SELECT count(*) AS n, max(at) AS at FROM reports WHERE serial = ? OR device = ?', who, who);
  const model = store.db.one('SELECT model FROM reports WHERE serial = ? OR device = ? ORDER BY n DESC LIMIT 1', who, who)?.model;
  const online = t.seen ? html`${ago(t.seen, c.now)}, with DS Medic ${t.version} ${t.edition && `(${EDITIONS[t.edition]?.name || t.edition})`}`
    : 'Not yet. It gets its features the next time it goes online.';
  return show(t.name || who, html`<h1>${t.name || 'Tester'}</h1>
${facts([
    [isSerial(who) ? 'Serial number' : 'DS Medic ID', html`<code>${who}</code>`], ['Console', model], ['Added', day(t.at)], ['Last online', online],
    ['Reports', reports.n ? html`<a href="/admin/reports?q=${who}">${many(reports.n, 'report')}</a>, the last one ${ago(reports.at, c.now)}` : 'None yet']])}
${getsPart(c, t)}
${isSerial(who) && cardsPart(c, who)}
${letterPart(c, who, t.name || 'this tester')}
<h2 id="page">Download page for this tester</h2>
<div class="card"><p>Send this address to the owner of the console. The page always has the newest version that this tester gets. DS Medic 1.3.2 and older
need it once, because they cannot get test versions by themselves. It is also for consoles without Wi-Fi.</p>
<p><code class="address">${c.url.origin + linkOf(store, who)}</code></p>
<p class="quiet">A click on the address selects all of it. Nobody can guess it. If others got it, make a new one, and the old one stops working.</p>
<div class="choices"><a class="button small plain" href="${linkOf(store, who)}">Open it</a>${button(c, 'tester-link', 'New address', { who }, 'small plain')}</div></div>
<h2>Revoke</h2>
<div class="acts">The console loses its features the next time it goes online, and the download page stops working at once.
${button(c, 'tester-remove', 'Take it off the list', { who }, 'bad')}</div>
<p><a href="/admin/testers">All testers</a></p>`, { ...c, here: '/testers' });
}

// ---- what the buttons do -----------------------------------------------------------------------------

// The tester's name, or what it goes by. Refuses when it is not on the list any more.
function nameOfTester(store, who) {
  const t = store.db.one('SELECT name FROM testers WHERE who = ?', who) || refuse(`${who} is not on the list any more.`);
  return t.name || who;
}

function moveCard(state) {
  return ({ store, get, now }) => {
    const [who, device] = [get('who'), get('device')];
    const name = store.db.one('SELECT name FROM testers WHERE who = ?', who);
    if (!name || !setCard(store, who, device, state)) refuse(`${device} is not on the list any more.`);
    const yes = state === IN;
    store.db.did(`${yes ? 'Let' : 'Kept'} ${device} ${yes ? 'in' : 'out'}, with the serial number of ${name.name || who}`, now);
    return { to: `/admin/testers/${who}#cards`, text: `${device} ${yes ? 'is let in. It gets the features' : 'gets nothing any more. It loses its features'} the next time it goes online.` };
  };
}

const WHO_GETS = { off: 'nobody gets it', testers: 'testers get it', beta: 'testers and everyone on Beta get it', all: 'everyone gets it' };

export const pages = { '/testers': listPage };
export const one = { testers: testerPage };
export const actions = {
  async 'tester-add'({ store, get, now, back }) {
    const who = whichConsole(store, get('who'));
    const name = get('name').slice(0, 60);
    if (blockedLine(store, who)) refuse(`${who} is blocked. Unblock it first, under Blocked.`);
    if (store.db.one('SELECT 1 AS x FROM testers WHERE who = ?', who)) return { to: '/admin/testers/' + who, text: `${who} is on the list already.` };
    await putTester(store, who, name, now, senderOf(store, get('who').toUpperCase())?.device);
    store.db.did(`Added the tester ${name || who}`, now);
    return { to: back('/admin/testers'), text: `${name || who} is a tester now. The console gets its features the next time it goes online. DS Medic 1.3.2 and older cannot: send its owner the address of the download page, which you find when you open the tester.` };
  },
  'tester-link'({ store, get, now }) {
    const who = get('who');
    const name = nameOfTester(store, who);
    newLink(store, who);
    store.db.did(`Made a new download page for ${name}`, now);
    return { to: `/admin/testers/${who}#page`, text: 'Here is the new address. The old one does not work any more.' };
  },
  'tester-save'({ store, get, all, now }) {
    const who = get('who');
    const gets = get('all') === '1' ? null : all('gets').filter((x) => Object.hasOwn(FEATURES, x));
    const name = get('name').slice(0, 60);
    if (!changeTester(store, who, name, gets)) refuse(`${who} is not on the list any more.`);
    store.db.did(`Changed the tester ${name || who}`, now);
    return { to: '/admin/testers', text: `Saved. ${name || who} gets the change the next time the console goes online.` };
  },
  'tester-remove'({ store, get, now }) {
    const name = nameOfTester(store, get('who'));
    removeTester(store, get('who'));
    store.db.did(`Took the tester ${name} off the list`, now);
    return { to: '/admin/testers', text: `${name} is off the list. The console loses its features the next time it goes online.` };
  },
  'card-in': moveCard(IN),
  'card-out': moveCard(OUT),
  feature({ store, get, now }) {
    const [id, to] = [get('id'), get('to')];
    if (!Object.hasOwn(FEATURES, id) || !Object.hasOwn(STATES, to) || !statesOf(FEATURES[id]).includes(to)) return null;
    store.db.setMeta('feature.' + id, to);
    store.db.did(`${FEATURES[id].name}: ${STATES[to]}`, now);
    return { to: '/admin/testers#features', text: `${FEATURES[id].name}: ${WHO_GETS[to]} from now on.` };
  },
};
