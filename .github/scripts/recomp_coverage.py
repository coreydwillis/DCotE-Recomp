#!/usr/bin/env python3
"""Summarize one Win32 conversion without printing game content."""

import argparse
from pathlib import Path
import re


DISCOVERY = re.compile(
    r"^functions: (\d+) \(from data pointers (\d+), entry/calls/immediates (\d+)\)\s*$",
    re.MULTILINE,
)
TRANSLATION = re.compile(
    r"^translated (\d+) functions \((\d+) native\), "
    r"(?:(\d+) imports|(\d+) of (\d+) imports referenced)\s*$",
    re.MULTILINE,
)


def summarize(log):
    discoveries = list(DISCOVERY.finditer(log))
    translations = list(TRANSLATION.finditer(log))
    if len(discoveries) != 1 or len(translations) != 1:
        raise ValueError("expected one discovery line and one translation line from translate32.c or recomp_w32.py")
    discovery, = discoveries
    translation, = translations
    if discovery.start() >= translation.start():
        raise ValueError("discovery summary must precede the translation summary")
    discovered, pointer_starts, other_starts = map(int, discovery.groups())
    emitted, native, c_slots, referenced, python_slots = translation.groups()
    emitted, native = int(emitted), int(native)
    import_slots = int(c_slots or python_slots)
    if discovered == 0 or discovered != pointer_starts + other_starts:
        raise ValueError("inconsistent discovered function counts")
    if not 0 < emitted <= discovered:
        raise ValueError("emitted count falls outside the discovered function count")

    lines = [
        f"Function entries emitted: {emitted:,} / {discovered:,} ({emitted / discovered:.2%})",
        f"Discovered via data pointers: {pointer_starts:,}",
        f"Discovered via entry points, calls and immediates: {other_starts:,}",
        f"Native replacements configured: {native:,}",
        f"PE import slots: {import_slots:,}",
    ]
    if referenced is not None:
        lines.append(f"Import names referenced: {int(referenced):,}")
    return lines


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path, help="log from one Win32 conversion")
    args = parser.parse_args()
    try:
        lines = summarize(args.log.read_text(encoding="utf-8", errors="replace"))
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print("\n".join(lines))


if __name__ == "__main__":
    main()
