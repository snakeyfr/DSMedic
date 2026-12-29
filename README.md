<p align="center"><img src="assets/logo.png" width="440" alt="DS Medic, system diagnostic"></p>

# DS Medic

**A health check for the Nintendo DSi, DSi XL, DS and DS Lite** (and a 3DS or 2DS running DS software). It is homebrew,
inspired by [WiiMedic](https://wiibrew.org/wiki/WiiMedic) on the Wii.

DS Medic reads and tests what software can reach in these consoles: the NAND, the memory card, the firmware, the memory,
the clock, the screens, the buttons, the sound, the cameras and Wi-Fi. It says in plain words what it found and what you
can do about it, and saves a report that you can show when you ask for help. For some problems it has a repair.

<p align="center">
  <img src="docs/screenshots/01_check.png" width="200" alt="The start screen">
  <img src="docs/screenshots/02_results.png" width="200" alt="The results of a Quick Health Check">
  <img src="docs/screenshots/04_repair.png" width="200" alt="Repair Mode">
  <img src="docs/screenshots/16_battery_test.png" width="200" alt="Battery Test">
</p>
<p align="center">
  <img src="docs/screenshots/05_info.png" width="200" alt="System Info: model, motherboard and factory date">
  <img src="docs/screenshots/09_buttons.png" width="200" alt="The buttons test found a double contact">
  <img src="docs/screenshots/07_nand.png" width="200" alt="NAND Health: 2 of 1920 blocks are bad, which is normal">
  <img src="docs/screenshots/15_ds_lite_melonDS.png" width="200" alt="Basic Health Check on a DS Lite">
</p>
<p align="center">This page is about version 2.0, a beta. <a href="https://github.com/snakeyfr/DSMedic/tree/main">Version 1.5.0</a> is the finished one.</p>

Get the **[2.0 beta](https://dsmedic.excellent-lavender.workers.dev/beta)**, or
**[download DS Medic 1.5.0](https://github.com/snakeyfr/DSMedic/releases/latest)**, and see
[which file you need](#which-file-do-i-need). The [website](https://dsmedic.excellent-lavender.workers.dev) shows how to
start it.

<p align="center">
  <a href="https://dsmedic.excellent-lavender.workers.dev/#download"><img src="https://dsmedic.excellent-lavender.workers.dev/downloads.svg" alt="Download counter: all downloads, those on GitHub and on the website, and updates on a DS"></a>
</p>

> [!NOTE]
> **AI notice:** DS Medic was made with the help of AI. Claude, an AI assistant, helped write the
> code, the tests, and the website. A person decides what DS Medic does, and puts out every
> version. [How that works and how it is checked](#made-with-the-help-of-ai)

## Contents

* [What works, and what is experimental](#what-works-and-what-is-experimental)
* [Which file do I need?](#which-file-do-i-need)
* [What it checks](#what-it-checks)
* [Repair Mode](#repair-mode)
* [Install Tools](#install-tools)
* [Reports, feedback and updates](#reports-feedback-and-updates)
* [The DS Medic server](#the-ds-medic-server)
* [Safety and privacy](#safety-and-privacy)
* [Questions](#questions)
* [Made with the help of AI](#made-with-the-help-of-ai)
* [Building](#building), [Testing](#testing) and [Helping](CONTRIBUTING.md)

## What works, and what is experimental

This page describes version 2.0, which is a beta. This is how far it has been tested, as of December 29, 2026:

| | |
|---|---|
| **Seen on a real console** | Older versions: DS Medic starts on a DSi, runs its checks and sends a report over Wi-Fi, and a few consoles have installed an update. A whole health check of a DSi with version 1.4.1 came in as a bug report. **Version 2.0 has not run on a real console yet**, so we would like to hear how it does on yours |
| **Tested in an emulator, with the released files** | The checks and the menus on a DS Lite and a DSi, the Chip Test and the Memory Test, Wi-Fi, updates, and the repairs of the NAND, of a card, of the firmware settings and of the clock |
| **Tested on simulated consoles only** | Most kinds of broken parts and fake cards, game cards, the 3DS, and most of the flashcarts |
| **EXPERIMENTAL, off until you turn it on** | Everything that writes to the DSi's NAND, to the file system of a memory card or to the firmware chip. **None of it has been tried on a real console** |
| **Not possible** | A quick answer on how worn a battery is: no chip in these consoles reports it. A certain answer on the motherboard: only the name printed on the board is certain |

[SOURCES.md](SOURCES.md) goes through every check: which public documentation it rests on, how it was tested, and what was
not. If something in there is wrong, please [say so](https://github.com/snakeyfr/DSMedic/issues).

DS Medic is still changing, and what people find on their own consoles gets fixed first. Version 1.4.0 owes a lot to
them. A developer who read the code pointed out that the old battery test and the scores were guesses, so both are gone.
Testers found a Setup Check that could never pass, motherboards with the wrong name, and a NAND check that took a
jailbreak for damage. Thank you.

## Which file do I need?

| Your console | From TWiLight Menu++ or Unlaunch | On a DSpico | On another flashcart |
|---|---|---|---|
| **DSi, DSi XL** | `DSMedic_TWL.nds` | `DSMedic_DSpico.nds` | Not compatible |
| **3DS, 2DS** | `DSMedic_TWL.nds`, from TWiLight Menu++ | `DSMedic_DSpico.nds` | Not compatible |
| **DS, DS Lite** | | `DSMedic_DSpico.nds` | `DSMedic_Flashcart.nds` |

* **`DSMedic_TWL.nds`** is for the console's own SD card. It checks everything, also the NAND and the cameras. On a 3DS or
  2DS it leaves out the NAND, which is different there.
* **`DSMedic_DSpico.nds`** can do the same in DSi mode, and works in DS mode too. It also checks the card's Pico Launcher
  and Pico Loader files.
* **`DSMedic_Flashcart.nds`** is for DS mode: an R4, Acekard, DSTT, SuperCard, EZ-Flash and others. It leaves out what only
  a DSi has. If you start it on a DSi in DSi mode, it says so and names the right file.

A console in DS mode gets the **Basic Health Check**: DS mode cannot reach the NAND, the SD card slot, the cameras or
networks with WPA2.

**How to start it.** Copy the file to the card, for example into `roms/nds`, and start it from TWiLight Menu++ or the
card's menu. If a DSi shows "Basic Health Check" with the TWiLight Menu++ file, set DS Medic to DSi mode in its settings
there. **To update**, choose More > Updates in the app, or copy the new file over the old one.

**Where its files are.** Reports, settings, logs and backups are in the folder `DSMedic` on the card. Every check runs anew
each time you start it: only a report that you save keeps the results.

## What it checks

DS Medic has five tabs: **Check**, **Tests**, **Fix**, **Info** and **More**.

| In the app | What it does |
|---|---|
| **Quick Health Check** | Firmware, battery, clock, memory, card, card slots, your homebrew setup and, on a DSi, the NAND. That takes a few minutes on a DSi |
| **Full Check-Up** | The same, and then up to nine short tests where you look, listen and press, with one list of results at the end. Good before you buy or sell a console |
| **Battery Test** | Charge the battery, let the console run until it switches off, and compare the hours with Nintendo's for a new battery. This takes hours, and there is no quick way |
| **Stress Test** | Memory, chips, firmware, card and NAND in turn, for 10 minutes, an hour or until you stop it. It counts every error, to find faults that come and go |
| **All Tests** | Each test on its own |
| Display | Test pictures for stuck or dark dots, colour faults and flicker, and a backlight test. **Screen Lab** has the pictures that monitor testers use: black and white level, gray steps, fine lines, flicker and motion |
| Touch | Nine targets, a steady hold, places that do not answer, and a live view |
| Buttons | Every button and the lid sensor, read fast enough to see contacts that bounce |
| Sound | Both speakers, a rising tone and the microphone. **Sound Lab** shows what the microphone hears as a live spectrum, plays any tone from 60 to 8000 Hz, and draws how loud each speaker is from low to high |
| Cameras | The live picture of both cameras of a DSi |
| Wi-Fi | The networks around you and how full the channels 1, 6 and 11 are, and a test of your connection: router, DNS, internet, login pages and speed |
| SD Card | Partition table, FAT12/16/32, both copies of the file table, free space, real speed, and a test for fake cards that hold less than they say |
| Chips | **Chip Test**: gives the maths unit, the timers, memory copying, interrupts and the 3D graphics work whose result is known, and compares. **Memory Test**: seven patterns for the main memory, the video memory and the small fast memories, also whether cells disturb each other and keep what they hold |
| NAND | The DSi's internal memory, read-only: how many blocks are bad (one or two are normal) and which files they hit, partitions, file systems, system files, installed titles and their checksums. It knows Unlaunch and homebrew titles, so a jailbreak is not taken for damage |
| Power | The battery's gauge as the console reports it, the charger and the power light |
| System | The firmware chip with both copies of your settings, the clock and the card slots |
| Setup Check | TWiLight Menu++ and nds-bootstrap, the DSpico's files, or which flashcart you have and what works with it |
| More | How exactly the clock runs, an automatic speaker and microphone test, and a hinge cable test |
| **System Info** | Eleven pages, for example the model, the motherboard, the system version and the date of the factory test. Serial numbers stay hidden until you choose Show IDs. **Live Monitor** shows battery, charger, clock, memory, microphone, buttons and touch as they change |

DS Medic speaks English, French, German, Italian and Spanish, and follows the language of the console. The translations
were made with the help of AI. [Corrections are welcome](lang/README.md).

**Unlocked features.** Some new tools are tried by a few testers before everybody gets them. Would you like to be one?
**Settings > Ask to be a tester** sends your request, and the answer comes as a message. Settings > Unlocked features can
turn all of that off. The server decides who gets them, and what it unlocks only works on that one console. Right now these are Health History, File Check, the Game Card Test, a Signal Meter for Wi-Fi, a Read Test for
the memory card and Card Space, which shows what fills it.

## Repair Mode

Repair Mode is the **Fix** tab. It lists what the checks found, with a repair or a tip for each. For a tip, **Search online** opens a search on
your phone. These repairs are always there:

| Problem | What the repair does |
|---|---|
| A missing or damaged file, such as nds-bootstrap | Gets a new copy from the DS Medic server and checks it. The old one is kept as `.bak` |
| Files that a Mac left on the card | Moves them to `DSMedic/Junk`, with a list of where each one was |
| Clock reset or wrong | You set date and time. DS Medic writes them, reads them back and checks that the clock runs |
| Stuck dots on a screen | Flashes colours over them for 5 to 30 minutes. Some people say that this helped them; there is no proof |

### EXPERIMENTAL repairs

<img src="docs/screenshots/18_experimental.png" width="200" align="right" alt="The switch for the experimental tools: not tested on real hardware as of December 23, 2026">

These write to places where a mistake can cost files, or keep a DSi from starting. They are hidden behind
**Settings > Experimental tools**, which is off. As of December 23, 2026 they have only run on simulated consoles and in an
emulator, **not on a real console**. We recommend leaving them off.

| Problem | What the repair does | Without it |
|---|---|---|
| Card: the two file tables differ, not safely removed, lost clusters | Checks the whole card, then corrects only that | Let a PC check the card: that is the better way |
| NAND: the two file tables differ | Copies the one with fewer errors over the other | Usually nothing changes. If the first one is badly damaged, the DSi may not start again |
| NAND: one of the two settings files is damaged | Copies the good one | The DSi does the same when you open its System Settings |
| Firmware: one of the two copies of your settings is damaged | Copies the good one | The console uses the good one |

What happens in such a repair:

1. DS Medic shows what is wrong and what it would change. You agree by holding L and R and pressing A.
2. For the NAND, the battery has to be at 70% or more, or the charger connected. DS Medic looks for a NAND backup on the
   card, or makes one, and checks that it is complete and from this console.
3. It saves the sectors that it is about to change, then writes each one and reads it back.
4. If a write fails, everything is put back. After a power cut, the next start of DS Medic puts everything back.

DS Medic only changes the two file systems of the NAND, never the parts that start the console, and it never touches the
NAND of a 3DS. It cannot repair failing hardware.

How well does it work? In an emulated DSi, 11 kinds of damage were made in copies of a real DSi's NAND. DS Medic repaired
all of them, and the DSi's own menu started from every copy afterwards. The power was cut 7 times during a repair, and
the NAND was as before each time. [SOURCES.md](SOURCES.md#nand-dsi) has the details. It is still an emulator, so the
warning above stays.

What else is under More repair tools: make or check a **NAND backup** (of a failing NAND, it saves what can still be
read), **save the photos** of a DSi to the card, the **Stuck Pixel Fixer**, and the log of all repairs.

### When a DSi does not start

Then DS Medic cannot run on it. What the DSi itself shows can help:

| On the screen | It means |
|---|---|
| `Error: 1-2435-8325` | The partition table or a file that the DSi needs to start is damaged |
| `Error: 2-2435-8325` | The NAND could not be read, or the System Menu's program is damaged |
| `Error: 3-2435-8325` | The System Menu failed a check of its signature or contents |
| "An error has occurred. Press and hold the Power Button…" | The System Menu started, but a system file or built-in title is missing or damaged |

[SOURCES.md](SOURCES.md#nand-dsi) says how we know.

## Install Tools

More > Install Tools gets these from the DS Medic server, over the console's saved Wi-Fi settings:

| On the card, ready to use | As a QR code for your phone |
|---|---|
| nds-bootstrap (release and homebrew), GodMode9i, Safe NAND Manager | TWiLight Menu++, the guides for Unlaunch and Memory Pit, Pico Launcher and Pico Loader (DSpico) |

They are the official files of each project. DS Medic checks the size and SHA-1 of every file before it is used. A tool
that can change the NAND is marked EXPERIMENTAL and gets a warning of its own, with the offer to make a NAND backup first.
DS Medic never starts such a tool itself.

## Reports, feedback and updates

**Reports.** DS Medic saves a report on the card, as a text (`DSMedic/DSMedic_Report.txt`) and as a web page
(`DSMedic_Report.html`) that is easier to read on a phone or a PC. Info > Share with a phone shows a short one as a QR code.

**Diagnostics.** You can also send the results to us, to help improve DS Medic. It asks at the first start, and you can
opt out. After that it asks at most once each time you start it, and **Don't ask again** ends that too. The console's
report goes only when you say so, and you can read all of it first.

* **Sent:** test results and errors; the model, system version and serial number; a random device ID.
* **Never sent:** Wi-Fi names, passwords, IP or MAC addresses; your nickname, birthday or message; your games, saves,
  photos or files.
* It goes encrypted to the [DS Medic server](#the-ds-medic-server), where only the people who run DS Medic can read it. It is
  deleted after 180 days. **It is never shared or used against you.**

**Settings > Diagnostics** turns it off, shows where your data goes, and has **Delete my data**, which deletes every report
that your console sent.

<p align="center">
  <img src="docs/screenshots/19_first_start.png" width="200" alt="The question at the first start">
  <img src="docs/screenshots/20_your_data.png" width="200" alt="Where your data goes">
  <img src="docs/screenshots/21_delete_my_data.png" width="200" alt="Delete my data">
</p>

**Feedback.** Type it on the touch screen and read it before it goes. It has no serial number in it. If the server can't be
reached, a QR code opens it as an issue on this page, with your DS Medic ID, or it is saved on the card. The website has a
[feedback form](https://dsmedic.excellent-lavender.workers.dev/feedback) too. What you write there lands in the same list, and
you need no account.

<img src="docs/screenshots/17_updates.png" width="200" align="right" alt="More > Updates: Main, Beta and all versions">

**Updates.** Versions come out on three branches. You choose one under More > Updates, and can go back to Main at any time:

| Branch | What you get |
|---|---|
| **Main** | Finished versions. Right for most people |
| **Beta** | What comes next, for everybody who wants to try it. On the releases page these are marked as pre-release |
| **Tester** | Test versions, for the consoles on the testers' list. Nobody else sees this branch in the app |

**Would you like to be a tester?** Ask in the app, under Settings, or
[on the website](https://dsmedic.excellent-lavender.workers.dev/tester). Testers get new tools and versions first, and say
how they do on their console.

When DS Medic is online for something else and there is a newer version, it asks whether you want it: Yes, No, or Don't ask
again. It shows what changed, downloads the file of your build and checks it. Only then does it replace
the copy that you are running, and the old one is kept as `.bak`. It then tells the server the new version and build,
which adds one to the download counter on this page.

**If 1.3.0 or 1.3.1 says "The DS Medic server did not answer"**, copy the new file to your card, just this once. Those
versions had a problem with networks that use IPv6.

## The DS Medic server

Its address is built into the app, so you have nothing to set up. DS Medic only talks to it when you choose something that
needs it.

* **It is encrypted.** A DS cannot open `https://` pages, so DS Medic encrypts everything it sends by itself, for this server
  only. Others on the network can see that a console talks to the server and which tools or updates it downloads, but not
  what it sends.
* **It keeps little.** Reports and feedback, for 180 days, and requests to be a tester until they are answered. It does not
  store internet addresses. For the download counter it keeps numbers, and nothing about who downloads.
* **Unlocked features.** While DS Medic is online for something that you chose, it asks whether your console is on the
  testers' list. For that it sends its version, build and update branch, the secret number behind the device ID and, on a
  DSi, a code made from the serial number. If that number is not on the list, the server keeps nothing of it. The answer is
  signed for this one console and stays on its card. It also says when a console was blocked from the server.
  Settings > Unlocked features turns all of this off.
* **It is open.** The code is in [`server/`](server/README.md), with a description of [how the two talk](server/PROTOCOL.md).

Its [privacy page](https://dsmedic.excellent-lavender.workers.dev/privacy) has all of it.

### A server of your own

You don't need one. If you want one anyway, there are two ways:

* **The same server, in your own Cloudflare account.** [server/README.md](server/README.md) shows how.
* **A small one at home**, for your own network. It needs only Python 3, and requests to it are not
  encrypted:

  ```bash
  python3 tools/diag_server.py --port 8080 --data dsmedic-data
  ```

Then put the address into `DSMedic/settings.ini` on the console's card. DS Medic uses that server for
everything instead of its own. The `server_key` line is only for the first kind:

    server=http://<address>/
    server_key=<the server's public key>

For the home server the address is `http://<your computer's address>:8080/dsmedic/`. It does this:

| Request | What it does |
|---|---|
| `POST upload` | Stores a diagnostics report in `<data>/uploads/` (see them with `--list`) |
| `POST feedback` | Stores feedback in `<data>/feedback/` (read it with `--feedback`) |
| `GET fixes.txt` | The online fixes list for Repair Mode's tips (starter list: `tools/fixes.txt`) |
| `GET tools.txt`, `tools/<file>` | Install Tools. Make the list with `tools/make_tools_list.py` from `tools/tools.in` |
| `GET update.txt`, `beta.txt`, `update/<file>` | Updates on Main and Beta. Make the list from a release with `tools/make_update.py --zip DSMedic_v1.4.0.zip` |

It logs no IP addresses and no feedback text. If others use your server, keep its data private: DS
Medic promises its users that their data is never shared or used against them.

## Safety and privacy

* The checks only read. The NAND is opened read-only, and the firmware chip is not written.
* On the card, DS Medic writes into its own folder `DSMedic`. The speed test and the fake card test use free places on the
  card for a moment. Nothing else is changed unless you confirm a repair, a tool or an update.
* **Privacy mode** is on at every start. It hides serial numbers, MAC and IP addresses, network names, your nickname and your
  message, on the screen and in reports. Only the Wi-Fi scan shows the names of the networks around you.
* The DSi's console ID is never shown or sent. DS Medic only writes it into the footer of a NAND backup, because NAND tools
  need it to read the backup. Keep your NAND backup private.

## Questions

**Can it brick my console?** The checks cannot: they only read. The experimental repairs of the NAND could. That is why they
are off, ask first, need a backup and undo themselves if something fails. If you turn them on, it is at your own risk.

**Why does my DSi get the Basic Health Check?** It runs in DS mode, or it runs the file for flashcarts. Start
`DSMedic_TWL.nds` from TWiLight Menu++ or Unlaunch for the full check.

**It said "TMD damaged" for the System Menu, but my DSi works.** Versions up to 1.3.2 took the files of a newer Unlaunch
installer for damage. 1.4.0 recognises them.

**Which motherboard do I have?** See System Info. A DSi's main chip has a number, and each number was used on one kind of
board. DS Medic says "Likely" at best: only the name printed on the green board, near the battery, is certain. Versions up to
1.3.2 went by the Wi-Fi card, a separate part, and named some boards wrongly.

| Console | Board | Main chip |
| --- | --- | --- |
| DSi, first board | C/TWL-CPU-01 | CPU TWL |
| DSi, later board | C/TWL-CPU-10 | CPU TWL A |
| DSi XL | C/UTL-CPU-01 | CPU TWL A |

**Do I need a server or an account?** No.

## Made with the help of AI

Claude, an AI assistant, helped write the code, the tests, and the website, and the
[list of changes](https://github.com/snakeyfr/DSMedic/commits/main) names it wherever it did. A person
decides what DS Medic does, and puts out every version.

* **Tests.** More than 11,000 automatic checks run before a version comes out: on a computer, on
  simulated consoles, and with the real files in an emulator. The tests of the repairs cut the power at
  every single write. [Testing](#testing) has the details, and you can run them yourself.
* **Code to read.** It is written so that developers can follow it: small files, each with a comment that
  says what it is for. [src/README.md](src/README.md) is a map, and with [BUILDING.md](BUILDING.md) you can
  build the files yourself.
* **Where it comes from.** [SOURCES.md](SOURCES.md) names the public documentation behind each check, and says
  what was not tested. Up to version 1.3.2 some results were guesses. Those are gone.
* **What it may do.** The checks only read. They never write to the NAND or the firmware. The repairs that do are
  experimental, have not been tried on a real console, and are off until you turn them on.
* **No AI inside.** The results come from fixed rules that anybody can read here.

If it gets something wrong on your console, please [say so](CONTRIBUTING.md). The
[website](https://dsmedic.excellent-lavender.workers.dev/ai) has a short answer to link to.

## Building

With [Docker](https://docs.docker.com/get-started/get-docker/) it is one command, in the folder with the source:

```bash
docker build --output build .
```

[BUILDING.md](BUILDING.md) has the other ways, and how to check that the files on the releases page were made
from this source. [src/README.md](src/README.md) is a map of the code. It also says where to look if you want
to know what can write to the NAND, or what is sent to the server.

## Testing

`make check-all` runs all tests on a PC: unit tests, the whole app on simulated consoles, the server, and the
real `.nds` files in the emulator [melonDS](https://melonds.kuribo64.net/), in DS mode, in DSi mode and online.
[tests/README.md](tests/README.md) says what they look for and how to run one of them.

Screenshots on this page come from these test runs (`tools/make_doc_shots.py`). The serial numbers and
addresses in them are made up.

## Licence

MIT, see `LICENSE`. DS Medic is built with [BlocksDS](https://blocksds.skylyrac.net/) (libnds, DSWiFi) and contains Monocypher,
Project Nayuki's QR Code generator, puff from zlib, KISS FFT, the font Nunito and the Phosphor icons:
[their licences](SOURCES.md#code-by-others). Nintendo DS, DSi and 3DS are trademarks of Nintendo. DS Medic is not made or
endorsed by Nintendo.
