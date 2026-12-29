// A DSi whose NAND has places that cannot be read any more (--nand-bad, --nand-shaky).
//
// melonDS's NAND gives everything back. A real chip corrects small errors by itself. When it cannot, it sends no more
// data, and its next answer has the bit for "internal ECC was applied but failed to correct the data" (JESD84-A43, the
// MMC standard: "Block read" and "Card status"). The DSi's SD controller waits for the data until its time is up, and
// says so in its status register (GBATEK, "DSi SD/MMC I/O Ports": SD_IRQ_STATUS bit 19, "Timeout Notes").
//
// So this file takes the place of the function that melonDS calls when a sector has arrived.
// SPDX-License-Identifier: MIT
#include "harness.h"

#include <algorithm>

static const u32 ECC_FAILED = 1u << 21; // in the chip's answer
static const u32 IRQ_DATA_END = 2, IRQ_DATA_TIMEOUT = 19;

static bool lost; // the sector that was read last does not come

// Called for every sector that melonDS reads from the NAND's file.
void nand_chip_reads(u64 sector)
{
    auto hit = [&](const BadPlace &p) { return sector >= p.first && sector < (u64)p.first + p.count; };
    auto p = std::find_if(g.bad_places.begin(), g.bad_places.end(), hit);
    lost = p != g.bad_places.end();
    if (lost && p->once)
        g.bad_places.erase(p);
}

// How long the controller waits for data, in cycles of the console's 33 MHz clock.
static s32 patience(const DSi_SDHost &host)
{
    const u32 setting = host.SDOption >> 4 & 15, divider = host.SDClock & 0xFF;
    const u64 clocks = setting == 15 ? 0x100 : 0x2000ull << setting;
    return (s32)std::min<u64>(clocks * (divider ? divider * 4 : 2), INT32_MAX);
}

static void sector_arrives(void *that, u32 waited)
{
    enum
    {
        RX = 1 // the number of this function in melonDS's list
    };
    auto &host = *static_cast<DSi_SDHost *>(that);
    if (!(host.PortSelect & 1)) // the card in the slot
        return host.FinishRX(0);

    auto &chip = static_cast<DSi_MMCStorage &>(*host.Ports[1]);
    if (!lost)
    {
        chip.CSR &= ~ECC_FAILED;
        host.FinishRX(0);
    }
    else if (!waited)
    {
        host.DataFIFO[host.CurFIFO ^ 1].Clear(); // melonDS has put the data there already
        host.DSi.ScheduleEvent(Event_DSi_SDMMCTransfer, false, patience(host), RX, 1);
    }
    else
    {
        lost = false;
        chip.CSR |= ECC_FAILED;
        host.SetIRQ(IRQ_DATA_TIMEOUT);
        host.SetIRQ(IRQ_DATA_END); // comes after an error as well (libnds, tmio.twl.c)
    }
}

void nand_chip_start(DSi &dsi)
{
    if (!g.bad_places.empty())
        dsi.RegisterEventFuncs(Event_DSi_SDMMCTransfer, &dsi.SDMMC,
                               { MakeEventThunk(DSi_SDHost, FinishTX), sector_arrives });
}
