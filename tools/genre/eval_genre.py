#!/usr/bin/env python3
"""Measures FluidoDJ's genre detection on your own music, on your PC.

    python tools/genre/eval_genre.py list  out\\labels.csv  [--db %APPDATA%\\FluidoDJ\\library.db] [--per-family 400]
    python tools/genre/eval_genre.py embed out\\labels.csv out\\emb-unfused.npz --model unfused
    python tools/genre/eval_genre.py embed out\\labels.csv out\\emb-general.npz --model general
    python tools/genre/eval_genre.py eval  out\\labels.csv out\\emb-unfused.npz out\\emb-general.npz --report out\\report.md

list   Takes the tracks of FluidoDJ's library whose genre came with the file (genre_source
       empty: not written by the app), maps each genre to a family with tools/genre/genres.csv
       and the app's style table, and keeps up to --per-family tracks of each family
       (artists spread out). Columns: file,genre,family,group (group = artist).
embed  CLAP audio embeddings of each file the way the app takes them: up to three 10-second
       windows from the middle 30 seconds, 48 kHz mono, averaged. Saves the file names, the
       embeddings and the model's text embeddings of every genre in genres.csv.
eval   For each embedding file, with artists never on both sides (5 folds):
         zero-shot   compares the track with the text of each genre, sums the genres of each family
         knn         the closest tracks of your Collection (what the app would learn on the PC)
         probe       a trained classifier on the embeddings (like the app's factory model)
         combined    probe + knn + zero-shot
       and writes a report with per-family accuracy and no file names.

Nothing leaves the PC: the report has counts and percentages only.
Needs: torch, transformers==5.24.1, librosa, scikit-learn, numpy.
"""

import argparse
import collections
import csv
import os
import random
import re
import sqlite3
import sys
import unicodedata

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))

MODELS = {
    "unfused": ("laion/clap-htsat-unfused", "8fa0f1c6d0433df6e97c127f64b2a1d6c0dcda8a"),
    # larger_clap_music as published gives nearly the same embedding for any audio (20/12/2026)
    "general": ("laion/larger_clap_general", None),
}
PROMPTS = ("{} music", "This is a sound of {} music.", "A {} song.", "A recording of {} music.")
SR, WINDOW = 48000, 480000


# ---- genre -> family -------------------------------------------------------------------

def norm(s):
    s = unicodedata.normalize("NFKD", s.lower()).encode("ascii", "ignore").decode()
    s = s.replace("&", " and ").replace("-", " ").replace("_", " ")
    s = re.sub(r"[^a-z0-9 ]", " ", s)
    s = re.sub(r"\s+", " ", s).strip()
    aliases = {"dnb": "drum and bass", "d and b": "drum and bass", "hiphop": "hip hop", "rnb": "r and b",
               "r b": "r and b", "synthpop": "synth pop", "reggaeton": "reggaeton"}
    return aliases.get(s, s)


def read_genres():
    with open(os.path.join(HERE, "genres.csv"), encoding="utf-8") as fh:
        return [(r["genre"], r["family"]) for r in csv.DictReader(fh)]


def family_table():
    """genres.csv first, then the names of the app's style table (StyleCatalogData.cpp)."""
    table = {}
    for genre, family in read_genres():
        table.setdefault(norm(genre), family)
    path = os.path.join(ROOT, "src", "genre", "StyleCatalogData.cpp")
    if os.path.exists(path):
        text = open(path, encoding="utf-8").read()
        for m in re.finditer(r'\{ "([^"]+)", \{ ([^}]*)\}', text):
            for name in re.findall(r'"([^"]+)"', m.group(2)):
                table.setdefault(norm(name), m.group(1))
    return table


KEYWORDS = [  # checked in order when no exact name matches
    ("Tango Electrónico", ["electrotango", "neotango", "tango electronico", "electronic tango"]),
    ("Metal", ["metal", "metalcore", "deathcore", "djent"]),
    ("Punk, Emo y Post-punk", ["punk", "emo", "screamo", "post hardcore", "new wave"]),
    ("Drum & Bass", ["drum and bass", "jungle", "neurofunk"]),
    ("UK Bass y Club", ["dubstep", "garage", "grime", "bassline"]),
    ("Hard Dance", ["hardstyle", "hardcore", "gabber"]),
    ("Trance", ["trance", "psytrance", "goa"]),
    ("Cumbia y Cuarteto", ["cumbia", "cuarteto"]),
    ("Latino y urbano", ["reggaeton", "dembow", "trap latino", "latin trap", "rkt", "perreo"]),
    ("Tropical y Caribe", ["salsa", "bachata", "merengue", "son cubano", "bolero"]),
    ("Techno", ["techno"]),
    ("House", ["house"]),
    ("Disco y afines", ["disco"]),
    ("Breakbeats", ["breakbeat", "breaks", "big beat"]),
    ("Synth y Dark Wave", ["synthwave", "darkwave", "ebm", "coldwave", "vaporwave"]),
    ("Ambient y Downtempo", ["ambient", "downtempo", "chillout", "trip hop", "lounge"]),
    ("Hip-hop y R&B", ["hip hop", "rap", "trap", "r and b", "drill"]),
    ("Soul y Funk", ["soul", "funk"]),
    ("Jazz y Blues", ["jazz", "blues", "swing"]),
    ("Folk y Country", ["folk", "country", "bluegrass"]),
    ("Reggae y Ska", ["reggae", "ska", "dub"]),
    ("Rock", ["rock", "grunge", "shoegaze"]),
    ("Pop", ["pop"]),
    ("Electro", ["electro"]),
]
VAGUE = {"electronic", "electronica", "electronic music", "dance", "various", "other", "unknown", "music",
         "misc", "none", "genre", "soundtrack", "electronic dance music"}


def family_of(genre, table):
    parts = [genre] + re.split(r"[,;/|]", genre)
    parts = [norm(p) for p in parts if p.strip()]
    for p in parts:
        if p in table:
            return table[p]
    for p in parts:
        words = f" {p} "
        for family, keys in KEYWORDS:
            if any(f" {k} " in words for k in keys):
                return family
    return None


# ---- list ------------------------------------------------------------------------------

def cmd_list(a):
    db = a.db or os.path.join(os.environ.get("APPDATA", os.path.expanduser("~/.config")), "FluidoDJ", "library.db")
    con = sqlite3.connect(f"file:{db}?mode=ro", uri=True)
    rows = con.execute("SELECT path, artist, genre FROM tracks WHERE genre != '' AND genre_source = ''"
                       " AND COALESCE(removed, 0) = 0").fetchall()
    table = family_table()
    by_family = collections.defaultdict(list)
    unplaced = collections.Counter()
    for path, artist, genre in rows:
        if norm(genre) in VAGUE:
            continue
        family = family_of(genre, table)
        if not family:
            unplaced[genre] += 1
            continue
        if os.path.exists(path):
            by_family[family].append((path, genre, family, (artist or "").strip().lower() or os.path.dirname(path)))

    rng = random.Random(1)
    out = []
    for family, items in sorted(by_family.items()):
        # spread the picks over artists so one big discography doesn't fill the family
        by_artist = collections.defaultdict(list)
        for it in items:
            by_artist[it[3]].append(it)
        groups = list(by_artist.values())
        for g in groups:
            rng.shuffle(g)
        rng.shuffle(groups)
        picked = []
        while len(picked) < a.per_family and any(groups):
            for g in groups:
                if g and len(picked) < a.per_family:
                    picked.append(g.pop())
        out += picked
        print(f"{family}: {len(items)} tracks, {len(by_artist)} artists, keeping {len(picked)}")
    with open(a.out, "w", newline="", encoding="utf-8") as fh:
        w = csv.writer(fh)
        w.writerow(["file", "genre", "family", "group"])
        w.writerows(out)
    print(f"{len(out)} tracks -> {a.out}. Genres not placed in a family (top 30):")
    for genre, n in unplaced.most_common(30):
        print(f"  {n:5d}  {genre}")


# ---- embed -----------------------------------------------------------------------------

def load_model(name):
    import torch
    from transformers import ClapModel, ClapProcessor
    checkpoint, revision = MODELS[name]
    model = ClapModel.from_pretrained(checkpoint, revision=revision).eval()
    processor = ClapProcessor.from_pretrained(checkpoint, revision=revision)
    torch.set_num_threads(os.cpu_count() or 4)
    return model, processor


def as_tensor(out):
    import torch
    return out if torch.is_tensor(out) else out.pooler_output


def text_embeddings(model, processor, genres):
    import torch
    out = []
    for genre in genres:
        batch = processor(text=[p.format(genre) for p in PROMPTS], return_tensors="pt", padding=True)
        with torch.no_grad():
            e = torch.nn.functional.normalize(as_tensor(model.get_text_features(**batch)), dim=-1).mean(0)
        out.append(torch.nn.functional.normalize(e, dim=0).numpy())
    return np.stack(out).astype(np.float32)


def windows(path):
    import librosa
    dur = librosa.get_duration(path=path)
    start = max(0.0, dur / 2 - 15)
    y, _ = librosa.load(path, sr=SR, mono=True, offset=start, duration=30)
    n = len(y) // WINDOW
    if n == 0:
        return None
    return [y[i * WINDOW:(i + 1) * WINDOW] for i in range(min(n, 3))]


def cmd_embed(a):
    import torch
    model, processor = load_model(a.model)
    with open(a.labels, newline="", encoding="utf-8") as fh:
        rows = list(csv.DictReader(fh))

    done = {}
    if os.path.exists(a.out):  # resume
        old = np.load(a.out, allow_pickle=False)
        done = dict(zip(old["files"].tolist(), old["audio"]))
    genres = [g for g, _ in read_genres()]
    text = text_embeddings(model, processor, genres)
    scale = float(model.logit_scale_a.detach().exp())

    def save():
        files = list(done)
        np.savez(a.out, model=a.model, files=np.array(files), audio=np.stack([done[f] for f in files]) if files else np.zeros((0, 512)),
                 text=text, genres=np.array(genres), scale=scale)

    for i, r in enumerate(rows):
        if r["file"] in done:
            continue
        try:
            w = windows(r["file"])
            if w is None:
                continue
            batch = processor(audio=w, sampling_rate=SR, return_tensors="pt")
            with torch.no_grad():
                e = torch.nn.functional.normalize(as_tensor(model.get_audio_features(**batch)), dim=-1).mean(0)
            done[r["file"]] = e.numpy().astype(np.float32)
        except Exception as ex:
            print("skip", r["file"], ex, file=sys.stderr)
        if (i + 1) % 50 == 0:
            print(f"{i + 1} / {len(rows)}", flush=True)
            save()
    save()
    print(f"{len(done)} embeddings -> {a.out}")


# ---- eval ------------------------------------------------------------------------------

def factory_model():
    """The classifier the app ships (src/genre/ClapModelData.cpp), trained on unfused embeddings."""
    text = open(os.path.join(ROOT, "src", "genre", "ClapModelData.cpp"), encoding="utf-8").read()
    body = text[text.index("static const ModelData data {"):]
    classes = re.findall(r'"([^"]+)"', body.split("\n")[4])
    arrays = [np.array([float(v) for v in re.findall(r"(-?[0-9.]+(?:e-?[0-9]+)?)f", line)], dtype=np.float64)
              for line in body.split("\n") if line.strip().startswith("{ ") and "f," in line and '"' not in line]
    mean, scale, w1, b1, w2, b2 = arrays[:6]
    hidden = len(b1)
    return classes, mean, scale, w1.reshape(-1, hidden), b1, w2.reshape(hidden, -1), b2


def run_factory(X):
    classes, mean, scale, w1, b1, w2, b2 = factory_model()
    h = np.maximum(0, ((X - mean) / np.where(scale > 0, scale, 1)) @ w1 + b1)
    return classes, softmax(h @ w2 + b2)


def device_probe(X, y, n_classes, steps=200, rate=0.01, l2=1e-4):
    """The classifier the app trains on the PC (GenreMemory::trainIfChanged): softmax
    regression, families weighted equally, full-batch Adam."""
    n, d = X.shape
    count = np.bincount(y, minlength=n_classes)
    sw = 1.0 / (n_classes * np.maximum(count[y], 1))
    w = np.zeros((n_classes, d))
    b = np.zeros(n_classes)
    m = [0, 0]
    v = [0, 0]
    for t in range(1, steps + 1):
        logit = X @ w.T + b
        logit -= logit.max(1, keepdims=True)
        p = np.exp(logit)
        p /= p.sum(1, keepdims=True)
        p[np.arange(n), y] -= 1
        g = p * sw[:, None]
        grads = (g.T @ X + l2 * w, g.sum(0))
        for i, (param, grad) in enumerate(zip((w, b), grads)):
            m[i] = 0.9 * m[i] + 0.1 * grad
            v[i] = 0.999 * v[i] + 0.001 * grad * grad
            param -= rate * (m[i] / (1 - 0.9 ** t)) / (np.sqrt(v[i] / (1 - 0.999 ** t)) + 1e-8)
    return w, b


def softmax(x):
    x = x - x.max(axis=1, keepdims=True)
    e = np.exp(x)
    return e / e.sum(axis=1, keepdims=True)


def evaluate(labels_path, emb_path):
    from sklearn.linear_model import LogisticRegression
    from sklearn.model_selection import GroupKFold

    with open(labels_path, newline="", encoding="utf-8") as fh:
        meta = {r["file"]: r for r in csv.DictReader(fh)}
    z = np.load(emb_path, allow_pickle=False)
    files = [f for f in z["files"].tolist() if f in meta]
    index = {f: i for i, f in enumerate(z["files"].tolist())}
    A = z["audio"]  # read once: indexing the npz entry reloads the whole array
    X = np.stack([A[index[f]] for f in files])
    X /= np.linalg.norm(X, axis=1, keepdims=True)
    families = sorted({meta[f]["family"] for f in files})
    fam_id = {f: i for i, f in enumerate(families)}
    y = np.array([fam_id[meta[f]["family"]] for f in files])
    groups = np.array([meta[f]["group"] for f in files])
    true_genre = [norm(meta[f]["genre"]) for f in files]

    # zero-shot: genres of families that are in the test set only (the others are noise here)
    genre_names = z["genres"].tolist()
    genre_family = dict(read_genres())
    keep = [i for i, g in enumerate(genre_names) if genre_family.get(g) in fam_id]
    T = z["text"][keep]
    owner = np.array([fam_id[genre_family[genre_names[i]]] for i in keep])
    p_genre = softmax(float(z["scale"]) * X @ T.T)
    zs = np.zeros((len(X), len(families)))
    for j in range(len(families)):
        zs[:, j] = p_genre[:, owner == j].sum(axis=1)
    top_genre = [norm(genre_names[keep[k]]) for k in p_genre.argmax(axis=1)]

    knn = np.zeros_like(zs)
    probe = np.zeros_like(zs)
    device = np.zeros_like(zs)
    folds = GroupKFold(n_splits=5)
    for tr, te in folds.split(X, y, groups):
        sims = X[te] @ X[tr].T
        k = min(15, len(tr))
        idx = np.argpartition(-sims, k - 1, axis=1)[:, :k]
        for row, nb in enumerate(idx):
            w = np.exp(10 * sims[row, nb])
            for n, wt in zip(nb, w):
                knn[te[row], y[tr][n]] += wt
        knn[te] /= knn[te].sum(axis=1, keepdims=True)
        w, bias = device_probe(X[tr], y[tr], len(families))
        device[te] = softmax(X[te] @ w.T + bias)
        clf = LogisticRegression(max_iter=3000, class_weight="balanced")
        clf.fit(X[tr], y[tr])
        p = np.zeros((len(te), len(families)))
        p[:, clf.classes_] = clf.predict_proba(X[te])
        probe[te] = p

    results = collections.OrderedDict()
    is_unfused = str(z["model"]) == "unfused" if "model" in z.files else "unfused" in os.path.basename(emb_path)
    if is_unfused:
        # the app's factory classifier; its "Otros" is split over the families it doesn't know, by zero-shot
        classes, pf = run_factory(X)
        factory = np.zeros_like(zs)
        known = set()
        for c, name in enumerate(classes):
            if name in fam_id:
                factory[:, fam_id[name]] += pf[:, c]
                known.add(fam_id[name])
        if "Otros" in classes:
            other = pf[:, classes.index("Otros")]
            unknown = [j for j in range(len(families)) if j not in known]
            if unknown:
                share = zs[:, unknown] / np.maximum(zs[:, unknown].sum(axis=1, keepdims=True), 1e-9)
                factory[:, unknown] += other[:, None] * share
        factory /= np.maximum(factory.sum(axis=1, keepdims=True), 1e-9)
        results["factory (Otros split by zero-shot)"] = factory
    # kNN with the families' sizes taken out (big families otherwise win every vote)
    prior = np.bincount(y, minlength=len(families)) / len(y)
    knn_bal = knn / np.maximum(prior, 1e-9)
    knn_bal /= np.maximum(knn_bal.sum(axis=1, keepdims=True), 1e-9)

    results["zero-shot"] = zs
    results["knn"] = knn
    results["knn (balanced)"] = knn_bal
    results["probe (sklearn, trained on the Collection)"] = probe
    results["PC classifier (what the app trains)"] = device

    # Log-linear mixes: p ~ factory^a * probe^b * knn^c * zero-shot^d. The weights are picked
    # on one half of the artists and scored on the other (and the other way round), so the
    # number is not flattered by the search.
    opinions = {"factory": results.get("factory (Otros split by zero-shot)"), "probe": device,
                "knn": knn_bal, "zs": zs}
    opinions = {k: np.log(np.maximum(v, 1e-6)) for k, v in opinions.items() if v is not None}
    grid = {"factory": (0, 0.5, 1), "probe": (0, 0.5, 1, 2), "knn": (0, 0.5, 1), "zs": (0, 0.25, 0.5, 1, 2)}
    names = list(opinions)
    combos = [dict(zip(names, ws)) for ws in __import__("itertools").product(*[grid[n] for n in names])]
    combos = [c for c in combos if any(c.values())]

    def mixed(c):
        logit = sum(c[n] * opinions[n] for n in names)
        return softmax(logit)

    big = [j for j in range(len(families)) if (y == j).sum() >= 20] or list(range(len(families)))

    def score(p, rows):
        pred = p.argmax(1)
        return np.mean([(pred[rows][y[rows] == j] == j).mean() for j in big if (y[rows] == j).any()])

    artists = sorted(set(groups))
    random.Random(2).shuffle(artists)
    half = set(artists[: len(artists) // 2])
    rows_a = np.array([g in half for g in groups])
    rows_b = ~rows_a
    picked = []
    honest = np.zeros_like(zs)
    for tune, test in ((rows_a, rows_b), (rows_b, rows_a)):
        best = max(combos, key=lambda c: score(mixed(c), tune))
        picked.append(best)
        honest[test] = mixed(best)[test]
    final = max(combos, key=lambda c: score(mixed(c), np.ones(len(y), bool)))
    results["log mix, weights from the other half"] = honest

    # Gated: the PC classifier (with a little zero-shot) decides how much goes to the
    # families the factory knows; inside them the factory splits that share.
    if "factory" in names:
        classes = factory_model()[0]
        known = np.array([families[j] in classes for j in range(len(families))])
        for wz in (0.0, 0.25, 0.5):
            gate = softmax(np.log(np.maximum(device, 1e-6)) + wz * np.log(np.maximum(zs, 1e-6)))
            fk = results["factory (Otros split by zero-shot)"] * known
            fk /= np.maximum(fk.sum(1, keepdims=True), 1e-9)
            gated = np.where(known, gate[:, known].sum(1, keepdims=True) * fk, gate)
            results[f"gated (PC classifier + zero-shot {wz} decides, factory splits its families)"] = gated
    # the same without the factory classifier: what learning on the PC alone gives
    if "factory" in names:
        nf = [c for c in combos if c["factory"] == 0]
        best_nf = max(nf, key=lambda c: score(mixed(c), np.ones(len(y), bool)))
        label = ", ".join(f"{n} {best_nf[n]}" for n in names if n != "factory")
        results[f"log mix without factory ({label})"] = mixed(best_nf)
    # last: the mix the app would use (the threshold table below is about it)
    results[f"log mix for the app ({', '.join(f'{n} {final[n]}' for n in names)})"] = mixed(final)
    print("weights picked on each half:", picked, file=sys.stderr)
    return families, y, results, (top_genre, true_genre)


def accuracy(y, p, n):
    pred = p.argmax(axis=1)
    overall = float((pred == y).mean())
    per = [float((pred[y == j] == j).mean()) if (y == j).any() else float("nan") for j in range(n)]
    return overall, float(np.nanmean(per)), per


def cmd_eval(a):
    lines = ["# Genre detection on the own library", ""]
    for emb in a.embeddings:
        families, y, results, (top, truth) = evaluate(a.labels, emb)
        n = len(families)
        big = [j for j in range(n) if (y == j).sum() >= 20] or list(range(n))
        lines += [f"## {os.path.basename(emb)}", "", f"Tracks: {len(y)}, families: {n} ({len(big)} with 20+ tracks)", "",
                  "| Method | Accuracy | Balanced | Balanced, 20+ | Written at 85% right |", "|---|---|---|---|---|"]
        per_method = {}
        for name, p in results.items():
            overall, balanced, per = accuracy(y, p, n)
            per_method[name] = per
            conf, ok = p.max(axis=1), p.argmax(axis=1) == y
            order = np.argsort(-conf)
            precision = np.cumsum(ok[order]) / np.arange(1, len(y) + 1)
            reach = np.where(precision >= 0.85)[0]
            written = (reach.max() + 1) / len(y) if len(reach) else 0.0
            from_conf = f" (from {conf[order][reach.max()]:.3f})" if len(reach) else ""
            lines.append(f"| {name} | {overall:.1%} | {balanced:.1%} | {np.mean([per[j] for j in big]):.1%} | {written:.1%}{from_conf} |")
        mix = list(results.values())[-1]
        conf, right = mix.max(axis=1), mix.argmax(axis=1) == y
        lines += ["", "Writing only sure guesses (app mix): threshold, share of tracks written, right among them", ""]
        for th in (0.4, 0.5, 0.6, 0.7, 0.8):
            sel = conf >= th
            if sel.any():
                lines.append(f"- {th:.1f}: {sel.mean():.1%} written, {right[sel].mean():.1%} right")
        exact = np.mean([t == g for t, g in zip(top, truth)])
        lines += ["", f"Zero-shot exact genre (top-1 equals the file's genre): {exact:.1%}", "",
                  "| Family | Tracks | " + " | ".join(results) + " |",
                  "|---|---|" + "---|" * len(results)]
        for j, fam in enumerate(families):
            lines.append(f"| {fam} | {(y == j).sum()} | " + " | ".join(f"{per_method[m][j]:.0%}" for m in results) + " |")
        lines.append("")
    text = "\n".join(lines)
    print(text)
    if a.report:
        with open(a.report, "w", encoding="utf-8") as fh:
            fh.write(text)


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("list")
    p.add_argument("out")
    p.add_argument("--db")
    p.add_argument("--per-family", type=int, default=400)
    p = sub.add_parser("embed")
    p.add_argument("labels")
    p.add_argument("out")
    p.add_argument("--model", choices=list(MODELS), default="unfused")
    p = sub.add_parser("eval")
    p.add_argument("labels")
    p.add_argument("embeddings", nargs="+")
    p.add_argument("--report")
    a = ap.parse_args()
    {"list": cmd_list, "embed": cmd_embed, "eval": cmd_eval}[a.cmd](a)


if __name__ == "__main__":
    main()
