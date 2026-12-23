#!/usr/bin/env python3
"""Stops the build when a stand-in for a library function has lost its use.

usage: check_wraps.py NM ELF FUNCTION...

DS Medic puts some functions of DSWiFi and lwIP right with the linker's --wrap
(ARM7_WRAP and ARM9_WRAP in the Makefile). The linker leaves out a stand-in
that nothing calls: then this is a different version of the library, and what
the stand-in puts right needs a new look instead of getting lost unnoticed.
"""
import subprocess
import sys

nm, elf, names = sys.argv[1], sys.argv[2], sys.argv[3:]
symbols = {line.split()[-1] for line in subprocess.check_output([nm, elf], text=True).splitlines() if line.strip()}
lost = [n for n in names if "__wrap_" + n not in symbols]
if lost or not names:
    sys.exit(f"{elf}: nothing calls the stand-in for {', '.join(lost) or 'any function'} any more")
