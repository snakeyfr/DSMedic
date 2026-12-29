"""The simulator tests, by topic. Importing this package puts all of them on the list (harness.SCENARIOS).

    consoles.py           the Quick, Basic and Full checks on every console, with good cards and broken ones
    hardware_tests.py     the tests that need the user: touch screen, buttons, display, sound, battery, ...
    labs.py               Screen Lab, Sound Lab, Chip Test, Stress Test and the Full Check-Up
    wifi.py               the network test when something is wrong between the console and the internet
    card_tests.py         the fake card test and the Game Card Test
    stopped.py            checks and tests that are stopped with B
    trouble.py            too little memory, a full card, a locked one: what DS Medic says then
    nand_blocks.py        bad blocks on a DSi's NAND
    nand_repair.py        Repair Mode on a DSi's NAND
    nand_tools.py         the tools that only read the NAND: Check a NAND backup, Save your photos
    card_repair.py        Repair Mode on the memory card
    other_repairs.py      clock, firmware settings, stuck pixels, tips
    diagnostics.py        Send Device Diagnostics
    public_server.py      the server that is built into the app: encryption, wrong keys, filters in its place
    tips_and_tools.py     lists from the server: tips, and Install Tools
    updates.py            Check for Updates, and What's New after one
    feedback.py           Send Feedback
    unlocked_features.py  what the server lets single consoles use before everybody else
    views.py              colours, results, hidden IDs, long lists, every menu line
    builds.py             the differences between the three builds
    doc_pictures.py       the pictures in README.md and on the website

SPDX-License-Identifier: MIT
"""
from . import (consoles, hardware_tests, labs, wifi, card_tests, stopped, trouble, nand_blocks, nand_repair,  # noqa: F401
               nand_tools, card_repair, other_repairs, diagnostics, public_server, tips_and_tools, updates, feedback,
               unlocked_features, views, builds, doc_pictures)
