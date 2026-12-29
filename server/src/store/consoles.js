// DS Medic server - which console it is. The testers' list and the block list
// both go by this.
//
// A DSi goes by its serial number. A DS or DS Lite has its serial number on
// the label only, where no program can read it, so it goes by its DS Medic ID:
// the device ID of its reports, which DS Medic also shows in its settings.
// SPDX-License-Identifier: MIT
import { concat, digest, hex, unhex, utf8 } from '../shared/bytes.js';
import { DEVICE_ID, Refused, SERIAL, VERSION } from '../shared/check.js';
import { withoutNote } from '../shared/text.js';

// The ID in a console's reports, from the 32-byte token that only this console
// can make. Whoever has the token may delete the reports, so no report has it.
export async function deviceOf(token) {
  const h = hex((await digest('SHA-512', concat(utf8('DSMedic device v2'), token))).subarray(0, 8)).toUpperCase();
  return h.match(/.{4}/g).join('-');
}

// What a console sends in place of its serial number when it says hello. The
// server can only tell whether it belongs to a number on the list.
export const codeOf = async (serial) => hex((await digest('SHA-512', utf8('DSMedic serial v1' + serial))).subarray(0, 16));

// The number on a console's label can have one more digit at the end than the
// one that DS Medic reads, a check digit. So both forms count as the same.
export async function codesOf(serial) {
  const near = [serial.slice(0, -1), ...Array.from('0123456789', (d) => serial + d)].filter((s) => SERIAL.test(s));
  return Promise.all([serial, ...near].map(async (s, i) => [await codeOf(s), i ? 0 : 1]));
}

// What a console says about itself, as "name = value" lines.
export async function readIdentity(text) {
  const get = (k, like) => new RegExp(`^${k} = (.*)$`, 'm').exec(text)?.[1].match(like)?.[0] ?? null;
  const token = get('token', /^[0-9a-f]{64}$/);
  const version = get('version', VERSION);
  if (!token || !version) throw new Refused(400, 'The message is damaged.');
  return {
    version, edition: get('edition', /^[a-z]{1,16}$/), branch: get('branch', /^(main|beta|tester)$/) || 'main',
    code: get('serial', /^[0-9a-f]{32}$/), device: await deviceOf(unhex(token)),
  };
}

// The line about a console in a list ("testers" or "blocked"), or null: by the
// code of its serial number, or by its DS Medic ID.
export const lineByCode = (store, list, code) =>
  (code && store.db.one(`SELECT l.* FROM codes c JOIN ${list} l ON l.who = c.who WHERE c.code = ? ORDER BY c.exact DESC LIMIT 1`, code)) || null;
export const lineById = (store, list, device) => store.db.one(`SELECT * FROM ${list} WHERE who = ?`, device);

export const isSerial = (who) => !DEVICE_ID.test(who);

// ---- whose report it is ------------------------------------------------------------------------
//
// A DSi in DS mode sends no serial number, because no program can read it there. Its DS Medic ID is the
// same in both modes, so such a report belongs to the number that came with the ID another time.

// The columns of a report without the long ones.
const SHORT = ['n', 'id', 'at', 'device', 'serial', 'model', 'board', 'sysver', 'mode', 'version', 'edition', 'fails', 'warns'];

// The start of a query: "sent" has a row for each report, with its console as "who", and "consoles" one
// for each console, with the columns of its newest report, and as "reports" how many there are.
// (SQLite takes them all from the row that has the max(): sqlite.org/lang_select.html#bareagg)
export const BY_CONSOLE = `WITH numbers AS (SELECT device, max(serial) AS number FROM reports WHERE serial IS NOT NULL GROUP BY device),
  sent AS (SELECT ${SHORT.map((x) => 'r.' + x).join(', ')}, coalesce(r.serial, numbers.number, r.device) AS who
    FROM reports r LEFT JOIN numbers ON numbers.device = r.device),
  consoles AS (SELECT max(n) AS n, count(*) AS reports, who, ${SHORT.slice(1).join(', ')} FROM sent GROUP BY who)`;

// The console with this serial number or DS Medic ID, as "who" has it.
export const ownerOf = (store, given) =>
  (isSerial(given) ? given : store.db.one('SELECT max(serial) AS number FROM reports WHERE device = ?', given).number || given);

// The console that sent the report with this ID: { serial, device }, or null.
export function senderOf(store, id) {
  const r = store.db.one('SELECT device FROM reports WHERE id = ?', id);
  const who = r && ownerOf(store, r.device);
  return r && { serial: isSerial(who) ? who : null, device: r.device };
}

// Who is meant: by serial number, by DS Medic ID, or by the ID of a report
// that the console sent. Null when it is none of them.
export function whoIs(store, given) {
  const s = withoutNote(given).toUpperCase().replace(/[^0-9A-Z-]+/g, ''); // some labels have the last digit in brackets
  if (s.startsWith('DM-')) {
    const r = senderOf(store, s);
    return r && (r.serial || r.device);
  }
  const id = s.replaceAll('-', '');
  if (/^[0-9A-F]{16}$/.test(id)) return id.match(/.{4}/g).join('-');
  return SERIAL.test(id) ? id : null;
}

// So that lineByCode() finds a serial number.
export async function putCodes(store, who) {
  const codes = isSerial(who) ? await codesOf(who) : [];
  for (const [code, exact] of codes) store.db.run('INSERT OR REPLACE INTO codes VALUES (?, ?, ?)', code, who, exact);
}
