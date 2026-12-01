#!/usr/bin/env python3
"""Chooses the Free Music Archive tracks the genre model is trained on.

    python tools/genre/fma_select.py --tool <FluidoDJGenreTool> --out selection.csv [--per-family 900]

Only tracks whose license allows a paid app to learn from them: Creative Commons
Attribution (BY), Attribution-ShareAlike (BY-SA), CC0 and public domain. NonCommercial
and NoDerivatives tracks are left out.

Each track is labelled with a style family using the app's own mapping (the tool's
`families` command), from the most specific FMA genres it has. Tracks whose genres point
to two different families, or only to broad ones ("Electronic"), are left out. The
families are capped at --per-family tracks and each artist at --per-artist tracks per
family, so that no artist dominates.

Downloads fma_metadata.zip (342 MiB) from the FMA dataset (github.com/mdeff/fma) when
it is not in --metadata-dir.
"""

import argparse
import ast
import collections
import csv
import hashlib
import os
import random
import subprocess
import sys
import urllib.request
import zipfile

METADATA_URL = "https://os.unil.cloud.switch.ch/fma/fma_metadata.zip"
METADATA_SHA1 = "f0df49ffe5f2a6008d7dc83c6915b31835dfe733"


def license_ok(text):
    t = (text or "").lower()
    if "noncommercial" in t or "non-commercial" in t or "noderiv" in t or "no deriv" in t:
        return False
    return "attribution" in t or "cc0" in t or "zero" in t or "public domain" in t or "cc by" in t


def ensure_metadata(folder):
    os.makedirs(folder, exist_ok=True)
    tracks, genres = os.path.join(folder, "tracks.csv"), os.path.join(folder, "genres.csv")
    if os.path.exists(tracks) and os.path.exists(genres):
        return tracks, genres
    archive = os.path.join(folder, "fma_metadata.zip")
    if not os.path.exists(archive):
        print("downloading", METADATA_URL, file=sys.stderr)
        urllib.request.urlretrieve(METADATA_URL, archive)
    sha1 = hashlib.sha1()
    with open(archive, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            sha1.update(block)
    if sha1.hexdigest() != METADATA_SHA1:
        sys.exit("fma_metadata.zip: wrong checksum")
    with zipfile.ZipFile(archive) as z:
        for name in ("fma_metadata/tracks.csv", "fma_metadata/genres.csv"):
            target = os.path.join(folder, os.path.basename(name))
            if not os.path.exists(target):
                with z.open(name) as src, open(target, "wb") as dst:
                    dst.write(src.read())
    return os.path.join(folder, "tracks.csv"), os.path.join(folder, "genres.csv")


def families_of(tool, titles):
    out = subprocess.run([tool, "families"], input="\n".join(titles) + "\n", capture_output=True,
                         text=True, check=True).stdout
    result = {}
    for line in out.splitlines():
        title, _, family = line.partition("\t")
        result[title.strip()] = family.strip()
    return result


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--tool", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--metadata-dir", default="fma_metadata")
    ap.add_argument("--per-family", type=int, default=900)
    ap.add_argument("--per-artist", type=int, default=4)
    ap.add_argument("--min-family", type=int, default=60, help="families with fewer tracks are left out")
    ap.add_argument("--seed", type=int, default=7)
    a = ap.parse_args()

    tracks_csv, genres_csv = ensure_metadata(a.metadata_dir)

    genres = {}
    parents = {}
    with open(genres_csv, newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            genres[int(row["genre_id"])] = row["title"]
            parents[int(row["genre_id"])] = int(row["parent"] or 0)
    family = families_of(a.tool, sorted(set(genres.values())))

    def depth(g):
        d = 0
        while parents.get(g, 0):
            g, d = parents[g], d + 1
        return d

    # tracks.csv has two header rows (table, column); data starts on the fourth line.
    with open(tracks_csv, newline="", encoding="utf-8") as f:
        reader = csv.reader(f)
        top, sub = next(reader), next(reader)
        next(reader)
        columns = {(t, s): i for i, (t, s) in enumerate(zip(top, sub))}
        col = lambda t, s: columns[(t, s)]
        rows = list(reader)

    licenses = collections.Counter()
    candidates = collections.defaultdict(list)
    skipped = collections.Counter()
    for r in rows:
        if len(r) < len(top):
            continue
        tid = r[0]
        lic = r[col("track", "license")]
        licenses[lic] += 1
        if not license_ok(lic):
            skipped["license"] += 1
            continue
        try:
            ids = ast.literal_eval(r[col("track", "genres_all")] or "[]")
        except (ValueError, SyntaxError):
            ids = []
        if not ids:
            skipped["no genre"] += 1
            continue

        specific = [g for g in sorted(ids, key=depth, reverse=True)]
        fams = {family.get(genres.get(g, ""), "") for g in specific}
        dance = {f for f in fams if f and f != "Otros"}
        if len(dance) == 1:
            label = dance.pop()
        elif len(dance) > 1:
            skipped["two families"] += 1
            continue
        elif "Otros" in fams:
            label = "Otros"  # rock, folk, jazz, experimental...: not a dance family
        else:
            skipped["too broad"] += 1
            continue

        artist = r[col("artist", "id")]
        credit = (r[col("artist", "name")], r[col("track", "title")])
        candidates[label].append((tid, artist, lic, credit))

    rng = random.Random(a.seed)
    chosen = []
    report = []
    for label in sorted(candidates):
        items = candidates[label]
        rng.shuffle(items)
        per_artist = collections.Counter()
        picked = []
        for tid, artist, lic, (artist_name, title) in items:
            if per_artist[artist] >= a.per_artist:
                continue
            per_artist[artist] += 1
            picked.append((tid, label, artist, lic, artist_name, title))
            if len(picked) >= a.per_family:
                break
        report.append(f"{label}: {len(items)} eligible, {len(picked)} chosen, {len(per_artist)} artists")
        if len(picked) >= a.min_family:
            chosen += picked
        else:
            report[-1] += " (too few: left out)"

    with open(a.out, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["track_id", "label", "group", "license", "artist", "title"])
        w.writerows(chosen)

    print("\n".join(report), file=sys.stderr)
    print("skipped:", dict(skipped), file=sys.stderr)
    print("licenses allowed:", sum(n for l, n in licenses.items() if license_ok(l)), "of", sum(licenses.values()),
          file=sys.stderr)
    print(len(chosen), "tracks chosen", file=sys.stderr)


if __name__ == "__main__":
    main()
