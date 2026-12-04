#!/usr/bin/env python3
"""Trains FluidoDJ's offline genre model and writes it as C++ (src/genre/GenreModelData.cpp).

    python tools/genre/train.py features.csv --out src/genre/GenreModelData.cpp \
        --report docs/genre-model-report.md --trained-on "FMA, CC BY/BY-SA/CC0, 6000 clips" [--real]

features.csv comes from `FluidoDJGenreTool features` (file,label,group,<features>), or with
--clap from tools/genre/clap_features.py (CLAP embeddings, written to src/genre/ClapModelData.cpp).
Tracks of one group (an artist) stay on the same side of the train/validation split,
so the score is not inflated by the same artist on both sides.

The model is a one-hidden-layer network (ReLU, softmax) trained with Adam and early
stopping. The write threshold is the lowest confidence at which, on the validation set,
at least --precision of the guesses are right: only those are written to file tags.
Needs only numpy.
"""

import argparse
import csv
import datetime
import sys

import numpy as np

FEATURE_VERSION = 1  # must match genre::featureVersion in src/genre/GenreFeatures.h
CLAP_VERSION = 1001  # must match genre::clap::embeddingVersion in src/genre/ClapGenre.h


def load(path):
    with open(path, newline="", encoding="utf-8") as f:
        reader = csv.reader(f)
        header = next(reader)
        rows = [r for r in reader if len(r) == len(header)]
    labels = np.array([r[1] for r in rows])
    groups = np.array([r[2] or r[0] for r in rows])
    x = np.array([[float(v) for v in r[3:]] for r in rows], dtype=np.float64)
    return header[3:], x, labels, groups


def split_by_group(groups, labels, valid_share, rng):
    """Whole groups go to validation until each label has about valid_share of its tracks there."""
    valid = np.zeros(len(groups), dtype=bool)
    for label in np.unique(labels):
        idx = np.where(labels == label)[0]
        label_groups = np.unique(groups[idx])
        rng.shuffle(label_groups)
        target = valid_share * len(idx)
        taken = 0
        for g in label_groups:
            if taken >= target:
                break
            members = idx[groups[idx] == g]
            valid[members] = True
            taken += len(members)
    return ~valid, valid


def softmax(z):
    z = z - z.max(axis=1, keepdims=True)
    e = np.exp(z)
    return e / e.sum(axis=1, keepdims=True)


def train(x, y, xv, yv, classes, hidden, epochs, lr, l2, seed, weights):
    rng = np.random.default_rng(seed)
    n_in, n_out = x.shape[1], len(classes)
    w1 = rng.normal(0, np.sqrt(2.0 / n_in), (n_in, hidden))
    b1 = np.zeros(hidden)
    w2 = rng.normal(0, np.sqrt(2.0 / hidden), (hidden, n_out))
    b2 = np.zeros(n_out)
    params = [w1, b1, w2, b2]
    m = [np.zeros_like(p) for p in params]
    v = [np.zeros_like(p) for p in params]
    onehot = np.eye(n_out)[y]
    sample_w = weights[y]

    def forward(a):
        h = np.maximum(0, a @ params[0] + params[1])
        return h, softmax(h @ params[2] + params[3])

    best, best_params, patience, step = -1.0, None, 0, 0
    batch = 64
    for epoch in range(epochs):
        order = rng.permutation(len(x))
        for start in range(0, len(x), batch):
            i = order[start:start + batch]
            h, p = forward(x[i])
            d2 = (p - onehot[i]) * sample_w[i, None] / sample_w[i].sum()
            g_w2 = h.T @ d2 + l2 * params[2]
            g_b2 = d2.sum(axis=0)
            dh = (d2 @ params[2].T) * (h > 0)
            g_w1 = x[i].T @ dh + l2 * params[0]
            g_b1 = dh.sum(axis=0)
            step += 1
            for k, g in enumerate([g_w1, g_b1, g_w2, g_b2]):
                m[k] = 0.9 * m[k] + 0.1 * g
                v[k] = 0.999 * v[k] + 0.001 * g * g
                mh = m[k] / (1 - 0.9 ** step)
                vh = v[k] / (1 - 0.999 ** step)
                params[k] -= lr * mh / (np.sqrt(vh) + 1e-8)

        _, pv = forward(xv)
        # Balanced accuracy: every family counts the same, however many tracks it has.
        score = np.mean([np.mean(pv[yv == c].argmax(axis=1) == c) for c in range(n_out) if np.any(yv == c)])
        if score > best + 1e-4:
            best, best_params, patience = score, [p.copy() for p in params], 0
        else:
            patience += 1
            if patience >= 15:
                break

    params = best_params
    return params, forward, best


def threshold_for(conf, correct, precision):
    """Lowest confidence from which the guesses reach the precision (1.0 when none does)."""
    order = np.argsort(-conf)
    hits = np.cumsum(correct[order])
    count = np.arange(1, len(order) + 1)
    ok = np.where(hits / count >= precision)[0]
    if len(ok) == 0:
        return 1.0, 0.0
    last = ok.max()
    return float(conf[order][last]), float(count[last] / len(order))


def cpp_floats(values):
    return ", ".join(f"{v:.7g}f" for v in np.asarray(values).ravel())


def write_cpp(path, classes, mean, scale, params, threshold, trained_on, real, clap=False):
    w1, b1, w2, b2 = params
    lines = [
        "// Generated by tools/genre/train.py on " + datetime.date.today().isoformat() + ". Do not edit:",
        "// train again instead (see docs/GENRE.md).",
        "",
        '#include "genre/GenreModel.h"',
        "",
        "namespace bati::genre",
        "{",
        "",
        "const ModelData& " + ("clapModelData()" if clap else "modelData()"),
        "{",
        "    static const ModelData data {",
        f"        {CLAP_VERSION if clap else FEATURE_VERSION},",
        f"        {'true' if real else 'false'},",
        "        " + '"' + trained_on.replace('"', "'") + '",',
        "        { " + ", ".join('"' + c + '"' for c in classes) + " },",
        "        { " + cpp_floats(mean) + " },",
        "        { " + cpp_floats(scale) + " },",
        f"        {w1.shape[1]},",
        "        { " + cpp_floats(w1) + " },",
        "        { " + cpp_floats(b1) + " },",
        "        { " + cpp_floats(w2) + " },",
        "        { " + cpp_floats(b2) + " },",
        f"        {threshold:.4f}f,",
        "    };",
        "    return data;",
        "}",
        "",
        "} // namespace bati::genre",
        "",
    ]
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("features")
    ap.add_argument("--out", required=True)
    ap.add_argument("--report")
    ap.add_argument("--trained-on", default="")
    ap.add_argument("--real", action="store_true", help="trained on real music (the app uses it)")
    ap.add_argument("--hidden", type=int, default=48)
    ap.add_argument("--epochs", type=int, default=300)
    ap.add_argument("--lr", type=float, default=0.002)
    ap.add_argument("--l2", type=float, default=1e-3)
    ap.add_argument("--precision", type=float, default=0.85)
    ap.add_argument("--valid", type=float, default=0.2)
    ap.add_argument("--seed", type=int, default=7)
    ap.add_argument("--clap", action="store_true", help="the features are CLAP embeddings (clap_features.py): "
                    "writes clapModelData() for src/genre/ClapModelData.cpp")
    a = ap.parse_args()

    names, x, labels, groups = load(a.features)
    if a.clap and x.shape[1] != 512:
        sys.exit(f"--clap needs 512 embedding columns, the file has {x.shape[1]}")
    classes = sorted(np.unique(labels))
    y = np.array([classes.index(l) for l in labels])
    rng = np.random.default_rng(a.seed)
    tr, va = split_by_group(groups, labels, a.valid, rng)

    mean = x[tr].mean(axis=0)
    scale = x[tr].std(axis=0)
    scale[scale < 1e-9] = 1.0
    z = (x - mean) / scale

    counts = np.bincount(y[tr], minlength=len(classes)).astype(float)
    weights = counts.sum() / (len(classes) * np.maximum(counts, 1))  # balance the families

    params, forward, balanced = train(z[tr], y[tr], z[va], y[va], classes, a.hidden, a.epochs,
                                      a.lr, a.l2, a.seed, weights)
    _, pv = forward(z[va])
    guess = pv.argmax(axis=1)
    conf = pv.max(axis=1)
    correct = (guess == y[va]).astype(float)
    threshold, coverage = threshold_for(conf, correct, a.precision)

    write_cpp(a.out, classes, mean, scale, params, threshold, a.trained_on, a.real, a.clap)

    report = [
        "# Genre model report",
        "",
        f"Trained {datetime.date.today().isoformat()} on: {a.trained_on or a.features}",
        "",
        f"- Tracks: {len(x)} ({tr.sum()} training, {va.sum()} validation; artists never on both sides)",
        f"- Network: {x.shape[1]} features, {a.hidden} hidden units, {len(classes)} families",
        f"- Validation accuracy: {correct.mean():.1%} (balanced: {balanced:.1%})",
        f"- Written to tags from confidence {threshold:.2f}: {coverage:.1%} of the tracks, "
        f"{a.precision:.0%} of them right",
        "",
        "| Family | Tracks | Validation | Right |",
        "|---|---|---|---|",
    ]
    for c, name in enumerate(classes):
        n = int((y == c).sum())
        nv = int((y[va] == c).sum())
        acc = correct[y[va] == c].mean() if nv else float("nan")
        report.append(f"| {name} | {n} | {nv} | {acc:.0%} |")

    report += ["", "Confusions (validation, rows = truth):", "", "| | " + " | ".join(classes) + " |",
               "|---" * (len(classes) + 1) + "|"]
    for c, name in enumerate(classes):
        row = [int(((y[va] == c) & (guess == k)).sum()) for k in range(len(classes))]
        report.append(f"| {name} | " + " | ".join(str(v) for v in row) + " |")

    text = "\n".join(report) + "\n"
    print(text)
    if a.report:
        with open(a.report, "w", encoding="utf-8") as f:
            f.write(text)


if __name__ == "__main__":
    sys.exit(main())
