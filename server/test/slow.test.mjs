// A server that has nothing yet, and a GitHub that says nothing: a console
// gives up after 20 seconds, so it must hear something before that. In a file
// of its own, because it takes that long.
// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { FILES, RELEASES, give, madeUp, releases, sha1, start } from './harness.mjs';

const NOT_YET = 'The server is still getting its files. Try again in a few minutes.';

test('a new server answers in time, also when GitHub does not', async () => {
  const data = Buffer.alloc(5000, 1);
  let files;
  let speak;
  const silence = new Promise((done) => (speak = done));
  const h = await start({
    changeTools: (doc) => ((files = madeUp(doc)), doc),
    updates: '[update]\nversion = 9.0.0\n' + FILES.map((name, i) => `[file]\nedition = ${['twl', 'flashcart'][i]}\nfile = 9.0.0/${name}\nsize = 5000\nsha1 = ${sha1(data)}\n`).join(''),
    github: async (url, request) => {
      await silence;
      if (url === RELEASES) return releases(FILES.map((name) => ['v9.0.0', name, 5000]));
      return files.has(url) ? give(files.get(url), request) : url.includes('/v9.0.0/') ? give(data, request) : new Response('no', { status: 404 });
    },
  });
  try {
    const took = async (most, what) => {
      const from = performance.now();
      const r = await what();
      const ms = Math.round(performance.now() - from);
      assert.ok(ms < most, `${ms} ms`);
      return r;
    };
    const file = async () => {
      const r = await h.get('/tools/GodMode9i-3.10.0.nds');
      return [r.status, await r.text()];
    };
    // read at once: an answer that waits unread is thrown away when Node cleans up its memory
    const home = async () => {
      const r = await h.get('/');
      return [r.status, await r.text()];
    };
    const [update, tools, tool, page] = await Promise.all([
      took(15_000, () => h.ask('get update.txt')), took(15_000, () => h.ask('get tools.txt')), took(15_000, file), took(4000, home)]);
    assert.deepEqual([update.status, update.json?.error], [503, NOT_YET]);
    assert.deepEqual([tools.status, tools.json?.error], [503, NOT_YET]);
    assert.deepEqual(tool, [502, "The project's download page did not answer. Try again later.\n"]);
    assert.equal(page[0], 200);
    assert.match(page[1], /<h1/);
    // GitHub is back
    speak();
    await (await h.store()).forgetReleases();
    assert.match((await h.ask('get update.txt')).text, /^version = 9\.0\.0$/m);
    assert.equal((await h.ask('get tools.txt')).status, 200);
    assert.equal((await file())[0], 200);
  } finally {
    speak();
    await h.stop();
  }
});
