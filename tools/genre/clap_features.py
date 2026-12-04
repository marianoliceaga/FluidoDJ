#!/usr/bin/env python3
"""CLAP embeddings for genre training, in the same CSV shape as `FluidoDJGenreTool features`.

    python tools/genre/clap_features.py features <list.csv> <out.csv> --model clap_audio.onnx

list.csv: file,label,group (paths absolute or relative to the list). For each file the
middle 30 seconds are cut in 10-second windows (at least one), resampled to 48 kHz mono,
run through the exported encoder (tools/genre/clap_export.py) and averaged: the same steps
the app takes (src/genre/ClapGenre.cpp). Writes file,label,group,clap_0..clap_511.

Can stand in for the tool in fetch_clips.py: pass a wrapper that runs this script.
"""
import argparse
import csv
import os
import sys

import librosa
import numpy as np
import onnxruntime as ort

SR, WINDOW = 48000, 480000


def windows(path):
    dur = librosa.get_duration(path=path)
    start = max(0.0, dur / 2 - 15)
    y, _ = librosa.load(path, sr=SR, mono=True, offset=start, duration=30)
    n = len(y) // WINDOW
    if n == 0:
        return None
    return np.stack([y[i * WINDOW:(i + 1) * WINDOW] for i in range(min(n, 3))]).astype(np.float32)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("command", choices=["features"])
    ap.add_argument("list")
    ap.add_argument("out")
    ap.add_argument("--model", default=os.environ.get("FLUIDODJ_CLAP_MODEL", "clap_audio.onnx"))
    a = ap.parse_args()

    opts = ort.SessionOptions()
    opts.intra_op_num_threads = os.cpu_count() or 4
    sess = ort.InferenceSession(a.model, opts, providers=["CPUExecutionProvider"])

    base = os.path.dirname(os.path.abspath(a.list))
    with open(a.list, newline="", encoding="utf-8") as f:
        rows = list(csv.DictReader(f))

    done = 0
    with open(a.out, "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["file", "label", "group"] + [f"clap_{i}" for i in range(512)])
        for i, r in enumerate(rows):
            path = r["file"] if os.path.isabs(r["file"]) else os.path.join(base, r["file"])
            try:
                x = windows(path)
                if x is None:
                    continue
                e = sess.run(None, {"audio": x})[0].mean(axis=0)
            except Exception as ex:
                print("skip", path, ex, file=sys.stderr)
                continue
            w.writerow([os.path.basename(path), r["label"], r.get("group", "")] + [f"{v:.6f}" for v in e])
            done += 1
            if (i + 1) % 100 == 0:
                print(f"{i + 1} / {len(rows)}", file=sys.stderr, flush=True)
    print(f"embeddings of {done} files, {len(rows) - done} failed", file=sys.stderr)


if __name__ == "__main__":
    main()
