// Pushing a version from the admin page: only DS Medic files for this server,
// to Tester first, then to Beta and Main, and back.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { after, before, test } from 'node:test';
import { DOWNLOAD, FILES, PASSWORD, RELEASES, browser, deviceId, feedback, releases, report, rom, sha1, start, token, updateBlock, wrongTags, zip } from './harness.mjs';

const NAMES = ['TWiLight Menu++', 'DSpico', 'Flashcart'];
const LIST = updateBlock('9.0.0', 5000, (name) => sha1(Buffer.alloc(5000, FILES.indexOf(name) + 1)));

let s;
let b;
let keys;
let ips = 0;
const onGitHub = new Map(); // "v9.0.0/DSMedic_TWL.nds" -> bytes
let asked = [];
const extra = {}; // what the list of releases says on top
let api = true;
const pages = (url) => {
  const all = [...onGitHub.keys()].map((k) => k.split('/')[0]);
  const link = (tag) => `https://github.com/snakeyfr/DSMedic/releases/tag/${tag}`;
  if (url.endsWith('/releases/latest')) return new Response(null, { status: 302, headers: { Location: link(all.findLast((x) => !x.includes('beta'))) } });
  if (url.endsWith('/releases.atom')) return new Response([...new Set(all)].map((tag) => `<entry><link rel="alternate" type="text/html" href="${link(tag)}"/></entry>`).join(''));
  const tag = /expanded_assets\/(v[\w.-]+)$/.exec(url)?.[1];
  return tag && all.includes(tag) ? new Response([...onGitHub.keys()].filter((k) => k.startsWith(tag + '/')).map((k) => `<a href="/snakeyfr/DSMedic/releases/download/${k}">`).join('')
    + `<a href="/snakeyfr/DSMedic/archive/refs/tags/${tag}.zip">`) : null;
};
before(async () => {
  FILES.forEach((name, i) => onGitHub.set('v9.0.0/' + name, Buffer.alloc(5000, i + 1)));
  s = await start({
    updates: LIST,
    github: async (url) => {
      asked.push(url);
      if (url === RELEASES) {
        if (!api) return new Response('busy', { status: 403 });
        const list = await releases([...onGitHub].map(([k, data]) => [...k.split('/'), data.length, 10, data])).json();
        return Response.json(list.map((r) => ({ ...r, ...extra[r.tag_name] })));
      }
      const file = url.startsWith(DOWNLOAD) && onGitHub.get(url.slice(DOWNLOAD.length));
      return (file && new Response(file, { headers: { 'Content-Length': String(file.length) } })) || (!api && pages(url)) || new Response('no', { status: 404 });
    },
  });
  keys = s.keys;
  b = browser(s);
  await b.login();
});
after(() => s?.stop());

const files = (version, more = {}) => Object.fromEntries(FILES.map((name, i) => [name, rom(keys, { version, edition: NAMES[i], ...more })]));
const upload = (f) => b.done(b.upload('version', f));
const push = (version, to, more = {}) => b.done(b.act({ act: 'version', version, to, notes: 'Something new', password: PASSWORD, ...more }));
const TESTER = token();

// What a console is offered: { version, notes, files }. Old ones say nothing
// about themselves. The first 1.4.0 says who it is, also when it asks for Main.
async function offered(tok, branch = 'update') {
  const me = tok ? `version = 1.4.0\nedition = twl\ntoken = ${tok.toString('hex')}\n` : '';
  const r = await s.ask(`get ${branch}.txt`, me, { ip: `198.51.102.${++ips}` });
  const all = (k) => [...r.text.matchAll(new RegExp(`^${k}\\s*= (.*)$`, 'gm'))].map((m) => m[1]);
  return { status: r.status, text: r.text, version: all('version')[0], notes: all('notes'), files: all('file'), sha1: all('sha1'), branch: all('branch')[0], test: all('test').length > 0 };
}
// The versions of Main, Beta and Tester.
const branches = async () => [(await offered()).version, (await offered(null, 'beta')).version, (await offered(TESTER, 'tester')).version];
const get = async (path, init) => {
  const r = await s.get(path, { headers: { 'CF-Connecting-IP': `198.51.103.${++ips}` }, ...init });
  return { status: r.status, where: r.headers.get('Location'), length: r.headers.get('Content-Length'), data: Buffer.from(await r.arrayBuffer()) };
};

test('only DS Medic files for this server are taken', async () => {
  const one = files('9.1.0')[FILES[0]];
  const broken = Buffer.from(one);
  broken[3] ^= 1;
  const cases = [
    [{}, /Choose the DS Medic files first/],
    [{ 'photo.png': Buffer.alloc(20000, 3) }, /^photo\.png is not a DS file/],
    [{ 'small.nds': Buffer.alloc(10) }, /is not a DS file/],
    [{ 'x.nds': broken }, /is not a DS file, or it is damaged/],
    [{ 'x.nds': one.subarray(0, 0x5000) }, /is not complete/],
    [{ 'x.nds': Buffer.concat([one, Buffer.alloc(9 << 20)]) }, /is too big/],
    [{ 'game.nds': rom(keys, { title: 'Some game' }) }, /not DS Medic/],
    [{ 'x.nds': rom(keys, { edition: 'Pico' }) }, /does not say which DS Medic it is/],
    [{ 'x.nds': rom(keys, { version: 'one' }) }, /does not say which DS Medic it is/],
    [{ [FILES[0]]: rom('ab'.repeat(32)) }, /built for another server/],
    [{ [FILES[0]]: rom(s.key.toString('hex'), { version: '1.5.0' }) }, /built without SERVER_SIGN_KEY/],
    [{ a: one, b: files('9.1.1')[FILES[1]] }, /two versions, 9\.1\.0 and 9\.1\.1/],
    [{ a: one, b: rom(keys, { version: '9.1.0', fill: 5 }) }, /two different files for TWiLight/],
    [{ 'x.zip': Buffer.from('PK nonsense') }, /not a \.zip that can be opened/],
    [files('9.0.0'), /9\.0\.0 is out already/],
  ];
  for (const [f, why] of cases) assert.match(await upload(f), why);
  assert.deepEqual(await (await s.store()).all('SELECT version FROM versions'), []);
  assert.equal((await b.upload('nonsense', {})).status, 400);
  const other = browser(s);
  await other.login();
  const form = new Response(Object.entries({ token: await other.token(), what: 'version' }).reduce((f, [k, v]) => (f.append(k, v), f), new FormData()));
  assert.equal((await b.post('/admin/upload', '', { 'Content-Type': 'text/plain' })).status, 403, 'nothing without the token');
  assert.equal((await b.post('/admin/upload', await form.text(), { 'Content-Type': form.headers.get('Content-Type') })).status, 403, "nor with another session's");
});

test('a version goes to Tester first, then to Main, and can be taken back', async () => {
  assert.equal((await offered()).version, '9.0.0');
  const id = await deviceId(TESTER);
  await b.act({ act: 'tester-add', who: id, name: 'Tester' });
  // one file after the other, or all of them, or a .zip
  assert.match(await upload({ anything: files('9.1.0')[FILES[0]] }), /9\.1\.0 for TWiLight Menu\+\+ is here\. Still missing: DSpico and Flashcart\./);
  assert.match(await push('9.1.0', 'everyone'), /Still missing: DSpico and Flashcart\. The website offers every build/);
  assert.match(await upload({ [FILES[2]]: files('9.1.0')[FILES[2]] }), /9\.1\.0 for TWiLight Menu\+\+ and Flashcart is here\. Still missing: DSpico\./);
  assert.match((await b.get('/admin/updates/9.1.0')).text, /<th>DSpico<\/th><td>Missing\./);
  assert.match(await upload({ [FILES[1]]: files('9.1.0')[FILES[1]] }), /9\.1\.0 is here, all three files/);
  const nothing = async () => {
    for (const who of [undefined, TESTER, token()]) assert.equal((await offered(who)).version, '9.0.0');
  };
  await nothing(); // a draft
  // the notes have to fit on a DS, and pushing needs the password
  assert.match(await push('9.1.0', 'testers', { notes: '' }), /at least one line/);
  assert.match(await push('9.1.0', 'testers', { notes: 'x\n'.repeat(9) }), /9 lines\. DS Medic shows 8/);
  assert.match(await push('9.1.0', 'testers', { notes: 'ok\n' + 'y'.repeat(100) }), /Line 2 has 100 characters/);
  assert.match(await push('9.1.0', 'testers', { password: 'guess' }), /not the password/);
  await nothing();
  assert.equal(await push('9.1.0', 'save', { notes: '- A – new “graph”\n\n* Faster', password: '' }), 'Saved.');
  assert.match((await b.get('/admin/updates/9.1.0')).text, /<textarea [^>]*>A - new &quot;graph&quot;\nFaster<\/textarea>/);
  await nothing();

  assert.match(await push('9.1.0', 'testers', { notes: 'A graph\nFaster' }), /^DS Medic 9\.1\.0 is on Tester now/);
  const t = await offered(TESTER, 'tester');
  assert.deepEqual([t.version, t.branch, t.test, t.notes, t.sha1], ['9.1.0', 'tester', true, ['A graph', 'Faster'], FILES.map((f) => sha1(files('9.1.0')[f]))]);
  assert.equal((await offered(TESTER)).version, '9.1.0', 'the first 1.4.0 knows no branches');
  assert.deepEqual([...await branches(), (await offered(token())).version], ['9.0.0', '9.0.0', '9.1.0', '9.0.0']);
  for (const who of [undefined, token()]) assert.equal((await offered(who, 'tester')).status, 403, 'Tester is not for the others');
  assert.equal((await s.ask('get update.txt', 'nonsense \u0000', { ip: '198.51.100.99' })).text.includes('9.0.0'), true, 'a strange question gets what everyone gets');
  // its file has an address that only testers were told
  assert.match(t.files[0], /^9\.1\.0\/[0-9a-f]{16}\/DSMedic_TWL\.nds$/);
  const got = await get('/update/' + t.files[0]);
  assert.deepEqual([got.status, sha1(got.data)], [200, t.sha1[0]]);
  for (const x of [`9.1.0/${FILES[0]}`, `9.1.0/${'0'.repeat(16)}/${FILES[0]}`, `9.0.0/${t.files[0].split('/')[1]}/${FILES[0]}`]) assert.equal((await get('/update/' + x)).status, 404, x);
  assert.ok(!(await (await s.get('/')).text()).includes('9.1.0'), 'the website does not tell');
  await b.act({ act: 'feature', id: 'updates', to: 'off' });
  assert.deepEqual([(await offered(TESTER)).version, (await offered(TESTER, 'tester')).status], ['9.0.0', 403]);
  await b.act({ act: 'feature', id: 'updates', to: 'testers' });

  // a number that is out cannot get other files, so a fix needs a new one
  assert.match(await upload(files('9.1.0', { fill: 9 })), /Consoles already got another DS Medic 9\.1\.0/);
  assert.match(await upload({ 'all.zip': zip({ 'readme.txt': Buffer.from('hi'), ...Object.fromEntries(Object.entries(files('9.1.0.1')).map(([n, x]) => ['DSMedic/' + n, x])) }) }),
    /9\.1\.0\.1 is here, all three files/);
  await push('9.1.0.1', 'testers');
  assert.equal((await offered(TESTER)).version, '9.1.0.1');

  assert.match(await push('9.1.0', 'everyone'), /^DS Medic 9\.1\.0 is on Main now/);
  assert.deepEqual(await branches(), ['9.1.0', '9.1.0', '9.1.0.1']);
  const all = await offered();
  assert.deepEqual([all.test, all.files], [false, FILES.map((f) => '9.1.0/' + f)]);
  assert.equal((await get('/update/' + t.files[0])).status, 200, 'who asked before still gets it');
  assert.equal(sha1((await get('/update/9.1.0/' + FILES[1])).data), t.sha1[1]);
  await upload(files('9.0.5', { word: 'Edition' })); // what they were called up to 1.3.2
  assert.match(await push('9.0.5', 'testers'), /Main already has 9\.1\.0/);

  // it is not on GitHub, so the website hands it out, and counts it
  const home = await (await s.get('/')).text();
  assert.match(home, /Version 9\.1\.0/);
  assert.ok(!home.includes('/releases/tag/v9.1.0'));
  const count = async () => {
    const { github, website, console: updated } = await (await s.store()).downloads();
    return { github, website, updated };
  };
  const was = await count();
  assert.deepEqual([(await get('/get/' + FILES[0])).where, (await get('/get/' + FILES[0], { method: 'HEAD' })).where], Array(2).fill('/update/9.1.0/' + FILES[0]));
  assert.deepEqual(await count(), { ...was, website: was.website + 1 });
  assert.equal((await s.ask('updated', '9.1.0.1 twl', { ip: '198.51.100.98' })).status, 200);
  assert.deepEqual(await count(), { ...was, website: was.website + 1, updated: was.updated + 1 });
  // while updates are off, visitors get what is on GitHub
  await b.act({ act: 'switch', name: 'updates', to: '0' });
  assert.equal((await get('/get/' + FILES[0])).where, `${DOWNLOAD}v9.0.0/${FILES[0]}`);
  await b.act({ act: 'switch', name: 'updates', to: '1' });

  assert.match(await b.done(b.act({ act: 'version-delete', version: '9.1.0' })), /Take it back first/);
  assert.match(await b.done(b.act({ act: 'version-back', version: '9.1.0' })), /taken back\. Main has 9\.0\.0 now\./);
  assert.deepEqual(await branches(), ['9.0.0', '9.0.0', '9.1.0.1']);
  assert.equal((await get('/update/9.1.0/' + FILES[0])).status, 404);
  for (const v of ['9.0.5', '9.1.0']) assert.match(await b.done(b.act({ act: 'version-delete', version: v })), /is deleted here/);
  // the same buttons again, on a page that was still open
  for (const fields of [{ act: 'version-delete' }, { act: 'version-back' }, { act: 'version', to: 'save', notes: 'New' }])
    assert.match(await b.done(b.act({ version: '9.1.0', ...fields })), /There is no version 9\.1\.0 here/);
  const store = await s.store();
  assert.deepEqual((await store.all('SELECT version FROM versions')).map((x) => x.version), ['9.1.0.1']);
  assert.equal((await store.all('SELECT DISTINCT sha1 FROM kept')).length, 2 * FILES.length, 'and its files are gone');
});

test('Beta is for everybody who asks for it, in the app and on the website', async () => {
  const text = async (path) => (await s.get(path)).text();
  assert.match(await text('/beta'), /There is no beta right now/);
  assert.match(await text('/beta'), /href="\/#download">Get 9\.0\.0</, 'and what to take instead');
  const first = await text('/');
  assert.match(first, /There is no beta right now: Main has the newest version\./);
  assert.match(first, /href="\/beta">Go to the beta builds</);
  for (const what of ['TWiLight Menu\\+\\+', 'DSpico', 'flashcarts']) assert.match(first, new RegExp(`>Download 9\\.0\\.0 for ${what} <span>`));
  assert.match(first, /class="button betas" href="\/beta">Beta builds </);
  assert.equal((await get('/get/beta/' + FILES[0])).where, `${DOWNLOAD}v9.0.0/${FILES[0]}`, 'so an old link still leads to a good file');

  await upload(files('9.1.1.2'));
  assert.match(await push('9.1.1.2', 'beta', { notes: 'A <new> graph' }), /^DS Medic 9\.1\.1\.2 is on Beta now, in the app and on the website\./);
  assert.deepEqual(await branches(), ['9.0.0', '9.1.1.2', '9.1.1.2'], 'testers get it too, because it is the newest');
  const beta = await offered(null, 'beta');
  assert.deepEqual([beta.branch, beta.test, beta.files], ['beta', false, FILES.map((f) => '9.1.1.2/' + f)]);
  assert.equal(sha1((await get('/update/' + beta.files[2])).data), beta.sha1[2]);
  assert.match((await b.get('/admin/updates')).text, /<h2>Main<\/h2><p class="big">9\.0\.0<[^]*<h2>Beta<\/h2><p class="big">9\.1\.1\.2<[^]*<h2>Tester<\/h2><p class="big">9\.1\.1\.2</);

  const page = await text('/beta');
  assert.deepEqual(wrongTags(page), []);
  assert.match(page, /DS Medic 9\.1\.1 beta 2 <span class="badge warn">Beta<\/span>[^]*A &lt;new&gt; graph/);
  assert.deepEqual([...new Set([...page.matchAll(/href="\/get\/beta\/([^"]+)"/g)].map((m) => m[1]))].sort(), [...FILES].sort());
  const home = await text('/');
  assert.match(home, /Version 9\.0\.0/);
  assert.match(home, /href="\/beta">Get the beta <span>DS Medic 9\.1\.1 beta 2</);
  assert.match(home, /href="\/beta">Beta builds <span>DS Medic 9\.1\.1 beta 2</);
  assert.match(home, />Download 9\.0\.0 <span>DSMedic_TWL\.nds/);
  assert.match(page, />Download 9\.1\.1 beta 2 <span>DSMedic_TWL\.nds/);
  const website = async () => (await (await s.store()).downloads()).website;
  const was = await website();
  assert.equal((await get('/get/beta/' + FILES[1])).where, '/update/9.1.1.2/' + FILES[1]);
  assert.equal(await website(), was + 1, 'it counts like the other buttons');
  assert.equal((await get('/get/' + FILES[1])).where, `${DOWNLOAD}v9.0.0/${FILES[1]}`);
  assert.equal((await get('/get/beta/nothing.nds')).status, 404);

  // the finished version is newer than its betas, so Beta gets it as well
  await upload(files('9.1.1.3'));
  await push('9.1.1.3', 'everyone');
  assert.deepEqual(await branches(), ['9.1.1.3', '9.1.1.3', '9.1.1.3']);
  assert.match(await text('/beta'), /There is no beta right now/);
  assert.match(await text('/'), /Version 9\.1\.1,/, 'the build is for consoles');
  for (const v of ['9.1.1.3', '9.1.1.2']) for (const act of ['version-back', 'version-delete']) await b.act({ act, version: v });
  assert.deepEqual(await branches(), ['9.0.0', '9.0.0', '9.1.0.1']);
});

test('a version of the project itself can be taken back and given out again', async () => {
  const click = async (act) => b.done(b.act({ act, version: '9.0.0', password: PASSWORD }));
  assert.match((await b.get('/admin/updates/9.0.0')).text, /<span class="badge pass">Main<\/span>/);
  assert.match(await click('version-back'), /There is no version on Main now/);
  assert.equal((await offered()).status, 404);
  assert.match((await b.get('/admin/updates/9.0.0')).text, /Taken back[^]*name="password"[^]*Push to Main/);
  assert.match(await b.done(b.act({ act: 'version-again', version: '9.0.0', password: 'x' })), /not the password/);
  assert.match(await click('version-again'), /9\.0\.0 is out again/);
  assert.equal((await offered()).version, '9.0.0');
  assert.match(await b.done(b.act({ act: 'version-again', version: '7.7.7', password: PASSWORD })), /no version 7\.7\.7 here/);
});

test('a new release on GitHub can be pushed with one click', async () => {
  const store = await s.store();
  const f = files('9.2.0');
  for (const name of FILES) onGitHub.set('v9.2.0/' + name, f[name]);
  extra['v9.2.0'] = { body: '# DS Medic 9.2.0\r\n\r\nHello!\r\n\r\n- **Repair Mode** knows [more cards](https://example.org)\r\n- A line that goes on and on, ' + 'and on '.repeat(20) + '\r\n\r\n```\r\ncode\r\n```\r\n' };
  assert.ok(!(await b.get('/admin/updates')).text.includes('9.2.0'), 'GitHub is asked every 10 minutes');
  const take = (tag) => b.done(b.act({ act: 'version-github', tag }));
  assert.match(await b.done(b.act({ act: 'look' })), /^New on GitHub: v9\.2\.0\.$/);
  assert.match((await b.get('/admin')).text, /v9\.2\.0 is on GitHub, but no console gets it yet/);
  assert.match(await take('v9.2.0'), /9\.2\.0 is here/);
  const page = (await b.get('/admin/updates/9.2.0')).text;
  const notes = /<textarea [^>]*>([^<]*)<\/textarea>/.exec(page)[1].split('\n');
  assert.equal(notes[0], 'Repair Mode knows more cards');
  assert.ok(notes[1].startsWith('A line that goes on') && notes[1].endsWith('...') && notes[1].length <= 99, notes[1]);
  assert.equal(notes.length, 2);
  assert.match(await push('9.2.0', 'everyone', { notes: notes.join('\n') }), /is on Main now/);
  const now = await offered();
  assert.deepEqual([now.version, now.sha1], ['9.2.0', FILES.map((n) => sha1(f[n]))]);
  // the website leads to GitHub for it, as for the project's own versions
  assert.equal((await get('/get/' + FILES[1])).where, `${DOWNLOAD}v9.2.0/${FILES[1]}`);
  assert.match(await (await s.get('/')).text(), /href="https:\/\/github\.com\/snakeyfr\/DSMedic\/releases\/tag\/v9\.2\.0">Version 9\.2\.0</);
  assert.match(await take('v9.2.0'), /no new version on GitHub/);
  // what the server fetched there is not on the counter
  assert.deepEqual(await store.all("SELECT n FROM downloads WHERE place = 'server' AND file LIKE '9.2.0/%'"), FILES.map(() => ({ n: 1 })));

  // and without GitHub's list, by its pages
  api = false;
  for (const name of FILES) onGitHub.set('v9.3.0/' + name, files('9.3.0')[name]);
  assert.match(await b.done(b.act({ act: 'look' })), /^New on GitHub: v9\.3\.0\.$/);
  asked = [];
  assert.match(await take('v9.3.0'), /9\.3\.0 is here/);
  assert.match(await push('9.3.0', 'testers', { notes: 'x' }), /9\.3\.0 is on Tester now/);
  assert.deepEqual([(await offered(TESTER)).version, (await offered()).version], ['9.3.0', '9.2.0']);
  api = true;
  // files that are not the version they say
  for (const name of FILES) onGitHub.set('v9.4.0/' + name, files('9.4.1')[name]);
  await b.act({ act: 'look' });
  assert.match(await take('v9.4.0'), /The files of the release v9\.4\.0 are DS Medic 9\.4\.1/);
});

test('a pre-release on GitHub is for Beta, and its version comes after it', async () => {
  const take = (tag) => b.done(b.act({ act: 'version-github', tag }));
  const put = (tag, version) => {
    for (const name of FILES) onGitHub.set(`${tag}/${name}`, files(version)[name]);
  };
  put('v9.5.0-beta.9', '9.5.0.9');
  put('v9.5.0-beta.10', '9.5.0.10');
  for (const way of [true, false]) { // GitHub's list, and its pages
    api = way;
    const said = await b.done(b.act({ act: 'look' }));
    assert.match(said, /v9\.5\.0-beta\.10/, said);
    assert.ok(!said.includes('beta.9'), said);
  }
  api = true;
  assert.match((await b.get('/admin/updates')).text, /<b>v9\.5\.0-beta\.10 is on GitHub<\/b>, as a beta/);
  assert.match(await take('v9.5.0-beta.10'), /9\.5\.0\.10 is here/);
  await push('9.5.0.10', 'beta');
  assert.equal((await offered(null, 'beta')).version, '9.5.0.10');
  assert.equal((await get('/get/beta/' + FILES[0])).where, `${DOWNLOAD}v9.5.0-beta.10/${FILES[0]}`);
  // then the finished version: a build of its own, under the version's own tag
  put('v9.5.0', '9.5.0.11');
  assert.match(await b.done(b.act({ act: 'look' })), /^New on GitHub: v9\.5\.0\.$/);
  assert.match(await take('v9.5.0'), /9\.5\.0\.11 is here/);
  await push('9.5.0.11', 'everyone');
  assert.deepEqual(await branches(), ['9.5.0.11', '9.5.0.11', '9.5.0.11']);
  assert.match(await (await s.get('/')).text(), /releases\/tag\/v9\.5\.0">Version 9\.5\.0</);
  for (const v of ['9.5.0.11', '9.5.0.10']) for (const act of ['version-back', 'version-delete']) await b.act({ act, version: v });
});

test('every page is put together right, in every state', async () => {
  // a version in every state, a tester, news, files, tips, reports and feedback
  await upload(files('9.5.0'));
  await upload({ one: files('9.6.0')[FILES[0]] });
  await upload(files('9.7.0'));
  await push('9.7.0', 'beta');
  const id = await deviceId(TESTER);
  const { id: sent } = (await s.ask('upload', report(id, { errors: ['Something'], repairs: [['PASS', 'Clock set']], lines: [['FAIL', 'Card has 12 bad sectors']] }), { ip: '198.51.100.97' })).json;
  await s.ask('upload', report(await deviceId(token()), { serial: null }), { ip: '198.51.100.97' });
  await s.ask('feedback', feedback('Hello'), { ip: '198.51.100.97' });
  await b.act({ act: 'news-save', title: 'News', text: 'See https://example.org/x.', app: 'everyone', site: '1' });
  await b.upload('file', { 'a.zip': Buffer.alloc(5000, 1) }, { about: 'A file', site: '1' });
  await b.act({ act: 'tip-save', section: 'storage', words: 'bad', title: 'Tip', text: 'Text' });
  const seen = new Set();
  const look = async (path) => {
    if (seen.has(path)) return;
    seen.add(path);
    const r = await b.get(path);
    assert.ok(r.status === 200 || r.where, path);
    if (r.status !== 200) return;
    assert.deepEqual(wrongTags(r.text), [], path);
    assert.ok(!/undefined|\[object|NaN|null</.test(r.text), path);
    for (const [, to] of r.text.matchAll(/href="(\/[^"#]*)"/g)) if (!/^\/(get|update|files|fonts|style|look|icon)/.test(to)) await look(to.replaceAll('&amp;', '&'));
  };
  for (const path of ['/', '/admin', '/admin/nothing', `/admin/reports/${sent}`, ...['9.0.0', '9.5.0', '9.6.0', '9.7.0'].map((v) => '/admin/updates/' + v), `/admin/testers/${id}`]) {
    if (path === '/admin/nothing') assert.deepEqual(wrongTags((await b.get(path)).text), []);
    else await look(path);
  }
  assert.ok(seen.size > 25, `${seen.size} pages: ${[...seen].join(' ')}`);
  const out = browser(s);
  for (const path of ['/admin', '/nothing', '/privacy', '/ai']) assert.deepEqual(wrongTags((await out.get(path)).text), [], path);
});

test('wrong tags are found', () => {
  assert.deepEqual(wrongTags('<div><p>a <b>b</b></p><br><label for="x">c</label><input id="x"></div>'), []);
  assert.equal(wrongTags('<p>a <form></form></p>').length, 1);
  assert.equal(wrongTags('<div><b></div></b>').length, 2);
  assert.equal(wrongTags('<div>').length, 1);
  assert.equal(wrongTags('<i id="a"></i><i id="a"></i><label for="b"></label>').length, 2);
});
