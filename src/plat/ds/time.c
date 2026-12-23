// DS Medic on the console - the clock that all measurements use, in
// microseconds.
// SPDX-License-Identifier: MIT
#include "ds.h"

#define TICKS_PER_SEC 523655u // 33513982 Hz / 64

// A 32-bit tick counter: TIMER0 (system clock / 64) cascaded into TIMER1.
// DSWiFi's lwIP takes TIMER3 for itself, so timers 2-3 are left alone. If
// anything reprograms timers 0-1 anyway, the clock is re-armed and goes on
// from where it was instead of jumping.
#define CLK_LO 0
#define CLK_HI 1
#define CR_LO (TIMER_ENABLE | TIMER_DIV_64)
#define CR_HI (TIMER_ENABLE | TIMER_CASCADE)
#define CR_MASK 0xC7 // enable, IRQ, cascade, prescaler

static uint32_t t_last; // last raw counter value
static uint64_t t_base; // ticks counted before the current counter run

static void timer_arm(void)
{
    TIMER_CR(CLK_LO) = 0;
    TIMER_CR(CLK_HI) = 0;
    TIMER_DATA(CLK_LO) = 0;
    TIMER_DATA(CLK_HI) = 0;
    TIMER_CR(CLK_HI) = CR_HI;
    TIMER_CR(CLK_LO) = CR_LO;
}

void ds_timer_start(void)
{
    t_last = 0;
    t_base = 0;
    timer_arm();
}

static uint32_t timer_ticks(void)
{
    // read hi/lo/hi to avoid tearing at the carry
    uint16_t hi, lo, hi2;
    do
    {
        hi = TIMER_DATA(CLK_HI);
        lo = TIMER_DATA(CLK_LO);
        hi2 = TIMER_DATA(CLK_HI);
    } while (hi != hi2);
    return ((uint32_t)hi << 16) | lo;
}

uint64_t dm_time_us(void)
{
    int ime = enterCriticalSection();
    if ((TIMER_CR(CLK_LO) & CR_MASK) != CR_LO || (TIMER_CR(CLK_HI) & CR_MASK) != CR_HI)
    {
        // reprogrammed behind our back: keep the time counted so far
        t_base += t_last;
        t_last = 0;
        timer_arm();
    }
    uint32_t t = timer_ticks();
    if (t < t_last)
        t_base += 1ull << 32;
    t_last = t;
    uint64_t ticks = t_base + t;
    leaveCriticalSection(ime);
    return ticks * 1000000ull / TICKS_PER_SEC;
}
