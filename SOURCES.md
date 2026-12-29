# Sources

What DS Medic says about a console, where that comes from, how it was checked, and what was not. The files under
`src/` name the same sources next to the code that uses them.

If something here is wrong, or you know a better source, please [open an issue](https://github.com/snakeyfr/DSMedic/issues).

Three things to know first:

* "Tested in the simulator" means the app's own code on a PC with made-up chips and disk images
  ([tests/sim](tests/sim)). "Tested in the emulator" means the released `.nds` files in melonDS ([tests/emu](tests/emu)).
  Neither is a real console.
* Confirmed on real consoles so far: the app starts on a DSi and sends a report over Wi-Fi, and updates were installed.
  A whole health check of a DSi with version 1.4.1 came in as a bug report. The block check of version 1.5.0 and
  everything that is new in 2.0 have not run on a real console yet.
  **The repairs that write to the NAND, to the card's file system and to the firmware chip have not been tried on a
  real console.** That is why they are off until you turn on Settings > Experimental tools.
* A result says what was measured or read. DS Medic gives no scores. The one number in percent, the block health of a
  DSi's NAND, is a plain count: 100% less 1% for each bad block.

## Console, motherboard, date

| What it shows | Source | How it was checked |
| --- | --- | --- |
| DS, DS Lite, DSi, 3DS | [GBATEK](https://problemkaputt.de/gbatek.htm), "DS Firmware Header" (console type); DS-Homebrew's [dsbf_dump](https://github.com/DS-Homebrew/dsbf_dump) and [GodMode9i](https://github.com/DS-Homebrew/GodMode9i/blob/master/arm9/source/consoleDetection.h) | Unit tests with a made-up header for each type |
| DSi motherboard: C/TWL-CPU-01, C/TWL-CPU-10, C/UTL-CPU-01 | The main chip's own number: [GBATEK, console IDs](https://problemkaputt.de/gbatek-dsi-console-ids.htm), [DSiBrew, Hardware](https://dsibrew.org/wiki/Hardware) | Compared with a [public list of 121 consoles](https://nands.randommeaninglesscharacters.com/) and with photos of opened ones ([1](https://makingstudio.blog/2016/09/15/nintendo-dsi-teardown/), [2](https://www.ifixit.com/Teardown/Nintendo+DSi+Teardown/714), [3](https://randommeaninglesscharacters.com/dsidev/release/proto-factory.html)). None of them contradicts it |
| Made (DSi) | The console's own factory log, `/sys/log/product.log`: the date of the final test | 72 of 74 retail consoles in that list have a valid date there |
| Model numbers | [3dbrew, Serials](https://www.3dbrew.org/wiki/Serials) | |
| Region, serial number, system version | GBATEK, "DSi SD/MMC Firmware Misc Files" (`HWINFO_S.dat`) and the version data title | Tested in the emulator |

Not certain: the motherboard. Only the name printed on the board is. DS Medic therefore says "Likely" at best, and "not
sure" when a DSi does not tell its main chip's number and was made in the months when both boards were in use. Versions
up to 1.3.2 went by the Wi-Fi card, which is a separate part, and named some boards wrongly.

## Battery and power

| What it shows | Source | How it was checked |
| --- | --- | --- |
| "OK" or "low" on a DS, bars on a DSi | GBATEK, "DS Power Management Device" and "DSi I2C Device 4Ah (BPTWL chip)"; `getBatteryLevel()` in [libnds](https://github.com/blocksds/libnds) | Unit tests for every step, some of them in the emulator |
| "The power light turns red at around 30%" | Nintendo: [DS](https://en-americas-support.nintendo.com/app/answers/detail/a_id/4045), [DSi](https://en-americas-support.nintendo.com/app/answers/detail/a_id/3833) | |
| Battery Test: hours from full to low and to off, next to a new battery's | Nintendo's hours: [DS, DS Lite](https://en-americas-support.nintendo.com/app/answers/detail/a_id/7464), [DSi, DSi XL](https://en-americas-support.nintendo.com/app/answers/detail/a_id/3833), [3DS family](https://en-americas-support.nintendo.com/app/answers/detail/a_id/385) | The clock and the log in the simulator and the emulator |

Not possible: a quick answer on how worn a battery is. No chip in these consoles reports a voltage or a current, only
the steps above. Up to version 1.3.2 DS Medic had such a quick test. A developer who read the code pointed out that it
was guesswork, so it is gone. What is left is the slow way: charge the battery fully, let the console run until it
switches off, and compare the hours. They depend on the brightness and on what runs, so a small difference means little.

## NAND (DSi)

| What it checks | Source | How it was checked |
| --- | --- | --- |
| Partitions, encryption, file system | GBATEK, "DSi SD/MMC Partition Table", "DSi SD/MMC Filesystem"; [DSiBrew, Bootloader](https://dsibrew.org/wiki/Stage2) | See below |
| Bad blocks | [JESD84-A43](https://community.nxp.com/pwmxy87654/attachments/pwmxy87654/lpc/27039/1/JESD84-A43.pdf), the MMC standard: "Block read", "Card status"; GBATEK, "DSi SD/MMC Internal NAND Layout"; Linux, [drivers/mmc/core/block.c](https://github.com/torvalds/linux/blob/master/drivers/mmc/core/block.c) | In the emulator, with and without bad blocks. Its chip fails the way the standard says. Not on a real DSi with bad blocks yet. See below |
| `/sys/cert.sys` | GBATEK, "DSi SD/MMC Firmware dev.kp and cert.sys Certificate Files"; [WiiBrew, Certificate chain](https://wiibrew.org/wiki/Certificate_chain) | Unit tests with made-up certificates; see below |
| System files, settings files, titles, tickets | GBATEK, "DSi SD/MMC Files", "DSi SD/MMC DSiware Files"; [DSiBrew, Title metadata](https://dsibrew.org/wiki/TMD) | See below |
| Unlaunch and homebrew titles | [Unlaunch](https://problemkaputt.de/unlaunch.htm), the source of the [newer installer](https://github.com/edo9300/unlaunch-installer), [NAND Title Manager](https://github.com/Epicpkmn11/NTM), [dsi.cfw.guide](https://dsi.cfw.guide/) | 20 kinds of installs, see below |
| A NAND backup on the card | GBATEK, "DSi SD/MMC Images" (the no$gba footer); [dsi.cfw.guide](https://dsi.cfw.guide/dumping-nand.html) | Byte for byte in the emulator |

Which damage matters was not taken from a book. About 40 kinds of damage were made in copies of a NAND, one at a time, and
Nintendo's own System Menu (1.4.2, US) was started from each copy in an emulator. DS Medic calls a problem what kept that
menu, or a part of it, from working. The same was done with the ways to install Unlaunch: up to version 1.3.2 DS Medic
took the newer installer's files for damage.

Up to version 1.4.1, DS Medic called `/sys/cert.sys` damaged on a DSi that works
([issue 1](https://github.com/snakeyfr/DSMedic/issues/1)). It expected the certificates of a new console, but a DSi that was
used with the DSi Shop has more of them. The System Menu was started with changed copies of the file, too: it needs
two of the certificates, CA00000001 and CP00000007, and starts with any order and any number of others.

### Bad blocks

Flash memory wears out block by block, and some blocks are bad from the factory on. For a chip of the DSi's size, 256 MB,
Samsung allows up to 40 of 2,048 ([K9F2G08U0C data sheet](https://community.nxp.com/pwmxy87654/attachments/pwmxy87654/imx-processors/109385/2/K9F2G08U0C.pdf),
"Valid Block"). So a few bad blocks are normal, but **a DSi cannot show those**. Its flash memory sits in one chip with a controller
of its own, which puts a spare block in the place of a bad one and does not tell the console: 240 of the 256 MB are for data, and
the rest is there for this ([DSiBrew, NAND](https://dsibrew.org/wiki/NAND), and
[Kioxia on bad blocks](https://kioxia.com/content/dam/kioxia/en-us/business/memory/mlc-nand/asset/KIOXIA_Managed_Flash_BOS_P2_Understanding_Bad_Block_Management_Tech_Brief.pdf)
for chips of this kind). Newer chips can say how many spare blocks are used up. The ones in a DSi are too old for that.

What DS Medic counts are the blocks that the chip cannot give back any more. It reads all of them, 128 KB at a time. When
the chip cannot correct a block, it stops sending data and reports the error in its next answer. A block counts as bad when
that happens twice in a row for the same part of it. A bad block without a file on it does no harm: when something is written
there, the controller can take a spare one for it.

The console waits about a second for each part that does not come (2^24 clocks of the chip's bus: `SD_OPTION_DEFAULT_TIMINGS`
in libnds, "Timeout Notes" in GBATEK). So the other parts of a bad block are read only once, and only where something is stored,
and after 50 bad blocks DS Medic stops. In the emulator, that took under three minutes. The speed and the slowest block are
those of the blocks that came at the first try.

The DSi keeps two copies of each partition's file table. When the first one cannot be read, DS Medic looks the files up in
the second one and says so. The DSi's own menu uses the first one: it did not start when that was empty, and started when only
the second one was (see "Repairs").

How many of these matter? We found no source that says it for a DSi. So the line is our own, and a mild one: one or two are
called normal, and leave the block health at 98% or more. From three on there is a small warning, and the advice to make a
NAND backup and to see whether the number grows. When something is stored on a bad block, DS Medic says so in a line of its
own, because that cannot be read any more.

Nobody has tried this on a DSi with bad blocks yet. If you have one, please
[send your report](https://github.com/snakeyfr/DSMedic/issues).

### Repairs

The EXPERIMENTAL repairs were tried on copies of the same NAND, on December 24, 2026. The emulated DSi ran the real
`.nds` file with a DSi's own boot code, and the System Menu was started from each copy before and after the repair:

| Damage in the copy | After the repair |
| --- | --- |
| A settings file damaged, or one of the two missing (3 kinds) | Both files are the same and valid |
| Main partition: one entry wrong in the first or second file table (2 kinds) | Both tables are the same |
| Main partition: 6 sectors of the first or second file table full of garbage (2 kinds) | The NAND is as it was before the damage, byte for byte |
| Main partition: first or second file table empty (2 kinds) | The same |
| Photo partition: one byte of the second file table wrong, or its first table empty (2 kinds) | The same |
| Both settings files empty | No repair is offered, because there is nothing to copy from |

The System Menu looked the same as on the undamaged NAND after all 11 repairs. Two kinds of damage had kept it from
starting before: the first file table of the main partition empty, or full of garbage. One repair had a cost: where the
damage was a free block marked as used in the first table, it stays marked. That wastes 16 KB and does no harm.

The power was cut 7 times during these repairs, at the first write, in the middle and at the last one. DS Medic undid
the half-done repair at the next start each time, and the NAND was as before, byte for byte.

This is still an emulator. Nobody has tried these repairs on a damaged real console yet.

Not checked: other versions of the System Menu, and consoles from China and Korea. For these the rules follow the
documentation only.

What the DSi's own error screens mean, from GBATEK ("DSi SD/MMC Bootloader") and those tests:

| On the screen | It means |
| --- | --- |
| `Error: 1-2435-8325` | The partition table or a file that the DSi needs to start is damaged |
| `Error: 2-2435-8325` | The NAND could not be read, or the System Menu's program is damaged |
| `Error: 3-2435-8325` | The System Menu failed a check of its signature or contents (from GBATEK only) |
| "An error has occurred. Press and hold the Power Button…" | The System Menu started, but a system file or built-in title is missing or damaged |

## Memory card

| What it checks | Source | How it was checked |
| --- | --- | --- |
| FAT file systems | Microsoft's [FAT specification](https://academy.cba.mit.edu/classes/networking_communications/SD/FAT.pdf) | Compared with [fsck.fat](https://github.com/dosfstools/dosfstools) on damaged images |
| "Not safely removed", read errors noted by a computer | The same, and [Linux's FAT driver](https://github.com/torvalds/linux/blob/master/fs/fat/inode.c) | The same |
| exFAT and GPT cannot be read | libnds and Pico Loader build [FatFs](https://elm-chan.org/fsw/ff/) without either | In the simulator and unit tests |
| 32 KB clusters | [dsi.cfw.guide](https://dsi.cfw.guide/sd-card-setup.html) recommends them. No source says what smaller ones do, so DS Medic does not warn about them | |
| Fake cards | The kinds that [F3](https://github.com/AltraMayor/f3) knows | Unit tests for each kind, two of them in the simulator |
| Setup Check: which files belong where | [TWiLight Menu++](https://wiki.ds-homebrew.com/twilightmenu/installing-dsi), [Pico Launcher](https://github.com/LNH-team/pico-launcher), [Pico Loader](https://github.com/LNH-team/pico-loader), and the [DSpico's bootloader](https://github.com/LNH-team/dspico-bootloader), which starts `_picoboot.nds` | In the simulator and the emulator, also with other menus and with hidden files. Not on a real DSpico |
| Read Test | It only reads, like [badblocks](https://github.com/tytso/e2fsprogs/blob/master/misc/badblocks.8.in) does by default. A card answers with an error when it cannot correct its data ([Linux, mmc.h](https://github.com/torvalds/linux/blob/master/include/linux/mmc/mmc.h): `R1_CARD_ECC_FAILED`) | Unit tests and the simulator with made-up bad sectors, the emulator with a good card |
| Card Space | The sizes and the space in use as the file table has them (FAT specification) | Two ways of counting have to agree on the test images |
| Names of flashcarts | [DS-Homebrew's DLDI drivers](https://github.com/DS-Homebrew/DLDI) | |

Not certain: the fake card test tries up to 1,024 places on the card. Only a test that fills the card, such as H2testw or F3 on
a PC, looks at every byte. The Read Test finds what a card cannot read. It does not notice data that comes back wrong
without an error. For that, File Check shows a file's checksum, to compare it with the one of the download.

## Firmware chip and clock

| What it checks | Source | How it was checked |
| --- | --- | --- |
| Header, settings, Wi-Fi data, connections and their checksums | GBATEK, "DS Firmware Serial Flash Memory" to "DS Firmware User Settings" | Unit tests, simulator, and the emulated chip |
| Clock: no power, low power, impossible dates | GBATEK, "DS Real-Time Clock (RTC)"; data sheet of a [sister chip](https://www.ablic.com/en/doc/datasheet/real_time_clock/S35390A_E.pdf) | The emulated chip |
| Clock Accuracy | Two quartz crystals against each other. Clock crystals are within about 20 ppm at room temperature ([data sheet](https://www.farnell.com/datasheets/2860356.pdf)) | Simulator |

## Tests with you

| Test | Source | How it was checked |
| --- | --- | --- |
| Memory | The first patterns are Michael Barr's, [Software-Based Memory Testing](https://barrgroup.com/embedded-systems/how-to/memory-test-suite-c), and random numbers after [Marsaglia](https://doi.org/10.18637/jss.v008.i14). March C- for cells that disturb each other: [Using march tests to test SRAMs](https://doi.org/10.1109/54.199799). Whether cells keep their contents: the bit fade test of [MemTest86](https://www.memtest86.com/tech_individual-test-descr.html). Sizes and places of the memories: GBATEK, "DS Memory Maps" and "DS Memory Control" | Each kind of fault in unit tests, and the whole test in the emulator |
| Chip Test | GBATEK: "DS Maths", "DS Timers", "DS DMA Transfers", "DS Interrupts", "DS 3D Video". Each part gets work whose result is known, and the answers are compared | Unit tests, and the emulator. An answer that DS Medic did not expect is shown as "not sure", because no real console has run this yet |
| Stress Test | It repeats the memory, chip, firmware, card and NAND checks above | Simulator and emulator |
| Screen Lab | The kinds of pictures are those of the [Lagom LCD monitor test](http://www.lagom.nl/lcd-test/), drawn anew for these screens. You say what you see | |
| Sound Lab | A Fourier transform ([KISS FFT](https://github.com/mborgerding/kissfft)) of what the microphone hears. The tones of the speaker range are the third-octave steps of ISO 266 | Known tones in unit tests |
| Touch screen | GBATEK, "DS Touch Screen Controller" | Emulator |
| Buttons: double contacts | Switch data sheets allow 5 to 10 ms of bouncing: [Omron B3F](https://omronfs.omron.com/en_US/ecb/products/pdf/en-b3f.pdf), [C&K PTS645](https://www.farnell.com/datasheets/2631234.pdf) | Simulator |
| Lid | GBATEK, "DS Keypad": a magnetic sensor | Simulator |
| Display | Nintendo on [dots](https://en-americas-support.nintendo.com/app/answers/detail/a_id/4649), [lines](https://en-americas-support.nintendo.com/app/answers/detail/a_id/4643) and [blotches](https://en-americas-support.nintendo.com/app/answers/detail/a_id/4642). You say what you see | |
| Cameras | GBATEK, "DSi Cameras" | Emulator, 15 pictures per second |
| Channels 1, 6 and 11 | A network also takes the channels next to its own, so only these three do not overlap: [MetaGeek](https://www.metageek.com/training/resources/why-channels-1-6-11/), [Cisco](https://www.cisco.com/c/en/us/td/docs/wireless/controller/9800/technical-reference/wireless-rf-reference-guide.pdf) | Unit tests |
| Wi-Fi | [DSWiFi](https://github.com/blocksds/dswifi). Signals, also in the Signal Meter, are shown as the hardware gives them: dBm on a DSi and 0 to 255 on a DS. Which networks work: [Nintendo](https://en-americas-support.nintendo.com/app/answers/detail/a_id/498) | A real DSi has sent a report over Wi-Fi. The rest in the emulator |
| Game card, GBA cartridge | GBATEK, "DS Cartridge Header", "GBA Cartridge Header" (checksums) | Only made-up game cards in the simulator and an emulated slot |

Not certain: the Stuck Pixel Fixer. People report that flashing colours woke up a stuck dot, but we found no study that
shows it.

## DS Medic's own limits

These numbers are choices, not facts from a source. They only decide when a line turns yellow. The measured value
always stands next to it.

| Limit | Value |
| --- | --- |
| A touch is off its target | more than 10 pixels (about 2.4 mm) |
| The touch position wanders while held | standard deviation above 2 pixels |
| A button's double contact | 10 to 25 ms after letting go |
| A button is stuck | on for 15 seconds without a pause |
| The microphone or a speaker works | the level at least doubles (6 dB) |
| The clock is inaccurate | more than 150 ppm (13 seconds a day) |
| Battery for writing to the NAND | 3 of 4 bars, or the charger |
| Bad blocks of the NAND | more than 2 |

## Tips in Repair Mode

Each tip names its source in [tools/fixes.txt](tools/fixes.txt), in the comment above it. Most are Nintendo's own
troubleshooting pages, iFixit's, or the guides of the homebrew that a tip is about.

## Code by others

| What | From | Licence |
| --- | --- | --- |
| Hardware, Wi-Fi, card and FAT drivers | [BlocksDS](https://blocksds.skylyrac.net/): libnds, DSWiFi, FatFs, lwIP, Mbed TLS | see there |
| Encryption of what is sent, and the check of the server's signature | [Monocypher](src/third_party/monocypher) | BSD-2-Clause or CC0 |
| QR codes | [QR Code generator](src/third_party/qrcodegen) by Project Nayuki | MIT |
| Unpacking the translations | [puff](src/third_party/puff) by Mark Adler, from zlib | zlib |
| The live spectrum | [KISS FFT](src/third_party/kissfft) by Mark Borgerding | BSD-3-Clause |
| The letters on the screens | [Nunito](https://github.com/googlefonts/nunito) | SIL Open Font License 1.1 |
| The pictograms | [Phosphor Icons](https://phosphoricons.com) | MIT |
| The letters of the logo | [DejaVu Sans](https://dejavu-fonts.github.io) | see there |

SHA-1 and SHA-256 follow [FIPS 180-4](https://csrc.nist.gov/pubs/fips/180-4/upd1/final). They are tested with its examples
on a PC and on the DS's processor.
