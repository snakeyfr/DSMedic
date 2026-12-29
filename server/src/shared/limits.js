// DS Medic server - the limits that keep it free to run and hard to abuse.
//
// Limits per address live in memory only: DS Medic promises that addresses
// are never stored. They start afresh when the server has been idle, so the
// limits per console and per day (counted from what is stored) back them up.
// SPDX-License-Identifier: MIT

export const MINUTE = 60_000;
export const HOUR = 60 * MINUTE;
export const DAY = 24 * HOUR;

export const LIMITS = {
  box: 72 * 1024, // bytes of a sealed request (the app's reports end at 44 KB)
  report: 48 * 1024, // characters of a report as it is stored
  keepDays: 180, // reports and feedback are deleted after this
  perConsoleDay: 20, // reports from one console in 24 hours
  reportsDay: 3000, // reports from everyone in a day
  bytesDay: 60 * 1024 * 1024, // and their size
  feedbackDay: 500, // feedback from all consoles in a day
  siteFeedbackDay: 200, // and from the website
  applicants: 300, // people who wait for an answer whether they can be testers
  applicantsDay: 60, // and how many can ask in a day
  downloadsDay: 10_000, // for the download counter. Files are handed out all the same
  storage: 800 * 1024 * 1024, // above this new reports are refused, old ones stay
  usedForgets: 100_000, // delete requests remembered, so that none works twice
  rom: 8 * 1024 * 1024, // bytes of a DS Medic file that is pushed on the admin page
  ownFile: 24 * 1024 * 1024, // and of a file for the website
  ownFiles: 40, // files for the website
  ownTools: 12, // of them in Install Tools: DS Medic takes 24 with the ones in content/tools.json
  ownTips: 40, // tips for Repair Mode: DS Medic takes 128 with the ones in tools/fixes.txt
  acts: 400, // lines in the list of what was done on the admin page
  // per address: how many, in how long
  address: {
    box: [60, 10 * MINUTE], // everything sealed
    upload: [20, HOUR],
    feedback: [6, HOUR], // also from the website
    apply: [4, HOUR], // to be a tester
    forget: [6, HOUR],
    hello: [40, HOUR], // what is unlocked for a console
    file: [20, 10 * MINUTE], // tools and updates
    count: [10, HOUR], // downloads counted
    login: [8, 15 * MINUTE], // the admin page's password
  },
};

// The switches on the admin page, all on until turned off.
export const SWITCHES = {
  reports: 'Take diagnostics reports',
  feedback: 'Take feedback from consoles',
  site_feedback: 'Take feedback from the website',
  applicants: 'Take requests to be a tester',
  updates: 'Offer updates',
  tools: 'Offer tools',
  files: 'Offer the files of the website',
};

export const day = (ms) => new Date(ms).toISOString().slice(0, 10);

// The part of an address that stands for one connection: a whole IPv4
// address, or the first half of an IPv6 one (homes get at least that much).
export function addressKey(ip) {
  const s = String(ip || '').trim().toLowerCase();
  if (!s) return 'unknown';
  if (!s.includes(':')) return s.slice(0, 40);
  const v4 = /^::ffff:(\d+\.\d+\.\d+\.\d+)$/.exec(s);
  if (v4) return v4[1];
  const [head, tail] = s.split('%')[0].split('::');
  const left = head ? head.split(':') : [];
  const right = tail ? tail.split(':') : [];
  const gap = Math.max(0, 8 - left.length - right.length);
  const all = tail === undefined ? left : [...left, ...Array(gap).fill('0'), ...right];
  return all.slice(0, 4).map((x) => x.replace(/^0+(?=.)/, '')).join(':').slice(0, 40);
}

export class RateLimiter {
  constructor(limits = LIMITS.address, most = 20_000) {
    this.limits = limits;
    this.most = most;
    this.seen = new Map();
    this.swept = 0;
  }

  // Counts one request; false when this address has had enough for now.
  take(kind, address, now) {
    const [count, span] = this.limits[kind];
    if (now - this.swept >= MINUTE) this.trim(now);
    const key = kind + ' ' + address;
    let e = this.seen.get(key);
    if (!e || now >= e.until) {
      this.seen.delete(key); // so that the newest is last
      e = { n: 0, until: now + span };
      this.seen.set(key, e);
      if (this.seen.size > this.most) this.trim(now);
    }
    if (e.n >= count) return false;
    e.n++;
    return true;
  }

  // One that should not count after all: the right password.
  giveBack(kind, address) {
    const e = this.seen.get(kind + ' ' + address);
    if (e) e.n--;
  }

  // Forgets the addresses whose time has run out (the privacy page promises
  // it), then the oldest if there are too many.
  trim(now) {
    this.swept = now;
    for (const [k, e] of this.seen) if (now >= e.until) this.seen.delete(k);
    for (const k of this.seen.keys()) {
      if (this.seen.size <= this.most) break;
      this.seen.delete(k);
    }
  }
}
