"""Simulator tests: where things are, the version of the app, and how this run was started.

SPDX-License-Identifier: MIT
"""
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
IMG = os.path.join(ROOT, "build", "testimg")
_common = os.path.join(ROOT, "src", "core", "common", "dm_common.h")
_defines = dict(re.findall(r'#define (DM_VERSION_STR|DM_BUILD) "([^"]+)"', open(_common).read()))
RELEASED_AS = _defines["DM_VERSION_STR"]  # "1.4.0": on the start screen and in What's new
VERSION = RELEASED_AS + "." + _defines["DM_BUILD"]  # "1.4.0.2", with the build: everywhere else

KEEP = False  # --keep: the image copies and NAND backups of the repair runs stay
LANG = "en"  # --lang: the language that the console is set to
LANGUAGES = {"en": 1, "fr": 2, "de": 3, "it": 4, "es": 5}  # the numbers in its settings
