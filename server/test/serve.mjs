// Runs the real server on this PC for tests/sim/run_server.py, which connects
// DS Medic's own code to it.
//
//   node server/test/serve.mjs setup.json
//
// setup.json can hold
//   files    { "<address on github.com>": "<path>" }: what the internet has
//   tools    a tools list to use in place of server/content/tools.json
//   updates  the same for server/content/update.txt
//   made_up  true: every tool on the list has a file, with made-up bytes. (A
//            tool without a file is not offered)
// Prints { base, key, sign_key } when the server runs. Then each line it reads is
// answered with one line. Ends with its input.
//   { sql, args }             a query: the rows, or { error }
//   { admin: { act, ... } }   presses a button on the admin page: { said }
//   { upload: { what, files: { name: path } } }   sends files there: { said }
// SPDX-License-Identifier: MIT
import { readFileSync } from 'node:fs';
import { createInterface } from 'node:readline';
import { DOWNLOAD, PASSWORD, RELEASES, browser, give, madeUp, releases, start } from './harness.mjs';

const setup = JSON.parse(readFileSync(process.argv[2], 'utf8'));
const files = new Map(Object.entries(setup.files || {}).map(([url, path]) => [url, readFileSync(path)]));

function github(url, request) {
  if (url === RELEASES)
    return releases([...files].filter(([at]) => at.startsWith(DOWNLOAD)).map(([at, all]) => [...at.slice(DOWNLOAD.length).split('/'), all.length]));
  const all = files.get(url);
  return all ? give(all, request) : new Response('not there', { status: 404 });
}

const server = await start({
  github,
  changeTools: (doc) => {
    if (setup.tools) doc = setup.tools;
    if (setup.made_up) for (const [url, bytes] of madeUp(doc)) files.set(url, bytes);
    return doc;
  },
  updates: setup.updates,
});
const store = await server.store();
console.log(JSON.stringify({ base: String(server.base), key: server.key.toString('hex'), sign_key: server.signKey }));
const person = browser(server); // who runs the server
async function onAdminPage({ admin, upload }) {
  if (!person.cookie) await person.login();
  if (admin) return person.done(person.act({ password: PASSWORD, ...admin }));
  const { what, files: paths, ...fields } = upload;
  return person.done(person.upload(what, Object.fromEntries(Object.entries(paths).map(([name, path]) => [name, readFileSync(path)])), fields));
}
for await (const line of createInterface({ input: process.stdin })) {
  const todo = JSON.parse(line);
  const answer = todo.sql ? store.all(todo.sql, ...(todo.args || [])) : onAdminPage(todo).then((said) => ({ said }));
  console.log(JSON.stringify(await answer.catch((e) => ({ error: String(e) }))));
}
await server.stop();
