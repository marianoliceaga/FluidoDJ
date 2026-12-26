#!/usr/bin/env python3
"""Downloads the two Spleeter networks FluidoDJ finds vocals with, and checks them.

    python tools/vocals/fetch_models.py <folder>

They are Deezer's 2-stem Spleeter models (MIT, code and models:
https://joss.theoj.org/papers/10.21105/joss.02154), converted to ONNX with 16-bit weights by
the sherpa-onnx project. The revision and the checksums are pinned, so a file that changes
there fails here. Then build with -DFLUIDODJ_VOCAL_MODELS=<folder>.
"""

import hashlib
import pathlib
import sys
import urllib.request

BASE = ("https://huggingface.co/csukuangfj/sherpa-onnx-spleeter-2stems-fp16/resolve/"
        "93ba771920ade509f8cbd6825b1a90856c797e08/")
MODELS = {
    "spleeter_vocals.onnx": ("vocals.fp16.onnx", "24cef84aedcd1fe87c0b743ef3370ad34dc1fabf6c9014d6128a75a538c7b668"),
    "spleeter_accompaniment.onnx": ("accompaniment.fp16.onnx", "d14cea55793cc531a5875f5f4da08207d1c5ab9292e8e0099a104eecb014fcc0"),
}


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    folder = pathlib.Path(sys.argv[1])
    folder.mkdir(parents=True, exist_ok=True)
    for name, (remote, sha256) in MODELS.items():
        target = folder / name
        if not target.exists() or hashlib.sha256(target.read_bytes()).hexdigest() != sha256:
            data = urllib.request.urlopen(BASE + remote, timeout=300).read()
            found = hashlib.sha256(data).hexdigest()
            if found != sha256:
                sys.exit(f"{remote}: checksum {found}, expected {sha256}")
            target.write_bytes(data)
        print(target)


if __name__ == "__main__":
    main()
