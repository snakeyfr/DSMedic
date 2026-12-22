// DS Medic server - asking the store.
//
// The store starts anew with each new version of this server, and now and then
// when Cloudflare moves it to another computer. What it was asked at that
// moment fails. And in the first minute of a new version, this part of the
// server and the store can be of different versions. So this asks again, for a
// few seconds. Nothing is stored twice by that: the store knows a message again.
//
//   connect()     a new connection to the store: one that failed stays broken
//   what(store)   the question
// SPDX-License-Identifier: MIT

const PAUSES = [0, 1000, 2000]; // ms before it asks again

export async function ask(connect, what, pauses = PAUSES) {
  const from = Date.now();
  for (const pause of pauses) {
    try {
      return await what(connect());
    } catch (e) {
      // more questions would make it worse, or the console has waited long enough
      if (e.overloaded || Date.now() - from > 5000) throw e;
    }
    await new Promise((done) => setTimeout(done, pause));
  }
  return what(connect());
}
