#!/usr/bin/env python3
"""DS Medic UI simulator scenarios.

Runs the real DS Medic application code (src/app + src/core, compiled for the
PC together with src/plat/sim) against simulated consoles: a DSi, a
DSi running in DS mode, a DS Lite, an original DS and a 3DS. A scripted user
presses buttons, taps and drags the stylus, closes the lid, makes noise into
the microphone and answers the questions. Faults are injected (stopped clock,
bad firmware CRC, damaged NAND, offset or dead digitizer, dead camera/mic,
no Wi-Fi, captive portal, worn battery...) and every run is checked: the
section verdicts, the saved report, the files left on the card and the
privacy masking.

    run_scenarios.py BINDIR OUTDIR [--only a,b] [--list] [--jobs N] [--keep] [--lang fr]

BINDIR holds the three builds (dsmedic_sim_twl, _pico for the DSpico and _flash
for the Flashcart build), OUTDIR receives one folder per scenario (screenshots,
results.tsv, sections.txt, the card folder) plus summary.txt. The disk images
come from tests/tools/mkimages.py and mknand.py (make testimg).

The scenarios are in scenarios/, sorted by topic. What the scripted user can do
is in screens.py, what is checked in harness.py. The made-up cards are in
cards.py, the disk images in images.py, the pretend server in pretend_server.py,
steps that many scenarios share in steps.py, and runner.py runs them all.
"""
import sys

import scenarios  # noqa: F401
from runner import main

if __name__ == "__main__":
    sys.exit(main(__doc__))
