# Branch Predictor Implementation Plan

## Scope and environment

- Implement the predictors in `src/predictor.c`; keep the supplied driver, header, and output format.
- Use C for predictor logic and Python for optional testing/benchmark scripts.
- Docker Desktop can start now. Implementation does not depend on Docker; building and testing do. Check `docker info` before running containers. The README names `prodromou87/ucsd_cse240a` as the compatibility image.

## Progress

- Starter and Gshare build successfully in the course Docker image. Gshare and shared counter logic are implemented; student information remains for the team to fill in.
- Five small traces and `scripts/check_correctness.py` provide 11 passing checks, including a static-mode regression and invalid-history diagnostics.
- After building, rerun checks from the repository root with `python scripts/check_correctness.py --docker-image prodromou87/ucsd_cse240a`.
- Next implementation: Tournament. Custom and the general benchmark script remain to be implemented.

Measured Gshare baseline (`--gshare:10`):

| Trace | Misprediction rate |
|---|---:|
| fp_1 | 1.220% |
| fp_2 | 6.131% |
| int_1 | 22.024% |
| int_2 | 0.734% |
| mm_1 | 13.104% |
| mm_2 | 13.314% |
| Unweighted mean across traces | **9.421%** |

## Implementation order

- [x] **Build the starter:** mount this repository in Docker, run `make clean` and `make` inside `src`, then run static mode on a supplied trace.
- [x] **Prepare small tests:** create `tests/*.trace` with always-taken, always-not-taken, alternating, and multiple-PC patterns. Hand-calculate expected predictions.
- [x] **Add shared helpers:** implement saturating counters, history masks, and initialization.
- [x] **Implement Gshare:** verify predictions against the small tests using `--verbose`.
- [ ] **Implement Tournament:** test local/global indexing, initial chooser preference, and chooser training.
- [ ] **Automate evaluation:** add the scripts below; collect Gshare and Tournament results on all six supplied traces.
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

## Submission

The current working `README.md` requests one report per team on Gradescope, with source available if requested. `README.txt` has older submission instructions. Exact grading configurations and the report rubric must come from the current course guidelines; they are not specified in the working README.
