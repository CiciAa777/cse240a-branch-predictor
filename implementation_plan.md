# Branch Predictor Implementation Plan

## Scope and environment

- Implement the predictors in `src/predictor.c`; keep the supplied driver, header, and output format.
- Use C for predictor logic and Python for optional testing/benchmark scripts.
- Docker Desktop can start now. Implementation does not depend on Docker; building and testing do. Check `docker info` before running containers. The README names `prodromou87/ucsd_cse240a` as the compatibility image.
- After each completed step, verify the changes, commit them, and push to the team's repository.

## Progress

- Starter, Gshare, and Tournament build successfully in the course Docker image. Student information remains for the team to fill in.
- Six small traces and `scripts/check_correctness.py` provide 24 passing checks, including chooser switching, unequal/zero history lengths, Gshare/static regressions, and invalid-configuration diagnostics. Instructor reference outputs are not provided in this repository.
- After building, rerun checks from the repository root with `python scripts/check_correctness.py --docker-image prodromou87/ucsd_cse240a`.
- Evaluation is automated with `python -B scripts/benchmark.py --docker-image prodromou87/ucsd_cse240a`. The 12 runs cover all six supplied traces for both configurations, totaling 17,074,605 branches per configuration.
- Full counts, rates, wall times, and trace hashes are saved in [results/baselines.csv](results/baselines.csv); definitions and aggregate results are in [results/baselines.txt](results/baselines.txt). The script was also checked against a tiny trace with hand-calculated error counts.
- Next: Custom. Tournament wins on all six traces at the configurations below; `int_1` and `mm_2` have its highest remaining miss rates.

Measured baselines (`--gshare:10` and `--tournament:10:10:10`). These are experiment settings; the working README specifies no required numeric baseline miss rate.

| Trace | Gshare miss rate | Tournament miss rate |
|---|---:|---:|
| fp_1 | 1.220% | 0.991% |
| fp_2 | 6.131% | 3.317% |
| int_1 | 22.024% | 11.779% |
| int_2 | 0.734% | 0.410% |
| mm_1 | 13.104% | 1.987% |
| mm_2 | 13.314% | 8.246% |
| Unweighted mean across traces | **9.421%** | **4.455%** |
| Branch-weighted overall rate | **10.319%** | **4.841%** |

The unweighted mean gives each trace equal influence; the branch-weighted rate divides total mistakes by total branches. At these configurations, nominal counter/history state is 2,058 bits for Gshare and 16,394 bits for Tournament, excluding the C representation and configuration constants. Tournament uses more predictor state in this comparison.

## Implementation order

- [x] **Build the starter:** mount this repository in Docker, run `make clean` and `make` inside `src`, then run static mode on a supplied trace.
- [x] **Prepare small tests:** create `tests/*.trace` with always-taken, always-not-taken, alternating, and multiple-PC patterns. Hand-calculate expected predictions.
- [x] **Add shared helpers:** implement saturating counters, history masks, and initialization.
- [x] **Implement Gshare:** verify predictions against the small tests using `--verbose`.
- [x] **Implement Tournament:** test local/global indexing, initial chooser preference, and chooser training.
- [x] **Automate evaluation:** add the scripts below; collect Gshare and Tournament results on all six supplied traces.
- [ ] **Implement Custom:** start with the candidate below, calculate its storage, and tune one parameter at a time. Compare against both baselines across all traces.
- [ ] **Finish:** fill in student information, rebuild cleanly, rerun correctness and performance checks, and write the team report with algorithms, bit accounting, configurations, and results.

## Basic implementation logic

### Shared interface and rules

- `init_predictor()`: allocate and initialize only the selected predictor's state.
- `make_prediction(pc)`: read current state and return `0` or `1`; do not train here.
- `train_predictor(pc, outcome)`: update state from the actual outcome.
- Histories start at zero. Direction counters start at `WN = 1`.
- Two-bit counter: predict taken at values 2 or 3; increment on taken, decrement on not taken, saturating at 0 and 3.
- Update history as `((history << 1) | outcome) & history_mask`, where the mask retains only the configured history bits.
- Use pre-update indices and predictions during training; update histories last. Use unsigned shifts and handle zero history bits without invalid shifts.

### Static — already provided

Always predict taken. No training or history is needed.

### Gshare

Let `g = ghistoryBits` and `mask = 2^g - 1`. Here and below, `2^g` means two to the power of `g`, not C's XOR operator.

- Allocate `2^g` two-bit counters and one `g`-bit global history register.
- Compute `index = (pc XOR global_history) AND mask`, using raw low PC bits.
- Predict from the indexed counter.
- Train that counter, then shift the outcome into global history.

### Tournament

Let `g = ghistoryBits`, `l = lhistoryBits`, and `p = pcIndexBits`.

- Allocate global and chooser tables with `2^g` two-bit counters each, a local-history table with `2^p` entries of `l` bits, and a local-prediction table with `2^l` two-bit counters.
- Index global and chooser tables directly with global history. Index local history with the low `p` PC bits, then use that local history to index the local-prediction table.
- Compute both predictions; the chooser selects which to return. Initialize the chooser to weakly prefer global.
- Train both direction counters. When their original predictions disagree, move the chooser toward the correct component; otherwise leave it unchanged.
- Update the selected local history and the global history.

### Custom — initial candidate, subject to measurement

Use two Gshare-style components with different history lengths and a PC-indexed two-bit chooser. Hash/fold each history into its table's index width. Predict using the selected component; train both components and move the chooser toward the correct one only on disagreement. Update histories last.

Tune table sizes, history lengths, and hashing based on measured results. This candidate is not guaranteed to outperform the baselines. Keep all stored predictor state within **65,792 bits**, documenting `entries × bits per entry` for every table plus histories and metadata.

## Helper scripts

- `scripts/check_correctness.py`: run tiny traces with `--verbose`, separate prediction lines from final statistics, and compare predictions with hand-calculated expectations. Cover counter saturation, history masking, PC aliasing, and chooser behavior.
- `scripts/benchmark.py`: use `bz2` to decompress traces, `subprocess` to run one fresh predictor process per trace/configuration, and `csv` to save configuration, branch count, incorrect count, miss rate, and runtime. Disable verbose output for benchmarks. Preserve per-trace results and state the averaging method.

For other experiments, repeat `--scheme` and select a separate output file, for example: `python -B scripts/benchmark.py --docker-image prodromou87/ucsd_cse240a --scheme gshare:13 --scheme tournament:9:10:10 --output results/experiment.csv`. These are optional experiment settings, not confirmed grading configurations. Docker must be running and `src/predictor` must have been rebuilt after predictor changes. Timing includes Docker startup/input transport and excludes decompression.

## Submission

The current working `README.md` requests one report per team on Gradescope, with source available if requested. `README.txt` has older submission instructions. Exact grading configurations and the report rubric must come from the current course guidelines; they are not specified in the working README.
