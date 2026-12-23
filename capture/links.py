"""Read PCI link state. Never writes to PCI configuration or sysfs."""

from pathlib import Path
from datetime import datetime, timezone
import argparse
import csv
import re
import sys
import time


def value(p):
    try:
        return p.read_text().strip()
    except OSError:
        return "unavailable"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("bdf", nargs="+", help="full host PCI address such as 0000:dd:00.0")
    ap.add_argument("--seconds", type=float, default=300)
    ap.add_argument("--interval", type=float, default=0.2)
    ap.add_argument("--root", type=Path, default=Path("/sys/bus/pci/devices"))
    args = ap.parse_args()
    if args.interval < 0.1 or args.seconds <= 0:
        ap.error("Use interval >=0.1s and positive duration")
    paths = {}
    for b in args.bdf:
        if not re.fullmatch(r"[0-9a-f]{4}:[0-9a-f]{2}:[0-9a-f]{2}\.[0-7]", b):
            ap.error("Use lowercase full BDF")
        p = (args.root / b).resolve()
        if not (p / "current_link_speed").exists():
            ap.error("No link speed for " + b)
        paths[b] = p
        if (p.parent / "current_link_speed").exists():
            paths[p.parent.name] = p.parent
    out = csv.writer(sys.stdout)
    out.writerow(
        ["utc", "pci", "speed", "width", "reset_methods", "correctable_errors"]
    )
    stop = time.monotonic() + args.seconds
    previous = {}
    heartbeat = 0.0
    while time.monotonic() < stop:
        refresh = time.monotonic() >= heartbeat
        if refresh:
            heartbeat = time.monotonic() + 1.0
        for b, p in paths.items():
            row = [
                value(p / k)
                for k in ("current_link_speed", "current_link_width", "reset_method")
            ]
            row.append(" | ".join(value(p / "aer_dev_correctable").splitlines()))
            if refresh or previous.get(b) != row:
                out.writerow([datetime.now(timezone.utc).isoformat(), b, *row])
                previous[b] = row
        sys.stdout.flush()
        time.sleep(args.interval)


if __name__ == "__main__":
    main()
