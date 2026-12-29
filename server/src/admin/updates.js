// DS Medic server, private pages: the versions of DS Medic, and which branch
// gets which one (store/pushed.js).
// SPDX-License-Identifier: MIT
import { html } from '../shared/html.js';
import { NOTE, NOTES, compareVersions, isBeta } from '../shared/text.js';
import { updates } from '../store/lists.js';
import { WHO, addFiles, addFromGitHub, giveTo, newOnGitHub, pushedVersion, pushedVersions, removeVersion, setNotes } from '../store/pushed.js';
import { EDITIONS, buildNames, missingFrom } from '../store/rom.js';
import { area, badge, button, form, hidden, many, notHere, num, password, show, size, table, upload } from './pieces.js';

const LOOK = { nobody: 'none', testers: 'info', beta: 'warn', everyone: 'pass' };

const versionOf = (store, version) => pushedVersion(store, version) || updates.find((u) => u.version === version) || null;

function allVersions(store) {
  const pushed = pushedVersions(store);
  return [...pushed, ...updates.filter((u) => !pushed.some((p) => p.version === u.version))].sort((a, b) => compareVersions(b.version, a.version));
}

// Which branch a version is on now: a key of WHO.
function branchOf(store, u) {
  const own = updates.find((x) => x.version === u.version && store.releases.isOut(x));
  return own ? own.who : u.pushed ? u.who : 'nobody';
}

// How a version stands, in one word.
function stateBadge(store, u) {
  const who = branchOf(store, u);
  const now = store.releases.offered()?.version;
  if (who === 'everyone' && now && now !== u.version) return badge('none', compareVersions(u.version, now) < 0 ? 'Older' : 'Getting its files');
  if (who !== 'nobody') return badge(LOOK[who], WHO[who]);
  const wasOut = u.pushed ? u.given : store.releases.isReleased(u);
  return badge('none', wasOut ? 'Taken back' : u.pushed ? 'Draft' : 'Not on GitHub yet');
}

// Releases on GitHub with other files than the ones on this server's list. No
// console gets those, so whoever published them should know.
export const wrongFiles = (store) => JSON.parse(store.db.meta('github.other') || '[]').map((tag) => html`<p class="note bad">${tag} is on GitHub, but its files are not
the ones that this server knows, or not all of them. No console gets it before the right files are there.</p>`);

// ---- the list ------------------------------------------------------------------------------------

// What a branch is offered now. below: the branch that it gets its versions from as well.
function branchCard(store, branch, name, who, below) {
  const [now, newest] = [store.releases.offered(branch), store.releases.newest(branch)];
  const same = below && now?.version === store.releases.offered(below)?.version;
  const state = same ? 'There is nothing newer for them right now.' : now ? `Since ${now.date}. ${many(store.counter.ofVersion(now.version), 'console')} updated to it.` : 'No version is out.';
  return html`<section class="card"><h2>${name}</h2><p class="big">${now?.version || 'nothing yet'}</p>
<p class="quiet">${who} ${state}${newest && newest.version !== now?.version && ` ${newest.version} is out, but the server does not have its files yet.`}</p></section>`;
}

const gitHubCard = (c, tag) => html`<div class="card"><p><b>${tag} is on GitHub</b>${isBeta(tag) ? ', as a beta' : ''}, and no console gets it yet.</p>
${button(c, 'version-github', `Take ${tag} from GitHub`, { tag })}</div>`;

function listPage(c) {
  const { store } = c;
  const rows = allVersions(store).map((u) => [
    html`<a href="/admin/updates/${u.version}"><b>${u.version}</b></a>`, stateBadge(store, u), u.date, num(store.counter.ofVersion(u.version)),
    html`<a class="button small plain" href="/admin/updates/${u.version}">Open</a>`]);
  return show('Updates', html`<h1>Updates</h1>
<div class="two three">
${branchCard(store, 'main', 'Main', 'For everyone.')}
${branchCard(store, 'beta', 'Beta', 'For everyone who chooses it in the app.', 'main')}
${branchCard(store, 'tester', 'Tester', "For the consoles on the testers' list.", 'beta')}
</div>
${!store.db.on('updates') && html`<p class="note bad">Updates are turned off in <a href="/admin/settings">Settings</a>, so no console gets any.</p>`}
${wrongFiles(store)}
<h2>Push an update</h2>
${newOnGitHub(store).map(({ tag }) => gitHubCard(c, tag))}
${upload(c, 'version', html`<p class="field"><label for="files">The three DS Medic files, or the .zip of a release</label>
<input id="files" name="files" type="file" multiple required accept=".nds,.zip">
<small>Choose ${Object.values(EDITIONS).map((x) => x.file).join(', ')} together. They say themselves which version they are.</small></p>
<button>Upload</button>
<p class="quiet">Nothing goes to a console yet: next you write what is new and choose the branch. A release that you publish on GitHub shows
up here by itself within ten minutes, also a pre-release for Beta (<code>v2.1.0-beta.1</code>).</p>`)}
<h2>All versions</h2>
${table(['Version', 'Branch', 'Date', 'Updated on a DS', ''], rows, 'None yet.')}
${button(c, 'look', 'Look on GitHub for new versions', {}, 'small plain')}`, { ...c, here: '/updates' });
}

// ---- one version ---------------------------------------------------------------------------------

function filesCard(store, u) {
  const file = (f) => html`<tr><th>${EDITIONS[f.edition].name}</th><td>${size(f.size)}, ${store.files.has(f) ? 'here and checked' : 'not here yet'}
<span class="quiet more">SHA-1 <code>${f.sha1}</code></span></td></tr>`;
  const missing = u.pushed ? missingFrom(u.files) : [];
  return html`<div class="card"><table class="facts">${u.files.map(file)}${
    missing.map((k) => html`<tr><th>${EDITIONS[k].name}</th><td>Missing. <a href="/admin/updates">Upload it</a> as well.</td></tr>`)}
<tr><th>Updated on a DS</th><td>${num(store.counter.ofVersion(u.version))}</td></tr>
${u.pushed && html`<tr><th>From testers' pages</th><td>${many(store.counter.ofVersion(u.version, 'test'), 'download')}</td></tr>`}</table></div>`;
}

const takeBackPart = (c, u, who) => who !== 'nobody' && html`<h2>Take it back</h2>
<div class="acts">Consoles are not offered it any more${who === 'everyone' ? ', and the website goes back to the version before' : ''}. Those that have it already keep it, until
their owner goes back under Updates in the app.
${button(c, 'version-back', 'Take it back', { version: u.version }, 'bad')}</div>`;

// A version of the project's own list (content/update.txt).
function listedPage(c, u) {
  const { store } = c;
  const who = branchOf(store, u);
  return show(`DS Medic ${u.version}`, html`<h1>DS Medic ${u.version} ${stateBadge(store, u)}</h1>
<p>This version is in the project's own list, for ${WHO[u.who]}. Consoles get it once ${u.tag} is on GitHub.</p>
${filesCard(store, u)}
<h2>What is new</h2>
<div class="card"><ul>${u.notes.map((x) => html`<li>${x}</li>`)}</ul></div>
${takeBackPart(c, u, who)}
${who === 'nobody' && store.releases.isReleased(u) && html`<h2>Give it out again</h2>${form(c, 'version-again', html`${hidden({ version: u.version })}
${password('Needed, because consoles install it.')}<button>Push to ${WHO[u.who]}</button>`, 'card form')}`}
<p><a href="/admin/updates">All versions</a></p>`, { ...c, here: '/updates' });
}

// A version that was pushed on these pages.
function pushedPage(c, u) {
  const { store } = c;
  const now = branchOf(store, u);
  const own = updates.find((x) => x.version === u.version);
  const pushTo = (who) => (now === who ? html`<span class="badge ${LOOK[who]}">On ${WHO[who]}</span>
` : html`<button name="to" value="${who}">Push to ${WHO[who]}</button>
`);
  const pushForm = form(c, 'version', html`${hidden({ version: u.version })}
${area(c, 'notes', 'What is new', { or: u.notes.join('\n'), rows: 8, most: 1200, hint: `One line for each thing, up to ${NOTES} lines with ${NOTE} characters. DS Medic shows them before it updates, and the website lists them.` })}
${password('Needed to push, because consoles install what you push. Not to save.')}
<p class="choices">${['testers', 'beta', 'everyone'].map(pushTo)}<button name="to" value="save" class="plain">Only save</button></p>
<p class="quiet"><b>Tester:</b> only the consoles on the <a href="/admin/testers">testers' list</a>. <b>Beta:</b> everyone who chooses Beta in the app or on the website,
and the testers. <b>Main:</b> everyone. Testers with DS Medic 1.3.2 or older, or without Wi-Fi, get it from their own download page: open a tester to see
its address.${u.tag ? '' : ' It is not on GitHub: the website gives out the files that you uploaded here.'}</p>`, 'card form');
  return show(`DS Medic ${u.version}`, html`<h1>DS Medic ${u.version} ${stateBadge(store, u)}</h1>
${filesCard(store, u)}
<h2>${now === 'nobody' ? 'Push it' : 'Change it'}</h2>
${own && store.releases.isReleased(own) ? '' : pushForm}
${takeBackPart(c, u, now)}
${now === 'nobody' && html`<h2>Delete</h2>${button(c, 'version-delete', 'Delete this version', { version: u.version }, 'bad')}`}
<p><a href="/admin/updates">All versions</a></p>`, { ...c, here: '/updates' });
}

function versionPage(c, version) {
  const u = versionOf(c.store, version);
  if (!u) return notHere(c, html`There is no version ${version} here. <a href="/admin/updates">All versions</a>`);
  return u.pushed ? pushedPage(c, u) : listedPage(c, u);
}

// ---- what the buttons do -------------------------------------------------------------------------

const WHERE = { testers: ': testers find it in the app under More > Updates', beta: ', in the app and on the website', everyone: ', in the app and on the website' };

export const pages = { '/updates': listPage };
export const one = { updates: versionPage };
export const actions = {
  async look({ store, now }) {
    await store.releases.forget();
    await store.releases.look(now);
    const [found, out] = [newOnGitHub(store).map((x) => x.tag).join(' and '), store.releases.newest('tester')?.version];
    return { to: '/admin/updates', text: found ? `New on GitHub: ${found}.` : out ? `Nothing newer than ${out} is on GitHub.` : 'There is no version on GitHub, or it did not answer.' };
  },
  async 'version-github'({ store, get, now }) {
    const v = await addFromGitHub(store, get('tag'), now);
    store.db.did(`Took DS Medic ${v} from GitHub`, now);
    return { to: '/admin/updates/' + v, text: `DS Medic ${v} is here. Say what is new and choose who gets it.` };
  },
  async version({ store, get, now, password: needPassword }) {
    const [version, to] = [get('version'), get('to')];
    if (to !== 'save' && (to === 'nobody' || !Object.hasOwn(WHO, to))) return null;
    setNotes(store, version, get('notes'));
    if (to === 'save') return { to: '/admin/updates/' + version, text: 'Saved.' };
    await needPassword();
    giveTo(store, version, to, now);
    store.db.did(`Pushed DS Medic ${version} to ${WHO[to]}`, now);
    return { to: '/admin/updates', text: `DS Medic ${version} is on ${WHO[to]} now${WHERE[to]}.` };
  },
  async 'version-again'({ store, get, now, password: needPassword }) {
    const version = get('version');
    await needPassword();
    giveTo(store, version, updates.find((u) => u.version === version)?.who || 'everyone', now);
    store.db.did(`Gave out DS Medic ${version} again`, now);
    return { to: '/admin/updates', text: `DS Medic ${version} is out again.` };
  },
  'version-back'({ store, get, now }) {
    const version = get('version');
    giveTo(store, version, 'nobody', now);
    store.db.did(`Took back DS Medic ${version}`, now);
    const next = store.releases.newest()?.version;
    return { to: '/admin/updates', text: `DS Medic ${version} is taken back. ${next ? `Main has ${next} now.` : 'There is no version on Main now.'}` };
  },
  'version-delete'({ store, get, now }) {
    removeVersion(store, get('version'));
    store.db.did(`Deleted DS Medic ${get('version')} here`, now);
    return { to: '/admin/updates', text: `DS Medic ${get('version')} is deleted here.` };
  },
};
export const uploads = {
  async version({ store, files, now }) {
    const version = await addFiles(store, files, now);
    const all = versionOf(store, version).files;
    store.db.did(`Uploaded DS Medic ${version}`, now);
    const missing = missingFrom(all);
    return {
      to: '/admin/updates/' + version,
      text: missing.length ? `DS Medic ${version} for ${buildNames(all.map((f) => f.edition))} is here. Still missing: ${buildNames(missing)}.`
        : `DS Medic ${version} is here, all three files. Say what is new and choose who gets it.`,
    };
  },
};
