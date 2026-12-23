# DS Medic

**A health check and repair app for the Nintendo DSi, DSi XL, DS and DS Lite** (and a 3DS or 2DS
running DS software). It is homebrew, inspired by [WiiMedic](https://wiibrew.org/wiki/WiiMedic) on
the Wii.

DS Medic tests the NAND, the SD card or flashcart, the firmware, the battery, the clock, the
memory, the touch screen, the buttons and hinge, both screens, the speakers and mic, the cameras
and Wi-Fi. It gives each part a score out of 100 and saves a report you can post when you ask for
help. **Repair Mode** fixes many of the problems it finds, and puts everything back if a repair
fails.

<p align="center">
  <img src="docs/screenshots/01_main_menu.png" width="200" alt="Main menu">
  <img src="docs/screenshots/02_quick_health_check.png" width="200" alt="Quick Health Check results">
  <img src="docs/screenshots/03_repair_mode.png" width="200" alt="Repair Mode">
  <img src="docs/screenshots/04_battery_health_test.png" width="200" alt="Battery Health Test">
</p>
<p align="center">
  <img src="docs/screenshots/05_system_info.png" width="200" alt="System Info: model and motherboard">
  <img src="docs/screenshots/06_touch_screen_test.png" width="200" alt="Touch screen accuracy test">
  <img src="docs/screenshots/07_send_feedback.png" width="200" alt="Send Feedback keyboard">
  <img src="docs/screenshots/08_ds_lite_basic_check_melonDS.png" width="200" alt="Basic Health Check on a DS Lite">
</p>

**[Download DS Medic](https://github.com/snakeyfr/DSMedic/releases/latest)**: get
`DSMedic_TWL.nds` for TWiLight Menu++ or Unlaunch on a DSi, 3DS or 2DS, or `DSMedic_Flashcart.nds`
for a flashcart. On a DS or DS Lite that can be an R4, Acekard, DSTT, DSpico, SuperCard or one of 40
more. On a DSi, 3DS or 2DS it is only compatible with the DSpico. The
[website](https://dsmedic.excellent-lavender.workers.dev) shows which one you need and how to start it.

<p align="center">
  <a href="https://dsmedic.excellent-lavender.workers.dev/#download"><img src="https://dsmedic.excellent-lavender.workers.dev/downloads.svg" alt="Download counter: all downloads, those on GitHub and on the website, and updates on a DS"></a>
</p>

> This page describes version 1.3.2. Versions before 1.3.0 have no server built in, so with them
> nothing is sent anywhere.

> [!NOTE]
> **AI notice:** DS Medic was made with the help of AI. Claude, an AI assistant, helped write the
> code, the tests, and the website. A person decides what DS Medic does, and puts out every
> version. [How that works and how it is checked](#made-with-the-help-of-ai)

Built with BlocksDS (libnds, DSWiFi). MIT licence.

## Contents

* [Features](#features)
* [Which file do I need?](#which-file-do-i-need)
* [Installing](#installing)
* [What it checks](#what-it-checks)
* [Repair Mode](#repair-mode)
* [Install Tools](#install-tools)
* [Diagnostics, feedback and updates](#diagnostics-feedback-and-updates)
* [The DS Medic server](#the-ds-medic-server)
* [Safety and privacy](#safety-and-privacy)
* [FAQ](#faq)
* [Made with the help of AI](#made-with-the-help-of-ai)
* [Building](#building), [Testing](#testing) and [Helping](CONTRIBUTING.md)

## Features

* **Quick Health Check**: firmware, battery, clock, memory, the card and, on a DSi, the NAND are
  checked in about a minute. The results give an overall health score and a verdict for each part.
  Press Y for the results in plain words.
* **Every console**: the full check on a DSi or DSi XL in DSi mode. A DS, DS Lite, or a DSi in DS
  mode gets the **Basic Health Check**, and DS Medic says what DS mode cannot reach.
* **Repair Mode**: FAT copies that differ, cards that were not safely removed, lost clusters, a
  damaged NAND settings file or firmware settings copy, a reset clock, stuck pixels, macOS junk
  files and missing or damaged files. Each repair is explained, backed up, checked and undone if it
  fails.
* **Battery Health Test**: a guided test of about 2 minutes, at rest, under load and after a rest,
  with a clear verdict. There is also a long runtime test.
* **More Tests**: clock accuracy against the CPU, an automatic speaker and mic test, a burn-in
  stability test and a hinge cable test.
* **System Info**: eleven pages with everything DS Medic can read, including the **motherboard
  revision**, the exact model (DSi or DSi XL) and the DSi system version (for example 1.4.5U).
  Serial numbers stay hidden until you choose Show IDs.
* **Flashcart support**: 45 flashcarts are recognised. Setup Check finds your card's menu files
  and says what works with it. If a test can't run on your card, DS Medic says so and names cards
  that can run it.
* **Install Tools**: downloads tools such as nds-bootstrap and GodMode9i to the card. For others,
  such as TWiLight Menu++ and the Unlaunch guide, a QR code opens the page on your phone. Each file
  is checked before use, and anything that changes the NAND gets a strong warning first.
* **Help online**: Repair Mode's tips come from a fixes list that DS Medic can update online.
  **Search online** shows a QR code that looks the problem up on your phone.
* **Diagnostics you control**: you can send a basic report to help improve DS Medic, or opt out.
  You see exactly what a report holds before it goes. It travels encrypted, and you can delete what
  you sent.
* **Send Feedback**: type a problem, idea or comment on an on-screen keyboard. It goes to the
  DS Medic server, or a QR code opens it as a GitHub issue on your phone.
* **Nothing to set up**: everything online uses DS Medic's own server, which is built in.
* **Check for Updates**, **What's New**, colour themes that follow the console's favourite colour,
  and a clock and battery icon on every screen.

## Which file do I need?

| Your console | From TWiLight Menu++ or Unlaunch | On a flashcart |
|---|---|---|
| **DSi, DSi XL** | `DSMedic_TWL.nds`: the full check with NAND, SD card, cameras and WPA2 Wi-Fi | `DSMedic_Flashcart.nds`: only compatible with the **DSpico** |
| **3DS, 2DS** | `DSMedic_TWL.nds` from TWiLight Menu++: everything but the NAND | `DSMedic_Flashcart.nds`: only compatible with the **DSpico** |
| **DS, DS Lite** | | `DSMedic_Flashcart.nds`: R4, R4i, Acekard 2i, DSTT, SuperCard, EZ-Flash, DSpico and 40 more. You get the Basic Health Check plus every test that applies |

The two files differ in the Setup Check and the wording. DS Medic detects the console and picks the
right checks:

* **DSi or DSi XL in DSi mode**: the full check.
* **3DS or 2DS in DSi mode** (TWiLight Menu++): the full check except the NAND, which has a
  different layout on the 3DS. DS Medic only identifies it.
* **DS or DS Lite** (and the iQue models): the Basic Health Check.
* **DSi or 3DS in DS mode**: the Basic Health Check, with a note on what DS mode cannot reach.

## Installing

**TWiLight Menu++.** Copy `DSMedic_TWL.nds` to the SD card, for example to `sd:/roms/nds/`, and
start it from TWiLight Menu++. It normally starts in DSi mode. If you see the "Basic Health Check"
notice on a DSi, open DS Medic's game settings in TWiLight Menu++ and set it to DSi mode. You can
also start it from Unlaunch.

**Flashcart.** Copy `DSMedic_Flashcart.nds` to the flashcart's microSD card and start it from the
card's menu. On a DSi, DSi XL, 3DS or 2DS it is only compatible with the DSpico.

DS Medic keeps everything it writes in a `DSMedic/` folder on the card: reports
(`DSMedic/DSMedic_Report.txt`), settings, logs and Repair Mode's backups.

## What it checks

| Menu | What it does |
|---|---|
| Quick Health Check / Basic Health Check | Runs the automatic checks and shows an overall score (EXCELLENT, GOOD, FAIR or POOR) |
| Repair Mode | Lists what the checks found, with a repair (FIX) or advice (TIP) for each, and runs the repairs you confirm |
| Install Tools | Tools and replacement files from the DS Medic server ([more](#install-tools)) |
| Battery Health Test | The guided 2-minute battery test with a health verdict |
| NAND Health (DSi mode) | Reads the whole internal NAND read-only: eMMC identity, partition table, both FATs, essential system files, installed titles (system titles are SHA-1 checked), free space, Unlaunch and other bricking risks |
| SD Card / Flashcart Storage | Partition table and alignment, FAT12/16/32 and exFAT, cluster size advice (nds-bootstrap wants FAT32 with 32 KB clusters), backup boot sector, both FAT copies, free space, dirty flags, the card's identity, and a walk of every folder in the Full Report |
| Storage Speed Test | Writes, verifies and reads back a temporary file for real read and write speeds, then deletes it |
| Firmware & Settings | Firmware header, both user settings copies and their CRCs, Wi-Fi calibration, WFC connection slots, touch calibration and the flash chip |
| Battery & Power | Battery level and charger, power chip registers, the power LED, and a battery runtime test that estimates health compared with a new battery |
| Clock (RTC) | Valid date, 12/24 hour mode, ticking speed, power-loss and low-voltage flags |
| Memory Test | All free main RAM and the spare video RAM banks with several patterns |
| Touch Screen | Accuracy on 9 targets, steadiness, straight lines (finds dead strips), paint to find dead spots, pressure and a live raw view |
| Buttons & Hinge | Every button and the lid switch, sampled about 1000 times a frame to catch worn, bouncing or stuck switches |
| Display | Colours, bars, gradients, checkerboard, edges and grid for dead or stuck pixels, and a backlight test |
| Audio | Left and right speaker tones, a frequency sweep and a microphone test |
| Cameras (DSi mode) | Live preview from both cameras with frame rate, black picture and dead line checks |
| Wi-Fi Scan | Nearby networks with signal, channel and security, and the least crowded channel |
| Network Test | Connects with your saved Wi-Fi settings, then tests DHCP, the router, DNS, internet servers, web access, captive portals and download speed |
| Setup Check | TWiLight edition: `_nds/TWiLightMenu`, settings, nds-bootstrap, BOOT.NDS, Unlaunch, hiyaCFW and a NAND backup. Flashcart edition: which card it is, its DLDI driver, its menu files and what works with it |
| Slot-1 / Slot-2 | Game card slot state, the DLDI driver and any GBA cartridge |
| More Tests | Clock accuracy, the automatic speaker and mic test, a burn-in test and a hinge cable test |
| System Info | Eleven pages: Console (model, motherboard revision, system version), CPU & Memory, Firmware & User, Wi-Fi, Power, Clock, Storage, NAND, Slots, Registers and Software. L and R change the page |
| Generate Full Report | Runs every automatic check and saves the report |
| Send Device Diagnostics Info, Send Feedback, Check for Updates | See [Diagnostics, feedback and updates](#diagnostics-feedback-and-updates) |
| Settings | Privacy mode, diagnostics (where your data goes, view it, delete it), colours, the plain-words view and NAND check options |

Some things cannot be read on these consoles. The DSi reports battery only as a few levels, not
a percentage. DS mode cannot see the DSi's NAND, SD slot, cameras or WPA2. The DS firmware does
not count charge cycles. When something can't be read, DS Medic says so on the page.

## Repair Mode

When the checks find something DS Medic can fix, it offers Repair Mode. You can also open it from
the main menu, or press X on the results. Each problem is listed as a **FIX** (DS Medic can repair
it) or a **TIP** (advice for things it cannot fix by itself). For a tip, **Search online** shows a
QR code that looks the problem up on your phone.

| Problem found | What the repair does |
|---|---|
| SD card or flashcart: the two FAT copies differ | Checks the card through each copy, keeps the more consistent one and copies it over the other |
| SD card or flashcart: not safely removed ("dirty" flag) | Checks the whole file system first, and clears the flag only if there are no errors |
| SD card (FAT32): FSInfo sector damaged | Counts the free space and writes a new FSInfo sector |
| SD card (FAT32): backup boot sector differs | Copies the boot sector in use over the backup |
| SD card or flashcart: lost clusters | Frees space that belongs to no file, in both FAT copies |
| SD card or flashcart: macOS junk files (`._*`, `.Trashes`...) | Moves them to `DSMedic/Junk` with a list of where each one was. Nothing is deleted |
| A missing or damaged file, such as nds-bootstrap | Downloads a new copy from the DS Medic server and checks it. The old file is kept as `.bak`. For TWiLight Menu++, a QR code opens its download page |
| NAND: FAT copies differ (main or photo partition) | Same as on the card |
| NAND: `TWLCFG0.dat` or `TWLCFG1.dat` blank or missing | Rebuilds it from its good twin (the DSi keeps its settings twice) |
| Firmware: one user settings copy damaged | Rewrites it from the good copy. The firmware code is never touched |
| Clock reset or wrong | A date and time editor. The clock is written, read back and checked to be ticking |
| Stuck pixels (from the Display test) | The **Stuck Pixel Fixer** flashes colours over the whole screen or a small square for 5 to 30 minutes |

How a repair runs:

1. DS Medic shows the error and exactly what it would change. Nothing is written yet.
2. A warning appears. For the NAND and the firmware it says that **DS Medic is not responsible**
   for damage. You accept by holding L and R and pressing A. A charged battery is needed.
3. NAND repairs need a NAND backup. DS Medic finds one on the card or makes one
   (`DSMedic/nand_backup.bin`, read back and checked). Firmware repairs save
   `DSMedic/firmware_backup.bin` first.
4. **Boot protection**: from TWiLight Menu++, DS Medic can set itself to start automatically
   while a NAND repair runs. After a power cut, the console goes straight back to DS Medic,
   which undoes the repair. Elsewhere it recommends Unlaunch.
5. The original sectors are saved in an undo journal. Each sector is then written and read back.
   **If a write fails, everything is put back** and DS Medic tells you so.
6. The file system is checked again. If that check fails, the repair is undone.
7. Every repair is listed in the report and in `DSMedic/repair_log.txt`.

DS Medic never writes outside the two FAT partitions of the NAND, never changes or deletes your
own files, and does not repair the NAND in DS mode or on a 3DS. It cannot fix failing hardware.
For that it explains what to do instead.

## Install Tools

Install Tools gets these from the DS Medic server, over the console's saved Wi-Fi settings:

| On the card, ready to use | As a QR code for your phone |
|---|---|
| nds-bootstrap (release and homebrew), GodMode9i, Safe NAND Manager | TWiLight Menu++, the guides for Unlaunch and Memory Pit, Pico Launcher and Pico Loader (DSpico) |

The files are official releases of each project, and the list comes encrypted from the server. DS
Medic checks the size and SHA-1 of every file before it is used. A damaged or swapped file is never
installed.

A tool that changes the NAND gets the strongest warning, accepted with L+R+A, and DS Medic offers a
NAND backup first. DS Medic never runs such a tool itself: you start it afterwards, knowing what it
does. A tool that does not suit your console or card says why. For example, a flashcart in DS mode
cannot install Unlaunch.

## Diagnostics, feedback and updates

**Diagnostics.** At the first start DS Medic asks: *"This app will collect basic diagnostic data
to help improve our app."* Choose OK or Opt out. After a test it asks *"Upload info? (this won't be
shared)"*. The **SELECT** button below the main menu sends device diagnostics info at any time.

* **Sent, only when you choose:** test results, scores and errors; the model, system version and
  serial number; a random device ID.
* **Never sent:** Wi-Fi names, passwords, IP or MAC addresses; your nickname, birthday or message;
  your games, saves, photos or files.
* **Where it goes:** encrypted to the [DS Medic server](#the-ds-medic-server), where only the people
  who run DS Medic can read it. It is deleted after 180 days.
* **Your data is never shared or used against you.**

You are in control in **Settings > Diagnostics**: turn it off, see where your data goes, view
everything a report holds, or choose **Delete my data** to delete every report your console sent. You
can also show a summary as a QR code instead of sending anything. When the server can't be reached, a
report waits on the card and goes with the next one you send.

<p align="center">
  <img src="docs/screenshots/09_diagnostics_choice.png" width="200" alt="The question at the first start">
  <img src="docs/screenshots/11_where_your_data_goes.png" width="200" alt="Where your data goes">
  <img src="docs/screenshots/12_delete_my_data.png" width="200" alt="Delete my data">
</p>

**Send Feedback.** Choose Report a problem, Suggest an idea, Something was confusing or Say what
you like. Then rate DS Medic (or skip that) and type your message on the touch screen. You read
it before it goes. Names, network names and serial numbers you type are hidden. If you agree,
it also says how each test you ran ended. The feedback goes encrypted to the DS Medic server. If
that does not work, a QR code opens it on your phone as a new issue on this GitHub page, or it is
saved on the card as `DSMedic/feedback/feedback_0001.txt`. Feedback carries no serial number or
device ID.

**Check for Updates** asks the DS Medic server for a newer version and shows what changed. It
downloads the file for your edition and checks its size and SHA-1. Only then does it replace
the copy you are running, and the old copy is kept as `.bak`. Once that is done, it tells the server
the new version and edition, which adds one to the download counter at the top of this page. When the
server can't be reached, a QR code opens the
[releases page](https://github.com/snakeyfr/DSMedic/releases) on your phone.

**If 1.3.0 or 1.3.1 says "The DS Medic server did not answer"**, your network probably uses IPv6,
which those versions do not handle well. Copy the new file to your card, just this once: version 1.3.2
fixes this, and later updates work from the app again. No computer at hand? On some networks this
helps: open Check for Updates, leave the DS open at *Update available* for 6 minutes, and then choose
Update.

## The DS Medic server

DS Medic has its own server, and its address is built into the app. You have nothing to set up, and
DS Medic only talks to it when you choose something that needs it.

* **It is encrypted.** A DS cannot open `https://` pages, so DS Medic encrypts everything it sends by
  itself, for this server only. Others on the network can see that a console talks to the server and
  which tools or updates it downloads, but not what it sends.
* **It keeps little.** Reports and feedback, for 180 days. Like any website, the server sees the
  internet address that connects, but it does not store it. For the download counter it keeps
  numbers, and nothing about who downloads. Its
  [privacy page](https://dsmedic.excellent-lavender.workers.dev/privacy) says the same in full.
* **It is open.** The code is in [`server/`](server/README.md), with a description of
  [how the two talk](server/PROTOCOL.md). It holds no keys or passwords.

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
| `GET update.txt`, `update/<file>` | Check for Updates. Make it from a release with `tools/make_update.py --zip DSMedic_v1.3.2.zip` |

It logs no IP addresses and no feedback text. If others use your server, keep its data private: DS
Medic promises its users that their data is never shared or used against them.

## Safety and privacy

* The checks only read. The NAND is opened read-only and the firmware chip is not written,
  except by a repair you start in Repair Mode and confirm.
* DS Medic only writes inside its own `DSMedic/` folder on the card, plus the files that Install
  Tools, Check for Updates and file repairs put in place after you confirm.
* **Privacy mode** is on at every start. It hides serial numbers, MAC and IP addresses, network
  names, and your nickname and message in results and reports. Only the list you see during a Wi-Fi
  scan has the names of the networks. Show IDs in System Info shows everything until you hide it
  again or leave DS Medic. The DSi's console ID never appears in reports, on screen or in
  diagnostics. The only place DS Medic writes it is the footer of the NAND backup, because NAND
  tools need it to read the backup. Keep your NAND backup private.
* Nothing is sent anywhere unless you choose to. What you send goes encrypted to the
  [DS Medic server](#the-ds-medic-server), and you can delete your reports there from the console.

## FAQ

**Can DS Medic brick my console?** The checks only read. Repairs that write to the NAND or the
firmware need a backup, a charged battery and your L+R+A confirmation, and they are undone if
anything fails. Still, writing to the NAND always carries some risk. That is why DS Medic warns
you and why its repairs are optional.

**Why does my DSi get the Basic Health Check?** It is running in DS mode, where no app can reach the
NAND, the SD card slot or the cameras. Start `DSMedic_TWL.nds` from TWiLight Menu++ or Unlaunch for
the full check.

**Which flashcarts work?** On a DS or DS Lite, more than 40: R4, Acekard, DSTT, DSpico, SuperCard,
EZ-Flash and others. On a DSi, DSi XL, 3DS or 2DS, `DSMedic_Flashcart.nds` is only compatible with
the DSpico. With any other card, use TWiLight Menu++ on the SD card of the console.

**Does it work on a 3DS?** Yes, in DSi mode from TWiLight Menu++. The NAND check is skipped
because the 3DS NAND is different.

**Which motherboard do I have?** See System Info > Console. DS Medic reads clues such as the
serial number, the Wi-Fi module and the NAND chip's date, and says how sure it is. The small DSi
has two boards, the DSi XL has one:

| Console | Board | Main chip | Wi-Fi module | Made |
| --- | --- | --- | --- | --- |
| DSi, first board | C/TWL-CPU-01 | CPU TWL | DWM-W015 | 2008 to early 2009 |
| DSi, second board ("RevA") | C/TWL-CPU-10 | CPU TWL A | DWM-W024 | late 2009 and after |
| DSi XL | C/UTL-CPU-01 | CPU TWL A | DWM-W024 | late 2009 and after |

The two DSi boards have the same speed and memory. The board's name is printed on the green board
inside, near the battery and the game slot. More on [DSiBrew](https://dsibrew.org/wiki/Hardware).

**Do I need a server?** No. DS Medic has [its own](#the-ds-medic-server), and everything online just
works.

**Where do my reports go?** Only to the DS Medic server, only when you say so, and encrypted. They
are deleted after 180 days, or at once with **Settings > Diagnostics > Delete my data**. Versions
before 1.3.0 had no server built in, so with them reports stayed on the card.

**Why does the server's address start with `http://`?** The DS cannot use `https://`. DS Medic does
the encryption itself, so your data is protected all the same.

## Made with the help of AI

DS Medic says so openly, so that you can decide for yourself. Claude, an AI assistant, helped write
the app, its tests, its texts and the website, and the
[list of changes](https://github.com/snakeyfr/DSMedic/commits/main) names it wherever it did.

* **It is really well tested.** More than 11,000 automatic checks run before a version comes out: on a
  computer, on simulated consoles, and with the real files in an emulator. The tests of the repairs cut
  the power at every single write. [Testing](#testing) has the details, and you can run them yourself.
* **The checks only read.** They never write to the NAND or the firmware. A repair does, but only after
  you confirm it. For the NAND it needs a backup first, and it is undone if a write fails.
* **It is honest about its limits.** The repairs of the NAND have only been tested on simulated
  consoles so far, so keep that backup.
* **There is no AI inside DS Medic.** Its results come from fixed rules that anybody can read here.

You would rather not use software that AI helped to make? That is fine. If it gets something wrong on
your console, please [say so](CONTRIBUTING.md). The
[website](https://dsmedic.excellent-lavender.workers.dev/ai) has a short answer to link to.

## Building

Needs the [BlocksDS](https://blocksds.skylyrac.net/) SDK (with the Wonderful toolchain) and
Python 3.

    make            # both editions: build/DSMedic_TWL.nds and build/DSMedic_Flashcart.nds
    make twl        # or one of them
    make pico       # the Flashcart edition
    make dist       # the release zip, with screenshots, sample reports and test results

A fork that publishes its own builds should change `DM_PROJECT_URL` in `src/core/common/dm_common.h`,
because the QR codes for releases and feedback open that page. It should also use a
[server of its own](server/README.md): set `SERVER` and `SERVER_KEY` at the top of the `Makefile`, or
build with `make SERVER=http://.../ SERVER_KEY=...`.

## Testing

`make check-all` runs all of these:

* `make test`: **unit tests** of the core (NAND, FAT and exFAT parsing, firmware, scoring, the
  report, battery, touch and button analysis, the repairs and their undo journal, diagnostics,
  encryption, updates, feedback...) on disk images made by `tests/tools/`, built with AddressSanitizer
  and UndefinedBehaviorSanitizer. The repair tests cut the power at every single write, make writes
  fail or store wrong data, and check that the disk ends up either repaired or exactly as it was.
  109 test cases, 5535 checks. It also checks that the DS font has every character in the app's texts.
* `make sim`: the **UI simulator** runs the real app code on a PC against simulated consoles
  (DSi, DSi XL, DSi in DS mode, DS Lite, original DS, 3DS) with a scripted user who presses
  buttons, taps, drags, types on the keyboard, closes the lid and makes noise. It injects faults
  (a stopped clock, bad firmware CRCs, a damaged NAND, a bad digitizer, a dead camera or mic, no
  Wi-Fi, a captive portal, a worn battery, a blocked or silent server, damaged downloads...)
  and checks the verdicts, the saved reports, what is sent, privacy masking, and text that does
  not fit. 115 scenarios, 1758 checks.
* `make server-test`: the **server's own tests** in Cloudflare's runtime (64 tests), and then the
  app's real code with the real server code. Something in between listens, changes messages and sends
  them again. 11 scenarios, 213 checks. Needs Node.js 22 or later.
* `make emu`: the **emulator tests** boot the real `.nds` files in
  [melonDS](https://melonds.kuribo64.net/) (DS mode on an emulated DS Lite, with a DLDI SD card)
  and drive them with the same scripted user. They check the screens reached, the files the ROM
  wrote, `fsck.fat` on the card afterwards, timings and privacy, including Repair Mode on
  damaged cards, firmware and clock, and Send Feedback typed with the stylus.
  `tests/emu/build_melonds.sh` fetches and builds the melonDS core. 11 scenarios, 336 checks.
* `make emu-dsi`: the same **in DSi mode**, on a made-up DSi. No file of a real console is needed:
  melonDS has free boot ROMs, and the NAND is made and encrypted by `tests/tools/`. The health check,
  the cameras, the DSi's SD card and Wi-Fi, a NAND backup and a NAND repair, also with the POWER button
  pressed and with the power failing in the middle of it. After each run the NAND is compared with the
  one before, sector by sector. 8 scenarios, 175 checks.
* `make emu-online`: the real `.nds` files **go online** in melonDS, through the DS's own Wi-Fi code
  and an access point on the PC, to the real server code: reports, Delete my data, Install Tools,
  the fixes list, updates and feedback, one after the other. The connection breaks, nobody
  answers or a filter answers instead, and no report may get lost. One of the networks is a home
  network with IPv6 and a slow router. 10 scenarios, 134 checks. Needs Node.js too.
* `make armtest`: the unit tests that need no disk images, **on the DS's own processor** in melonDS,
  with the time and memory that the encryption takes there. 57 test cases, 3609 checks.

Screenshots on this page come from these test runs (`tools/make_doc_shots.py`). The serial
numbers and addresses in them are made up.

## Licence

MIT, see `LICENSE`. The fonts are X11 misc-fixed (public domain). Nintendo DS, DSi and 3DS are
trademarks of Nintendo. DS Medic is not made or endorsed by Nintendo.
