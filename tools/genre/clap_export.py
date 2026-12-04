#!/usr/bin/env python3
"""Exports CLAP's audio encoder (laion/clap-htsat-unfused, Apache-2.0) to ONNX for FluidoDJ.

    python tools/genre/clap_export.py --out clap_audio.onnx [--int8]

The exported graph takes raw audio, so the app needs no mel code of its own:

    input  "audio"      float32 [batch, 480000]   10 s, mono, 48 kHz, -1..1
    output "embedding"  float32 [batch, 512]      CLAP's audio embedding

The log-mel front end is rebuilt from matrix products (Hann window, |STFT|^2, Slaney mel,
10*log10), the same as transformers' ClapFeatureExtractor for this checkpoint, and the
script checks that the ONNX output matches the Python pipeline before saving.
Needs: torch, transformers, onnx, onnxruntime (and onnxscript for the exporter). The release
workflow runs it with the versions pinned there, then clap_fp16.py.
"""

import argparse

import numpy as np
import torch
from transformers import ClapFeatureExtractor, ClapModel

CHECKPOINT = "laion/clap-htsat-unfused"
REVISION = "8fa0f1c6d0433df6e97c127f64b2a1d6c0dcda8a"  # the weights the classifier was trained on
SR, N_FFT, HOP, SAMPLES = 48000, 1024, 480, 480000


class ClapAudio(torch.nn.Module):
    def __init__(self, model, mel):
        super().__init__()
        self.model = model
        n = torch.arange(N_FFT, dtype=torch.float64)
        window = 0.5 - 0.5 * torch.cos(2 * torch.pi * n / N_FFT)  # periodic Hann
        k = torch.arange(N_FFT // 2 + 1, dtype=torch.float64)
        angle = 2 * torch.pi * n[:, None] * k[None, :] / N_FFT
        self.register_buffer("cos", (window[:, None] * torch.cos(angle)).float())
        self.register_buffer("sin", (window[:, None] * -torch.sin(angle)).float())
        self.register_buffer("mel", torch.tensor(mel, dtype=torch.float32))  # [513, 64]
        frames = 1 + SAMPLES // HOP
        self.register_buffer("index", (torch.arange(frames)[:, None] * HOP + torch.arange(N_FFT)[None, :]).long())

    def forward(self, audio):
        x = torch.nn.functional.pad(audio[:, None, :], (N_FFT // 2, N_FFT // 2), mode="reflect")[:, 0, :]
        frames = x[:, self.index]                              # [B, 1001, 1024]
        power = (frames @ self.cos) ** 2 + (frames @ self.sin) ** 2
        logmel = 10.0 * torch.log10(torch.clamp(power @ self.mel, min=1e-10))
        out = self.model.get_audio_features(input_features=logmel[:, None, :, :])
        if not torch.is_tensor(out):
            out = out.pooler_output
        return out


def reference(fe, model, audio):
    inp = fe(list(audio), sampling_rate=SR, return_tensors="pt")
    with torch.no_grad():
        out = model.get_audio_features(**inp)
    return (out if torch.is_tensor(out) else out.pooler_output).numpy()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--int8", action="store_true", help="also write <out>-int8.onnx (dynamic quantization)")
    a = ap.parse_args()

    fe = ClapFeatureExtractor.from_pretrained(CHECKPOINT, revision=REVISION)
    model = ClapModel.from_pretrained(CHECKPOINT, revision=REVISION).eval()
    wrapper = ClapAudio(model, np.array(fe.mel_filters_slaney)).eval()

    rng = np.random.default_rng(1)
    t = np.arange(SAMPLES) / SR
    test = np.stack([0.3 * np.sin(2 * np.pi * 110 * t) * (np.sin(2 * np.pi * 2 * t) > 0) + 0.05 * rng.standard_normal(SAMPLES),
                     0.2 * rng.standard_normal(SAMPLES)]).astype(np.float32)

    ref = reference(fe, model, test)
    with torch.no_grad():
        mine = wrapper(torch.from_numpy(test)).numpy()
    print("torch front end vs transformers: max diff", float(np.abs(mine - ref).max()))

    torch.onnx.export(wrapper, (torch.from_numpy(test),), a.out, input_names=["audio"], output_names=["embedding"],
                      dynamic_axes={"audio": {0: "batch"}, "embedding": {0: "batch"}}, opset_version=17, dynamo=False)

    import onnxruntime as ort
    sess = ort.InferenceSession(a.out, providers=["CPUExecutionProvider"])
    got = sess.run(None, {"audio": test})[0]
    cos = (got * ref).sum(1) / np.linalg.norm(got, axis=1) / np.linalg.norm(ref, axis=1)
    print("onnx vs transformers: max diff", float(np.abs(got - ref).max()), "cosine", cos)
    assert cos.min() > 0.999, "ONNX export does not match"

    if a.int8:
        from onnxruntime.quantization import QuantType, quantize_dynamic
        q = a.out.replace(".onnx", "-int8.onnx")
        quantize_dynamic(a.out, q, weight_type=QuantType.QInt8)
        got = ort.InferenceSession(q, providers=["CPUExecutionProvider"]).run(None, {"audio": test})[0]
        cos = (got * ref).sum(1) / np.linalg.norm(got, axis=1) / np.linalg.norm(ref, axis=1)
        print("int8 vs transformers: cosine", cos)


if __name__ == "__main__":
    main()
