// Runs the real server on this PC for tests/sim/run_server.py, which connects
// DS Medic's own code to it.
//
//   node server/test/serve.mjs setup.json
//
// setup.json can hold
//   files    { "<address on github.com>": "<path>" }: what the internet has
//   tools    a tools list to use in place of server/content/tools.json
//   updates  the same for server/content/update.txt
// Prints { base, key } when the server runs. Then each line it reads, a query
// { sql, args }, is answered with one line, the rows or { error }. Ends with
// its input.
// SPDX-License-Identifier: MIT
import { readFileSync } from 'node:fs';
import { createInterface } from 'node:readline';
import { DOWNLOAD, RELEASES, releases, start } from './harness.mjs';

const setup = JSON.parse(readFileSync(process.argv[2], 'utf8'));
const files = new Map(Object.entries(setup.files || {}).map(([url, path]) => [url, readFileSync(path)]));

function github(url, request) {
  if (url === RELEASES)
    return releases([...files].filter(([at]) => at.startsWith(DOWNLOAD)).map(([at, all]) => [...at.slice(DOWNLOAD.length).split('/'), all.length]));
  const all = files.get(url);
  if (!all) return new Response('not there', { status: 404 });
  const range = /^bytes=(\d+)-(\d+)$/.exec(request.headers.get('Range') || '');
  if (!range) return new Response(all, { headers: { 'Content-Length': String(all.length) } });
  const [from, to] = [Number(range[1]), Number(range[2])];
  return new Response(all.subarray(from, to + 1), {
    status: 206,
    headers: { 'Content-Range': `bytes ${from}-${to}/${all.length}` },
  });
}

const server = await start({
  github,
  changeTools: setup.tools ? () => setup.tools : undefined,
  updates: setup.updates,
});
const store = await server.store();
console.log(JSON.stringify({ base: String(server.base), key: server.key.toString('hex') }));
for await (const line of createInterface({ input: process.stdin })) {
  const { sql, args = [] } = JSON.parse(line);
  const rows = await store.all(sql, ...args).catch((e) => ({ error: String(e) }));
  console.log(JSON.stringify(rows));
}
await server.stop();
