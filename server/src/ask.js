// DS Medic server - asking the store.
//
// The store starts anew with each new version of this server, and now and then
// when Cloudflare moves it to another computer. What it was asked at that
// moment fails: then this asks once more. Nothing is stored twice by that,
// because the store knows a message again.
//
//   connect()     a new connection to the store: one that failed stays broken
//   what(store)   the question
// SPDX-License-Identifier: MIT

export async function ask(connect, what) {
  try {
    return await what(connect());
  } catch (e) {
    if (!e.retryable || e.overloaded) throw e;
    return await what(connect());
  }
}
