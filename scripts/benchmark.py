"""Evaluate built predictors on traces and save CSV results plus a text summary.

Windows/Docker: python scripts/benchmark.py --docker-image prodromou87/ucsd_cse240a
Linux:         python3 scripts/benchmark.py
Defaults follow the report guideline: Gshare 13, Tournament 9:10:10, and Custom.
"""

import argparse
import bz2
import csv
import hashlib
import math
from pathlib import Path
import re
import subprocess
import sys
import time

from check_correctness import PROJECT_ROOT, predictor_command


DEFAULT_SCHEMES = ["gshare:13", "tournament:9:10:10", "custom"]
FIELDS = [
    "trace", "scheme", "branches", "incorrect",
    "misprediction_rate_pct", "accuracy_pct", "elapsed_seconds", "trace_sha256",
]


def scheme_name(value):
    if not re.fullmatch(r"static|custom|gshare:\d+|tournament:\d+:\d+:\d+", value):
        raise argparse.ArgumentTypeError("use static, custom, gshare:g, or tournament:g:l:p")
    return value


def parse_statistics(output, expected_branches):
    lines = output.decode("ascii").splitlines()
    if len(lines) != 3:
        raise ValueError("expected three statistics lines; verbose output is not supported")
    stats = dict(line.split(":", 1) for line in lines)
    if set(stats) != {"Branches", "Incorrect", "Misprediction Rate"}:
        raise ValueError("unexpected predictor statistics format")
    branches = int(stats["Branches"])
    incorrect = int(stats["Incorrect"])
    if branches != expected_branches or not 0 <= incorrect <= branches:
        raise ValueError("predictor counts do not match the input trace")
    rate = 100 * incorrect / branches
    reported = float(stats["Misprediction Rate"])
    if not math.isfinite(reported) or abs(reported - rate) > 0.00051:
        raise ValueError("reported miss rate does not match the counts")
    return branches, incorrect, rate


def write_results(rows, output, summary, execution, binary_hash):
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=FIELDS)
        writer.writeheader()
        for row in rows:
            formatted = dict(row)
            for field in ("misprediction_rate_pct", "accuracy_pct", "elapsed_seconds"):
                formatted[field] = "{:.6f}".format(row[field])
            writer.writerow(formatted)

    schemes = list(dict.fromkeys(row["scheme"] for row in rows))
    traces = list(dict.fromkeys(row["trace"] for row in rows))
    lines = [
        "Branch Predictor Evaluation",
        "Execution: " + execution,
        "Predictor binary SHA-256: " + binary_hash,
        "Each trace/configuration starts a fresh predictor process; verbose output is disabled.",
        "CSV trace SHA-256 values identify the original input files (compressed when .bz2).",
        "Rates are calculated from integer counts, rather than rounded simulator output.",
        "Accuracy: 100 * (branches - incorrect) / branches = 100 - miss rate.",
        "Unweighted mean: arithmetic mean of the per-trace percentages.",
        "Branch-weighted rate: 100 * total incorrect / total branches.",
        "Elapsed seconds include process/container startup and input transport; decompression is excluded.",
        "These wall times are not measurements of CPU predictor latency.",
        "One run per trace/configuration; no warm-up or discarded branches.",
    ]
    for field, title in [("accuracy_pct", "Per-trace prediction accuracy (%)"),
                         ("misprediction_rate_pct", "Per-trace misprediction rates (%)")]:
        lines += ["", title, "Trace | Branches | " + " | ".join(schemes)]
        for trace in traces:
            trace_rows = [row for row in rows if row["trace"] == trace]
            lines.append("{} | {} | {}".format(
                trace, trace_rows[0]["branches"],
                " | ".join("{:.3f}".format(row[field]) for row in trace_rows),
            ))
    lines += [
        "", "Overall",
        "Scheme | Mean accuracy % | Mean miss % | Weighted miss % | Incorrect | Branches | Total elapsed seconds",
    ]
    for scheme in schemes:
        selected = [row for row in rows if row["scheme"] == scheme]
        branches = sum(row["branches"] for row in selected)
        incorrect = sum(row["incorrect"] for row in selected)
        mean = sum(row["misprediction_rate_pct"] for row in selected) / len(selected)
        elapsed = sum(row["elapsed_seconds"] for row in selected)
        lines.append("{} | {:.3f} | {:.3f} | {:.3f} | {} | {} | {:.3f}".format(
            scheme, 100 - mean, mean, 100 * incorrect / branches, incorrect, branches, elapsed,
        ))
    if "custom" in schemes:
        lines += ["", "Per-trace wins (strictly fewer incorrect predictions)"]
        for baseline in (scheme for scheme in schemes if scheme != "custom"):
            wins = 0
            for trace in traces:
                pair = {row["scheme"]: row for row in rows if row["trace"] == trace}
                wins += pair["custom"]["incorrect"] < pair[baseline]["incorrect"]
            lines.append("Custom vs {}: {}/{} traces".format(baseline, wins, len(traces)))
    summary.parent.mkdir(parents=True, exist_ok=True)
    summary.write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines[lines.index("Overall"):]), flush=True)
    print("\nSaved {} and {}".format(output, summary), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group()
    target.add_argument("--predictor", help="path to a locally runnable predictor")
    target.add_argument("--docker-image", help="run the built predictor inside this image")
    parser.add_argument("--scheme", action="append", type=scheme_name,
                        help="configuration without leading --; repeat for several configurations")
    parser.add_argument("--trace", action="append", type=Path,
                        help=".bz2 or uncompressed trace; repeat to select files")
    parser.add_argument("--output", type=Path, default=PROJECT_ROOT / "results" / "grading_comparison.csv")
    parser.add_argument("--timeout", type=float, default=180, help="seconds per predictor run")
    args = parser.parse_args()
    if not math.isfinite(args.timeout) or args.timeout <= 0:
        parser.error("--timeout must be a positive finite number")

    schemes = list(dict.fromkeys(args.scheme or DEFAULT_SCHEMES))
    traces = [path.resolve() for path in (args.trace or sorted((PROJECT_ROOT / "traces").glob("*.bz2")))]
    if not traces:
        parser.error("no traces found")
    if len({path.name for path in traces}) != len(traces):
        parser.error("trace filenames must be unique")
    output = args.output.resolve()
    summary = output.with_suffix(".txt")
    if output == summary or output in traces or summary in traces:
        parser.error("choose an output ending in .csv that does not overwrite an input trace")
    if output.suffix.lower() != ".csv":
        parser.error("--output must end in .csv")
    binary = Path(args.predictor or PROJECT_ROOT / "src" / "predictor").resolve()
    if output == binary or summary == binary:
        parser.error("output must not overwrite the predictor")
    binary_hash = hashlib.sha256(binary.read_bytes()).hexdigest()
    command = predictor_command(args.predictor, args.docker_image)
    execution = "Docker image " + args.docker_image if args.docker_image else str(binary)
    rows = []
    for path in traces:
        raw = path.read_bytes()
        trace_hash = hashlib.sha256(raw).hexdigest()
        data = bz2.decompress(raw) if path.suffix == ".bz2" else raw
        branches = data.count(b"\n") + int(bool(data) and not data.endswith(b"\n"))
        if branches == 0:
            raise ValueError("empty trace: {}".format(path))
        for scheme in schemes:
            start = time.perf_counter()
            result = subprocess.run(
                command + ["--" + scheme], input=data, capture_output=True,
                timeout=args.timeout, check=True,
            )
            elapsed = time.perf_counter() - start
            count, incorrect, rate = parse_statistics(result.stdout, branches)
            rows.append(dict(zip(FIELDS, [
                path.name, scheme, count, incorrect, rate,
                100 * (count - incorrect) / count, elapsed, trace_hash,
            ])))
            print("{} {}: {}/{} incorrect ({:.3f}%), {:.3f}s".format(
                path.name, scheme, incorrect, count, rate, elapsed,
            ), flush=True)

    # Write only after every run succeeds, so a failed run cannot replace results.
    write_results(rows, output, summary, execution, binary_hash)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, EOFError, subprocess.SubprocessError) as error:
        print("FAIL: {}".format(error), file=sys.stderr)
        if isinstance(error, subprocess.CalledProcessError):
            print(error.stderr.decode("utf-8", errors="replace"), file=sys.stderr)
        sys.exit(1)
