"""Check hand-calculated predictions; no reference predictor is implemented.

Windows/Docker: python scripts/check_correctness.py --docker-image prodromou87/ucsd_cse240a
Linux:         python3 scripts/check_correctness.py
"""

import argparse
from pathlib import Path
import subprocess
import sys


PROJECT_ROOT = Path(__file__).resolve().parent.parent

# Expected predictions were calculated by hand from WN counters and zero history.
# The mixed-PC case uses low PC bits 1,2,3,0,1,2,1,3,2,1,1,1,0,2,3,1.
# Its pre-training table indices are 1,3,1,1,2,0,1,2,0,1,1,1,1,1,1,1.
CASES = [
    ("--gshare:0", "always_taken.trace", "011111"),
    ("--gshare:2", "always_taken.trace", "000111"),
    ("--gshare:0", "always_not_taken.trace", "000000"),
    ("--gshare:3", "always_not_taken.trace", "000000"),
    ("--gshare:0", "alternating.trace", "00000000"),
    ("--gshare:1", "alternating.trace", "00000101"),
    ("--gshare:2", "mixed_pc.trace", "0011001001101110"),
    ("--gshare:0", "counter_switch.trace", "011111000011"),
    ("--static", "mixed_pc.trace", "1111111111111111"),
    ("--tournament:0:0:0", "counter_switch.trace", "011111000011"),
    ("--tournament:2:2:2", "always_taken.trace", "000111"),
    ("--tournament:3:2:1", "always_not_taken.trace", "000000"),
    ("--tournament:1:0:2", "alternating.trace", "00000101"),
    ("--tournament:1:1:0", "alternating.trace", "00000101"),
    ("--tournament:2:2:2", "mixed_pc.trace", "0000011001100001"),
    # With g=0,l=1,p=1, choice first moves to local after branch 6,
    # reaches strongly local after branch 8, returns to global after
    # branch 17, and reaches strongly global after branch 20.
    ("--tournament:0:1:1", "chooser_switch.trace", "00000001010110110111"),
    ("--custom", "always_not_taken.trace", "000000"),
    ("--custom", "always_taken.trace", "000000"),
    ("--custom", "alternating.trace", "00000000"),
    ("--custom", "counter_switch.trace", "000000000000"),
    # Local history fills first. After branch 14, the chooser selects local.
    # The first NT uses warmed counters; subsequent transitions are cold.
    ("--custom", "custom_warmup.trace", "0" * 14 + "1" * 7 + "0" * 10),
]

INVALID_OPTIONS = [
    "--gshare:-1", "--gshare:33",
    "--tournament:-1:1:1", "--tournament:33:1:1",
    "--tournament:1:-1:1", "--tournament:1:33:1",
    "--tournament:1:1:-1", "--tournament:1:1:33",
]


def predictor_command(predictor=None, docker_image=None):
    if docker_image:
        return [
            "docker", "run", "--rm", "-i", "--network", "none",
            "--mount", "type=bind,source={},target=/project,readonly".format(PROJECT_ROOT),
            "--entrypoint", "/project/src/predictor", docker_image,
        ]
    return [str(Path(predictor or PROJECT_ROOT / "src" / "predictor").resolve())]


def check_predictions(command, option, filename, expected):
    trace = (PROJECT_ROOT / "tests" / filename).read_text(encoding="ascii")
    result = subprocess.run(
        command + [option, "--verbose"], input=trace,
        capture_output=True, text=True, timeout=30, check=True,
    )
    lines = result.stdout.splitlines()
    actual = lines[:len(expected)]
    assert actual == list(expected), "expected {}, got {}".format(expected, actual)
    summary_lines = lines[len(expected):]
    assert len(summary_lines) == 3, "unexpected statistics format"
    statistics = dict(line.split(":", 1) for line in summary_lines)
    outcomes = [int(line.split()[1]) for line in trace.splitlines()]
    assert len(outcomes) == len(expected), "fixture/expectation length mismatch"
    incorrect = sum(int(pred) != outcome for pred, outcome in zip(expected, outcomes))
    assert int(statistics["Branches"]) == len(expected), "incorrect branch count"
    assert int(statistics["Incorrect"]) == incorrect, "incorrect mistake count"
    rate = float(statistics["Misprediction Rate"])
    assert abs(rate - 100 * incorrect / len(expected)) <= 0.00051, "incorrect miss rate"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group()
    target.add_argument("--predictor", help="path to a locally runnable predictor")
    target.add_argument("--docker-image", help="run the built predictor inside this image")
    args = parser.parse_args()
    command = predictor_command(args.predictor, args.docker_image)
    passed = 0
    for option, filename, expected in CASES:
        check_predictions(command, option, filename, expected)
        passed += 1
        print("PASS {} {}".format(option, filename), flush=True)

    for option in INVALID_OPTIONS:
        result = subprocess.run(
            command + [option], input="0x1000 1\n",
            capture_output=True, text=True, timeout=30,
        )
        assert result.returncode != 0, "invalid history length was accepted"
        assert not result.stdout and result.stderr, "expected diagnostic on stderr only"
        passed += 1
        print("PASS reject {}".format(option), flush=True)

    print("{} correctness checks passed.".format(passed))


if __name__ == "__main__":
    try:
        main()
    except (AssertionError, OSError, ValueError, KeyError, subprocess.SubprocessError) as error:
        print("FAIL: {}".format(error), file=sys.stderr)
        if isinstance(error, subprocess.CalledProcessError):
            print(error.stderr, file=sys.stderr)
        sys.exit(1)
