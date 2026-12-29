# How DS Medic and its server talk

A DS has no modern TLS, so it can only open plain `http://` connections. DS Medic therefore encrypts
what it sends by itself, for the server's public key, which is built into the app. The answers are
encrypted too. Whoever is in between (the Wi-Fi's owner, a provider) can see that a console talks to
the server, how much it sends, and which tool or update files it downloads. They cannot read
messages, change them, or answer in the server's place.

The app's side is `src/core/online/seal.c`, the server's is `server/src/shared/seal.js`. Both are tested against
each other and against the values at the end of this page.

## A message

```
POST <server>box
User-Agent: DSMedic/1.5.0.1 (Nintendo DS)
Content-Type: application/octet-stream
```

| Offset | Bytes | |
|---|---|---|
| 0 | 4 | `DSM1` |
| 4 | 32 | `E`, a one-time X25519 public key |
| 36 | 16 | Poly1305 tag |
| 52 | n | Encrypted text: `<operation>`, a line feed, `<body>` |

`S` is the server's public key and `e` the secret half of `E`. `||` puts bytes behind each other.

```
K       = SHA-512("DSMedic box v1" || X25519(e, S) || E || S)
message = XChaCha20-Poly1305, key K[0..32], nonce 24 zero bytes, additional data "DSM1" || E
answer  = XChaCha20-Poly1305, key K[32..64], nonce N,            additional data "DSA1"
```

The message's nonce can be zero, because every message has a new `E` and so its own key. DS Medic
makes `e` from random bytes and from the message itself. Even with a weak random number, two different
messages never share a key.

The server refuses messages over 72 KB.

## The answer

HTTP status 200, whatever the server thinks of the message:

| Offset | Bytes | |
|---|---|---|
| 0 | 4 | `DSA1` |
| 4 | 24 | `N`, random |
| 28 | 16 | Poly1305 tag |
| 44 | n | Encrypted text: `<status>`, a line feed, `<body>` |

The status inside is a number like an HTTP status. The body is a list as text, or JSON:

```
{"ok":true,"id":"DM-7K3F-9QXC"}
{"ok":true,"deleted":3}
{"ok":false,"error":"Too many reports. Try again in an hour."}
```

`error` is a sentence that DS Medic shows as it is.

When the server cannot open a message, it answers with plain text and one of these HTTP statuses. DS
Medic never uses anything else from an answer that is not encrypted.

| HTTP status | Meaning |
|---|---|
| 413 | The message is too large |
| 421 | It was not encrypted for this server, or was changed on the way |
| 429 | Too many messages from this address |
| 503 | The server has a problem |

## Operations

| Operation | Body | Answer |
|---|---|---|
| `upload` | A diagnostics report, JSON (`dsmedic-diag/1`) | `id` |
| `feedback` | Feedback, JSON (`dsmedic-feedback/1`) | `id` |
| `forget` | The console's token, 64 lowercase hex digits | `deleted`, the number of reports |
| `get fixes.txt` | | The fixes list (`src/core/online/fixes.h` has the format) |
| `get tools.txt` | | The tools list (`src/core/online/tools.h`) |
| `get update.txt` | Nothing, or who asks ([below](#unlocked-features)) | The newest version on the Main branch (`src/core/online/update.h`) |
| `get beta.txt` | | The newest version on the Beta branch |
| `get tester.txt` | Who asks | The newest version on the Tester branch |
| `hello` | Who asks ([below](#unlocked-features)) | What is unlocked for this console, and a message |
| `apply` | Who would like to be a tester ([below](#asking-to-be-a-tester)), from 2.0 on | `ok` |
| `updated` | The version and the build that were installed, such as `1.3.1 twl` | `ok` |

| Status | Meaning |
|---|---|
| 200 | Done |
| 400 | The body is not what it should be |
| 403 | `get tester.txt` from a console that is not on the testers' list, anything from a [blocked](#unlocked-features) one, or `get update.txt` from a [version that cannot update itself](#old-versions) |
| 404 | There is no such list, or no such operation |
| 409 | `apply` from a console that is on the testers' list already |
| 413 | The report is too large (48 KB) |
| 429 | Enough from this console or address for now |
| 503 | Turned off on the admin page, enough for today, or the server is still getting its files |
| 507 | The server's storage is full |

`server/src/shared/check.js` lists the fields of a report and of feedback, and `src/core/online/diag.c` and
`src/core/online/feedback.c` make them. The server stores only those fields.

Sending the same report twice gives the same ID and stores it once, for when an answer got lost. A
`forget` message works only once. A copy that somebody recorded and sends again later deletes nothing.
An `updated` message counts once too. It is for the download counter, and only the version and the build
are kept, as a number.

There are three builds, and messages and lists call them `twl` (TWiLight Menu++), `dspico` (DSpico, from
1.4.0 on) and `flashcart` (Flashcart).

## Branches

Versions come out on three branches, and whoever uses DS Medic chooses one under **More > Updates**:

| Branch | List | Who can use it |
|---|---|---|
| Main | `update.txt` | Everybody |
| Beta | `beta.txt` | Everybody who wants to try what comes next |
| Tester | `tester.txt` | Consoles on the testers' list |

A branch also has the versions of the ones above it, so somebody on Beta gets each finished version as
soon as it is the newest. A version that is not for Main says so in its list, with `branch = beta` or
`branch = tester`.

A version is offered when its number is higher than the one of the copy that asks. The number has four
parts, and the last one is the build: `1.4.0.2` is the second build of 1.4.0. Screens and file names
leave the build out where it does not matter.

DS Medic up to 1.3.2 and the first build of 1.4.0 know only `update.txt`. The first build of 1.4.0 says
who asks, and when that is a tester with test versions unlocked, the server answers with the Tester
list, marked `test = yes`.

### Old versions

Up to 1.5.0, DS Medic only looks for a newer version when somebody opens **Updates**. A copy that is out
there cannot be changed any more, so the server tells it, in a way that each version can show. It knows
the version from the `User-Agent` line. While there is a newer version on the branch of the console:

| Version | What it gets |
|---|---|
| 1.3.0, 1.3.1 | 403 for `get update.txt` and for the files of updates, with the sentence "Please get 1.3.2+ for updates to function as intended." On networks with IPv6 only the first connection works in these versions, so their updates fail |
| up to 1.3.2 | The tools list begins with a link to the releases page, called "DS Medic 1.5.0 is out" |
| up to 1.3.2 | The ID of a report has words behind it: `DM-7K3F-9QXC_UPDATE-1-5-0` |
| from 1.4.0 on | A [message](#unlocked-features) that says so, once a day, with the news of the last week below it |
| all of them | The ID of feedback has the same words behind it |

The server does not keep who was told. From 2.0 on, DS Medic asks for its list whenever it is online, and
lets people choose: Yes, No, or Don't ask again.

## Files

Tools and updates are official release files and not secret, so they come as they are:

```
GET <server>tools/<file>
GET <server>update/<version>/<file>
```

DS Medic takes the name, size and SHA-1 of a file from the encrypted list, and refuses a file that
does not match. The server has a copy of every file that its lists name: those in this repository's
lists, and those that whoever runs the server added on the admin page. A version that only testers get
has 16 random hex digits in its address, `update/<version>/<digits>/<file>`, and its list says
`test = yes`. Nobody else is told that address.

DS Medic gives up when it hears nothing for 20 seconds. The server answers from what it has, as a rule
at once and always within about 12 seconds, whatever GitHub does.

`GET <server>key` shows the server's public key as 64 hex digits, for whoever sets the server up. DS
Medic never asks for it: a key that comes over the same connection would prove nothing.

## Who a report is from

Each report has a device ID, so that two reports from one console do not count as two consoles. It
comes from a random secret on the card and the console's MAC address:

```
token     = SHA-512("DSMedic owner v1" || secret (16 bytes) || MAC (6) || console type (1))[0..32]
device ID = SHA-512("DSMedic device v2" || token)[0..8], as XXXX-XXXX-XXXX-XXXX
```

The ID tells nobody the MAC address, and does not lead back to the token. Only the console can make
the token. It sends it for **Delete my data**, and the server then deletes the reports with the ID
that belongs to it.

## Unlocked features

Whoever runs the server can unlock features for single consoles before everybody gets them. DS Medic
asks when it is online for something else, or with **Check now** in Settings > Unlocked features, and
not at all when that setting is off:

```
hello
version = 1.4.0.2
edition = twl
branch = main
token = <the console's token, 64 lowercase hex digits>
serial = <32 lowercase hex digits, only when DS Medic knows the serial number>
```

`serial` is not the serial number, but a code made from it:

```
serial = SHA-512("DSMedic serial v1" || the serial number as text)[0..16]
```

The server has the same code for each serial number on its list, and compares the two. The check digit
that some labels show at the end may be there or missing. A DS or DS Lite has no serial number that
software can read. It is on the list with its device ID, which the server makes from the token.

The code keeps the number itself out of the message. It is no secret, because somebody could try all
serial numbers, and so the message is encrypted like every other.

```
[unlocked]
tester = yes
feature = updates
feature = history
feature = signal
device = 1A2B-3C4D-5E6F-7081
serial = <the code of the serial number, when the server knows it>
sign = <the signature, 128 hex digits>

[message]
id = 12
title = Thank you for testing
text = Please tell us what you think
text = of the new graph.
```

| Feature | |
|---|---|
| `updates` | The Tester branch under More > Updates |
| `history` | Health History |
| `files` | File Check |
| `gamecard` | Game Card Test (a DSi that runs DS Medic from its SD card) |
| `signal` | Signal Meter |
| `readtest` | Read Test |
| `space` | Card Space |
| `theme` | Two more colour themes |

A console that is not on the list gets `tester = no` and only what is unlocked for everyone, or for
everyone who chose Beta. That is what `branch` is for. The server keeps nothing about it. For one that
is on the list, it keeps when it asked, with which version and build, and its device ID. `forget`
deletes these.

The answer replaces what DS Medic knew before. So a feature that was taken away is gone after the next
answer, and stays until then. DS Medic ignores features that it does not know.

The message is optional. It is news for many consoles, a letter to this one, which the server finds by the
device ID and never by a serial number alone, or the word that there is [an update](#old-versions). DS Medic
shows a message only when its `id` is higher than the last one it showed, so all of them share one row of
numbers: the time in seconds since 1970, or the next number when that one is taken.

### Asking to be a tester

**Settings > Ask to be a tester** sends the lines of a `hello`, and these:

```
apply
version = 2.0.0.1
...
number = <the serial number, only when DS Medic knows it>
model = Nintendo DSi XL
name = Kim
text = I have two DSi XL and would like to test the Wi-Fi.
```

Here the serial number itself goes out, because a DSi is on the testers' list with it. The server only takes
it when it belongs to the code in `serial`. There is one request for each device ID, and a new one takes the
place of the one before. The [form of the website](https://dsmedic.excellent-lavender.workers.dev/tester) makes
the same kind of request from a device ID that somebody typed. It never replaces one that came from the app.

Whoever runs the server accepts or declines the request on the admin page. Then the console gets a message,
and the request is deleted. They can also write back first, for example to ask something. That message has the
line `answer = tester` in its block, and DS Medic shows a button under it that opens the request again. The
request is also deleted with `forget`, and after 180 days without an answer. This is the
only thing that the server keeps about a console that is not on the list, and only because its owner asks.

### One serial number, one console

A serial number is on the label of the console, so others can know it. That is why the server also goes
by the device ID, which it makes from the token. The token comes from a random number on the memory card
and the console's MAC address, and only goes out encrypted.

The first console that sends a serial number from the list is in, with its device ID. Any other one that
sends the same number gets `tester = no`, and 403 for `get tester.txt`. The server notes its device ID, and
whoever runs the server lets it in on the admin page, or keeps it out. That is also how a tester's second
or newly formatted memory card gets in. In DS mode, where no program can read the serial number, a DSi is
known by the device ID that it had in DSi mode.

### What is kept on the card

From 1.5.0 on, DS Medic keeps the `[unlocked]` block as it is, in `DSMedic/unlocked_<device ID>.txt`, and
reads it at every start. It only counts when

* `sign` is the server's Ed25519 signature ([RFC 8032](https://www.rfc-editor.org/rfc/rfc8032)) of everything
  before that line,
* `device` is the device ID of this console and card, and
* `serial` belongs to this console's serial number, if DS Medic can read that. It can on a DSi in DSi mode.

So nobody can write such a file by hand, change it, or use the one of another console. Up to 1.4.1, DS Medic
kept the features as plain words in `settings.ini`. It does not read those any more.

The signature has a key pair of its own, made from the same secret as the one for the messages. `GET /sign-key`
gives its public key, which is built into DS Medic (`SERVER_SIGN_KEY` in the `Makefile`):

```
the private key = SHA-512("DSMedic sign v1" || the server's 32 secret bytes)[0..32]
```

A console that was blocked on the admin page gets this, and nothing else:

```
[unlocked]
tester = no
blocked = yes
```

From 1.4.1 on, DS Medic remembers that. Before its next request it says `hello` again, and stops there
while the answer is the same. Only `forget` goes through. The server also refuses `upload`,
`get tester.txt` and `get update.txt` from a blocked console with 403, when they say who asks.

`get tester.txt` and `get update.txt` take the same lines as `hello`. A server that does not know `hello`
answers it with 404, and then DS Medic keeps what it had. The same goes for an answer that is not signed.

There is one thing that this cannot do. DS Medic is open source and runs on their own console, so whoever
changes it can show themselves every feature that is in it. What they cannot get that way is all that only
the server has: the list of testers, the versions of the Tester branch, and the messages to testers.

## A server of your own

With `server=` in `DSMedic/settings.ini`, DS Medic talks to that server instead. With a `server_key=`
line it works as described here, but DS Medic never says `hello` to it: only the server that is built in
unlocks features. Without a key, the requests are not encrypted, for a small server on your own network
such as `tools/diag_server.py`:

| | |
|---|---|
| `POST <server>upload`, `POST <server>feedback` | The JSON as it is, answered with JSON as above |
| `GET <server>fixes.txt`, `tools.txt`, `update.txt`, `beta.txt` | The lists |
| `GET <server>tools/<file>`, `GET <server>update/<file>` | The files |

## Values to test with

The server's secret is 32 bytes of 7, and the console's one-time secret 32 bytes of 9.

```
server's public key
  13be4feaeaf204c7fd3358fc9c00721881d174278128227ec674f37f7fe97b6d
message: operation upload, body {"hello":"DS"}
  44534d3157db4b359f23ae5e146e4e2512056704722506348c150c14753d0c93
  3d04d4211f8740802b9d70c0103aa0b10a4f4cfabccadcd04ac9f7d04476deb0
  8ab9857c099a17ea4d
key for the answer
  0af6e21b71e0c02745e447e179c20c09ea23d35726f73c5e41b9a023cbc7ccb4
answer: status 200, body {"ok":true,"id":"DM-7K3F-9QXC"}
  4453413169b3e1fc2bcb4de92820ff50114b58a484f7fd897264ee588de0a5df
  d7bc812e1f20bc7dd38ce6f2407aebcb39b7185ddef5b918324f41d14d5dbe82
  5918dbafce9c50e3dbe17ab0b21fb2

token and device ID: secret 01 02 ... 10, MAC 00:09:BF:12:34:56, console type 57
  6e61efb053a411439c9282ce13b9f8f5d3cea73d0540c6b735c40d3a459a7833
  0F95-D44C-7842-153A

server's public key for signatures
  6ca3746a7163a1e7a9b44c8c3478042e30f7bdcfa7c5500a8c74bfbc8cbce53c
signature of the four lines [unlocked], tester = yes, feature = history,
device = 1A2B-3C4D-5E6F-7081, with a line break after each
  4ce5c895aa356a0ebb4abd0d5450e06b635dcd1e7382e5b081f646a5d59aa439
  c4f36f3d799a36c11f07765be308183a9ba1703cebb0690f09432f01472a7e02
```
