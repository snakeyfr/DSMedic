# The DS Medic server

DS Medic talks to this server. It takes the diagnostics and feedback that people choose to send,
and gives consoles the fixes list, the tools and the updates. The address and the public key of the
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
* **Exact files.** The server only hands out the tools and updates listed in this repository. It gets
  each one from its official GitHub release once, checks its size and SHA-1, and keeps it. DS Medic
  checks both again.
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

7. Build DS Medic with the address and that public key. For your own copy of DS Medic you can also
   put both into the `Makefile` (`SERVER` and `SERVER_KEY`). Neither of them is a secret.

   ```bash
   make SERVER=http://dsmedic.<name>.workers.dev/ SERVER_KEY=<the public key>
   ```

If step 6 shows an error or a redirect to `https://`, give the Worker a domain of your own: open its
**Settings** > **Domains & Routes** > **Add** > **Custom Domain**. Then turn off **Always Use HTTPS**
for that domain, because a DS cannot follow to `https://`, and use the domain as the address.

## The admin page

Open `https://<the server>/admin` in a browser.

* **Overview**: how many reports came in, the most common problems, and which models, motherboards,
  system versions, flashcarts and DS Medic versions people have. Under **The server itself** it says
  what went wrong on the server and how often, for example a file that it could not get.
* **Reports**: every report. Search for an ID (`DM-7K3F-9QXC`), a device ID, a serial number or a
  word such as a model.
* **Feedback**: what people wrote. You can search here too, for an ID or a word.
* **Settings**: turn reports, feedback, updates or tools off for a while, delete old data, download
  copies, download the key, and sign out everywhere.

DS Medic promises its users that their data is only used to improve the app, and is never shared or
used against them. Please keep that promise: do not post serial numbers or whole reports, and keep
downloaded copies private.

If someone asks you to delete their feedback or reports, they give you the ID that DS Medic showed.
Search for it and choose **Delete**.

## Keep it up to date

When the repository is connected to Cloudflare, every push to its main branch updates the server. If
you did not create the Worker from GitHub, connect it now: open the Worker, then **Settings** >
**Builds** > **Connect**.

| To change | Do this, then push |
|---|---|
| Repair Mode's tips | Edit `tools/fixes.txt` and run `make fixes` |
| The tools | Run `python3 tools/pin_server_tools.py --latest`, which moves each tool to its newest release, and look at the changes. New tools and links go into `content/tools.json` |
| The home page | Edit `src/home.js`. It always offers the newest release that is out and lists what is new in it, so a new version needs no change here. Its pictures are the ones in `docs/`, made by `tools/make_doc_shots.py` |
| The update that consoles get | Write its notes into `content/update.txt`. DS Medic shows them before the update, and the home page as "New in" that version. `make dist` then adds the files' sizes and SHA-1s. Publish the release with exactly the files from `dist/` |

The server offers a new version of DS Medic once its files are on the releases page and the server has
its own copy of them. It looks about every ten minutes, whenever somebody opens the home page or a
console asks for something. **Settings** says which version consoles are offered, and whether a newer
one is out whose files the server does not have yet. That can mean that other files than the ones from
`dist/` were published.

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
  visitor on to the file on GitHub. Link previews, search engines and browsers that load ahead do not
  count.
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
it to `src/tests.js`, and it is taken off.

## Limits

| | |
|---|---|
| Reports from one console | 20 a day |
| Reports from everyone | 3000 a day |
| Feedback from everyone | 500 a day |
| Requests from one internet address | 60 in 10 minutes, with 20 reports, 6 feedback messages and 6 delete requests an hour |
| Tool and update files for one internet address | 20 in 10 minutes |
| Downloads counted for one internet address | 10 an hour. It still gets the files after that |
| Storage | 800 MB. A report takes a few KB |

They are in `src/limits.js`. Cloudflare's free plan allows
[100,000 requests a day](https://developers.cloudflare.com/workers/platform/limits/) and has
[its own limits](https://developers.cloudflare.com/durable-objects/platform/pricing/) for the
database. When a day's limit is used up, the server stops answering until midnight UTC. Reports then
wait on the consoles' cards and nothing is lost.

The home page's pictures do not count towards these limits, because Cloudflare hands out the `docs/`
folder by itself. Everything in that folder is public, so keep only pictures in it.

## Move it or bring it back

DS Medic only trusts a server that has the key it was built with. To run the server in another
account, or after it was deleted:

1. Put it online there (steps 1 to 4 above).
2. Add a second **Secret** with the name `SERVER_SEED` and the 64 letters and digits from the key
   file you downloaded.
3. If the address changed, build and publish a new DS Medic with it. Copies with the old address stop
   reaching the server. Their owners get the new version from the releases page.

The reports do not move. Download them first in **Settings** if you need them.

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

| File | What it does |
|---|---|
| `src/index.js` | Takes the requests and gives out the answers and files |
| `src/ask.js` | Asks the database once more when it has just started anew |
| `src/store.js` | The database: opens the messages, keeps reports and feedback, deletes them in time, and keeps the files that consoles download |
| `src/seal.js` | The encryption ([PROTOCOL.md](PROTOCOL.md)) |
| `src/check.js` | What a report and a feedback message may hold |
| `src/home.js`, `src/pages.js` | The home page, and the other public pages |
| `src/counter.js` | The download counter, as a row of numbers and as a picture |
| `src/tests.js` | Downloads that were tests, for the counter to leave out |
| `src/admin.js` | The admin page |
| `src/style.js`, `src/html.js` | What all pages look like, and how they are put together |
| `src/limits.js`, `src/lists.js` | The limits, and the lists consoles get, with where each file comes from |
| `content/` | The tools and updates |
| `vendor/` | One cipher that Cloudflare does not have built in (unchanged from npm) |
| `../docs/` | The pictures of the home page, and in `_headers` how Cloudflare hands them out |
| `../wrangler.jsonc` | The settings for Cloudflare |
