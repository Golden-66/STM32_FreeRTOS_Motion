"""Export labeled non-overlapping capture windows. Interrupted sequences reset the window."""
import argparse
import csv
from pathlib import Path

N = 52
CLASSES = ("idle", "left", "right", "shake")


def rows(path):
    previous = None
    window = []
    with path.open(encoding="utf-8-sig", errors="replace") as log:
        for line in log:
            if line.startswith(("status,", "motion,")):
                previous = None
                window.clear()
            if not line.startswith("sample,"):
                continue
            try:
                sequence, *sample = [int(value) for value in line.strip().split(",")[1:]]
            except ValueError:
                previous = None
                window.clear()
                continue
            if len(sample) != 6 or any(not -32768 <= v <= 32767 for v in sample):
                previous = None
                window.clear()
                continue
            sequence &= 0xffffffff
            if previous is not None and sequence != ((previous + 1) & 0xffffffff):
                window.clear()
            previous = sequence
            window.append(sample)
            if len(window) == N:
                yield [v for sample in window for v in sample]
                window.clear()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--label", choices=CLASSES, required=True)
    parser.add_argument("--append", action="store_true")
    args = parser.parse_args()
    if args.capture.resolve() == args.output.resolve():
        parser.error("Input and output must have distinct paths")
    windows = list(rows(args.capture))
    if not windows:
        parser.error("No complete 52-sample window found")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("a" if args.append else "x", newline="", encoding="utf-8") as out:
        csv.writer(out).writerows([args.label, *window] for window in windows)
    print(f"Wrote {len(windows)} labeled windows to {args.output}")


if __name__ == "__main__":
    main()
