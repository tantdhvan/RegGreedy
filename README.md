# Regularized k-Submodular Maximization: Code and Experiment Data

This repository contains the source code and complete experiment record for
the paper *Regularized Monotone k-Submodular Maximization under a Cardinality
Constraint*. It includes the k-IC and exact k-product-revenue runners, the
locked parameter protocol, dataset preparation, strict result aggregation,
plotting scripts, and per-run CSV output.

## Contents

- `src/`: C++17/OpenMP implementations of the two application runners.
- `scripts/`: dataset download, build smoke test, local experiment, aggregation,
  plotting, and end-to-end reproduction scripts.
- `data/tiny-directed.txt`: the small graph used only by the smoke test.
- `data/raw/README.md`: dataset sources and topology/preprocessing notes.
- `data/SHA256SUMS.txt`: SHA-256 checksums of the downloaded SNAP inputs used
  for the released run.
- `results/timer-rerun-20261128/`: raw per-run CSV files, run logs, aggregate
  tables, plots, and plot manifests from the released run.
- `results/timer-rerun-20261128/SHA256SUMS.txt`: checksums for the released
  run files.
- `PROTOCOL.md`: the experimental setup and audit rules.
- `RUN_METADATA.md`: machine, compiler, software, seeds, and run settings for
  the released data.

Raw SNAP graph files are downloaded by the preparation script and are not
duplicated in this repository. The released per-run experiment output is
included.

## Requirements

- Bash, GNU Make, `curl`, `gzip`, and `sha256sum` or `shasum`;
- a C++17 compiler with OpenMP support;
- Python 3.10 or newer and Matplotlib.

Install the Python plotting dependency with:

```bash
python3 -m pip install -r requirements.txt
```

The scripts are designed for a POSIX shell. On Windows, use an MSYS2 UCRT64
shell with its compiler and tools on `PATH`.

## Reproduce every headline result

From a clean checkout, run:

```bash
bash scripts/reproduce_headline.sh
```

The script downloads the four official SNAP edge lists, builds both runners,
runs the tracked smoke test, runs all four methods on every headline setting,
validates and aggregates the raw CSV files, then writes the figures and plot
manifests. It uses fresh per-run files and generated cost caches; it does not
read any historical result directory. By default, output goes to
`results/headline-reproduction/`. Set `OUT_ROOT=/path/to/output` to choose a
different output directory.

The locked defaults are ten replicates, five support budgets
`tau = 0.01, 0.02, 0.03, 0.04, 0.05`, `k=3`, and cost scale `rho=0.50`.
k-IC uses 100 calibration worlds, 100 selection worlds, and 1,000 held-out
evaluation worlds with eight OpenMP threads. Product revenue uses the fixed
seeded alpha and cost vectors with 16 threads. Exact seeds and all settings
are listed in `PROTOCOL.md` and `RUN_METADATA.md`.

Thread and replicate counts can be changed with `KIC_THREADS`,
`PRODUCT_THREADS`, and `REPLICATES`. k-IC Monte Carlo counts can be changed
with `MC_COST`, `MC_SELECT`, and `MC_EVAL`. Changing these values creates a
different experiment configuration; retain the defaults to reproduce the
released headline run.

## Released data and figures

The released run contains 200 raw task CSV files and 200 logs, one per dataset,
budget, and replicate. Every task CSV has one row for each of the four methods
(800 method rows total):

- k-IC: Email-Eu-core and ca-GrQc, 5 budgets x 10 replicates each;
- product revenue: ca-HepTh and Wiki-Vote, 5 budgets x 10 replicates each.

Logs record the command-level configuration and runner messages. The two k-IC
cost-calibration caches are included. Each aggregate `summary.csv` is
validated for complete replicate sets and expected methods; each k-IC summary
has 20 setting-by-method rows and the product-revenue summary has 40. The plot
summaries each contain 120 metric rows with the mean, sample standard
deviation, and untruncated 95% confidence limits.

Verify the released output files from the repository root with:

```bash
cd results/timer-rerun-20261128
sha256sum --check SHA256SUMS.txt
```

To redraw figures from the released aggregate tables without rerunning the
experiments:

```bash
python3 scripts/plot_kic_results.py \
  --results-root results/timer-rerun-20261128/kic \
  --outdir results/timer-rerun-20261128/charts/kic \
  --manuscript-panel-dir results/timer-rerun-20261128/charts/manuscript/kic
python3 scripts/plot_product_revenue_results.py \
  --results-root results/timer-rerun-20261128/product \
  --outdir results/timer-rerun-20261128/charts/product-revenue \
  --manuscript-panel-dir results/timer-rerun-20261128/charts/manuscript/product-revenue \
  --rhos 0.50 --prefix product
```

## Timing and confidence intervals

The timer starts after shared graph/application setup and allocation of the
output assignment and objective state. It includes method selection, oracle
work, lazy-heap population, and k-IC per-method singleton initialization. In
particular, the pair-indexed k-IC RegGreedy timer starts before its pair heap
is populated. Graph parsing and preprocessing, live-world generation,
alpha/weight generation, cost generation or loading, and final objective
evaluation are outside the timed interval. See `PROTOCOL.md` for the exact
definitions.

Shaded bands show two-sided 95% Student-t confidence intervals for means,
computed as `mean +/- t(0.975, n-1) * sample_sd / sqrt(n)`. k-IC means use ten
independent replicates. On the fixed product-revenue instance, objective and
query values of deterministic methods have zero-width intervals; Random and
wall-clock time vary across ten runs. For log-scale runtime panels, lower CI
endpoints below the minimum positive observed runtime for that method and
dataset are drawn at that floor and marked by downward triangles. No runtime
confidence limit was clipped in the released run. Plot-summary CSVs retain
the full, unclipped endpoints.

## Dataset sources

The preparation script downloads the official SNAP edge lists:

- [Email-Eu-core](https://snap.stanford.edu/data/email-Eu-core.txt.gz)
- [ca-GrQc](https://snap.stanford.edu/data/ca-GrQc.txt.gz)
- [ca-HepTh](https://snap.stanford.edu/data/ca-HepTh.txt.gz)
- [Wiki-Vote](https://snap.stanford.edu/data/wiki-Vote.txt.gz)

The input topology and experimental representation for each dataset are
documented in [`data/raw/README.md`](data/raw/README.md). Do not replace a
source graph without recording its URL, checksum, topology interpretation,
preprocessing, and resulting node/edge counts.
