// DS Medic server - how long the answer to a console may wait for GitHub, in
// ms. The console gives up when it hears nothing for 20 seconds.
// SPDX-License-Identifier: MIT

export const WAIT_KNOWN = 1000; // when there is something to answer already
export const WAIT_NEW = 12_000; // when there is not

// Waits until the work is done, but not longer than ms: then it is null.
export function within(work, ms) {
  let timer;
  const late = new Promise((done) => {
    timer = setTimeout(done, ms, null);
  });
  return Promise.race([work, late]).finally(() => clearTimeout(timer));
}
