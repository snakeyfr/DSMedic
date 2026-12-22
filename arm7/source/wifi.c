// DS Medic - two additions to DSWiFi, so that Wi-Fi can be used more than once.
//
// The library (DSWiFi 2.0.2) is linked unchanged. The linker's --wrap option
// (see the Makefile) sends its calls of three of its functions through here.
// SPDX-License-Identifier: Zlib

#include <nds.h>

// How the radio wakes up when the Wi-Fi hardware starts. Bit 1: turn it on.
#define REG_W_POWER_048 (*(vu16 *)0x04808048)
#define RADIO_ON 3

void Wifi_AccessPointClearAll(void); // in the library, but not in its headers
void __real_Wifi_NTR_Start(void);
void __real_Wifi_NTR_Stop(void);
void __real_Wifi_TWL_Stop(void);
void __wrap_Wifi_NTR_Start(void);
void __wrap_Wifi_NTR_Stop(void);
void __wrap_Wifi_TWL_Stop(void);

// DS mode. Turning Wi-Fi off also turns the radio off, and the library does
// not turn it on again: its first start only works because the hardware has set
// this register by then, and the end of that start clears it. Without the
// radio, no access point ever answers. Set it, and every start is like the
// first one. The first one itself is left alone.
void __wrap_Wifi_NTR_Start(void)
{
    static bool started_before;
    if (started_before)
        REG_W_POWER_048 = RADIO_ON;
    started_before = true;
    __real_Wifi_NTR_Start();
}

// Forget the access points when Wi-Fi goes off. The next connection would join
// one from the old list at once, without a look whether it is still there and
// on the same channel.
void __wrap_Wifi_NTR_Stop(void)
{
    __real_Wifi_NTR_Stop();
    Wifi_AccessPointClearAll();
}

void __wrap_Wifi_TWL_Stop(void) // the same in DSi mode
{
    __real_Wifi_TWL_Stop();
    Wifi_AccessPointClearAll();
}
