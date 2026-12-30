"""Run office_test or office_ui_test and sample only its LibreOffice descendants."""
import argparse
from pathlib import Path
import json
import os
import subprocess
import time

import psutil

parser = argparse.ArgumentParser()
parser.add_argument("tester", type=Path)
parser.add_argument("samples", type=Path)
parser.add_argument("engine", help="auto, native or path to soffice.com. For office_ui_test use auto, libre, repeat or partial.")
parser.add_argument("output", type=Path)
args = parser.parse_args()
if args.output.exists():
    raise SystemExit("Choose a fresh directory")
process = subprocess.Popen([args.tester.resolve(), args.samples.resolve(), args.engine, args.output.resolve()],
                           creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
parent = psutil.Process(process.pid)
peak = private_peak = samples = 0
seen = {}
start = time.monotonic()
while process.poll() is None:
    try:
        pieces = []
        for child in parent.children(recursive=True):
            if child.name().lower() in ("soffice.bin", "soffice.exe", "soffice.com"):
                pieces.append(child.memory_info())
                seen[child.pid] = child.create_time()
        if pieces:
            peak = max(peak, sum(x.rss for x in pieces))
            private_peak = max(private_peak, sum(x.private for x in pieces))
            samples += 1
    except (psutil.NoSuchProcess, psutil.AccessDenied):
        pass
    time.sleep(.04)
duration = time.monotonic() - start
time.sleep(.3)
alive = 0
for pid, birth in seen.items():
    try:
        if psutil.Process(pid).create_time() == birth:
            alive += 1
    except psutil.NoSuchProcess:
        pass
stats = {"exit_code": process.returncode, "elapsed_s": round(duration, 3), "lo_samples": samples,
         "lo_peak_working_set_bytes": peak, "lo_peak_private_bytes": private_peak, "lo_remaining": alive}
print(json.dumps(stats))
if args.output.is_dir():
    (args.output / "office-metrics.json").write_text(json.dumps(stats, indent=2), encoding="utf-8")
if process.returncode or alive:
    raise SystemExit(1)
