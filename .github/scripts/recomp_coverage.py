#!/usr/bin/env python3
"""Summarize one existing DCoTE convert.log without printing game content."""

import argparse
from pathlib import Path
import re


DISCOVERY = re.compile(
    r"^functions: (\d+) \(from data pointers (\d+), entry/calls/immediates (\d+)\)\s*$",
    re.MULTILINE,
)
TRANSLATION = re.compile(
    r"^translated (\d+) functions \((\d+) native\), (\d+) imports\s*$",
    re.MULTILINE,
)


def summarize(log):
    discoveries = DISCOVERY.findall(log)
    translations = TRANSLATION.findall(log)
    if len(discoveries) != 1 or len(translations) != 1:
        raise ValueError("expected one discovery summary and one completed translation summary")
    discovery = DISCOVERY.search(log)
    translation = TRANSLATION.search(log)
    if discovery.start() >= translation.start():
        raise ValueError("discovery summary must precede the translation summary")
    discovered, pointer_starts, other_starts = map(int, discovery.groups())
    emitted, native, import_slots = map(int, translation.groups())
    if discovered == 0 or discovered != pointer_starts + other_starts:
        raise ValueError("inconsistent discovered function counts")
    if not 0 < emitted <= discovered:
        raise ValueError("emitted count falls outside the discovered function count")

    return [
        f"Function entries emitted: {emitted:,} / {discovered:,} ({emitted / discovered:.2%})",
        f"Discovered via data pointers: {pointer_starts:,}",
        f"Discovered via entry points, calls and immediates: {other_starts:,}",
        f"Native replacements configured: {native:,}",
        f"PE import slots: {import_slots:,}",
    ]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path, help="convert.log from a single conversion")
    args = parser.parse_args()
    try:
        lines = summarize(args.log.read_text(encoding="utf-8", errors="replace"))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print("\n".join(lines))


if __name__ == "__main__":
    main()
