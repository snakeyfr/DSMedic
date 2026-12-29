# A map of the code

For everybody who wants to look inside DS Medic: to change something, to check what it really does, or
to see how a DS works. The code is written to be read. Every file starts with a comment that says what
it is for, and the names say what things are. The longest file written by hand has about 650 lines.

There are three layers:

    src/app      the screens and menus: what the user sees and decides
      |
      +-- src/core    what is right and what is wrong on a console: plain C, no screens, no DS libraries
      |
      +-- src/plat    the hardware. plat.h lists what the app needs from it, and it exists twice:
            ds/       the real one, with the DS libraries (libnds and DSWiFi)
            sim/      a pretend console on a PC, for the tests

[`arm7/`](../arm7/source/main.c) is the small program for the DS's second processor, which the battery,
the clock and the firmware chip are connected to.

`src/third_party` has code by others, unchanged: [Monocypher](third_party/monocypher/README.md) (encryption),
[QR Code generator](third_party/qrcodegen/README.md), [puff](third_party/puff/README.md) (unpacking) and
[KISS FFT](third_party/kissfft/README.md) (the live spectrum). Each folder says where it comes from, and
[check_built_in.py](../tests/tools/check_built_in.py) compares them with it.

[SOURCES.md](../SOURCES.md) lists where the facts come from: for everything that DS Medic checks, the public
source, how it was tested, and what was not.

## Is it safe? Where to look

| Question | Look at |
| --- | --- |
| What can write to the NAND? | `nand_dec_write()` in [plat/ds/nand.c](plat/ds/nand.c), and nothing else. It refuses everything outside the two partitions with files. Only the repair engine uses it |
| How does a repair write? | [core/repair/repair.c](core/repair/repair.c): first a journal with the old contents, then sector by sector, each read back. A mistake puts everything back |
| What has to be true before that? | [app/repair/experimental.c](app/repair/experimental.c): the switch in Settings, the battery, a checked NAND backup |
| What can write to the firmware chip? | `plat_firmware_write()` in [plat/ds/hardware.c](plat/ds/hardware.c), only for [app/repair/repair_firmware.c](app/repair/repair_firmware.c): one block of 256 bytes, the damaged copy of the settings |
| What is sent to the server? | [app/online/diag_report.c](app/online/diag_report.c) says what goes into a report, [core/online/scrub.c](core/online/scrub.c) takes private things out. Every request goes through [app/online/server.c](app/online/server.c) |
| Who else does it connect to? | Only the Network Test does, when you start it: [app/tests/network_test.c](app/tests/network_test.c) has the list at the top |
| What does it write on the card? | Its own folder, `DSMedic`. Outside of it: tools, updates and repaired files that you agreed to ([app/online/install.c](app/online/install.c)), files moved away from where a Mac left them ([app/checks/junk_files.c](app/checks/junk_files.c)), TWiLight Menu++'s autorun setting during a NAND repair ([app/repair/bootguard.c](app/repair/bootguard.c)), and free space during the fake card test ([core/storage/capacity.c](core/storage/capacity.c)) |
| What if a download was changed on the way? | [core/online/download.c](core/online/download.c): it is checked before it replaces anything |
| Is there anything that cannot be read? | No. Two files are made by scripts: the fonts in `app/gen/assets.c` ([tools/gen_assets.py](../tools/gen_assets.py)) and the help list in `core/online/fixes_builtin.c` (from [tools/fixes.txt](../tools/fixes.txt)). The translations in [`lang/`](../lang) are packed while building |

[BUILDING.md](../BUILDING.md) says how to build the `.nds` files from this source and compare them with
the ones on the releases page.

## How a check works

The firmware check, as an example:

1. [app/checks/identify.c](app/checks/identify.c) reads the chip at the start, through
   `plat_firmware_read()`.
2. [core/console/firmware.c](core/console/firmware.c) makes sense of the bytes, and
   [firmware_check.c](core/console/firmware_check.c) says what is right and wrong with them. It writes lines into a
   `dm_section`: a title and lines with PASS, WARN or FAIL. Every check gives its result in this form
   ([core/results/report.h](core/results/report.h)).
3. [app/checks/checks.c](app/checks/checks.c) starts it, and [health_check.c](app/checks/health_check.c) runs one check
   after the other.
4. [app/checks/results.c](app/checks/results.c) shows the list, [app/ui/facts.c](app/ui/facts.c) one result, and
   [core/results/reportfile.c](core/results/reportfile.c) writes them into the report on the card.
5. [app/repair/repair_list.c](app/repair/repair_list.c) turns what was found into repairs and tips.

## src/app: the screens

[app.h](app/app.h) has what the screens share. [app.c](app/app.c) is where DS Medic starts. [catalog.c](app/catalog.c) is
the list of all checks and tests: what each is called, what it does, which console it needs and what starts it. The tabs,
the results and the Full Check-Up go by it, so a new test only needs a line there.

| Folder | What is in it |
| --- | --- |
| [`ui/`](app/ui) | Drawing and everything that looks the same on every screen: tiles, lists, questions, results, long texts, the keyboard. [page.h](app/ui/page.h) has the parts that a screen is made of, [look.c](app/ui/look.c) the colours |
| [`tabs/`](app/tabs) | The five tabs: Check, Tests, Fix (in `repair/`), Info and More |
| [`menus/`](app/menus) | Settings, languages, About and what is new |
| [`checks/`](app/checks) | The checks that run by themselves, their results, System Info |
| [`tests/`](app/tests) | The tests that need you: touch, buttons, display, sound, cameras, battery, Wi-Fi |
| [`repair/`](app/repair) | Repair Mode, NAND backups, saving photos. [repairmode.h](app/repair/repairmode.h) has the steps that every repair takes |
| [`online/`](app/online) | Wi-Fi, the DS Medic server, reports, feedback, updates, tools, asking to be a tester |
| [`gen/`](app/gen) | Fonts, pictograms and pictures, made by [tools/gen_assets.py](../tools/gen_assets.py) |

## src/core: right and wrong

It knows nothing about screens or DS libraries, so all of it is tested on a PC.

| Folder | What is in it |
| --- | --- |
| [`console/`](core/console) | Which console and board it is, the firmware chip, battery, clock, cartridges, flashcarts |
| [`storage/`](core/storage) | The memory card and FAT file systems: reading and checking them, speed, fake cards |
| [`nand/`](core/nand) | The DSi's internal storage: its files and titles, backups, photos |
| [`repair/`](core/repair) | The repair engine with its undo journal, and the repairs of file systems |
| [`tests/`](core/tests) | What the results of the tests mean: touch, buttons, sound, memory, battery, game card |
| [`online/`](core/online) | What is sent and received: reports, encryption, lists, downloads |
| [`results/`](core/results) | A result, the report, the history, results in plain words |
| [`common/`](core/common) | Small helpers, checksums, settings, languages |

## src/plat: the hardware

[plat.h](plat/plat.h) lists every function that the app needs from the console. [`plat/ds`](plat/ds) does it on a real
one. [`plat/sim`](plat/sim) does it on a PC, with disk images for the card and the NAND, made-up chips, and a script
that presses the buttons. So the tests run the same app that runs on your console.

## If you want to change something

* **A check:** what is right and wrong goes into `src/core`, with a test in [`tests/unit`](../tests/unit). Reading the
  hardware goes into `src/plat/ds`, and `src/plat/sim` gets a pretend version.
* **A screen:** a function in `src/app`. `plat_snapshot()` gives it the name that the tests wait for, and a scenario in
  [`tests/sim/scenarios`](../tests/sim/scenarios) goes there and looks at it.
* **A tip in Repair Mode:** [tools/fixes.txt](../tools/fixes.txt), then `make fixes`.
* **A text:** whole sentences, in English. Then run `make lang`, which adds it to the files in [`lang/`](../lang/README.md).

[tests/README.md](../tests/README.md) says how the tests work and how to run one of them.
[CONTRIBUTING.md](../CONTRIBUTING.md) says what a change should come with.
