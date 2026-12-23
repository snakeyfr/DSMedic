"""The network test when something is wrong between the console and the internet.

SPDX-License-Identifier: MIT
"""
from cards import card_twl
from harness import check, scenario


@scenario("twl_dsi_net_faults", "twl", "dsi", card_twl, args=["--net-portal"],
          desc="Hotel Wi-Fi with a captive login page")
def _(s):
    s.boot().network()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("network", "WARN")
    c.text(r"captive portal")


@scenario("twl_dsi_no_internet", "twl", "dsi", card_twl, args=["--net-local"],
          desc="Router reachable, but no internet behind it")
def _(s):
    s.boot().network()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("network", "FAIL", "WARN")
    c.text(r"Router|router")
    c.text(r"DNS")


@scenario("twl_dsi_no_dhcp", "twl", "dsi", card_twl, args=["--dhcp-fail"],
          desc="Joins the access point, but the router hands out no address")
def _(s):
    s.boot().network()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("network", "FAIL", "WARN", max_score=75)
    c.text(r"Connected to access point in 1830 ms")
    c.text(r"Signal \d+%")
    c.text(r"No IP address \(DHCP failed\)")
    c.text(r"DHCP timed out")
    c.text(r"HomeNet", present=False)  # privacy mode


@scenario("twl_dsi_no_wifi", "twl", "dsi", card_twl, args=["--wifi-fail"],
          desc="Wi-Fi hardware that does not start")
def _(s):
    s.boot().menu("wifi").view_back("wifi", "wifi_fail")
    s.network()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("wifi", "FAIL")
    c.status("network", "FAIL")


@scenario("twl_dsi_no_wfc", "twl", "dsi", card_twl, args=["--no-wfc"],
          desc="No saved Wi-Fi connection")
def _(s):
    s.boot().network()
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("network", "FAIL", "WARN", "INFO", "SKIP")
    c.text(r"No saved Wi-Fi connection|System Settings > Internet")
