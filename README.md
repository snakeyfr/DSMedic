# DS Medic

![DS Medic](assets/logo_preview.png)

A system health checker for the Nintendo DSi, DS and DS Lite, inspired by
[WiiMedic](https://wiibrew.org/wiki/WiiMedic) on the Wii. It checks the NAND, the SD card or
flashcart, the firmware, battery, clock, memory, touch screen, buttons, screens, speakers, mic,
cameras and Wi-Fi, gives every part a score out of 100, and saves a report you can post when
asking for help.

Version 1.0.0. Built with BlocksDS (libnds, DSWiFi).

## Editions

| File | For | What you get |
|---|---|---|
| `DSMedic_TWL.nds` | TWiLight Menu++ (or Unlaunch) on a DSi / 3DS | The full check in DSi mode: NAND, SD card, cameras, WPA2 Wi-Fi and everything else |
| `DSMedic_Pico.nds` | The DSpico flashcart (Pico Launcher) | On a DS or DS Lite: the **Basic Health Check**, a stripped-down check for consoles without NAND, SD slot or cameras, plus every test that applies to them |

Both files work on every model: the edition only changes the Setup Check (TWiLight Menu++
files or DSpico files) and the wording. DS Medic detects the console and picks the right
checks:

* **DSi / DSi XL in DSi mode**: the full check.
* **3DS / 2DS in DSi mode** (TWiLight Menu++): the full check except the NAND, which has a
  different layout on the 3DS; DS Medic only identifies it.
* **DS, DS Lite** (and iQue models): the Basic Health Check.
* **DSi or 3DS in DS mode** (a flashcart started in DS mode): the Basic Health Check, with a
  note that the DSi features cannot be reached in DS mode.

## Installing

**DSpico.** Copy `DSMedic_Pico.nds` to the DSpico's micro-SD card and start it from
Pico Launcher. On a DS or DS Lite you get the Basic Health Check. On a DSi or 3DS you get the
full check only if Pico Loader starts DS Medic in DSi mode; otherwise it runs in DS mode and
uses the Basic Health Check.

**TWiLight Menu++.** Copy `DSMedic_TWL.nds` to the SD card, for example to `sd:/roms/nds/`,
and start it from TWiLight Menu++. It has a DSi-enhanced header, so it normally starts in DSi
mode. If you see the "Basic Health Check" notice on a DSi, open the game settings for
DS Medic in TWiLight Menu++ and set it to run in DSi mode. You can also start it from Unlaunch.

**Reports** are saved to `DSMedic/DSMedic_Report.txt` on the card (SD or flashcart).

## What it checks

| Menu | What it does |
|---|---|
| Quick Health Check / Basic Health Check | Runs the automatic checks and shows an overall score (EXCELLENT / GOOD / FAIR / POOR / CRITICAL) |
| NAND Health (DSi mode) | Reads the internal NAND, read-only: eMMC size and identity, partition table, both FATs, essential system files, installed titles (system titles are SHA-1 checked; DSiWare too in the thorough Full Report, which also walks the file system for lost or cross-linked files), free space, Unlaunch and other bricking risks |
| SD Card / Flashcart Storage | Partition table and alignment, FAT12/16/32 and exFAT, cluster size advice (nds-bootstrap wants FAT32 with 32 KB clusters), backup boot sector, both FAT copies, free space, dirty flags, the card's identity (CID, DSi SD slot) and, in the thorough Full Report, a walk of every folder for lost or cross-linked files |
| Storage Speed Test | Writes, verifies and reads back a temporary file for real read/write speed, then deletes it |
| Firmware & Settings | Firmware header, both user-settings copies and their CRCs, Wi-Fi calibration block, WFC connection slots, touch calibration, the flash chip and its status |
| Battery & Power | Battery level and charger, power chip registers, power LED, and a **battery runtime test**: leave it running from a full charge until the console switches off, and the next start estimates the battery's health compared with a new one |
| Clock (RTC) | Valid date, 12/24 h mode, that the clock ticks at the right speed, power-loss and low-voltage flags |
| Memory Test | All free main RAM and the spare video RAM banks with several patterns (the Quick Health Check tests 1 MB) |
| Touch Screen | Digitizer suite: accuracy on 9 targets, steadiness while held, straight horizontal and vertical lines (finds dead strips), paint to find dead spots, pressure (DS mode) and a live raw view |
| Buttons & Hinge | Every button and the lid switch, sampled about 1000 times a frame to catch worn, bouncing switches and stuck keys |
| Display | Solid colours, colour bars, gradients, checkerboard, edges and grid for dead or stuck pixels, plus a backlight test of every level |
| Audio | Left and right speaker tones, a frequency sweep and a microphone level test |
| Cameras (DSi mode) | Live preview from both cameras with frame-rate, black-picture and dead-line checks |
| Wi-Fi Scan | Nearby networks with signal, channel and security (WPA2 shows only in DSi mode), and the least crowded channel |
| Network Test | Connects with your saved Wi-Fi settings, then tests DHCP, the router, DNS, internet servers, web access, captive portals and download speed |
| Setup Check | TWiLight edition: `_nds/TWiLightMenu`, settings, nds-bootstrap, BOOT.NDS, Unlaunch, hiyaCFW and a NAND backup (DSi only). DSpico edition: Pico Launcher, Pico Loader files, patch and save lists, `biosnds7.rom`, themes, the DLDI driver |
| Slot-1 / Slot-2 | Game card slot state, the DLDI driver and any GBA cartridge |
| System Info | Eleven pages with every detail DS Medic can read: Console, CPU & Memory, Firmware & User, Wi-Fi, Power, Clock, Storage, NAND, Slots, Registers, Software. L/R changes page |
| Generate Full Report | Runs every automatic check and saves the report |
| Settings | Privacy mode for reports, NAND check options |

Some things cannot be read on these consoles. The DSi has no battery percentage (only a few
levels), DS mode cannot see the DSi's NAND, SD slot, cameras or WPA2, and the DS's own
firmware does not record charge cycles. DS Medic says so on the page instead of guessing.

## Safety and privacy

* The NAND is opened **read-only** (write protection on) and never written. The firmware
  chip is never written.
* DS Medic only writes its own folder `DSMedic/` on the card: reports, the battery log and the
  speed-test file, which is deleted after the test.
* **Privacy mode** (on by default) hides serial numbers, MAC and IP addresses, network names,
  your nickname and message in reports. The DSi's console ID never leaves the ARM7; reports
  only say whether it is present.

## Building

Needs the [BlocksDS](https://blocksds.skylyrac.net/) SDK (with the Wonderful toolchain) and
Python 3.

    make            # both editions: build/DSMedic_TWL.nds and build/DSMedic_Pico.nds
    make twl        # or one of them
    make pico

## Testing

There are three test layers:

* `make test`: **unit tests** of the core (NAND, FAT and exFAT parsing, firmware, scoring,
  report, battery, touch and button analysis...) on disk images made by `tests/tools/`,
  built with AddressSanitizer and UndefinedBehaviorSanitizer. 36 test cases, 947 checks.
* `make sim`: the **UI simulator** runs the real application code on the PC against simulated
  consoles (DSi, DSi in DS mode, DS Lite, original DS, 3DS) with a scripted user who presses
  buttons, taps and drags the stylus, closes the lid and makes noise. It injects faults (stopped
  clock, bad firmware CRC, damaged NAND, offset or dead digitizer, dead camera or mic, no
  Wi-Fi, no DHCP, captive portal, worn battery...) and checks the verdicts, the saved reports,
  the privacy masking, text that does not fit the screen and missing glyphs. 23 scenarios,
  254 checks.
* `make emu`: the **emulator tests** boot the real `.nds` files in
  [melonDS](https://melonds.kuribo64.net/) (DS mode on an emulated DS Lite, with a DLDI SD card)
  and drive them with the same scripted user. They check the screens reached, the report the
  ROM wrote to the card, `fsck.fat` on the card afterwards, timings and privacy.
  `tests/emu/build_melonds.sh` fetches and builds the melonDS core (needs git and cmake).
  6 scenarios, 208 checks.

DSi mode cannot run in the emulator tests: melonDS needs dumps of a console's own DSi BIOS and
NAND for it. DSi mode is covered by the simulator.

## Licence

MIT, see `LICENSE`. The fonts are X11 misc-fixed (public domain).
