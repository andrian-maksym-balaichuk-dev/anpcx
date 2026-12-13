#!/usr/bin/env python3
"""Prints the description of a GitHub release: what anpcx is, the changelog of one version, and how to install it.

usage: tools/release_notes.py version
"""
import pathlib
import re
import sys

CHANGELOG = pathlib.Path(__file__).resolve().parents[1] / "docs/CHANGELOG.md"
NOTES = """anpcx is a small driver on top of CMake, Meson, Ninja, ccache, Conan and vcpkg. It needs no changes to an existing
repository.

## Changes

{changes}

## Install

Download the archive for your system, check it against the `.sha256` file beside it, unpack it and put `bin` on your `PATH`.
`darwin` is macOS, 13.3 or later. The Linux binaries run on any distribution.

The macOS and Windows programs are not signed, so the system may warn when you open a downloaded one. Every archive
contains the license, the third-party notices and an SBOM (`share/doc/anpcx`).
"""


def changes(text, version):
    """The section of one version; links are relative to docs/, so only their text is kept."""
    section = re.search(rf"^## {re.escape(version)}(?![\w.]).*?\n(.*?)(?=^## |\Z)", text, re.MULTILINE | re.DOTALL)
    if not section or not section[1].strip():
        sys.exit(f"{CHANGELOG.name} says nothing about {version}")
    return re.sub(r"\[([^\]]+)\]\((?!http)[^)]+\)", r"\1", section[1].strip())


if __name__ == "__main__":
    print(NOTES.format(changes=changes(CHANGELOG.read_text(encoding="utf-8"), sys.argv[1])), end="")
