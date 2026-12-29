# The DS Medic server

DS Medic talks to this server. It takes the diagnostics and feedback that people choose to send,
gives consoles the fixes list, the tools and the updates, and unlocks new features for testers. The address and the public key of the
public server are built into DS Medic, so nobody has to run one. In a browser, the same address is DS
Medic's [home page](https://dsmedic.excellent-lavender.workers.dev).

It is a [Cloudflare Worker](https://developers.cloudflare.com/workers/) with one small database (a
Durable Object). The free plan is enough for it. This page is for whoever runs the public server, or
wants to run a copy.

* [What keeps it safe](#what-keeps-it-safe)
* [Put it online](#put-it-online)
* [The admin page](#the-admin-page)
* [Keep it up to date](#keep-it-up-to-date)
* [Limits](#limits)
* [Move it or bring it back](#move-it-or-bring-it-back)
* [Tests](#tests)

## What keeps it safe

* **Encrypted.** A DS cannot open `https://` pages. DS Medic encrypts every message itself, for this
  server's public key, and sends it inside a plain `http://` request. Nobody in between can read it,
  change it or answer in the server's place. [PROTOCOL.md](PROTOCOL.md) describes how.
* **Only known fields.** The server builds each report anew from the fields it knows. Anything else
  is left out, and whatever looks like an IP address, a MAC address or an e-mail address is removed.
* **No addresses kept.** IP addresses are never stored. To stop abuse, the server counts the requests
  of each address in its memory only, and forgets them after about an hour.
* **Deleted in time.** Reports and feedback are deleted after 180 days. **Delete my data** on a
  console deletes that console's reports at once.
* **Private.** Reports can only be read on the admin page. It needs a password, works only over
  `https://`, and is off until you set the password.
* **Exact files.** The server only hands out the tools and updates listed in this repository, and what
  you add on the admin page. It gets each listed one from its official GitHub release once, checks its
  size and SHA-1, and keeps it. DS Medic checks both again.
* **Only DS Medic as an update.** A version that you push has to be DS Medic, complete, and built for
  this server. Pushing it needs your password again.
* **No secrets in this repository.** The server makes its own key when it first starts, and the
  password is a secret in the Cloudflare dashboard.

## Put it online

You need a GitHub account and a [Cloudflare account](https://dash.cloudflare.com/sign-up).

1. If this repository is not yours, fork it on GitHub.
2. In the [Cloudflare dashboard](https://dash.cloudflare.com), open **Workers & Pages** and choose
   **Create application**, then **GitHub**. Sign in, select the repository, and choose
   **Save and Deploy**. Keep the name `dsmedic`.
3. The server now runs at `https://dsmedic.<name>.workers.dev`. This address will be public inside
   the app, so `<name>` should not be your real name. To change it, open **Workers & Pages** and
   choose **Change** next to **Your subdomain**. Do that before the next steps, and never after you
   have published DS Medic with the address: its copies could not reach the server any more.
4. Turn on the admin page. Open the Worker, then **Settings** > **Variables and Secrets** > **Add**.
   Choose the type **Secret**, the name `ADMIN_PASSWORD`, and a password of at least 12 characters
   that you use nowhere else. Then deploy.
5. Save the server's key. Open `https://dsmedic.<name>.workers.dev/admin`, sign in, open
   **Settings**, and choose **Download the key**. Keep the file private and safe. If the server is
   ever deleted, DS Medic can only use a new one that has this key.
6. Check that a console can reach the server. This must print 64 letters and digits, the public key:

   ```bash
   curl http://dsmedic.<name>.workers.dev/key
   ```

   This checks all the rest the way a console uses it. The reports that it sends are made up, and it
   deletes them again:

   ```bash
   node server/test/live.mjs http://dsmedic.<name>.workers.dev/
   ```

7. Build DS Medic with the address and that public key. `SERVER_SIGN_KEY` is a second public key, which you
   get from `/sign-key` in the same way: with it, DS Medic checks what the server unlocks for testers. For
   your own copy of DS Medic you can also put all three into the `Makefile`. None of them is a secret.

   ```bash
   make SERVER=http://dsmedic.<name>.workers.dev/ SERVER_KEY=<the public key> SERVER_SIGN_KEY=<the other one>
   ```

If step 6 shows an error or a redirect to `https://`, give the Worker a domain of your own: open its
**Settings** > **Domains & Routes** > **Add** > **Custom Domain**. Then turn off **Always Use HTTPS**
for that domain, because a DS cannot follow to `https://`, and use the domain as the address.

## The admin page

Open `https://<the server>/admin` in a browser.

| Page | What it is for |
|---|---|
| **Overview** | What is new, what needs a look, and what went wrong on the server |
| **Reports** | One line for each console, with its serial number or DS Medic ID and how many reports it sent. A click on the number opens the page of that console, with all its reports, what changed between them, and a form to send it a message. One click makes a console a tester |
| **Feedback** | What people wrote, in the app and with the form on the website. Mark what is dealt with as done, and add a note for yourself |
| **Testers** | People who ask to be testers, the consoles that get features before everybody else, and who gets which feature |
| **Blocked** | The consoles that you have shut out of the server |
| **Updates** | Push a new version to Tester, Beta or Main, and take it back |
| **Website** | News for the home page and the app, files to download, and tips for Repair Mode |
| **Insights** | Reports, downloads and updates over time, the most common problems and whether Repair Mode has a tip for each, how often each check finds something in each version, and which consoles people have |
| **Data** | A backup of the server, copies of the reports and feedback, deleting old data, and what was done on the admin page |
| **Settings** | Turn parts of the server off for a while, download the key, sign out everywhere, and let the server check itself |

The search at the top takes an ID (`DM-7K3F-9QXC`), a serial number, a DS Medic ID or a word, and looks in the reports, the
feedback and the testers.

Visitors have a page as well that says whether the server works: `/status`. It is for people whose console could not reach it.

### Let a console try new features

1. Open **Testers**. People who would like to help ask in the app, under **Settings > Ask to be a tester**
   (from 2.0 on), or on the website under `/tester`, and stand on top of the page: choose **Accept** or
   **Decline**, and the console gets a message about it, in your own words if you type some. **Only write
   back** sends your message and keeps the request, for example to ask which flashcart they have. Their answer
   takes the place of the request. You can also choose **Make tester** in **Reports**,
   or type a serial number under **Testers**. A DS or DS Lite cannot tell its serial number to software, so it goes by its **DS
   Medic ID**. The console shows both under **Settings > Unlocked features**.
2. The next time the console goes online, DS Medic unlocks the features. **Check now** on the same page
   of the app does it at once.
3. DS Medic 1.3.2 and older do not say which console they are, and some consoles have no Wi-Fi. For
   these, open the tester and send its owner the address of the **download page** that you find there. It
   always has the newest version for this tester. The owner copies it to the card once. From 1.4.0 on,
   the tester finds the next ones in the app, under **More > Updates** > **Tester**.
4. **Revoke** takes the console off the list. The next time it goes online, its features are gone. Its
   download page stops working at once.

Under **Testers** you also choose who gets each feature: nobody, **Tester** (the consoles on the list),
**Beta** (and everyone who chose the Beta branch in the app) or **Main** (everyone). So once a feature is
good, everyone can have it without a new version.

A DS Medic ID belongs to a console and its card. With another card, or without the `DSMedic` folder, it
is a different one, and you have to add the console again.

### Why a serial number is not enough

A serial number is on the label of the console, and in many photos. So it only works for one console, the
one with the right DS Medic ID: the console whose report you made a tester, or else the first one that goes
online with that number. Any other one gets nothing and waits. The overview tells you, and on the tester's
page you choose **Let in** or **Keep out**.

It can be the tester themselves, with another or a newly formatted memory card. Ask them which DS Medic ID
is on their screen, under **Settings > Unlocked features > Serial number and ID**.

The server signs what it unlocks, and DS Medic only accepts it on that console. So nobody becomes a tester
by writing into the files on the card. Somebody who changes DS Medic itself can still show themselves the
features in it, because they are in the source and in every `.nds` file. What nobody gets that way is what
only the server has: the list of testers, the test versions and your messages to testers. So a feature
that has to stay secret belongs in a test version.

### Block a console

1. Open one of its reports and choose **Block**. Or open **Blocked** and type its serial number or DS
   Medic ID.
2. From then on the server takes no reports from it and unlocks nothing. DS Medic 1.4.1 and newer also
   stops asking for updates, tips and tools and sends no feedback, once it knows. It asks again each time
   somebody wants to go online, so **Unblock** works at once.

DS Medic 1.4.0 and older does not say which console asks for updates, tips and tools or sends feedback,
so the server cannot refuse that. A DS or DS Lite goes by an ID that belongs to its memory card, and
gets a new one with another card. DS Medic is open source: a block keeps out people who use the released
files, not somebody who changes and builds their own.

### Push an update

Versions come out on three branches. **Main** is for everyone. **Beta** is for everyone who chooses it in
the app under **More > Updates**, or on the website. **Tester** is for the consoles on the testers' list.

1. Open **Updates** and upload `DSMedic_TWL.nds`, `DSMedic_DSpico.nds` and `DSMedic_Flashcart.nds`, or
   the release's `.zip`.
   If you published a release on GitHub, there is a button that gets it from there instead.
2. Write what is new, a line for each thing. **Push to Tester** offers it to testers only, in the app and
   on their own download pages.
3. When it works well, open it again and choose **Push to Beta**, and later **Push to Main**. The home page
   then shows it too.
4. **Take it back** stops offering it. Consoles that already have it keep it. Their owners can go back
   under **More > Updates**.

Copies that are older than the newest version are told so when they go online. 1.3.0 and 1.3.1 get no update
from the server, because updating fails in them on many networks: they say "Please get 1.3.2+ for updates to
function as intended". [PROTOCOL.md](PROTOCOL.md#old-versions) lists what each version shows. **Take it back**
and the switch for updates under **Settings** turn that off too.

You can also publish a beta on GitHub: make a release with the tag `v1.5.0-beta.1`, choose **Set as a
pre-release**, and add the three `.nds` files. Within ten minutes it shows up under **Updates**, and one
click takes it from there.

Two different files can never have the same number. So raise `DM_BUILD` in
`src/core/common/dm_common.h` for every version that you give to somebody: the third build of 1.5.0 is
1.5.0.3, and `v1.5.0-beta.3` on GitHub. A new version number starts again at build 1.

### Write to one console

You can send a message to a single console, for example to ask a tester how a new version does. Open its page under
**Reports** or **Testers**, and write a title and a short text. The console shows it once, the next time it goes online for
something else. The page says when it was sent.

A message goes by the DS Medic ID and never by a serial number that somebody only typed, so nobody else gets to read it. It is
only offered for 30 days, and only while Unlocked features is on in the console's settings. DS Medic shows it since 1.4.0. There is
no answer to it: people answer with **Send Feedback**.

### News, files and tips

* **News** appear on the home page, in the app, or in both. The app shows each one once, the next time
  it is online. A copy that is not the newest version shows it for a week, below the words that there is an
  update.
* **Files** get a place under "More downloads" on the home page, in the app's Install Tools, or in both.
  Offer only files that you made or may share.
* **Tips** tell people in Repair Mode what to do about a problem. **Insights** shows which common
  problems have no tip yet. Consoles get new tips with **Check online for fixes**.

DS Medic promises its users that their data is only used to improve the app, and is never shared or
used against them. Please keep that promise: do not post serial numbers or whole reports, and keep
downloaded copies private.

If someone asks you to delete their feedback or reports, they give you the ID that DS Medic or the website showed.
Search for it and choose **Delete**.

## Keep it up to date

When the repository is connected to Cloudflare, every push to its main branch updates the server. If
you did not create the Worker from GitHub, connect it now: open the Worker, then **Settings** >
**Builds** > **Connect**.

| To change | Do this, then push |
|---|---|
| Repair Mode's tips | Edit `tools/fixes.txt` and run `make fixes` |
| The tools | Run `python3 tools/pin_server_tools.py --latest`, which moves each tool to its newest release, and look at the changes. New tools and links go into `content/tools.json` |
| The home page | Edit `src/site/home.js`. News and files need no change here: add them on the admin page. It always offers the newest version that is out and lists what is new in it. Its pictures are the ones in `docs/`, made by `tools/make_doc_shots.py` |
| The update that consoles get | Write its notes into `content/update.txt`. DS Medic shows them before the update, and the home page as "New in" that version. `make dist` then adds the files' sizes and checksums (`make dist BRANCH=beta` for a beta). Publish the release with exactly the files from `dist/` |

The server offers a new version of DS Medic once its files are on the releases page and the server has
its own copy of them. It looks about every ten minutes, whenever somebody opens the home page or a
console asks for something. **Updates** says which version consoles are offered, and whether a newer
one is out whose files the server does not have yet. That can mean that other files than the ones from
`dist/` were published.

A version that is not in `content/update.txt` can still go out: push it on the admin page, from its files
or from GitHub.

Consoles never wait for GitHub. The server answers them from what it has, and looks for news in the
background. When GitHub is slow or down, consoles still get the lists, the tools and the newest version
that the server knows.

## The download counter

The home page shows how often DS Medic was downloaded, and `/downloads.svg` is a picture of the same
numbers for the project's page on GitHub:

* **On GitHub**: what GitHub counts for all files of all releases, without what this server sent there
  or fetched there, and without tests. The server fetches each update's file once and keeps it, so
  consoles that update never show up in GitHub's number.
* **On this website**: the download buttons. They lead to `/get/<file>`, which counts and passes the
  visitor on to the file on GitHub, or to the server's own copy of a version that is not there. Link
  previews, search engines and browsers that load ahead do not count. Neither do your own files under
  "More downloads": **Website** > **Files** has a number for each of them.
* **Updates on a DS**: updates that were installed. DS Medic says so once the new version is on the
  card and was read back. Looking for updates does not count, a download that was cancelled or failed
  does not either, and an emulator never does. Versions before 1.3.1 cannot say it. For those, the
  new version does, the first time it asks the server for something.

The server reads GitHub's public list of releases, without a key and at most every ten minutes.
GitHub often refuses that to Cloudflare, whose addresses many people share. Then the server asks
[Shields.io](https://shields.io) for the sum of all downloads, and when that fails too, the last
number stays. GitHub itself counts about ten minutes late, and keeps the picture for about five.

**Tests must not count.** GitHub counts every request to a file on the releases page as a download,
even one that only asks for its size. So do not download files from there to check something. This
shows what is up there, with the SHA-256 of each file:

```bash
gh api repos/snakeyfr/DSMedic/releases/latest --jq '.assets[] | "\(.digest)  \(.name)"'
```

`test/live.mjs` changes nothing on the counter. If a test had to download from GitHub after all, add
it to `src/store/tests.js`, and it is taken off.

## Limits

| | |
|---|---|
| Reports from one console | 20 a day |
| Reports from everyone | 3000 a day |
| Feedback from all consoles | 500 a day |
| Feedback from the website | 200 a day |
| Requests from one internet address | 60 in 10 minutes, with 20 reports, 6 feedback messages and 6 delete requests an hour |
| Checks for unlocked features from one internet address | 40 an hour |
| Tool and update files for one internet address | 20 in 10 minutes |
| Files that you add on the admin page | 40, up to 24 MB each, and 12 of them in Install Tools |
| Downloads counted for one internet address | 10 an hour. It still gets the files after that |
| Storage | 800 MB. A report takes a few KB |

They are in `src/shared/limits.js`. Cloudflare's free plan allows
[100,000 requests a day](https://developers.cloudflare.com/workers/platform/limits/) and has
[its own limits](https://developers.cloudflare.com/durable-objects/platform/pricing/) for the
database. When a day's limit is used up, the server stops answering until midnight UTC. Reports then
wait on the consoles' cards and nothing is lost.

The home page's pictures do not count towards these limits, because Cloudflare hands out the `docs/`
folder by itself. Everything in that folder is public, so it holds the pictures and the font, and nothing else.

## Move it or bring it back

DS Medic only trusts a server that has the key it was built with. To run the server in another
account, or after it was deleted:

1. Put it online there (steps 1 to 4 above).
2. Add a second **Secret** with the name `SERVER_SEED` and the 64 letters and digits from the key
   file you downloaded.
3. If the address changed, build and publish a new DS Medic with it. Copies with the old address stop
   reaching the server. Their owners get the new version from the releases page.

**Data** > **Download the backup** saves the testers, the blocked consoles, news, tips and settings as one file. **Put a backup
back** on the new server brings in what is missing there, and never deletes anything. Make a backup now and then.

It holds no reports, no files and no key. Download the reports first under **Data** if you need them, and upload your files again.

If somebody else got hold of the key file, delete the `SERVER_SEED` secret if you use one, delete the
Worker, put it online again so that it makes a new key, and publish a new DS Medic with that key.

## Tests

They run the server in Cloudflare's own runtime on your computer, with a stand-in for GitHub that can
also be slow, silent or wrong. Nothing goes online. They need Node.js 22 or later.

```bash
cd server && npm ci && npm test
```

`make server-test` runs them too, and then lets the app's real code send reports to the real server
code, with somebody in between who listens and changes things (`tests/sim/run_server.py`).

`test/live.mjs` is for a server that is already online (step 6 above). `npm test` does not run it.

## Files

| In `src/` | What it does |
|---|---|
| `index.js` | Takes every request and passes it on: to a page, to a file or to the database |
| `ask.js` | Asks the database again when it has just started anew |
| **`store/`** | **The database, and everything that is kept in it** |
| `store/store.js` | The Durable Object: opens the messages from consoles, and cleans up once a day |
| `store/database.js` | The tables, and the steps that bring an older database up to date |
| `store/messages.js` | What a console can ask for, and the answers |
| `store/inbox.js` | Keeps reports and feedback |
| `store/letters.js` | Messages in the app: news for many consoles, and letters for a single one |
| `store/consoles.js` | Which console it is: serial numbers, DS Medic IDs and what a console says about itself |
| `store/testers.js`, `store/cards.js` | Which console gets which feature, and the lock on a tester's serial number: only one console and card can use it |
| `store/applicants.js` | People who would like to be testers |
| `store/blocked.js` | The consoles that may not use the server |
| `store/lists.js`, `store/files.js`, `store/releases.js` | The lists that consoles get, the files behind them, and which version is out on GitHub |
| `store/pushed.js`, `store/rom.js` | The three branches with the versions pushed on the admin page, and the look into a file whether it is DS Medic |
| `store/outdated.js` | What copies are told that are not the newest version |
| `store/extras.js` | News, files and tips from the admin page |
| `store/counter.js`, `store/tests.js` | The numbers of the download counter, and downloads that were tests |
| `store/wait.js` | How long a console may have to wait for GitHub |
| **`site/`** | **The pages for visitors** |
| `site/home.js`, `site/pages.js`, `site/status.js` | The home page, the pages about privacy and AI, and the one that says whether the server works |
| `site/feedback.js`, `site/apply.js`, `site/testpage.js` | The feedback form, the one that asks to be a tester, and the download pages for Beta and for each tester |
| `site/counter.js` | The download counter, as a row of numbers and as a picture |
| `site/style/`, `site/look.js`, `site/icons.js` | What all pages look like, the dark colours, and the icons |
| **`admin/`** | **The private pages**, one file for each, with what its buttons do |
| `admin/admin.js`, `admin/session.js` | Finds the page or button that was asked for, and signs in |
| `admin/pieces.js`, `admin/charts.js` | What the pages are made of: the menu, tables, forms and charts |
| `admin/backup.js`, `admin/selfcheck.js` | The backup and putting it back, and the server's check of itself |
| **`shared/`** | **What the others need** |
| `shared/seal.js`, `shared/sign.js` | The encryption ([PROTOCOL.md](PROTOCOL.md)), and signing what a console keeps on its card |
| `shared/check.js` | What a report and a feedback message may hold |
| `shared/html.js`, `shared/forms.js` | How a page is put together, and reading what a form sent |
| `shared/text.js`, `shared/bytes.js`, `shared/limits.js` | Text that a DS can show and version numbers, bytes, and the limits |

| Next to it | |
|---|---|
| `content/` | The tools and updates |
| `vendor/` | One cipher that Cloudflare does not have built in (unchanged from npm) |
| `../docs/` | The pictures and the font of the website, and in `_headers` how Cloudflare hands them out |
| `../wrangler.jsonc` | The settings for Cloudflare |
