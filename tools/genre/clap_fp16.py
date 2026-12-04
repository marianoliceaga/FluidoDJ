#!/usr/bin/env python3
"""Halves the size of the exported CLAP encoder: large weights are stored as float16 and cast
back to float32 when the model loads, so every computation stays float32. Checks it still
matches the float32 model.

    python tools/genre/clap_fp16.py clap_audio.onnx clap_audio-fp16.onnx
"""
import sys

import numpy as np
import onnx
import onnxruntime as ort
from onnx import helper, numpy_helper

src, dst = sys.argv[1], sys.argv[2]
model = onnx.load(src)
g = model.graph
casts, kept = [], []
for init in g.initializer:
    if init.data_type == onnx.TensorProto.FLOAT and np.prod(init.dims) >= 1024:
        w = numpy_helper.to_array(init).astype(np.float16)
        half = numpy_helper.from_array(w, init.name + "_fp16")
        kept.append(half)
        casts.append(helper.make_node("Cast", [half.name], [init.name], to=onnx.TensorProto.FLOAT))
    else:
        kept.append(init)
del g.initializer[:]
g.initializer.extend(kept)
for node in reversed(casts):
    g.node.insert(0, node)
onnx.save(model, dst)

rng = np.random.default_rng(3)
t = np.arange(480000) / 48000
audio = np.stack([0.3 * np.sin(2 * np.pi * 55 * t) * (np.sin(2 * np.pi * 2.1 * t) > 0) + 0.05 * rng.standard_normal(480000),
                  0.2 * rng.standard_normal(480000), 0.4 * np.sign(np.sin(2 * np.pi * 220 * t))]).astype(np.float32)
a = ort.InferenceSession(src, providers=["CPUExecutionProvider"]).run(None, {"audio": audio})[0]
b = ort.InferenceSession(dst, providers=["CPUExecutionProvider"]).run(None, {"audio": audio})[0]
cos = (a * b).sum(1) / np.linalg.norm(a, axis=1) / np.linalg.norm(b, axis=1)
print("fp16 weights vs fp32 cosine", cos)
assert cos.min() > 0.999, "float16 weights drift too far"
