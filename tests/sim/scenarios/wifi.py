"""The network test when something is wrong between the console and the internet, and the Signal Meter.

SPDX-License-Identifier: MIT
"""
from cards import card_pico, card_twl
from harness import check, scenario, settings_with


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
    c.status("network", "FAIL", "WARN")
    c.text(r"Connected to access point in 1830 ms")
    c.text(r"Signal \.+ -48 dBm")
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
          desc="No saved Wi-Fi connection: the test says so, and Repair Mode what to do about it")
def _(s):
    s.boot().network()
    s.menu("repair").until("msg Repair Mode").press("A").until("repair list").shot("tip").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.status("network", "FAIL", "WARN", "INFO", "SKIP")
    c.text(r"No saved Wi-Fi connection|System Settings > Internet")
    c.shot_text("tip", r"No saved Wi-Fi connection was found\. Set up a connection in System Settings")


@scenario("twl_signal_meter", "twl", "dsi", card_twl, args=["--wifi-walk"], settings=settings_with("signal"),
          unlocked="signal",
          desc="Wi-Fi > Signal Meter while walking away from the router and back: the value, the graph and the best and "
               "weakest follow, and a network that is out of range says so")
def _(s):
    s.boot().menu("signal").until("signal_meter", 2000).wait(300).shot("near").wait(300).shot("far").wait(600).shot("back")
    s.press("DOWN").press("DOWN").wait(20).shot("other").wait(500).shot("other_far").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("near", r"HomeNet .*-6\d dBm Best: -48 dBm")
    c.shot_text("far", r"HomeNet .*-8\d dBm Best: -48 dBm Weakest: -8\d dBm")
    c.shot_text("back", r"HomeNet .*-(4|5)\d dBm Best: -48 dBm Weakest: -88 dBm")
    c.shot_text("other", r"Neighbour5G|OldRouter")
    c.shot_text("other_far", r"Out of range")
    c.wifi([])   # it only listens


@scenario("pico_signal_meter", "pico", "dslite", card_pico, basic=True, args=["--wifi-walk"],
          settings=settings_with("signal"), unlocked="signal", desc="Signal Meter in DS mode, where the hardware counts from 0 to 255")
def _(s):
    s.boot().menu("signal").until("signal_meter", 2000).wait(400).shot("meter").press("B")
    return s.exit()


@check
def _(c):
    c.exit_ok()
    c.shot_text("meter", r"HomeNet .*\d+ of 255 Best: 208 of 255 Weakest: \d+ of 255")
