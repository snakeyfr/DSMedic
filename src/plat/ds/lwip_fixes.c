// DS Medic on the console - two faults in the Wi-Fi library, worked around:
// the linker puts these functions in place of the library's own (ARM9_WRAP in
// the Makefile).
// SPDX-License-Identifier: MIT
#include "ds.h"

#include <nds/cothread.h>
#include <netinet/in.h>

// DS Medic only uses IPv4, so IPv6 stays off: the linker puts these in place
// of DSWiFi's and lwIP's own functions (ARM9_WRAP in the Makefile). With IPv6
// on, DSWiFi calls itself connected as soon as it has an address of that kind.
// It keeps one from connection to connection, so from the second one on it was
// "connected" before the router had given the console an IPv4 address, and
// nothing could be reached yet. DHCPv6 would also put its name servers in the
// place of the router's IPv4 ones.
bool __wrap_wifi_get_ip6(struct in6_addr *addr);
signed char __wrap_dhcp6_enable_stateless(void *netif);
void __wrap_netif_create_ip6_linklocal_address(void *netif, unsigned char from_mac);

bool __wrap_wifi_get_ip6(struct in6_addr *addr)
{
    (void)addr;
    return false;
}

signed char __wrap_dhcp6_enable_stateless(void *netif)
{
    (void)netif;
    return 0; // ERR_OK
}

void __wrap_netif_create_ip6_linklocal_address(void *netif, unsigned char from_mac)
{
    (void)netif;
    (void)from_mac;
}

#ifdef DM_LWIP_NEEDS_LOCK
// Up to BlocksDS 2.0.2 (the Makefile looks at the version), DSWiFi gives received
// packets to lwIP, and runs lwIP's timers, from a thread of its own without
// taking lwIP's lock. Since libnds 2.0 any interrupt
// can bring that thread in, also while another one is in the middle of lwIP's
// lists. Now and then a packet was freed twice that way, and DS Medic crashed
// or the connection broke. These functions stand in for the ones DSWiFi calls:
// they take the lock first, unless the thread has it already, like lwIP's own
// thread when it runs the timers.
extern comutex_t lock_tcpip_core;
static volatile cothread_t g_lwip_thread; // the thread that has the lock

void __real_sys_mutex_lock(comutex_t *mutex);
void __wrap_sys_mutex_lock(comutex_t *mutex);
void __real_sys_mutex_unlock(comutex_t *mutex);
void __wrap_sys_mutex_unlock(comutex_t *mutex);
signed char __real_ethernet_input(void *packet, void *netif);
signed char __wrap_ethernet_input(void *packet, void *netif);
void __real_sys_check_timeouts(void);
void __wrap_sys_check_timeouts(void);

void __wrap_sys_mutex_lock(comutex_t *mutex)
{
    __real_sys_mutex_lock(mutex);
    if (mutex == &lock_tcpip_core)
        g_lwip_thread = cothread_get_current();
}

void __wrap_sys_mutex_unlock(comutex_t *mutex)
{
    if (mutex == &lock_tcpip_core)
        g_lwip_thread = 0;
    __real_sys_mutex_unlock(mutex);
}

signed char __wrap_ethernet_input(void *packet, void *netif)
{
    bool had = g_lwip_thread == cothread_get_current();
    if (!had)
        __wrap_sys_mutex_lock(&lock_tcpip_core);
    signed char err = __real_ethernet_input(packet, netif);
    if (!had)
        __wrap_sys_mutex_unlock(&lock_tcpip_core);
    return err;
}

void __wrap_sys_check_timeouts(void)
{
    bool had = g_lwip_thread == cothread_get_current();
    if (!had)
        __wrap_sys_mutex_lock(&lock_tcpip_core);
    __real_sys_check_timeouts();
    if (!had)
        __wrap_sys_mutex_unlock(&lock_tcpip_core);
}
#endif
