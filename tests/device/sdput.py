#!/usr/bin/env python3
# Retro Plus: copy test files to the Tab5's SD card over USB, for the device test.
#
# Copyright (C) 2026 Joshua Wowk
# SPDX-License-Identifier: GPL-2.0-or-later
"""Copy files to the SD card through the app's console command "plus file".

  sdput.py LOCAL REMOTE [LOCAL REMOTE ...]     REMOTE must be under /sdcard/retro
  sdput.py --delete REMOTE [REMOTE ...]

A file is first made at its full size, filled with zeros; then only the parts that are not all
zeros are sent, base64 in pieces of 300 bytes. Last, the card's size and FNV-1a checksum are
compared with the local file. Talks to the Tab5 with sappctl.py from Sentinel KVM's tools
($KVM_TOOLS, default ~/Repos/sentinel-kvm/tools), which picks the port ($SAPP_PORT first).
"""
import base64
import os
import sys

sys.path.insert(0, os.environ.get("KVM_TOOLS", os.path.expanduser("~/Repos/sentinel-kvm/tools")))
import sappctl  # noqa: E402

PIECE = 300


def fnv1a(data):
    h = 0x811C9DC5
    for b in data:
        h = ((h ^ b) * 0x01000193) & 0xFFFFFFFF
    return h


def send(con, line):
    """Run one console command; a line lost on USB is tried once more."""
    msg = ""
    for _ in range(2):
        ok, msg, _info, _rest = con.cmd(line, timeout=20)
        if ok:
            return msg
        print(f"again: {line[:60]} ({msg})", file=sys.stderr)
    sys.exit(f"FAIL {line[:60]}: {msg}")


def put(con, local, remote):
    with open(local, "rb") as f:
        data = f.read()
    send(con, f"plus file {remote} create {len(data)}")
    sent = 0
    for off in range(0, len(data), PIECE):
        part = data[off:off + PIECE]
        if any(part):
            send(con, f"plus file {remote} write {off} {base64.b64encode(part).decode()}")
            sent += len(part)
    got = send(con, f"plus file {remote} sum").strip()
    want = f"size={len(data)} fnv={fnv1a(data):08x}"
    if not got.endswith(want):
        sys.exit(f"FAIL {remote}: the card has \"{got}\", expected \"{want}\"")
    print(f"put {remote}: {len(data)} bytes ({sent} sent)")


def main():
    args = sys.argv[1:]
    port = sappctl.find_serial(None)
    if not port:
        sys.exit("no Tab5 serial port found")
    con = sappctl.Console(sappctl.SerialLink(port))
    if args[:1] == ["--delete"]:
        for remote in args[1:]:
            con.cmd(f"plus file {remote} delete", timeout=10)
        return
    if not args or len(args) % 2:
        sys.exit(__doc__)
    for local, remote in zip(args[0::2], args[1::2]):
        put(con, local, remote)


if __name__ == "__main__":
    main()
