# The tests

A health check that is wrong is worse than none, and a repair must never make things worse. So most of the work on
DS Medic goes into these tests. All of them run on a PC, without a console, and `make check-all` runs them one after
the other. The last three are not part of it: they go on for as long as you let them.

| Command | What it does | Needs |
| --- | --- | --- |
| `make test` | **Unit tests** of `src/core`: every check, every repair, encryption, lists, reports. Then the project's files: do all links lead somewhere, and are the fonts, icons and fixes that are built in the ones from their sources? | gcc, Python 3, dosfstools, mtools |
| `make sim` | **Simulator**: the whole app on pretend consoles, with a script as its user | the same |
| `make sim-lang` | The same in French, German, Italian and Spanish: does every text fit? | the same |
| `make server-test` | The **server's** own tests, then the app's real code against the real server code | Node.js 22 or later |
| `make emu` | The real `.nds` files in the emulator [melonDS](https://melonds.kuribo64.net/), as on a DS Lite | BlocksDS, CMake, a C++ compiler |
| `make emu-dsi` | The same in **DSi mode**, with a NAND that is made up here: no file of a real console is needed | the same |
| `make emu-online` | The real files go **online** in the emulator, to the real server code on this PC | the same, and Node.js |
| `make armtest` | The unit tests that need no disk images, on the DS's own processor in the emulator | as for `make emu` |
| `make random` | **Random users**: they press and tap whatever comes along, each on another pretend console with other faults | as for `make sim` |
| `make emu-random` | The same with the real `.nds` files in the emulator. Slower: a user takes about a minute | as for `make emu` |
| `make fuzz` | **Broken data**: disks, lists, answers and files with random damage, made by [libFuzzer](https://llvm.org/docs/LibFuzzer.html) | clang with libFuzzer (on Ubuntu 24.04: `clang` and `libclang-rt-18-dev`) |

`make emu` and the ones after it fetch and build melonDS once, with [`tests/emu/build_melonds.sh`](emu/build_melonds.sh).
Nothing here talks to the real DS Medic server or counts as a download.

## What they look for

* **Repairs.** The power fails at every single write, one after the other. Writes fail or store wrong data. Each time the
  disk must end up either repaired or exactly as it was. In DSi mode, the NAND is compared with the one before, sector by
  sector.
* **Faults.** A stopped clock, wrong checksums, a damaged NAND, a dead camera, a fake card: each must be
  found, and a healthy console must get no warning.
* **Private things.** Every report and everything that is sent is searched for serial numbers, names, network names and
  addresses that must not be in it.
* **Trouble.** No memory left, a card that is full or write-protected, files that cannot be read: DS Medic must say so,
  and no result may look better than it is. The simulator does this with `--no-memory`, `--card-full`, `--card-locked` and
  `--fail-read`, for a scenario or for random users.
* **The network.** The connection breaks, nobody answers, or somebody in between changes messages or sends them again.
* **The screens.** No text may be cut off or lie over another one.
* **What nobody thought of.** Random users, broken data, and odd requests to the server
  ([odd.test.mjs](../server/test/odd.test.mjs)): nothing may crash, get stuck or damage the card. What they find becomes a
  test of its own.

Sanitizers (AddressSanitizer and UndefinedBehaviorSanitizer) watch the unit tests and the simulator for memory errors.

## Where things are

| Folder | What is in it |
| --- | --- |
| [`unit/`](unit) | Unit tests, one file for each module of `src/core`. [tt.h](unit/tt.h) has `CHECK` and its relatives |
| [`sim/scenarios/`](sim/scenarios) | What the simulator plays, by topic: consoles, card repairs, diagnostics, updates and so on |
| [`sim/`](sim) | What a scenario is made of: [harness.py](sim/harness.py), and [screens.py](sim/screens.py) with everything the pretend user can do |
| [`fuzz/`](fuzz) | What gets broken data, and [run.py](fuzz/run.py), which says how to try one input again |
| [`emu/`](emu) | The emulator tests, and in [`harness/`](emu/harness) the program that runs melonDS without a window |
| [`arm/`](arm) | The unit tests as an `.nds` file |
| [`server/test/`](../server/test) | The tests of the server and the website |
| [`tools/`](tools) | Makes the disk images and the made-up NAND, and checks the texts of the app and the links in the guides |

## One test alone

```bash
make -j4 build/host/unittest testimg && ./build/host/unittest clock
```

```bash
make -j4 build/host/dsmedic_sim_twl testimg && python3 tests/sim/run_scenarios.py build/host build/sim --only twl_dsi_quick
```

The simulator saves a picture of every screen that a scenario stops at, in `build/sim/<name>/`. That is the quickest way
to see a change on both screens.

## A new scenario

A script for the user, and what must be true afterwards. It goes into the file for its topic in
[`sim/scenarios/`](sim/scenarios). `screens.py` knows the way to every menu, so the script only names where it wants to go:

```python
@scenario("twl_example", "twl", "dsi", card_twl, args=["--rtc-stopped"], desc="A clock that stands still is found")
def _(s):
    s.boot().menu("clock").until("clock").shot("clock").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("clock", "FAIL")
```

A fix comes with a test that fails without it.
