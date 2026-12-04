#!/usr/bin/env python3
# Retro Plus: check that the app fits the room Sentinel's launcher has for apps.
#
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
"""Fail when the app would not fit.

Sentinel gives an app its image rounded up to 64 KiB, plus each data partition of partitions.csv
(a core dump partition counts at most 256 KiB). The limit is the largest free block on the
reference Tab5 with its other apps installed: 2,752,512 bytes (2026-11-14). --limit changes it.

  tools/check_size.py [APP_DIR] [--limit BYTES]
"""
import argparse
import csv
import os
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("app", nargs="?", default=os.path.join(os.path.dirname(__file__), ".."))
    ap.add_argument("--limit", type=lambda s: int(s, 0), default=2752512)
    a = ap.parse_args()
    image = os.path.getsize(os.path.join(a.app, "build", "sentinel-retro-plus.bin"))
    need = (image + 0xFFFF) // 0x10000 * 0x10000
    with open(os.path.join(a.app, "partitions.csv")) as f:
        for row in csv.reader(f):
            row = [c.strip() for c in row]
            if len(row) >= 5 and not row[0].startswith("#") and row[1] == "data":
                size = int(row[4], 0)
                need += min(size, 0x40000) if row[2] == "coredump" else size
    print(f"sentinel-retro-plus needs {need} bytes of {a.limit} ({100 * need // a.limit}%)")
    return 0 if need <= a.limit else 1


if __name__ == "__main__":
    sys.exit(main())
