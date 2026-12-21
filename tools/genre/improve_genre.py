#!/usr/bin/env python3
"""Tries the genre-detection improvements of the 21/12/2026 plan on your own music, on your PC.

    python tools/genre/improve_genre.py meta    out\\labels.csv out\\labels2.csv [--db %APPDATA%\\FluidoDJ\\library.db]
    python tools/genre/improve_genre.py embed   out\\labels2.csv out\\emb9.npz
    python tools/genre/improve_genre.py eval    out\\labels2.csv out\\emb9.npz --factory-seen "D:\\Music\\House;D:\\Music\\Techno" --report out\\improve.md
    python tools/genre/improve_genre.py suspects out\\labels2.csv out\\emb9.npz out\\sospechosos.csv

meta      Adds album and folder to eval_genre.py's track list (from FluidoDJ's library).
embed     For each track, nine CLAP windows of 10 s: the app's three from the middle 30 s, and six
          spread from 20 % to 80 % of the track. Plus a few rhythm numbers measured on the six
          (tempo without any genre help, how marked the pulse is, onsets, bass share, dynamics).
eval      A fixed test set: one artist in five (by a hash of the name), leaving out the tracks the
          shipped classifier was trained on (--factory-seen folders). Everything is trained on the
          other artists and measured on that set only. Compares:
            what the app listens to (middle) / spread windows / all nine / spread with its spread
            with and without the rhythm numbers
            one write threshold vs. one per family (both picked on the training artists only)
            sharing the guess between tracks of the same album or folder
suspects  Tracks whose genre tag looks wrong: a classifier that never saw the track (nor its
          artist) is sure of another family. A CSV for you to review, with a per-folder summary.
          Nothing is changed in the files.

The report has numbers only; the suspects CSV has file names and stays on the PC.
Needs what eval_genre.py needs (torch, transformers==5.24.1, librosa, scikit-learn, numpy).
"""

import argparse
import collections
import csv
import hashlib
import os
import sqlite3
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import eval_genre as eg  # noqa: E402

SR, WINDOW = eg.SR, eg.WINDOW
MID, SPREAD = slice(0, 3), slice(3, 9)
CENTRES = (0.2, 0.32, 0.44, 0.56, 0.68, 0.8)


# ---- meta ------------------------------------------------------------------------------

def cmd_meta(a):
    db = a.db or os.path.join(os.environ.get("APPDATA", os.path.expanduser("~/.config")), "FluidoDJ", "library.db")
    con = sqlite3.connect(f"file:{db}?mode=ro", uri=True)
    info = {p: (al or "", ar or "", ti or "") for p, al, ar, ti in
            con.execute("SELECT path, album, artist, title FROM tracks")}
    with open(a.labels, newline="", encoding="utf-8") as fh:
        rows = list(csv.DictReader(fh))
    with open(a.out, "w", newline="", encoding="utf-8") as fh:
        w = csv.writer(fh)
        w.writerow(["file", "genre", "family", "group", "album", "dir", "artist", "title"])
        for r in rows:
            album, artist, title = info.get(r["file"], ("", "", ""))
            w.writerow([r["file"], r["genre"], r["family"], r["group"], album, os.path.dirname(r["file"]), artist, title])
    print(f"{len(rows)} tracks -> {a.out}")


# ---- embed -----------------------------------------------------------------------------

def load_windows(path):
    """The app's three middle windows, then six spread ones (None where the track is too short)."""
    import librosa
    dur = librosa.get_duration(path=path)
    start = max(0.0, dur / 2 - 15)
    y, _ = librosa.load(path, sr=SR, mono=True, offset=start, duration=30)
    n = min(3, len(y) // WINDOW)
    if n == 0:
        return None, None
    mid = [y[i * WINDOW:(i + 1) * WINDOW] for i in range(n)]
    while len(mid) < 3:
        mid.append(mid[-1])
    spread = []
    if dur >= 60:
        for c in CENTRES:
            s, _ = librosa.load(path, sr=SR, mono=True, offset=max(0.0, c * dur - 5), duration=10)
            if len(s) >= WINDOW:
                spread.append(s[:WINDOW])
    if len(spread) < 6:
        spread = None
    return mid, spread


def rhythm(chunks):
    """Tempo without genre help, pulse strength, onsets, bass share and dynamics, over the chunks."""
    import librosa
    bpms, strengths, onsets, bass, dyn = [], [], [], [], []
    for y in chunks:
        y = librosa.resample(y, orig_sr=SR, target_sr=22050)
        oenv = librosa.onset.onset_strength(y=y, sr=22050, hop_length=512)
        fps = 22050 / 512
        ac = librosa.autocorrelate(oenv - oenv.mean())
        lo, hi = int(fps * 60 / 200), int(fps * 60 / 60)
        if ac[0] <= 0 or hi >= len(ac):
            continue
        lag = lo + int(np.argmax(ac[lo:hi + 1]))
        bpms.append(60 * fps / lag)
        strengths.append(ac[lag] / ac[0])
        onsets.append(np.log1p(oenv.mean()))
        spec = np.abs(librosa.stft(y, n_fft=2048, hop_length=1024)) ** 2
        freqs = librosa.fft_frequencies(sr=22050, n_fft=2048)
        bass.append(spec[freqs < 150].sum() / max(spec.sum(), 1e-12))
        rms = librosa.feature.rms(y=y, hop_length=1024)[0]
        dyn.append(np.std(20 * np.log10(np.maximum(rms, 1e-5))))
    if not bpms:
        return np.zeros(7, np.float32)
    bpm = float(np.median(bpms))
    octave = np.log2(bpm / 60) % 1.0
    return np.array([np.log2(bpm / 120), np.sin(2 * np.pi * octave), np.cos(2 * np.pi * octave),
                     np.mean(strengths), np.mean(onsets), np.mean(bass), np.mean(dyn)], np.float32)


def cmd_embed(a):
    import torch
    model, processor = eg.load_model("unfused")
    with open(a.labels, newline="", encoding="utf-8") as fh:
        rows = list(csv.DictReader(fh))
    done, rh = {}, {}
    if os.path.exists(a.out):  # resume
        old = np.load(a.out, allow_pickle=False)
        for f, e, r in zip(old["files"].tolist(), old["audio9"], old["rhythm"]):
            done[f], rh[f] = e, r
    genres = [g for g, _ in eg.read_genres()]
    text = eg.text_embeddings(model, processor, genres)
    scale = float(model.logit_scale_a.detach().exp())

    def save():
        files = list(done)
        np.savez(a.out, files=np.array(files),
                 audio9=np.stack([done[f] for f in files]) if files else np.zeros((0, 9, 512), np.float16),
                 rhythm=np.stack([rh[f] for f in files]) if files else np.zeros((0, 7), np.float32),
                 text=text, genres=np.array(genres), scale=scale)

    for i, r in enumerate(rows):
        if r["file"] in done:
            continue
        try:
            mid, spread = load_windows(r["file"])
            if mid is None:
                continue
            chunks = mid + (spread or mid + mid)  # short tracks: the middle twice stands in for the spread
            batch = processor(audio=chunks, sampling_rate=SR, return_tensors="pt")
            with torch.no_grad():
                e = torch.nn.functional.normalize(eg.as_tensor(model.get_audio_features(**batch)), dim=-1)
            done[r["file"]] = e.numpy().astype(np.float16)
            rh[r["file"]] = rhythm(spread or mid)
        except Exception as ex:
            print("skip", r["file"], ex, file=sys.stderr)
        if (i + 1) % 50 == 0:
            print(f"{i + 1} / {len(rows)}", flush=True)
            save()
    save()
    print(f"{len(done)} tracks -> {a.out}")


# ---- shared ----------------------------------------------------------------------------

def unit(x):
    return x / np.maximum(np.linalg.norm(x, axis=-1, keepdims=True), 1e-9)


def load(labels_path, emb_path):
    with open(labels_path, newline="", encoding="utf-8") as fh:
        meta = {r["file"]: r for r in csv.DictReader(fh)}
    z = np.load(emb_path, allow_pickle=False)
    names = z["files"].tolist()
    keep = [i for i, f in enumerate(names) if f in meta]
    files = [names[i] for i in keep]
    E = z["audio9"][keep].astype(np.float32)
    R = z["rhythm"][keep].astype(np.float32)
    rows = [meta[f] for f in files]
    families = sorted({r["family"] for r in rows})
    fid = {f: i for i, f in enumerate(families)}
    y = np.array([fid[r["family"]] for r in rows])
    return files, rows, E, R, y, families, z


def views(E, R):
    """The ways of turning the nine windows (and the rhythm numbers) into one vector."""
    mid, spread, all9 = unit(E[:, MID].mean(1)), unit(E[:, SPREAD].mean(1)), unit(E.mean(1))
    spread_sd = E[:, SPREAD].std(1)
    rz = (R - R.mean(0)) / np.maximum(R.std(0), 1e-6)
    out = collections.OrderedDict()
    out["middle 30 s (the app today)"] = (mid, mid)
    out["6 spread windows"] = (spread, spread)
    out["all 9 windows"] = (all9, all9)
    out["6 spread, mean + spread"] = (np.hstack([spread, spread_sd]), spread)
    # 2x today's time: the app's three middle windows plus three spread ones away from the middle
    # (centres 20 %, 32 % and 80 %); the shipped classifier keeps hearing the middle three
    six = E[:, [0, 1, 2, 3, 4, 8]]
    out["middle + 3 spread (2x), mean + spread"] = (np.hstack([unit(six.mean(1)), six.std(1)]), unit(six.mean(1)))
    out["middle + 3 spread (2x)"] = (unit(six.mean(1)), unit(six.mean(1)))
    for w in (0.05, 0.15):
        out[f"middle + rhythm x{w}"] = (np.hstack([mid, w * rz]), mid)
        out[f"6 spread + rhythm x{w}"] = (np.hstack([spread, w * rz]), spread)
        out[f"all 9 + rhythm x{w}"] = (np.hstack([all9, w * rz]), all9)
    return out


def zero_shot(z, X512, families):
    fid = {f: i for i, f in enumerate(families)}
    genre_names = z["genres"].tolist()
    gf = dict(eg.read_genres())
    keep = [i for i, g in enumerate(genre_names) if gf.get(g) in fid]
    owner = np.array([fid[gf[genre_names[i]]] for i in keep])
    p = eg.softmax(float(z["scale"]) * X512 @ z["text"][keep].T)
    zs = np.zeros((len(X512), len(families)))
    for j in range(len(families)):
        zs[:, j] = p[:, owner == j].sum(1)
    return zs


def factory_probs(X512, zs, families):
    """The shipped classifier, its "Otros" split over the families it doesn't know by zero-shot."""
    classes, pf = eg.run_factory(X512)
    fid = {f: i for i, f in enumerate(families)}
    out = np.zeros_like(zs)
    known = set()
    for c, name in enumerate(classes):
        if name in fid:
            out[:, fid[name]] += pf[:, c]
            known.add(fid[name])
    if "Otros" in classes:
        unknown = [j for j in range(len(families)) if j not in known]
        if unknown:
            share = zs[:, unknown] / np.maximum(zs[:, unknown].sum(1, keepdims=True), 1e-9)
            out[:, unknown] += pf[:, classes.index("Otros")][:, None] * share
    out /= np.maximum(out.sum(1, keepdims=True), 1e-9)
    return out, np.array([f in classes for f in families])


def gated(device, factory, known):
    """The app's mix: the Collection's classifier decides the share of the factory's families,
    the factory splits it."""
    fk = factory * known
    fk /= np.maximum(fk.sum(1, keepdims=True), 1e-9)
    return np.where(known, device[:, known].sum(1, keepdims=True) * fk, device)


def knn_balanced(Xtr, ytr, Xte, n):
    sims = unit(Xte[:, :512]) @ unit(Xtr[:, :512]).T
    k = min(15, len(Xtr))
    idx = np.argpartition(-sims, k - 1, axis=1)[:, :k]
    out = np.zeros((len(Xte), n))
    for r, nb in enumerate(idx):
        np.add.at(out[r], ytr[nb], np.exp(10 * sims[r, nb]))
    prior = np.maximum(np.bincount(ytr, minlength=n) / len(ytr), 1e-9)
    out = out / prior
    return out / np.maximum(out.sum(1, keepdims=True), 1e-9)


def collection(Xtr, ytr, Xte, n):
    w, b = eg.device_probe(Xtr, ytr, n)
    return eg.softmax(Xte @ w.T + b)


def oof(X, y, groups, n, fn, folds=5):
    from sklearn.model_selection import GroupKFold
    out = np.zeros((len(X), n))
    for tr, te in GroupKFold(n_splits=folds).split(X, y, groups):
        out[te] = fn(X[tr], y[tr], X[te], n)
    return out


def written_oracle(p, y):
    conf, ok = p.max(1), p.argmax(1) == y
    order = np.argsort(-conf)
    prec = np.cumsum(ok[order]) / np.arange(1, len(y) + 1)
    reach = np.where(prec >= 0.85)[0]
    return (reach.max() + 1) / len(y) if len(reach) else 0.0


def pick_threshold(conf, ok, target=0.85, min_n=5):
    """The lowest confidence from which at least `target` of the guesses are right."""
    order = np.argsort(-conf)
    prec = np.cumsum(ok[order]) / np.arange(1, len(conf) + 1)
    good = [i for i in range(min_n - 1, len(conf)) if prec[i] >= target]
    return float(conf[order][max(good)]) if good else 2.0


def thresholds(p, y, n):
    conf, pred = p.max(1), p.argmax(1)
    ok = pred == y
    glob = pick_threshold(conf, ok)
    per = np.full(n, glob)
    for j in range(n):
        sel = pred == j
        if sel.sum() >= 10:
            # never lower than 0.5 nor higher than "never": a family the model is rarely sure of keeps the global one
            per[j] = max(0.5, min(pick_threshold(conf[sel], ok[sel]), 2.0)) if sel.sum() else glob
    return glob, per


def write_stats(p, y, th):
    conf, pred = p.max(1), p.argmax(1)
    sel = conf >= (th[pred] if np.ndim(th) else th)
    return sel.mean(), (pred[sel] == y[sel]).mean() if sel.any() else float("nan")


def album_keys(rows):
    out = []
    for r in rows:
        album = eg.norm(r.get("album", ""))
        out.append((r["dir"], album) if album else (r["dir"], ""))
    return out


def smooth(p, keys, rows, alpha, alpha_comp, idx=None):
    """Shares the guess between tracks of the same album (or folder): each track's log-probabilities
    are mixed with the mean of the others'. A group with 3+ artists counts as a compilation."""
    idx = np.arange(len(p)) if idx is None else idx
    logp = np.log(np.maximum(p, 1e-6))
    members = collections.defaultdict(list)
    for i in idx:
        members[keys[i]].append(i)
    out = p.copy()
    for m in members.values():
        if len(m) < 2:
            continue
        artists = {eg.norm(rows[i].get("artist", "") or rows[i]["group"]) for i in m}
        a = alpha_comp if len(artists) >= 3 else alpha
        if a == 0:
            continue
        total = logp[m].sum(0)
        for i in m:
            others = (total - logp[i]) / (len(m) - 1)
            out[i] = eg.softmax(((1 - a) * logp[i] + a * others)[None])[0]
    return out


def balanced(p, y, fams):
    pred = p.argmax(1)
    return float(np.mean([(pred[y == j] == j).mean() for j in fams]))


# ---- eval ------------------------------------------------------------------------------

def cmd_eval(a):
    files, rows, E, R, y, families, z = load(a.labels, a.emb)
    n = len(families)
    groups = np.array([r["group"] for r in rows])
    seen_prefixes = [os.path.normcase(os.path.normpath(s)) + os.sep for s in (a.factory_seen or "").split(";") if s.strip()]
    seen = np.array([any(os.path.normcase(os.path.normpath(f)).startswith(s) for s in seen_prefixes) for f in files])
    test_artist = np.array([int(hashlib.md5(g.encode("utf-8")).hexdigest(), 16) % 5 == 0 for g in groups])
    test = test_artist & ~seen
    train = ~test_artist
    print(f"tracks {len(y)}, seen by the factory {seen.sum()}, test {test.sum()}, train {train.sum()}", file=sys.stderr)
    tr, te = np.where(train)[0], np.where(test)[0]
    big = [j for j in range(n) if (y[te] == j).sum() >= 5]

    lines = ["# Genre detection: the 21/12/2026 plan, measured", "",
             f"Tracks: {len(y)} in {n} families. Fixed test set: {len(te)} tracks of {len(set(groups[te]))} artists "
             f"(one artist in five, none of the {int(seen.sum())} tracks the shipped classifier was trained on). "
             f"Training: {len(tr)} tracks of the other artists. Balanced = mean over the {len(big)} families with 5+ test tracks.", "",
             "Test families: " + ", ".join(f"{families[j]} {int((y[te] == j).sum())}" for j in range(n)), "",
             "## What it listens to", "",
             "| Listens to | Method | Accuracy | Balanced | Written at 85 % (best case) |", "|---|---|---|---|---|"]
    best = None
    per_family = collections.OrderedDict()
    store = {}
    # The shipped classifier and the zero-shot split of its "Otros" always hear the middle 30 s,
    # as they were trained; only the Collection's classifier gets the other listenings.
    # --factory-windows centre: the two spread windows around the middle (centres 44 % and 56 %),
    # so the app needs only the six spread windows (about twice today's time instead of three times)
    mid512 = unit(E[:, MID].mean(1)) if a.factory_windows == "middle" else unit(E[:, 5:7].mean(1))
    zs_mid = zero_shot(z, mid512, families)
    fac_mid, known = factory_probs(mid512, zs_mid, families)
    for name, (X, X512) in views(E, R).items():
        fac = fac_mid
        dev = collection(X[tr], y[tr], X[te], n)
        knn = knn_balanced(X[tr], y[tr], X[te], n)
        app = gated(dev, fac[te], known)
        for label, p in (("Collection classifier", dev), ("15 neighbours", knn), ("app mix (gated)", app)):
            acc = float((p.argmax(1) == y[te]).mean())
            bal = balanced(p, y[te], big)
            lines.append(f"| {name} | {label} | {acc:.1%} | {bal:.1%} | {written_oracle(p, y[te]):.1%} |")
            if label == "app mix (gated)":
                per_family[name] = p
                if best is None or bal > best[1]:
                    best = (name, bal)
        store[name] = (X, X512, fac, known)

    lines += ["", "Per family (app mix):", "", "| Family | Test | " + " | ".join(per_family) + " |",
              "|---|---|" + "---|" * len(per_family)]
    for j in range(n):
        if (y[te] == j).any():
            lines.append(f"| {families[j]} | {int((y[te] == j).sum())} | " +
                         " | ".join(f"{(p.argmax(1)[y[te] == j] == j).mean():.0%}" for p in per_family.values()) + " |")

    # thresholds and albums: on the app's listening and on the best one
    for name in dict.fromkeys(["middle 30 s (the app today)", best[0]] + list(a.also or [])):
        X, X512, fac, known = store[name]
        # out-of-fold guesses on the training artists, to pick thresholds and album weights honestly
        p_tr = gated(oof(X[tr], y[tr], groups[tr], n, collection), fac[tr], known)
        p_te = per_family[name]
        glob, per = thresholds(p_tr, y[tr], n)
        lines += ["", f"## Writing the genre, listening to: {name}", "",
                  "Thresholds picked on the training artists (85 % right there), applied to the test set.", "",
                  "| Rule | Written | Right among written |", "|---|---|---|"]
        for label, th in ((f"one threshold ({glob:.2f})", glob), ("one per family", per), ("the app's 0.65", 0.65),
                          ("0.70", 0.70), ("0.75", 0.75), ("0.80", 0.80), ("0.85", 0.85), ("0.90", 0.90)):
            share, right = write_stats(p_te, y[te], th)
            lines.append(f"| {label} | {share:.1%} | {right:.1%} |")
        lines += ["", "Per-family thresholds: " + ", ".join(f"{families[j]} {per[j]:.2f}" for j in range(n) if per[j] < 2), ""]

        lines += ["## Sharing the guess within an album / folder", "",
                  "Weights picked on the training artists. A group with 3+ artists counts as a compilation.", "",
                  "| Group by | Weight (album, compilation) | Accuracy | Balanced | Written (one threshold) | Right among written |",
                  "|---|---|---|---|---|---|"]
        acc0 = float((p_te.argmax(1) == y[te]).mean())
        lines.append(f"| nothing | - | {acc0:.1%} | {balanced(p_te, y[te], big):.1%} | "
                     f"{write_stats(p_te, y[te], glob)[0]:.1%} | {write_stats(p_te, y[te], glob)[1]:.1%} |")
        for label, keys in (("album tag (folder when empty)", album_keys(rows)), ("folder", [(r["dir"], "") for r in rows])):
            grid = [(x, c) for x in (0, 0.25, 0.5, 0.75) for c in (0, 0.25, 0.5)]
            full_tr = np.zeros((len(y), n))
            full_tr[tr] = p_tr
            score = lambda w: balanced(smooth(full_tr, keys, rows, *w, idx=tr)[tr], y[tr], [j for j in range(n) if (y[tr] == j).sum() >= 5])
            w = max(grid, key=score)
            full_te = np.zeros((len(y), n))
            full_te[te] = p_te
            q = smooth(full_te, keys, rows, *w, idx=te)[te]
            q_tr = smooth(full_tr, keys, rows, *w, idx=tr)[tr]
            g2 = thresholds(q_tr, y[tr], n)[0]
            share, right = write_stats(q, y[te], g2)
            lines.append(f"| {label} | {w[0]}, {w[1]} | {(q.argmax(1) == y[te]).mean():.1%} | {balanced(q, y[te], big):.1%} | "
                         f"{share:.1%} (from {g2:.2f}) | {right:.1%} |")
        sizes = collections.Counter(album_keys([rows[i] for i in te]))
        lines += ["", f"Test tracks whose album has other test tracks: {sum(c for c in sizes.values() if c > 1)} of {len(te)}.", ""]

    text = "\n".join(lines)
    print(text)
    if a.report:
        with open(a.report, "w", encoding="utf-8") as fh:
            fh.write(text)


# ---- suspects --------------------------------------------------------------------------

def cmd_suspects(a):
    files, rows, E, R, y, families, z = load(a.labels, a.emb)
    n = len(families)
    groups = np.array([r["group"] for r in rows])
    X = views(E, R)[a.view][0]
    # never the factory classifier here: it was trained on many of these tracks
    p = 0.5 * oof(X, y, groups, n, collection) + 0.5 * oof(X, y, groups, n, knn_balanced)
    pred, conf = p.argmax(1), p.max(1)
    own = p[np.arange(len(y)), y]
    sus = np.where((own < a.own_below) & (conf >= a.sure_from) & (pred != y))[0]
    sus = sorted(sus, key=lambda i: (rows[i]["dir"].lower(), -conf[i]))
    with open(a.out, "w", newline="", encoding="utf-8-sig") as fh:
        w = csv.writer(fh, delimiter=a.sep)
        w.writerow(["carpeta", "disco", "artista", "título", "archivo", "género en el archivo", "familia",
                    "familia que sugiere", "seguridad", "corregir (sí/no/otra familia)"])
        for i in sus:
            r = rows[i]
            w.writerow([r["dir"], r.get("album", ""), r.get("artist", "") or r["group"], r.get("title", ""),
                        os.path.basename(r["file"]), r["genre"], r["family"], families[pred[i]], f"{conf[i]:.0%}", ""])
    by_dir = collections.defaultdict(list)
    for i in range(len(y)):
        by_dir[rows[i]["dir"]].append(i)
    summary = os.path.splitext(a.out)[0] + "-carpetas.csv"
    with open(summary, "w", newline="", encoding="utf-8-sig") as fh:
        w = csv.writer(fh, delimiter=a.sep)
        w.writerow(["carpeta", "temas medidos", "sospechosos", "familia en las etiquetas", "familia que más sugiere"])
        for d, m in sorted(by_dir.items(), key=lambda kv: -sum(1 for i in kv[1] if i in set(sus))):
            s = [i for i in m if i in set(sus)]
            if not s:
                continue
            tagged = collections.Counter(rows[i]["family"] for i in m).most_common(1)[0][0]
            sug = collections.Counter(families[pred[i]] for i in s).most_common(1)[0][0]
            w.writerow([d, len(m), len(s), tagged, sug])
    print(f"{len(sus)} suspects of {len(y)} -> {a.out} (summary by folder: {summary})")
    print("By family (tagged -> suggested), counts only:")
    for (t, s), c in collections.Counter((rows[i]["family"], families[pred[i]]) for i in sus).most_common(25):
        print(f"  {c:4d}  {t} -> {s}")


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("meta")
    p.add_argument("labels")
    p.add_argument("out")
    p.add_argument("--db")
    p = sub.add_parser("embed")
    p.add_argument("labels")
    p.add_argument("out")
    p = sub.add_parser("eval")
    p.add_argument("labels")
    p.add_argument("emb")
    p.add_argument("--factory-seen", help="folders the shipped classifier was trained on, separated by ;")
    p.add_argument("--factory-windows", choices=("middle", "centre"), default="middle",
                   help="what the shipped classifier hears: the app's middle 30 s, or two of the spread windows")
    p.add_argument("--report")
    p.add_argument("--also", action="append", help="also give the threshold/album tables for this listening")
    p = sub.add_parser("suspects")
    p.add_argument("labels")
    p.add_argument("emb")
    p.add_argument("out")
    p.add_argument("--view", default="6 spread windows")
    p.add_argument("--own-below", type=float, default=0.10, help="the file's family gets less than this")
    p.add_argument("--sure-from", type=float, default=0.50, help="and another family at least this")
    p.add_argument("--sep", default=";", help="CSV separator (; opens directly in Excel in Spanish)")
    a = ap.parse_args()
    {"meta": cmd_meta, "embed": cmd_embed, "eval": cmd_eval, "suspects": cmd_suspects}[a.cmd](a)


if __name__ == "__main__":
    main()
