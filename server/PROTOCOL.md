# How DS Medic and its server talk

A DS has no modern TLS, so it can only open plain `http://` connections. DS Medic therefore encrypts
what it sends by itself, for the server's public key, which is built into the app. The answers are
encrypted too. Whoever is in between (the Wi-Fi's owner, a provider) can see that a console talks to
the server, how much it sends, and which tool or update files it downloads. They cannot read
messages, change them, or answer in the server's place.

The app's side is `src/core/seal.c`, the server's is `server/src/seal.js`. Both are tested against
each other and against the values at the end of this page.

## A message

```
POST <server>box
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
| `get fixes.txt` | | The fixes list (`src/core/fixes.h` has the format) |
| `get tools.txt` | | The tools list (`src/core/tools.h`) |
| `get update.txt` | | The newest version (`src/core/update.h`) |
| `updated` | The version and edition that were installed, such as `1.3.1 twl` | `ok` |

| Status | Meaning |
|---|---|
| 200 | Done |
| 400 | The body is not what it should be |
| 404 | There is no such list, or no such operation |
| 413 | The report is too large (48 KB) |
| 429 | Enough from this console or address for now |
| 503 | Turned off on the admin page, enough for today, or the server is still getting its files |
| 507 | The server's storage is full |

`server/src/check.js` lists the fields of a report and of feedback, and `src/core/diag.c` and
`src/core/feedback.c` make them. The server stores only those fields.

Sending the same report twice gives the same ID and stores it once, for when an answer got lost. A
`forget` message works only once. A copy that somebody recorded and sends again later deletes nothing.
An `updated` message counts once too. It is for the download counter, and only its version and edition
are kept, as a number.

## Files

Tools and updates are official release files and not secret, so they come as they are:

```
GET <server>tools/<file>
GET <server>update/<version>/<file>
```

DS Medic takes the name, size and SHA-1 of a file from the encrypted list, and refuses a file that
does not match. Only files in this repository's lists can be downloaded. The server keeps a copy of
each one, and its lists only name files that it has.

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

## A server of your own

With `server=` in `DSMedic/settings.ini`, DS Medic talks to that server instead. With a `server_key=`
line it works as described here. Without one, the requests are not encrypted, for a small server on
your own network such as `tools/diag_server.py`:

| | |
|---|---|
| `POST <server>upload`, `POST <server>feedback` | The JSON as it is, answered with JSON as above |
| `GET <server>fixes.txt`, `tools.txt`, `update.txt` | The lists |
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
```
