// DS Medic server, private pages: what whoever runs the server adds to the
// website and to the app: news, files, and tips for Repair Mode (store/extras.js).
// SPDX-License-Identifier: MIT
import { html } from '../shared/html.js';
import { LIMITS } from '../shared/limits.js';
import { APP, CONSOLES, SECTIONS, addFile, fixesFor, readTips, removeFile, removeNews, removeTip, saveNews, saveTip } from '../store/extras.js';
import { MESSAGE_ROOM } from '../store/letters.js';
import { ago, area, button, choice, field, form, hidden, num, password, show, size, table, tabs, tick, upload } from './pieces.js';

const PARTS = [['/admin/website', 'News'], ['/admin/website/files', 'Files'], ['/admin/website/tips', 'Tips for Repair Mode']];

const part = (c, title, here, body) => show(title, html`<h1>Website and app</h1>
${tabs(PARTS, here)}
${body}`, { ...c, here: '/website' });

// The one to change, when the address has ?edit=
const toEdit = (c, list, key) => c.store.db.one(`SELECT * FROM ${list} WHERE ${key} = ?`, c.url.searchParams.get('edit') ?? '');
const saveButton = (old, label, away) => html`<button>${old ? 'Save' : label}</button>${old && html` <a class="button plain" href="${away}">Do not change it</a>`}`;

// ---- news ----------------------------------------------------------------------------------------

function newsPage(c) {
  const all = c.store.db.all('SELECT * FROM news ORDER BY id DESC');
  const old = toEdit(c, 'news', 'id');
  return part(c, 'News', '/admin/website', html`<h2>${old ? 'Change news' : 'Write news'}</h2>
${form(c, 'news-save', html`${old && hidden({ id: old.id })}
${field(c, 'title', 'Title', { or: old?.title, maxlength: 80, required: true, autocomplete: 'off' })}
${area(c, 'text', 'Text', { or: old?.text, rows: 5, hint: 'Links that start with https:// work on the website.' })}
${tick(c, 'site', 'Show it on the home page', old ? old.site === 1 : true)}
${choice(c, 'app', 'Show it in DS Medic to', APP, old?.app || 'nobody', `Each console shows it once, the next time it goes online. ${MESSAGE_ROOM}
A DS Medic that is not the newest one shows it for a week, below the words that an update is available.`)}
${saveButton(old, 'Publish', '/admin/website')}`, 'card form')}
<h2>All news</h2>
${all.map((x) => html`<article class="card"><p><b>${x.title}</b> <span class="quiet">${ago(x.at, c.now)}</span></p>
<p class="said">${x.text}</p>
<p class="quiet">${[x.site && 'On the home page', x.app !== 'nobody' && `In the app: ${APP[x.app].toLowerCase()}`].filter(Boolean).join('. ')}.</p>
<a class="button small plain" href="/admin/website?edit=${x.id}">Change</a> ${button(c, 'news-delete', 'Delete', { id: x.id }, 'small bad')}</article>`)}
${!all.length && html`<p class="quiet">None yet.</p>`}`);
}

// ---- files ---------------------------------------------------------------------------------------

function filesPage(c) {
  const { store } = c;
  const all = store.db.all('SELECT * FROM uploads ORDER BY at DESC').map((f) => ({ ...f, tool: f.tool && JSON.parse(f.tool) }));
  const got = (name) => store.db.one("SELECT n FROM downloads WHERE place = 'own' AND file = ?", name)?.n || 0;
  const old = all.find((f) => f.name === c.url.searchParams.get('edit'));
  return part(c, 'Files', '/admin/website/files', html`<h2>${old ? `Change ${old.name}` : 'Add a file'}</h2>
${upload(c, 'file', html`${old && hidden({ old: old.name })}
<p class="field"><label for="file">${old ? 'New file, if it changed' : 'File'}</label><input id="file" name="files" type="file"${old ? '' : html` required`}>
<small>Up to ${LIMITS.ownFile / 1024 / 1024} MB. Only add what you may give away. A file with the same name is replaced.</small></p>
${field(c, 'about', 'What it is', { or: old?.about, maxlength: 190, autocomplete: 'off', required: true })}
${tick(c, 'site', 'Offer it on the home page', old ? old.site === 1 : true)}
<fieldset><legend>In DS Medic</legend>
${tick(c, 'tool', 'Also offer it under Install Tools', Boolean(old?.tool))}
${field(c, 'title', 'Name in the app', { or: old?.tool?.title, maxlength: 38, autocomplete: 'off' })}
${field(c, 'install', 'Where it goes on the card', { or: old?.tool?.install, maxlength: 95, autocomplete: 'off', placeholder: '/roms/nds/MyApp.nds' })}
${choice(c, 'console', 'For', CONSOLES, old?.tool?.console || 'any')}
${tick(c, 'nand', "It changes the DSi's NAND when it runs: DS Medic warns about that first", Boolean(old?.tool?.nand))}
${password('Only needed for Install Tools, because consoles install it.')}
</fieldset>
${saveButton(old, 'Upload', '/admin/website/files')}`)}
<h2>All files</h2>
${table(['File', 'What it is', 'Offered', 'Downloads', 'Added', ''], all.map((f) => [
    html`${f.site ? html`<a class="name" href="/files/${f.name}"><b>${f.name}</b></a>` : html`<b class="name">${f.name}</b>`} <span class="quiet more">${size(f.size)}</span>`,
    html`<span class="long">${f.about}</span>`,
    [f.site && 'Home page', f.tool && `Install Tools: ${f.tool.install}`].filter(Boolean).join(', '), num(got(f.name)), ago(f.at, c.now),
    html`<a class="button small plain" href="/admin/website/files?edit=${f.name}">Change</a> ${button(c, 'file-delete', 'Delete', { name: f.name }, 'small bad')}`]), 'None yet.')}`);
}

// ---- tips ----------------------------------------------------------------------------------------

function tipsPage(c) {
  const { store, url } = c;
  const old = toEdit(c, 'tips', 'id');
  const from = (k) => old?.[k] ?? (url.searchParams.get(k) || '').slice(0, 120);
  const all = store.db.all('SELECT * FROM tips ORDER BY id DESC');
  return part(c, 'Tips', '/admin/website/tips', html`<p>Repair Mode shows a tip for each problem that it cannot fix by itself. The app has ${num(readTips(fixesFor(store)).length - all.length)} of them.
Yours come first, and consoles get them with <b>Check online for fixes</b>.</p>
<h2>${old ? 'Change a tip' : 'Write a tip'}</h2>
${form(c, 'tip-save', html`${old && hidden({ id: old.id })}
${choice(c, 'section', 'For problems of', SECTIONS, from('section') || 'storage')}
${field(c, 'words', 'With these words in the result', { or: from('words'), maxlength: 120, autocomplete: 'off', hint: 'Put | between alternatives. Leave it empty for every problem of this check.' })}
${field(c, 'title', 'Title', { or: old?.title, maxlength: 36, autocomplete: 'off', required: true, hint: 'Up to 36 characters, for example: Use 32 KB clusters' })}
${area(c, 'text', 'What to do', { or: old?.text, rows: 6, most: 400, hint: 'Up to 300 characters.' })}
${saveButton(old, 'Add tip', '/admin/website/tips')}`, 'card form')}
<h2>Your tips</h2>
${all.map((t) => html`<article class="card"><p><b>${t.title}</b> <span class="quiet">${SECTIONS[t.section]}${t.words && `: ${t.words}`}</span></p>
<p class="said">${t.text}</p>
<a class="button small plain" href="/admin/website/tips?edit=${t.id}">Change</a> ${button(c, 'tip-delete', 'Delete', { id: t.id }, 'small bad')}</article>`)}
${!all.length && html`<p class="quiet">None yet. <a href="/admin/insights#problems">The most common problems</a> say which ones have no tip.</p>`}`);
}

// ---- what the buttons do -------------------------------------------------------------------------

export const pages = { '/website': newsPage, '/website/files': filesPage, '/website/tips': tipsPage };
export const actions = {
  'news-save'({ store, get, now }) {
    const id = get('id');
    saveNews(store, { id, title: get('title'), text: get('text'), site: get('site') === '1', app: get('app') }, now);
    store.db.did(`${id ? 'Changed' : 'Published'} the news "${get('title').slice(0, 60)}"`, now);
    return { to: '/admin/website', text: id ? 'Saved.' : 'Published.' };
  },
  'news-delete'({ store, get, now }) {
    removeNews(store, get('id'));
    store.db.did('Deleted news', now);
    return { to: '/admin/website', text: 'Deleted.' };
  },
  'tip-save'({ store, get, now }) {
    const id = get('id');
    saveTip(store, { id, section: get('section'), words: get('words'), title: get('title'), text: get('text') }, now);
    store.db.did(`${id ? 'Changed' : 'Added'} the tip "${get('title').slice(0, 60)}"`, now);
    return { to: '/admin/website/tips', text: 'Saved. Consoles get it with "Check online for fixes" in Repair Mode.' };
  },
  'tip-delete'({ store, get, now }) {
    removeTip(store, get('id'));
    store.db.did('Deleted a tip', now);
    return { to: '/admin/website/tips', text: 'Deleted.' };
  },
  'file-delete'({ store, get, now }) {
    removeFile(store, get('name'));
    store.db.did(`Deleted the file ${get('name')}`, now);
    return { to: '/admin/website/files', text: 'Deleted.' };
  },
};
export const uploads = {
  async file({ store, get, files, now, password: needPassword }) {
    const tool = get('tool') === '1' && { title: get('title'), about: get('about'), install: get('install'), console: get('console'), nand: get('nand') === '1' };
    if (tool) await needPassword();
    const name = await addFile(store, { ...files[0], old: get('old'), about: get('about'), site: get('site') === '1', tool }, now);
    store.db.did(`Added the file ${name}`, now);
    return { to: '/admin/website/files', text: `${name} is online.` };
  },
};
