// DS Medic server - what GitHub counted as a download and what was none: tests
// of the releases and of this server, also before it went online, and the looks
// that the server itself took at the files until 22 December 2026. The download
// counter leaves them out (store.js).
//
// GitHub counts every request to a release's file, also one that only asks how
// big it is. If a test had to do that, add it here.
// SPDX-License-Identifier: MIT

export const TESTS = {
  '1.3.0/DSMedic_TWL.nds': 11,
  '1.3.0/DSMedic_Flashcart.nds': 13,
  '1.2.0/DSMedic_TWL.nds': 20,
  '1.2.0/DSMedic_Flashcart.nds': 17,
  '1.1.0/DSMedic_Pico.nds': 1,
  '1.1.0/DSMedic_v1.1.0.zip': 3,
  '1.0.0/DSMedic_Pico.nds': 1,
  '1.0.0/DSMedic_v1.0.0.zip': 2,
};

export const TESTED = Object.values(TESTS).reduce((sum, n) => sum + n, 0);
