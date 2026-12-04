# Branch Predictor Implementation Plan

## Scope and environment

- Implement the predictors in `src/predictor.c`; keep the supplied driver, header, and output format.
- Use C for predictor logic and Python for optional testing/benchmark scripts.
- Docker Desktop can start now. Implementation does not depend on Docker; building and testing do. Check `docker info` before running containers. The README names `prodromou87/ucsd_cse240a` as the compatibility image.
- After each completed step, verify the changes, commit them, and push to the team's repository.

## Progress

- Student information is filled in. Static, Gshare, Tournament, and Custom pass the final clean build with GCC 5.4.0 in the course Docker image.
- Seven small traces and `scripts/check_correctness.py` provide 29 passing checks, including chooser switching, unequal/zero history lengths, Custom warm-up, Gshare/static regressions, and invalid-configuration diagnostics. Instructor reference outputs are not provided in this repository.
- `tests/check_custom_state.c` passes with address and undefined-behavior sanitizers. It checks packed counters, chooser transitions, pre-update training, PC/history indexing, reset, and the actual storage budget.
- After building, rerun checks from the repository root with `python scripts/check_correctness.py --docker-image prodromou87/ucsd_cse240a`.
- Evaluation is automated with `python -B scripts/benchmark.py --docker-image prodromou87/ucsd_cse240a`. The default 18 runs cover all six supplied traces for all three dynamic predictors, totaling 17,074,605 branches per predictor.
- Current counts, rates, wall times, and trace hashes are saved in [results/comparison.csv](results/comparison.csv); definitions and aggregate results are in [results/comparison.txt](results/comparison.txt). The earlier two-predictor results remain in `results/baselines.*`.
- Custom beats both measured baselines on every supplied trace. Final validation reproduces all previous branch/error counts and passes help, stdin/file-input, output-format, sanitizer, and storage checks. See [results/final_check.txt](results/final_check.txt).
- Code validation is complete. The remaining deliverables are the project report and Gradescope submission; results on instructor-only traces are not available.

Measured comparison (`--gshare:10`, `--tournament:10:10:10`, and `--custom`). These are experiment settings; the working README specifies no required numeric baseline miss rate.

| Trace | Gshare miss rate | Tournament miss rate | Custom miss rate |
|---|---:|---:|---:|
| fp_1 | 1.220% | 0.991% | 0.811% |
| fp_2 | 6.131% | 3.317% | 0.220% |
| int_1 | 22.024% | 11.779% | 10.772% |
| int_2 | 0.734% | 0.410% | 0.277% |
| mm_1 | 13.104% | 1.987% | 1.360% |
| mm_2 | 13.314% | 8.246% | 6.716% |
| Unweighted mean across traces | **9.421%** | **4.455%** | **3.359%** |
| Branch-weighted overall rate | **10.319%** | **4.841%** | **3.794%** |

The unweighted mean gives each trace equal influence; the branch-weighted rate divides total mistakes by total branches. Nominal counter/history state is 2,058 bits for Gshare and 16,394 bits for Tournament, excluding the C representation and configuration constants. Custom's actual C structure uses 65,568 bits, including unused history bits and padding. The configurations use different amounts of predictor state.

## Implementation order

- [x] **Build the starter:** mount this repository in Docker, run `make clean` and `make` inside `src`, then run static mode on a supplied trace.
- [x] **Prepare small tests:** create `tests/*.trace` with always-taken, always-not-taken, alternating, and multiple-PC patterns. Hand-calculate expected predictions.
- [x] **Add shared helpers:** implement saturating counters, history masks, and initialization.
- [x] **Implement Gshare:** verify predictions against the small tests using `--verbose`.
- [x] **Implement Tournament:** test local/global indexing, initial chooser preference, and chooser training.
- [x] **Automate evaluation:** add the scripts below; collect Gshare and Tournament results on all six supplied traces.
- [x] **Implement Custom:** implement the local + Gshare hybrid below, calculate its storage, tune one factor at a time, and compare against both baselines across all traces.
- [x] **Fill in student information:** name, student ID, and email are present in `src/predictor.c`.
- [x] **Complete final code validation:** rebuild cleanly, rerun correctness/sanitizer/compatibility checks, and reproduce the full evaluation.
- [ ] **Write and review the project report:** include algorithms, Custom bit accounting, experiment configurations, results, and references; follow the current course guidelines.
- [ ] **Submit the report on Gradescope:** one report per team, if applicable. Keep source available if requested.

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

### Custom — implemented local + Gshare hybrid

- Global component: 13-bit global history and 8,192 two-bit Gshare counters, indexed by `(pc XOR global_history) & 8191`.
- Local component: 2,048 per-PC histories, indexed by `pc & 2047`, retaining 12 outcomes each. The local history directly indexes 4,096 two-bit direction counters.
- Chooser: 4,096 two-bit counters indexed by `pc & 4095`; states 0/1 select global and 2/3 select local. Initialize weakly global.
- Predict using the chosen component. Train both components using the original histories and train the chooser only when the original predictions disagree. Update histories last.
- All direction counters start weakly not taken; histories start at zero. Four two-bit counters are packed into each byte.

Actual stored state, also documented and checked at compile time in `predictor.c`:

| Structure | Stored bits |
|---|---:|
| 8,192 global counters, 2 bits each | 16,384 |
| 2,048 local histories, full 16-bit C elements | 32,768 |
| 4,096 local counters, 2 bits each | 8,192 |
| 4,096 chooser counters, 2 bits each | 8,192 |
| Global history, full 32-bit C element | 32 |
| Total, including padding | **65,568** |

This is **8,196 bytes**, below the **8,224-byte / 65,792-bit** limit. There are no persistent cached predictions or indices; sizes and masks are compile-time constants.

Tuning retained the same table sizes, 13-bit global history, and PC-based chooser throughout:

| Candidate | Local history | Local counter index | Mean miss rate | Saved results |
|---|---:|---|---:|---|
| Initial | 10 bits | PC XOR local history | 4.018% | `results/custom_initial.*` |
| Longer local history | 12 bits | PC XOR local history | 4.062% | `results/custom_local12.*` |
| Selected | 12 bits | Local history directly | **3.359%** | `results/comparison.*` |

The final design uses the established idea of combining predictors: Scott McFarling, [Combining Branch Predictors (1993)](https://www.ece.ucdavis.edu/~akella/270W05/mcfarling93combining.pdf). The code, allocation, and experiments are this project's implementation. Tuning used the six visible traces; performance on additional workloads remains unmeasured.

## Helper scripts

- `scripts/check_correctness.py`: run tiny traces with `--verbose`, separate prediction lines from final statistics, and compare predictions with hand-calculated expectations. Cover counter saturation, history masking, PC aliasing, and chooser behavior.
- `scripts/benchmark.py`: use `bz2` to decompress traces, `subprocess` to run one fresh predictor process per trace/configuration, and `csv` to save configuration, branch count, incorrect count, miss rate, and runtime. Disable verbose output for benchmarks. Preserve per-trace results and state the averaging method.

Run the custom state checks in Docker from the repository root (PowerShell):

```powershell
docker run --rm --network none --mount "type=bind,source=$($PWD.Path),target=/project,readonly" --workdir /project --entrypoint /bin/bash prodromou87/ucsd_cse240a -c "gcc -std=c99 -Werror -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer tests/check_custom_state.c -o /tmp/check_custom_state && /tmp/check_custom_state"
```

For other experiments, repeat `--scheme` and select a separate output file, for example: `python -B scripts/benchmark.py --docker-image prodromou87/ucsd_cse240a --scheme gshare:13 --scheme tournament:9:10:10 --output results/experiment.csv`. These are optional experiment settings, not confirmed grading configurations. Docker must be running and `src/predictor` must have been rebuilt after predictor changes. Timing includes Docker startup/input transport and excludes decompression.

## Submission

The current working `README.md` requests one report per team on Gradescope, with source available if requested. `README.txt` has older submission instructions. Exact grading configurations and the report rubric must come from the current course guidelines; they are not specified in the working README.
