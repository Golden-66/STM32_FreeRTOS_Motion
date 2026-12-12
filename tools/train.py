"""Train and export a tiny Conv1D classifier. Default data are synthetic."""
import argparse
import csv
import json
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
CLASSES = ("idle", "left", "right", "shake")
N, AXES, CHANNELS, KERNEL, BINS = 52, 6, 12, 5, 4


def synthetic(count, seed):
    rng = np.random.default_rng(seed)
    labels = np.arange(count) % len(CLASSES)
    rng.shuffle(labels)
    t = np.arange(N)
    rows = []
    for label in labels:
        signal = rng.normal(0, rng.uniform(.008, .023), (N, AXES))
        signal[:, :3] += rng.uniform(-.4, .4, 3)
        signal[:, 3:] += rng.uniform(-.03, .03, 3)
        center = rng.uniform(19, 32)
        gain = rng.uniform(.24, .63)
        if label in (1, 2):
            width = rng.uniform(2.5, 4.8)
            pulse = np.exp(-.5 * ((t - center + 5) / width)**2)
            pulse -= np.exp(-.5 * ((t - center - 5) / width)**2)
            signal[:, 0] += (1 if label == 2 else -1) * gain * pulse
            signal[:, 4] += rng.uniform(-.12, .12) * pulse
        elif label == 3:
            envelope = np.exp(-.5 * ((t - center) / rng.uniform(6, 12))**2)
            wave = np.sin(t * rng.uniform(.63, 1.45) + rng.uniform(0, 6.28)) * envelope
            signal[:, 0] += gain * wave
            signal[:, 1] += gain * rng.uniform(.28, .78) * wave
            signal[:, 5] += gain * rng.uniform(.25, .85) * wave
        rows.append(np.clip(np.rint(signal * 32768), -32768, 32767).astype(np.int16))
    return np.asarray(rows), labels


def read_csv(path):
    windows, labels = [], []
    with path.open(newline="", encoding="utf-8") as data:
        for line, row in enumerate(csv.reader(data), 1):
            if len(row) != N * AXES + 1 or row[0] not in CLASSES:
                raise ValueError(f"{path}:{line}: expected a class and 312 raw sensor values")
            values = [int(value) for value in row[1:]]
            if any(not -32768 <= value <= 32767 for value in values):
                raise ValueError(f"{path}:{line}: raw sensor value out of range")
            windows.append(values)
            labels.append(CLASSES.index(row[0]))
    if not windows:
        raise ValueError(f"{path}: empty dataset")
    return np.array(windows, dtype=np.int16).reshape(-1, N, AXES), np.asarray(labels)


def input_int(raw):
    x = raw.astype(np.int32)
    x[..., :3] -= np.trunc(x[..., :3].mean(axis=1)).astype(np.int32)[:, None, :]
    return np.clip(np.trunc(x / 256), -127, 127).astype(np.int32)


def patches(x):
    return np.lib.stride_tricks.sliding_window_view(x, KERNEL, axis=1)[:, ::2].transpose(0, 1, 3, 2).reshape(len(x), 24, KERNEL * AXES)


def forward(x, weights):
    conv_w, conv_b, dense_w, dense_b = weights
    z = x @ conv_w + conv_b
    pooled = np.maximum(z, 0).reshape(-1, BINS, 6, CHANNELS).mean(axis=2).reshape(-1, BINS * CHANNELS)
    return pooled @ dense_w + dense_b, z, pooled


def fit(x, labels, seed):
    rng = np.random.default_rng(seed)
    weights = [rng.normal(0, .09, (KERNEL * AXES, CHANNELS)), np.zeros(CHANNELS),
               rng.normal(0, .12, (BINS * CHANNELS, len(CLASSES))), np.zeros(len(CLASSES))]
    for epoch in range(140):
        shuffled = rng.permutation(len(x))
        for ids in np.array_split(shuffled, max(1, len(x) // 48)):
            logits, conv, pooled = forward(x[ids], weights)
            exp = np.exp(logits - logits.max(axis=1, keepdims=True))
            loss_grad = exp / exp.sum(axis=1, keepdims=True)
            loss_grad[np.arange(len(ids)), labels[ids]] -= 1
            loss_grad /= len(ids)
            dense_grad = pooled.T @ loss_grad
            conv_grad = (loss_grad @ weights[2].T).reshape(-1, BINS, 1, CHANNELS)
            conv_grad = (np.repeat(conv_grad, 6, axis=2).reshape(conv.shape) / 6) * (conv > 0)
            grads = [x[ids].reshape(-1, KERNEL * AXES).T @ conv_grad.reshape(-1, CHANNELS),
                     conv_grad.sum(axis=(0, 1)), dense_grad, loss_grad.sum(axis=0)]
            for w, g in zip(weights, grads):
                w -= (.09 if epoch < 100 else .035) * g
    return weights


def export_arrays(weights):
    cw, cb, dw, db = weights
    conv_scale = 2.0 ** np.ceil(np.log2(max(np.abs(cw).max(), 1e-6) / 127))
    dense_scale = max(np.abs(dw).max(), 1e-6) / 127
    shift = int(np.log2(4 / conv_scale))
    if not 1 <= shift <= 20:
        raise ValueError("Invalid Conv1D fixed-point scale")
    return (
        np.clip(np.rint(cw / conv_scale), -127, 127).astype(np.int32),
        np.rint(cb * 128 / conv_scale).astype(np.int32),
        np.clip(np.rint(dw / dense_scale), -127, 127).astype(np.int32),
        np.rint(db * 32 / dense_scale).astype(np.int32),
        shift, max(1, round(.20 * 32 / dense_scale)),
    )


def fixed_logits(x, arrays):
    cw, cb, dw, db, shift, _ = arrays
    conv = np.clip((np.maximum(x @ cw + cb, 0) + (1 << (shift - 1))) >> shift, 0, 127)
    pool = ((conv.reshape(-1, BINS, 6, CHANNELS).sum(axis=2) + 3) // 6).reshape(-1, BINS * CHANNELS)
    return pool @ dw + db


def export_header(path, arrays):
    cw, cb, dw, db, shift, margin = arrays
    body = ["#pragma once", "#include <stdint.h>", "", "// Generated by tools/train.py.", "namespace motion::model {",
            f"inline constexpr int channels = {CHANNELS}, kernel = {KERNEL}, bins = {BINS};",
            f"inline constexpr int conv_shift = {shift};",
            f"inline constexpr int32_t margin_threshold = {margin};"]
    for name, dtype, arr in (("conv_weights", "int8_t", cw), ("conv_bias", "int32_t", cb),
                             ("dense_weights", "int8_t", dw), ("dense_bias", "int32_t", db)):
        flat = list(map(str, arr.flat))
        body += [f"inline constexpr {dtype} {name}[] = {{"]
        body += ["    " + ", ".join(flat[i:i+16]) + "," for i in range(0, len(flat), 16)]
        body += ["};"]
    path.write_text("\n".join(body + ["}", ""]), encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--train", type=Path, help="Optional labeled sensor CSV")
    parser.add_argument("--validation", type=Path, help="Independent labeled sensor CSV")
    parser.add_argument("--header", type=Path, default=ROOT / "src/model.hpp")
    parser.add_argument("--out", type=Path, default=ROOT / "build")
    args = parser.parse_args()
    if bool(args.train) != bool(args.validation):
        parser.error("Provide both real train and independent validation CSVs")
    if args.train and args.train.resolve() == args.validation.resolve():
        parser.error("Use different sessions for training and validation")
    train, y = read_csv(args.train) if args.train else synthetic(960, 112)
    val, expected = read_csv(args.validation) if args.validation else synthetic(240, 887)
    if len(set(y)) != len(CLASSES):
        parser.error("Training data must include every supported action")
    x, v = patches(input_int(train)), patches(input_int(val))
    weights = fit(x / 128, y, 208)
    arrays = export_arrays(weights)
    logits = fixed_logits(v, arrays)
    scores = np.sort(logits, axis=1)
    preds = np.where(scores[:, -1] - scores[:, -2] >= arrays[-1], logits.argmax(axis=1), len(CLASSES))
    confusion = np.zeros((len(CLASSES), len(CLASSES) + 1), dtype=int)
    np.add.at(confusion, (expected, preds), 1)
    args.out.mkdir(parents=True, exist_ok=True)
    args.header.parent.mkdir(parents=True, exist_ok=True)
    export_header(args.header, arrays)
    summary = {"source": "user_csv" if args.train else "synthetic", "validation_windows": len(expected),
               "float_accuracy": float((forward(v / 128, weights)[0].argmax(axis=1) == expected).mean()),
               "quantized_accuracy": float((preds == expected).mean()),
               "confusion_rows": list(CLASSES), "confusion_columns": [*CLASSES, "unknown"],
               "confusion": confusion.tolist()}
    (args.out / "metrics.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    with (args.out / "parity.txt").open("w", encoding="utf-8") as out:
        for window, score, predicted in zip(val, logits, preds):
            print(*window.flat, *score, predicted, file=out)
    print(json.dumps(summary))


if __name__ == "__main__":
    main()
