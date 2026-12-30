# Copyright 2026 Alex Garcia
# SPDX-License-Identifier: Apache-2.0
"""What the tests in Python share: a folder of their own that goes away at the end, building a test program with the compiler's checks for bad accesses, running it, and saying "right" or "WRONG"."""
import atexit, os, platform, shutil, signal, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
HERE = os.path.dirname(os.path.abspath(__file__)); SOURCE = os.path.dirname(HERE); T = tempfile.mkdtemp(prefix="planckBoot-"); atexit.register(shutil.rmtree, T, True); wrong = 0
for s in (signal.SIGTERM, signal.SIGHUP): signal.signal(s, lambda *_: sys.exit(1))        # so that the folder goes away then, too

def build(program, *sources):
    """sources: beginning with ../ for those of planckBoot. STORE=partition in the environment: the program reads its chip from a partition (store.h)"""
    if os.environ.get("STORE") == "partition": sources = [*dict.fromkeys([*sources, *(f"../{s}.c" for s in ("partition", "stage", "settings", "boot", "machine"))]), "-DPARTITION"]
    out = f"{T}/{program}"; arm = ["-march=armv8-a+crc"] if platform.machine() == "arm64" else []
    subprocess.run(["clang", "-O1", "-g", "-Wall", "-Wextra", *arm, "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-o", out, *(s if s[0] == "-" else os.path.join(HERE, s) for s in sources)], check=True); return out
def run(program, *words, **env):
    """What it prints; if it ends in any other way than with 0, also what the compiler's checks say. Words in capitals go into its environment"""
    r = subprocess.run([program, *map(str, words)], capture_output=True, text=True, errors="replace", env={**os.environ, **{k: str(v) for k, v in env.items()}})
    return r.stdout.rstrip("\n") if r.returncode == 0 else f"CRASH {r.returncode} {r.stdout[-200:]} {r.stderr[:700]}"
def all_of(work, items):
    """work(item) for each, several at a time; the answers in order"""
    with ThreadPoolExecutor(min(8, os.cpu_count() or 2)) as pool: return list(pool.map(work, items))

def check(what, have, want=True):
    global wrong
    if have == want: print(f"right: {what}", flush=True)
    else: wrong += 1; print(f"WRONG: {what}: {have!r}, not {want!r}", flush=True)
def check_all(what, rows):
    """One line for many of a kind. rows: (which one, have, want)"""
    global wrong
    rows = list(rows); bad = [r for r in rows if r[1] != r[2]]
    if not bad and rows: print(f"right: {what} ({len(rows)})", flush=True); return
    wrong += 1; print(f"WRONG: {what}: {len(bad)} of {len(rows)}", flush=True)
    for which, have, want in bad[:5]: print(f"       {which}: {have!r}, not {want!r}", flush=True)
def end(): print("ALL RIGHT" if not wrong else f"{wrong} WRONG", flush=True); sys.exit(bool(wrong))
