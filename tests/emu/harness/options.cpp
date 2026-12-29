// The command line. harness.h explains the options.
// SPDX-License-Identifier: MIT
#include "harness.h"

#include <cstdio>
#include <cstdlib>

static void usage()
{
    fprintf(stderr,
            "usage: emu_harness ROM.nds OUTDIR [--sd DIR | --sd-image FILE] [--script FILE]\n"
            "                   [--sd-size MB] [--max-frames N] [--no-jit] [--log-all]\n"
            "                   [--fw-bad-copy] [--rtc-reset | --rtc-low] [--net PORT | --net6 PORT]\n"
            "                   [--dsi | --nand FILE] [--dsi-files DIR] [--sd-slot | --slot-sd DIR]\n"
            "                   [--cut-nand-write N] [--nand-bad SECTOR:COUNT] [--nand-shaky SECTOR]\n"
            "                   [--boot-nand] [--fw-language N] [--fw-bad-copies] [--save-firmware FILE]\n");
    exit(2);
}

Options parse_args(int argc, char **argv)
{
    Options o;
    std::vector<std::string> pos;
    for (int i = 1; i < argc; i++)
    {
        std::string a = argv[i];
        auto next = [&]() -> std::string {
            if (i + 1 >= argc)
                usage();
            return argv[++i];
        };
        if (a == "--sd")
            o.sd = next();
        else if (a == "--sd-image")
            o.sd_image = next();
        else if (a == "--script")
            o.script = next();
        else if (a == "--sd-size")
            o.sd_mb = std::stoull(next());
        else if (a == "--max-frames")
            o.max_frames = std::stol(next());
        else if (a == "--no-jit")
            o.jit = false;
        else if (a == "--log-all")
            g.log_all = true;
        else if (a == "--fw-language")
            o.fw_language = std::stoi(next());
        else if (a == "--fw-bad-copy")
            o.fw_bad_copy = true;
        else if (a == "--fw-bad-copies")
            o.fw_bad_copy = o.fw_bad_copies = true;
        else if (a == "--save-firmware")
            o.save_fw = next();
        else if (a == "--rtc-reset")
            o.rtc_reset = true;
        else if (a == "--rtc-low")
            o.rtc_low = true;
        else if (a == "--net" || a == "--net6")
        {
            o.net6 = a == "--net6";
            o.net_port = std::stoi(next());
        }
        else if (a == "--dsi")
            o.dsi = true;
        else if (a == "--nand")
        {
            o.dsi = true;
            o.nand = next();
        }
        else if (a == "--dsi-files")
            o.dsi_files = next();
        else if (a == "--sd-slot")
            o.sd_slot = true;
        else if (a == "--slot-sd")
            o.slot_sd = next();
        else if (a == "--boot-nand")
            o.boot_nand = true;
        else if (a == "--cut-nand-write")
            g.cut_at = std::stol(next());
        else if (a == "--nand-bad")
        {
            const std::string v = next();
            const size_t colon = v.find(':');
            g.bad_places.push_back({ (u32)std::stoul(v), colon == v.npos ? 1 : (u32)std::stoul(v.substr(colon + 1)), false });
        }
        else if (a == "--nand-shaky")
            g.bad_places.push_back({ (u32)std::stoul(next()), 1, true });
        else if (a.size() > 1 && a[0] == '-')
            usage();
        else
            pos.push_back(a);
    }
    if (pos.size() != 2 || (!o.sd.empty() && !o.sd_image.empty()) || (!o.dsi && (o.sd_slot || !o.slot_sd.empty() || !o.dsi_files.empty())) ||
        (o.sd_slot && !o.slot_sd.empty()) ||
        (o.boot_nand && (o.nand.empty() || o.dsi_files.empty())))
        usage();
    o.rom = pos[0];
    o.out = pos[1];
    return o;
}
