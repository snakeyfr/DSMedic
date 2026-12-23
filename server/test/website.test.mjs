// What the admin page adds to the website and the app: news, files and tips.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { after, before, test } from 'node:test';
import { PASSWORD, browser, deviceId, report, sha1, start, token } from './harness.mjs';

let s;
let b;
let ips = 0;
before(async () => {
  s = await start();
  b = browser(s);
  await b.login();
});
after(() => s?.stop());

const home = async () => (await s.get('/')).text();
const list = async (what) => (await s.ask(`get ${what}.txt`, '', { ip: `198.51.104.${++ips}` })).text;
const get = async (path, init) => {
  const r = await s.get(path, { headers: { 'CF-Connecting-IP': `198.51.105.${++ips}` }, ...init });
  return { status: r.status, headers: r.headers, data: Buffer.from(await r.arrayBuffer()) };
};

test('news are on the home page, as text with links that work', async () => {
  assert.ok(!(await home()).includes('id="news"'));
  const write = (fields) => b.done(b.act({ act: 'news-save', app: 'nobody', site: '1', ...fields }));
  assert.equal(await write({ title: 'Hello <b>', text: 'See https://example.org/a?b=1&c=2.\r\nhttp://plain.example <script>x</script>\njavascript:alert(1)' }), 'Published.');
  let page = await home();
  assert.ok(page.includes('Hello &lt;b&gt;') && page.includes('&lt;script&gt;x'));
  assert.ok(page.includes('<a href="https://example.org/a?b=1&amp;c=2" rel="nofollow noopener">https://example.org/a?b=1&amp;c=2</a>.'), page.slice(page.indexOf('id="news"'), page.indexOf('id="news"') + 900));
  assert.ok(!/href="(http:|javascript:)/.test(page));
  // it can be changed, and deleted
  const edit = /href="(\/admin\/website\?edit=\d+)"/.exec((await b.get('/admin/website')).text)[1];
  assert.match((await b.get(edit)).text, /<h2>Change news<\/h2>[^]*value="Hello &lt;b&gt;"/);
  const id = edit.split('=')[1];
  assert.equal(await write({ id, title: 'Better title', text: 'New text' }), 'Saved.');
  page = await home();
  assert.ok(page.includes('Better title') && !page.includes('Hello'));
  await b.act({ act: 'news-delete', id });
  assert.ok(!(await home()).includes('Better title'));
  // the newest ones only
  for (let i = 1; i <= 8; i++) await write({ title: `News ${i}.`, text: 'x' });
  page = await home();
  assert.deepEqual([...page.matchAll(/News (\d)\./g)].map((m) => m[1]), ['8', '7', '6']);
  await b.act({ act: 'news-save', title: 'For the app', text: 'x', app: 'everyone' });
  assert.ok(!(await home()).includes('For the app'));
});

test('a file on the website is only ever saved, never opened', async () => {
  const data = Buffer.from('<script>alert(document.cookie)</script>');
  const add = (files, fields) => b.done(b.upload('file', files, { about: 'A file', site: '1', ...fields }));
  assert.equal(await add({ '../..\\My page (1).html': data }), 'My_page_1_.html is online.');
  const r = await get('/files/My_page_1_.html');
  assert.deepEqual([r.status, r.data.toString()], [200, data.toString()]);
  assert.equal(r.headers.get('Content-Type'), 'application/octet-stream');
  assert.equal(r.headers.get('Content-Disposition'), 'attachment');
  assert.equal(r.headers.get('X-Content-Type-Options'), 'nosniff');
  assert.match(r.headers.get('Content-Security-Policy'), /sandbox/);
  const head = await get('/files/My_page_1_.html', { method: 'HEAD' });
  assert.deepEqual([head.status, head.headers.get('Content-Length'), head.data.length], [200, String(data.length), 0]);
  let page = await home();
  assert.match(page, /<a href="\/files\/My_page_1_\.html"[^>]*>My_page_1_\.html<\/a>/);
  assert.match((await b.get('/admin/website/files')).text, /<td data-th="Downloads"><div>1<\/div>/);
  for (const [files, fields, why] of [[{}, {}, /Choose a file first/], [{ 'x.zip': data }, { about: '' }, /Say in a few words/],
    [{ 'x.zip': data }, { site: '' }, /Choose where it is offered/], [{ '...': data }, {}, /Choose a file first/]])
    assert.match(await add(files, fields), why);
  // changed without a new file, then with one
  assert.equal(await add({}, { old: 'My_page_1_.html', about: 'Something else' }), 'My_page_1_.html is online.');
  assert.ok((await home()).includes('Something else'));
  assert.equal(await add({ 'other.zip': Buffer.alloc(2_500_000, 5) }, { old: 'My_page_1_.html' }), 'other.zip is online.');
  assert.equal((await get('/files/My_page_1_.html')).status, 404);
  assert.equal(sha1((await get('/files/other.zip')).data), sha1(Buffer.alloc(2_500_000, 5)));
  await b.act({ act: 'switch', name: 'files', to: '0' });
  assert.equal((await get('/files/other.zip')).status, 503);
  assert.ok(!(await home()).includes('other.zip'));
  await b.act({ act: 'switch', name: 'files', to: '1' });
  const store = await s.store();
  assert.equal((await store.all('SELECT count(*) AS n FROM kept'))[0].n, 3, 'in parts');
  await b.act({ act: 'file-delete', name: 'other.zip' });
  assert.deepEqual([(await get('/files/other.zip')).status, (await store.all('SELECT count(*) AS n FROM kept'))[0].n], [404, 0]);
  const counted = await store.downloads();
  assert.deepEqual([counted.website, counted.console], [0, 0], 'the counter is for DS Medic only');
});

test('a file can be offered in Install Tools, with the password', async () => {
  const data = Buffer.alloc(300_000, 9);
  const tool = { tool: '1', title: 'My game', install: '/roms/nds/MyGame.nds', console: 'ds', password: PASSWORD };
  const add = (fields, name = 'MyGame.nds') => b.done(b.upload('file', { [name]: data }, { about: 'A small game', ...tool, ...fields }));
  assert.match(await add({ password: 'guess' }), /not the password/);
  for (const install of ['', 'roms/x.nds', '/DSMedic/x.nds', '/sys/x', '/title/a', '/../x', '/a//b', '/a b.nds', '/' + 'x'.repeat(99)]) assert.match(await add({ install }), /where on the card/, install);
  assert.match(await add({ title: '' }), /name for the app/);
  assert.match(await add({ title: 'x'.repeat(39) }), /38 characters. This one has 39/);
  assert.match(await add({ title: 'ゲーム' }), /plain letters/);
  assert.match(await add({ about: 'ゲーム' }), /plain letters/);
  assert.match(await add({ console: 'wii' }), /which consoles/);
  assert.match(await add({ about: 'word '.repeat(38) }), /4 lines of 39/);
  assert.match(await add({}, 'SafeNANDManager-1.1.1.nds'), /already offers/);
  assert.ok(!(await list('tools')).includes('MyGame'));
  assert.equal(await add({ nand: '1' }), 'MyGame.nds is online.');
  const text = await list('tools');
  assert.ok(text.endsWith(`\n[tool]\nid = own-${sha1(data).slice(0, 8)}\nname = My game\nfile = MyGame.nds\nsize = 300000\nsha1 = ${sha1(data)}\n` +
    'install = /roms/nds/MyGame.nds\nconsole = ds\nnand = yes\nabout = A small game\n'), text.slice(-400));
  assert.equal(sha1((await get('/tools/MyGame.nds')).data), sha1(data));
  assert.equal((await get('/files/MyGame.nds')).status, 404, 'not on the website unless that was chosen');
  assert.ok(!(await home()).includes('MyGame'));
  // a DS has no letters with accents, and a line break would start another line of the list
  assert.equal(await add({ title: 'Pokémon’s “Cœur”', about: 'Läuft auf jedem DS…\r\nnand = no', site: '1' }), 'MyGame.nds is online.');
  assert.match(await list('tools'), /\nname = Pokemon's "Coeur"\n[^]*\nabout = Lauft auf jedem DS\.\.\. nand = no\n$/);
  assert.ok((await home()).includes('Läuft auf jedem DS…'), 'the website shows it as it was written');
  await b.act({ act: 'file-delete', name: 'MyGame.nds' });
  assert.ok(!(await list('tools')).includes('MyGame'));
});

test('own tips come first in the list for Repair Mode', async () => {
  const before = await list('fixes');
  const add = (fields) => b.done(b.act({ act: 'tip-save', section: 'storage', words: 'bad sectors', title: 'Replace this card', text: 'Copy your files.\nThen buy a new card.', ...fields }));
  for (const [fields, why] of [[{ title: '' }, /needs a title/], [{ title: 'x'.repeat(37) }, /36 characters/], [{ text: 'word '.repeat(70) }, /9 lines of 40/],
    [{ section: 'nothing' }, /Choose the check/], [{ section: '*', words: '' }, /any check needs words/]]) assert.match(await add(fields), why);
  assert.equal(await list('fixes'), before);
  assert.match(await add({}), /^Saved\./);
  const after = await list('fixes');
  const at = before.indexOf('\n[fix]\n') + 1;
  assert.equal(after.slice(at, at + 130), '[fix]\nsection = storage\ncontains = bad sectors\ntitle = Replace this card\ntext = Copy your files.\\n\ntext = Then buy a new card.\n\n[fix]\n'.slice(0, 130));
  assert.equal(after.length - before.length, 128);
  // the overview says which common problems have a tip
  const lines = [['FAIL', 'Card has 12 bad sectors'], ['WARN', 'Something nobody has seen before 7'], ['WARN', 'File system is FAT12']];
  await s.ask('upload', report(await deviceId(token()), { lines, results: [{ id: 'nonsense', title: 'x', status: 'WARN', score: 50, warn: 1, fail: 0, summary: 'x', lines: [['WARN', 'Odd: 5 things of 9']] },
    { id: 'storage', title: 'x', status: 'FAIL', score: 50, warn: 1, fail: 1, summary: 'x', lines }] }), { ip: '198.51.100.94' });
  const page = (await b.get('/admin')).text;
  assert.match(page, /Card has # bad sectors<\/a><\/div><\/td><td data-th="Tip"><div><span class="quiet">Replace this card</);
  const link = /Odd: # things of #<\/a><\/div><\/td><td data-th="Tip"><div><a href="([^"]+)">Write one/.exec(page)[1].replaceAll('&amp;', '&');
  assert.match((await b.get(link)).text, /<option value="\*" selected>[^]*name="words" value="things of"/);
  const id = /tips\?edit=(\d+)/.exec((await b.get('/admin/website/tips')).text)[1];
  await add({ id, title: 'Another title' });
  assert.ok((await list('fixes')).includes('Another title') && !(await list('fixes')).includes('Replace this card'));
  await b.act({ act: 'tip-delete', id });
  assert.equal(await list('fixes'), before);
});
