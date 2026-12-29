// The DSi: boot ROMs, NAND, its own SD slot.
// SPDX-License-Identifier: MIT
#include "harness.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "FreeBIOS.h"
#include "NDSCart.h"

std::vector<u8> load_file(const std::string &path)
{
    FILE *f = fopen(path.c_str(), "rb");
    std::vector<u8> d;
    if (f)
    {
        fseek(f, 0, SEEK_END);
        d.resize((size_t)ftell(f));
        fseek(f, 0, SEEK_SET);
        d.resize(fread(d.data(), 1, d.size(), f));
        fclose(f);
    }
    if (d.empty())
    {
        fprintf(stderr, "cannot read %s\n", path.c_str());
        exit(3);
    }
    return d;
}

static std::unique_ptr<DSiBIOSImage> load_dsi_rom(const std::string &path)
{
    std::vector<u8> d = load_file(path);
    auto bios = std::make_unique<DSiBIOSImage>();
    memcpy(bios->data(), d.data(), std::min(d.size(), bios->size()));
    return bios;
}

// melonDS's free DSi boot ROM, plus the function that the NAND needs (bios_sha1.c).
static std::unique_ptr<DSiBIOSImage> free_dsi_rom7()
{
    static const u8 code[] =
#include "bios_sha1.h"
        ;
    const u32 at = 0x2100, back = 0x10; // where the code goes; in it, the word for the way back
    auto bios = std::make_unique<DSiBIOSImage>(FreeBIOSGetTwlArm7());
    u8 *b = bios->data();
    // the ROM's list of functions follows "ldr pc, [pc, r12, lsl #2]" and a nop
    static const u8 jump[] = { 0x0C, 0xF1, 0x9F, 0xE7, 0x00, 0x00, 0xA0, 0xE1 };
    u8 *list = std::search(b, b + at, jump, jump + sizeof(jump)) + sizeof(jump);
    bool room = std::all_of(b + at, b + at + sizeof(code), [](u8 x) { return x == 0; });
    if (list >= b + at || !room)
    {
        fprintf(stderr, "the free boot ROM is not the one that bios_sha1.c was written for\n");
        exit(3);
    }
    memcpy(b + at, code, sizeof(code));
    memcpy(b + at + back, list + 0x27 * 4, 4);
    memcpy(list + 0x27 * 4, &at, 4);
    return bios;
}

// A DSi. card: what is in its SD slot; the ROM is put on it, too.
std::unique_ptr<NDS> make_dsi(NDSArgs &&args, const Options &o, std::optional<FATStorageArgs> &&card,
                              const std::vector<u8> &rom, const std::string &romname)
{
    DSiArgs d;
    static_cast<NDSArgs &>(d) = std::move(args);
    if (o.dsi_files.empty())
    {
        d.ARM9iBIOS = std::make_unique<DSiBIOSImage>(FreeBIOSGetTwlArm9());
        d.ARM7iBIOS = free_dsi_rom7();
        d.Firmware = Firmware(1);
    }
    else
    {
        d.ARM9iBIOS = load_dsi_rom(o.dsi_files + "/biosdsi9.bin");
        d.ARM7iBIOS = load_dsi_rom(o.dsi_files + "/biosdsi7.bin");
        std::vector<u8> fw = load_file(o.dsi_files + "/firmware.bin");
        d.Firmware = Firmware(fw.data(), (u32)fw.size());
    }
    if (!o.nand.empty())
    {
        Platform::FileHandle *f = g.nand = Platform::OpenFile(o.nand, Platform::FileMode::ReadWriteExisting);
        if (f)
            d.NANDImage.emplace(f, &(*d.ARM7iBIOS)[0x8308]);
        if (!d.NANDImage || !*d.NANDImage)
        {
            fprintf(stderr, "no DSi NAND image: %s\n", o.nand.c_str());
            exit(3);
        }
    }
    if (card)
    {
        d.DSiSDCard.emplace(std::move(*card));
        std::vector<u8> copy = rom;
        if (o.sd_slot)
            d.DSiSDCard->InjectFile(romname, copy.data(), (u32)copy.size());
    }
    auto dsi = std::make_unique<DSi>(std::move(d));
    nand_chip_start(*dsi);
    return dsi;
}

// What a loader leaves in memory for a program that it started from the DSi's SD card: its path.
void set_path(NDS &nds, const std::string &path)
{
    const NDSHeader &h = nds.NDSCartSlot.GetCart()->GetHeader();
    u32 at = (h.ARM9RAMAddress + h.ARM9Size + 0xF) & ~0xFu;
    std::vector<char> text(path.begin(), path.end());
    text.resize((path.size() / 4 + 1) * 4);
    for (size_t i = 0; i < text.size(); i += 4)
    {
        u32 w;
        memcpy(&w, &text[i], 4);
        nds.ARM9Write32(at + (u32)i, w);
    }
    nds.ARM9Write32(0x02FFFE70, 0x5F617267); // "_arg"
    nds.ARM9Write32(0x02FFFE74, at);
    nds.ARM9Write32(0x02FFFE78, (u32)path.size() + 1);
}
