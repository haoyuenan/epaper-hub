#!/usr/bin/env python3
"""Allocate global firmware versions in one checkout, independently of OTA channels."""

import argparse
import json
import os
from pathlib import Path
import tempfile

LEDGER = Path(__file__).resolve().parents[1] / "firmware-versions.json"
X4 = "xteink-x4"
WAVE = "waveshare-154"
RP = "waveshare-rp2350"
MODELS = (X4, WAVE, RP)


def read(path=LEDGER):
    rows = json.loads(path.read_text())
    next_release = 4
    for patch, row in enumerate(rows, start=5):
        if row["version"] != f"v0.9.{patch}" or row["model"] not in MODELS:
            raise ValueError(f"Invalid firmware allocation at {patch}")
        if row["model"] == X4:
            if row["release"] != next_release:
                raise ValueError("X4 OTA serial out of sequence")
            next_release += 1
    return rows


def current(model, release=None):
    for row in reversed(read()):
        if row["model"] == model and (release is None or row.get("release") == release):
            return row
    raise SystemExit("No allocation. Reserve a firmware version first.")


def reserve(model, path=LEDGER):
    lock = path.with_suffix(".lock")
    try:
        fd = os.open(lock, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    except FileExistsError:
        raise SystemExit(f"Allocation in progress. Check {lock}")
    try:
        rows = read(path)
        row = {"version": f"v0.9.{5 + len(rows)}", "model": model}
        if model == X4:
            row["release"] = 4 + sum(r["model"] == X4 for r in rows)
        rows.append(row)
        with tempfile.NamedTemporaryFile("w", dir=path.parent, delete=False) as out:
            out.write("[\n  " + ",\n  ".join(map(json.dumps, rows)) + "\n]\n")
        Path(out.name).replace(path)
        return row
    finally:
        os.close(fd)
        lock.unlink()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("list", "reserve", "current"))
    parser.add_argument("model", nargs="?", choices=MODELS)
    args = parser.parse_args()
    if args.action == "list":
        for item in read():
            print(
                item["version"],
                item["model"],
                "r" + str(item["release"]) if "release" in item else "",
            )
    elif not args.model:
        parser.error("Specify a model")
    elif args.action == "current":
        print(current(args.model)["version"])
    else:
        print(json.dumps(reserve(args.model)))
