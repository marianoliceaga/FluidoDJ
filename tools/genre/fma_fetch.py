#!/usr/bin/env python3
"""Downloads the chosen FMA clips and computes their features, in batches.

    python tools/genre/fma_fetch.py selection.csv --tool <FluidoDJGenreTool> --out features.csv

Reads only the needed 30-second clips out of fma_large.zip (93 GiB) with HTTP range
requests, so the whole archive is never downloaded. Each batch is deleted once its
features are computed, which keeps disk use low. Needs the `remotezip` package.
"""

import argparse
import concurrent.futures
import csv
import os
import shutil
import subprocess
import sys
import threading

from remotezip import RemoteZip

LARGE_URL = "https://os.unil.cloud.switch.ch/fma/fma_large.zip"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("selection")
    ap.add_argument("--tool", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--work", default="clips")
    ap.add_argument("--batch", type=int, default=800)
    ap.add_argument("--threads", type=int, default=8)
    a = ap.parse_args()

    with open(a.selection, newline="", encoding="utf-8") as f:
        rows = list(csv.DictReader(f))

    local = threading.local()

    def archive():
        if not hasattr(local, "zip"):
            local.zip = RemoteZip(LARGE_URL)
            local.names = {os.path.basename(n): n for n in local.zip.namelist() if n.endswith(".mp3")}
        return local.zip, local.names

    def fetch(row, folder):
        name = f"{int(row['track_id']):06d}.mp3"
        try:
            z, names = archive()
            member = names.get(name)
            if member is None:
                return None
            target = os.path.join(folder, name)
            with z.open(member) as src, open(target, "wb") as dst:
                shutil.copyfileobj(src, dst)
            return name
        except Exception as e:  # a broken clip or a dropped connection: skip it
            print("skip", name, e, file=sys.stderr)
            return None

    header_written = False
    total = 0
    with open(a.out, "w", newline="", encoding="utf-8") as out:
        for start in range(0, len(rows), a.batch):
            batch = rows[start:start + a.batch]
            folder = os.path.join(a.work, f"batch{start // a.batch:03d}")
            os.makedirs(folder, exist_ok=True)
            with concurrent.futures.ThreadPoolExecutor(a.threads) as pool:
                names = list(pool.map(lambda r: fetch(r, folder), batch))

            listing = os.path.join(folder, "list.csv")
            with open(listing, "w", newline="", encoding="utf-8") as f:
                w = csv.writer(f)
                w.writerow(["file", "label", "group"])
                for row, name in zip(batch, names):
                    if name:
                        w.writerow([name, row["label"], row["group"]])

            features = os.path.join(folder, "features.csv")
            subprocess.run([a.tool, "features", listing, features], check=True)
            with open(features, encoding="utf-8") as f:
                lines = f.readlines()
            if not header_written and lines:
                out.write(lines[0])
                header_written = True
            out.writelines(lines[1:])
            out.flush()
            total += len(lines) - 1
            shutil.rmtree(folder)
            print(f"{start + len(batch)} / {len(rows)} fetched, {total} with features", file=sys.stderr)


if __name__ == "__main__":
    main()
