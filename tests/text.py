"""Passes on what a build says, at once, and fails at the end if some of it was not text: grep finds nothing in such a log,
so a search for a fault in it would look like "no fault". SPDX-License-Identifier: MIT"""
import os, re, sys
rest, n, bad = b"", 0, []

def look(line):
    global n
    n += 1
    try: ok = not re.search(r"[\x00-\x08\x0b\x0c\x0e-\x1a\x1c-\x1f\x7f]", line.decode())   # tabs and colours are fine
    except UnicodeDecodeError: ok = False
    if not ok: bad.append(f"line {n}: {line[:200]!r}")

while got := os.read(0, 65536):
    sys.stdout.buffer.write(got)
    sys.stdout.buffer.flush()
    *lines, rest = (rest + got).split(b"\n")
    for line in lines: look(line)
if rest: look(rest)
if bad: sys.exit("\n".join([f"\nNot text, so the log can't be searched ({len(bad)}):"] + bad[:10]))
