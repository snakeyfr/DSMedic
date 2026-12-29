// DS Medic - headless melonDS harness for the emulator integration tests.
//
//   main.cpp      puts the console, its card and the script together
//   options.cpp   the command line
//   console.cpp   the DSi: boot ROMs, NAND, its own SD slot
//   nandchip.cpp  a NAND with places that cannot be read (--nand-bad)
//   script.cpp    the script, frame by frame
//   network.cpp   what is behind the access point (--net)
//   pictures.cpp  screenshots
//   platform.cpp  what melonDS asks its host for: files, threads, time, microphone, camera
//
// Boots a real .nds file (FreeBIOS, generated firmware, direct boot) with an
// SD card that is synced to a host folder, drives it with a small script and
// saves screenshots. The ROM prints the name of every screen it draws on the
// no$gba debug port ("DMSNAP:<name>"), so scripts can wait for screens the
// same way the simulator scripts do.
//
//   emu_harness ROM.nds OUTDIR [--sd DIR | --sd-image FILE] [--script FILE]
//                              [--sd-size MB] [--max-frames N] [--no-jit] [--log-all]
//                              [--net PORT | --net6 PORT]
//                              [--dsi | --nand FILE] [--dsi-files DIR]
//                              [--sd-slot | --slot-sd DIR]
//                              [--cut-nand-write N] [--boot-nand]
//                              [--nand-bad SECTOR:COUNT] [--nand-shaky SECTOR]
//
// The console is a DS Lite. --dsi makes it a DSi in DSi mode, --nand FILE a DSi
// with this NAND (encrypted, with the no$gba footer; it is written to). It
// starts with melonDS's free boot ROMs, so no file of a real console is
// needed. --dsi-files DIR uses biosdsi9.bin, biosdsi7.bin and firmware.bin of
// your own DSi instead. --cut-nand-write N: the power fails right before the
// Nth sector is written to the NAND. --boot-nand (with --dsi-files): the ROM is
// only a game card in the slot; the console starts with what is in its NAND, to
// see if its own menu still comes up after a repair. --nand-bad SECTOR:COUNT (as
// often as needed): the NAND's chip cannot read these any more. --nand-shaky
// SECTOR: it fails there once.
//
// --sd DIR uses a fresh FAT image (--sd-size MB, default 64) synced with the
// folder DIR; --sd-image FILE uses an existing card image as it is (it is
// written to). It is the card of a flashcart (DLDI), or with --sd-slot the one
// in the DSi's own SD slot. --slot-sd DIR: the DSi has one more card there,
// besides the one in the flashcart.
//
// --net PORT gives melonDS's access point a network (DHCP, DNS and TCP by
// libslirp). Nothing leaves this PC: every name leads here, and every TCP
// connection to PORT, whatever address and port the DS asked for. Without it
// the DS can join the access point but gets no address. --net6 is more like
// the network at home: its router takes half a second for each step of giving
// the DS an address, and it has IPv6 too, so the DS also gives itself an IPv6
// address, a few seconds later.
//
// Script commands (one per line, '#' comments):
//   wait N                 run N frames
//   press KEYS [N]         hold KEYS (A+B, START, ...) for N frames (default 4)
//   tap X Y [N]            touch the bottom screen for N frames (default 4)
//   drag X0 Y0 X1 Y1 N     stylus stroke over N frames
//   scribble               zig-zag over the whole touch screen (450 frames)
//   until NAME             run until the ROM has drawn screen NAME since the
//                          last input action; a trailing '*' matches a prefix
//   limit N                frame limit for the following 'until' commands
//   lid close|open         close or open the hinge
//   mic LEVEL              microphone input: 440 Hz sine, LEVEL = amplitude
//                          in 16-bit sample units (0 = silence)
//   battery N              DSi: the battery's code (15, 11, 7, 3, 1 or 0); DS: 0 = low, 1 = fine
//   charger on|off         DSi: plug it in or pull it out
//   power [N]              DSi: hold the POWER button for N frames (default 10)
//   random N SEED          N times something that somebody might do: a button, a
//                          tap, a stroke, the lid, the charger. It never leaves DS Medic
//   home                   back to the start screen, wherever that led; fails
//                          with exit code 4 when no way leads there any more
//   shot NAME              save both screens to OUTDIR/NNN_NAME.png
//   quit                   stop; the SD folder is synced and the run ends
//
// Exit codes: 0 ok (quit, end of script, or the console was turned off, was
// restarted or lost its power), 2 usage, 3 ROM/SD load failure, 4 timeout in 'until',
// 5 emulation stopped unexpectedly, 6 frame limit reached.
// SPDX-License-Identifier: MIT
#ifndef HARNESS_H
#define HARNESS_H

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Args.h"
#include "DSi.h"
#include "NDS.h"
#include "Platform.h"

using namespace melonDS;

struct Options
{
    std::string rom, out, sd, sd_image, script;
    u64 sd_mb = 64;
    long max_frames = 400000;
    bool jit = true;
    int fw_language = -1;       // the console's language (GBATEK: 0 Japanese ... 5 Spanish)
    bool fw_bad_copy = false;   // settings copy B damaged (its CRC no longer matches)
    bool fw_bad_copies = false; // both settings copies damaged
    std::string save_fw;        // the firmware chip's contents at the end go to this file
    bool rtc_reset = false;   // the clock lost power: 2000-01-01 00:00, 12-hour mode
    bool rtc_low = false;     // its power was only low: the date is still there
    int net_port = 0;
    bool net6 = false;
    bool dsi = false;      // a DSi in DSi mode
    std::string nand;      // its NAND
    std::string dsi_files; // boot ROMs and firmware of a real one
    bool sd_slot = false;  // the card is in the console, not in a flashcart
    std::string slot_sd;   // the card is in a flashcart, and this one is in the console
    bool boot_nand = false; // it starts from its NAND, not with the ROM
};

Options parse_args(int argc, char **argv);

struct BadPlace // sectors of the NAND that cannot be read
{
    u32 first, count;
    bool once; // the next time they can
};

// what the files share about this run
struct State
{
    FILE *log = nullptr;            // OUTDIR/emulator.log
    bool log_all = false;           // also echo emulator messages to stderr
    long frame = 0;
    std::vector<std::string> snaps; // every screen name, in order
    size_t snap_mark = 0;           // first snapshot after the last input
    bool stopped = false;
    bool restart = false;           // the console restarts itself: DS Medic was left, or the POWER button was tapped
    Platform::StopReason stop_reason = Platform::StopReason::Unknown;
    int mic_level = 0;
    Platform::FileHandle *nand = nullptr; // the DSi's NAND
    long nand_writes = 0;           // sectors written to it
    long cut_at = 0;                // the power fails before this one
    bool power_cut = false;         // it did: nothing is written any more, neither to the NAND nor to the card
    std::vector<BadPlace> bad_places; // of the NAND
};
extern State g;

// ---- console.cpp
std::vector<u8> load_file(const std::string &path);
// A DSi. card: what is in its SD slot; with --sd-slot the ROM is put on it, too.
std::unique_ptr<NDS> make_dsi(NDSArgs &&args, const Options &o, std::optional<FATStorageArgs> &&card,
                              const std::vector<u8> &rom, const std::string &romname);
// What a loader leaves in memory for a program that it started from the DSi's SD card: its path.
void set_path(NDS &nds, const std::string &path);

// ---- nandchip.cpp
void nand_chip_start(DSi &dsi);
void nand_chip_reads(u64 sector);

// ---- script.cpp: plays the script (none: no input) and returns the exit code
int run_script(NDS &nds, const Options &o);

// ---- pictures.cpp: both screens, the top one first
enum
{
    SCR_W = 256,
    SCR_H = 192,
    GAP = 6
};
bool grab_screens(NDS &nds, std::vector<unsigned char> &rgb);
bool write_png(const std::string &path, int w, int h, const std::vector<unsigned char> &rgb);

// ---- network.cpp
void net_start(int port, bool net6);
void net_stop();

#endif
