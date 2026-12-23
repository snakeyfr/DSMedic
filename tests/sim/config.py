"""Simulator tests: where things are, the version of the app, and how this run was started.

SPDX-License-Identifier: MIT
"""
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
IMG = os.path.join(ROOT, "build", "testimg")
_common = os.path.join(ROOT, "src", "core", "common", "dm_common.h")
VERSION = re.search(r'DM_VERSION_STR "([^"]+)"', open(_common).read()).group(1)

KEEP = False  # --keep: the image copies and NAND backups of the repair runs stay
LANG = "en"  # --lang: the language that the console is set to
LANGUAGES = {"en": 1, "fr": 2, "de": 3, "it": 4, "es": 5}  # the numbers in its settings
