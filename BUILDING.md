# Build DS Medic yourself

The three `.nds` files are made from the source in this repository and nothing else. You can build them
yourself, and check that the ones on the releases page are the same.

You do not need this to use DS Medic: the [finished files](https://github.com/snakeyfr/DSMedic/releases/latest)
are on the releases page.

## The easy way: Docker

Works on Windows, macOS and Linux. The compiler for the DS comes along by itself.

1. Install [Docker](https://docs.docker.com/get-started/get-docker/) and start it.
2. Get the source: `git clone https://github.com/snakeyfr/DSMedic.git`, or **Code > Download ZIP** on GitHub.
3. In the folder with the source:

   ```bash
   docker build --output build .
   ```

After a minute or two, the folder `build` has the three files:

| File | For |
| --- | --- |
| `DSMedic_TWL.nds` | TWiLight Menu++ or Unlaunch on a DSi, 3DS or 2DS |
| `DSMedic_DSpico.nds` | the DSpico |
| `DSMedic_Flashcart.nds` | any other flashcart |

The recipe is the short [`Dockerfile`](Dockerfile). It uses the official image of
[BlocksDS](https://blocksds.skylyrac.net/), the free toolchain for the DS.

## With BlocksDS on your computer

This is quicker when you want to change something, because only what changed is built again.

1. Install [BlocksDS](https://blocksds.skylyrac.net/docs/setup/) and Python 3. On Windows, use WSL or the
   Wonderful Toolchain shell.
2. In the folder with the source:

   ```bash
   make -j4
   ```

| Command | What it does |
| --- | --- |
| `make` | all three builds |
| `make twl`, `make pico`, `make flash` | one of them: TWiLight Menu++, DSpico, Flashcart |
| `make test` | the unit tests, on the PC, and a check of all texts, links and built-in files. [tests/README.md](tests/README.md) has the other tests |
| `make clean` | deletes the folder `build` |

Releases are built with BlocksDS 2.0.2. The source builds with 2.1.0 too, and the emulator tests pass with both.

## Is the release really made from this source?

From version 1.4.0 on you can check that. The same source gives the same files, byte for byte, when BlocksDS is
the same version. The Dockerfile takes care of that.

1. Get the source of that version: `git checkout v1.4.1`, or **Source code (zip)** on the releases page.
2. Build it with Docker, as above.
3. Compare the checksums. The releases page shows the SHA-256 of every file next to its name. Yours are shown by:

   Linux:

   ```bash
   sha256sum build/*.nds
   ```

   macOS:

   ```bash
   shasum -a 256 build/*.nds
   ```

   Windows (PowerShell):

   ```powershell
   Get-FileHash build\*.nds
   ```

Older versions contain the time at which they were built, so they come out different each time.

[src/README.md](src/README.md) is a map of the code. It also says where to look if you want to know what can write
to the NAND, or what is sent to the server.

## Your own version

If you publish your own builds:

* Change `DM_PROJECT_URL` in `src/core/common/dm_common.h`. The QR codes for releases and feedback open that page.
* Use a [server of your own](server/README.md), or none. Its address and its two public keys are `SERVER`, `SERVER_KEY`
  and `SERVER_SIGN_KEY` at the top of the `Makefile`. `make SERVER=` builds DS Medic without a server.
* Give it another name, so that nobody takes it for this one.
