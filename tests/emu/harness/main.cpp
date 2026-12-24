// One run: the console, its card and the script are put together, and what came out is written to OUTDIR.
// SPDX-License-Identifier: MIT
#include "harness.h"

#include <cstdio>
#include <cstring>
#include <filesystem>

#include "NDSCart.h"
#include "RTC.h"
#include "SPI.h"

namespace fs = std::filesystem;

State g;

// A card made from a folder: a fresh image every run, and what was written to it goes back to the folder.
static FATStorageArgs card_from(const std::string &folder, const std::string &img, u64 mb)
{
    std::error_code ec;
    fs::create_directories(folder, ec);
    fs::remove(img, ec);
    fs::remove(img + ".idx", ec);
    return FATStorageArgs{ img, mb * 1024 * 1024, false, fs::absolute(folder).string() };
}

int main(int argc, char **argv)
{
    Options o = parse_args(argc, argv);
    std::error_code ec;
    fs::create_directories(o.out, ec);
    g.log = fopen((o.out + "/emulator.log").c_str(), "w");

    std::vector<u8> rom = load_file(o.rom);
    std::string romname = fs::path(o.rom).filename().string();
    std::optional<FATStorageArgs> card;
    if (!o.sd.empty())
        card = card_from(o.sd, o.out + "/sd.img", o.sd_mb);
    else if (!o.sd_image.empty())
    {
        if (!fs::is_regular_file(o.sd_image, ec))
        {
            fprintf(stderr, "no card image %s\n", o.sd_image.c_str());
            return 3;
        }
        card = FATStorageArgs{ o.sd_image, 0, false, std::nullopt };
    }
    NDSCart::NDSCartArgs cartargs;
    if (card && !o.sd_slot)
    {
        cartargs.SDCard = std::move(*card);
        card.reset();
    }
    if (!o.slot_sd.empty())
        card = card_from(o.slot_sd, o.out + "/slot.img", o.sd_mb);
    auto cartrom = std::make_unique<u8[]>(rom.size());
    memcpy(cartrom.get(), rom.data(), rom.size());
    auto cart = NDSCart::ParseROM(std::move(cartrom), (u32)rom.size(), nullptr, std::move(cartargs));
    if (!cart)
    {
        fprintf(stderr, "melonDS could not parse %s\n", o.rom.c_str());
        return 3;
    }

    if (o.net_port)
        net_start(o.net_port, o.net6);

    NDSArgs args;
    if (!o.jit)
        args.JIT = std::nullopt;
    int rc;
    {
        auto nds = o.dsi ? make_dsi(std::move(args), o, std::move(card), rom, romname)
                         : std::make_unique<NDS>(std::move(args));
        nds->SetNDSCart(std::move(cart));
        nds->Reset();
        // fixed clock so runs are repeatable
        nds->RTC.SetDateTime(2026, 12, 20, 12, 0, 0);
        if (o.rtc_reset)
        {
            nds->RTC.SetDateTime(2000, 1, 1, 0, 0, 0);
            RTC::StateData st;
            nds->RTC.GetState(st);
            st.StatusReg1 = 0x80; // power-loss flag, 12-hour mode
            nds->RTC.SetState(st);
        }
        if (o.rtc_low)
        {
            RTC::StateData st;
            nds->RTC.GetState(st);
            st.StatusReg1 |= 0x40; // low-voltage flag
            nds->RTC.SetState(st);
        }
        if (o.fw_language >= 0)
            for (auto &copy : nds->GetFirmware().GetUserData())
            {
                copy.Bytes[0x64] = (copy.Bytes[0x64] & ~7) | o.fw_language;
                copy.UpdateChecksum();
            }
        // faults go in after Reset(), which recomputes the firmware checksums
        if (o.fw_bad_copy)
            nds->GetFirmware().GetUserData()[1].Bytes[0x02] ^= 0x01; // only in memory
        if (o.fw_bad_copies)
            nds->GetFirmware().GetUserData()[0].Bytes[0x02] ^= 0x01;
        if (!o.boot_nand)
            nds->SetupDirectBoot(romname);
        if (o.sd_slot && !o.boot_nand)
            set_path(*nds, "sd:/" + romname);
        nds->Start();

        rc = run_script(*nds, o);

        FILE *sf = fopen((o.out + "/snapshots.txt").c_str(), "w");
        if (sf)
        {
            for (const std::string &s : g.snaps)
                fprintf(sf, "%s\n", s.c_str());
            fclose(sf);
        }
        FILE *ff = o.save_fw.empty() ? nullptr : fopen(o.save_fw.c_str(), "wb");
        if (ff)
        {
            fwrite(nds->GetFirmware().Buffer(), 1, nds->GetFirmware().Length(), ff);
            fclose(ff);
        }
        nds->Stop();
        // destroying the console saves the SD image back to the folder
    }
    net_stop(); // connections that are still open end here, and are logged
    if (g.log)
        fclose(g.log);
    g.log = nullptr;
    return rc;
}
