#!/usr/bin/env python3
"""Plot the locked exact k-product-revenue results.

This is the same multi-page PDF pipeline used by the group-fairness draft:
one PDF per dataset, a horizontal legend page, then one title-free page for
each criterion.  The full-size pages are retained as PNG previews and compact
panel PNGs can be written for the manuscript's three-panel rows.
"""

from __future__ import annotations

import argparse
import csv
import json
import sys
from collections import defaultdict
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.backends.backend_pdf import PdfPages
from matplotlib.lines import Line2D
from matplotlib.ticker import FuncFormatter, LogLocator, MaxNLocator, NullLocator

# Keep the plotting pipeline self-contained when this directory is copied to
# a separate repository.
sys.path.insert(0, str(Path(__file__).resolve().parent))
from plot_results import mean_interval  # noqa: E402


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_RESULTS_ROOT = ROOT / "results" / "combined-lazy-threshold" / "product"
DEFAULT_OUTDIR = ROOT / "charts" / "product-revenue"
DATASETS = ("hep-th", "wiki-vote")
ALGORITHMS = (
    ("RegGreedy", "RegGreedy", "#1f77b4", "o", "-"),
    ("Random", "Random", "#d62728", "D", "-"),
    ("Lazy RegGreedy", "Lazy RegGreedy", "#2ca02c", "^", "--"),
    ("Threshold RegGreedy", r"Threshold RegGreedy ($\varepsilon=0.1$)",
     "#9467bd", "s", ":"),
)
EXPECTED_ALGORITHMS = frozenset(method for method, *_ in ALGORITHMS)
METRICS = (
    ("objective", "final_objective", "Objective", False),
    ("queries", "queries", r"Queries $f(\cdot)$", False),
    ("runtime", "running_seconds", "Running time (s)", True),
)
EXPECTED_REPETITIONS = 10


def read_rows(directory: Path) -> list[dict[str, str]]:
    files = sorted(directory.rglob("*.csv"))
    files = [path for path in files if path.name != "summary.csv"]
    if not files:
        raise ValueError(f"no raw CSV files found under {directory}")
    rows: list[dict[str, str]] = []
    for path in files:
        with path.open(newline="", encoding="utf-8-sig") as handle:
            file_rows = list(csv.DictReader(handle))
        if len(file_rows) != len(EXPECTED_ALGORITHMS):
            raise ValueError(
                f"{path}: expected {len(EXPECTED_ALGORITHMS)} method rows")
        if {row.get("algorithm") for row in file_rows} != EXPECTED_ALGORITHMS:
            raise ValueError(f"{path}: unexpected method rows")
        rows.extend(file_rows)
    return rows


def numeric(row: dict[str, str], column: str) -> float:
    value = row.get(column, "")
    if value in ("", "nan", "None"):
        raise ValueError(f"missing numeric value in column {column}")
    return float(value)


def rounded(value: float) -> float:
    return round(value, 10)


def load_dataset(dataset: str, results_root: Path, requested_rhos: list[float]):
    rows = read_rows(results_root / dataset / "raw")
    required = {
        "dataset", "application", "topology", "budget_fraction", "budget",
        "rho", "lambda_greedy", "algorithm", "replicate", "k", "support",
        "final_objective", "queries", "running_seconds",
    }
    missing = required - set(rows[0])
    if missing:
        raise ValueError(f"{dataset}: missing columns {sorted(missing)}")
    rhos = sorted({rounded(numeric(row, "rho")) for row in rows})
    selected = sorted({rounded(value) for value in requested_rhos})
    unknown = sorted(set(selected) - set(rhos))
    if unknown:
        raise ValueError(f"{dataset}: requested unknown rho values {unknown}")
    grouped: dict[tuple[str, float, float, str], list[float]] = defaultdict(list)
    betas = sorted({rounded(numeric(row, "budget_fraction")) for row in rows})
    if betas != [0.01, 0.02, 0.03, 0.04, 0.05]:
        raise ValueError(f"{dataset}: unexpected budget fractions {betas}")
    algorithms = {algorithm for algorithm, *_ in ALGORITHMS}
    seen = defaultdict(set)
    for row in rows:
        if row["dataset"] != dataset or row["application"] != "k-product-revenue":
            raise ValueError(f"{dataset}: inconsistent dataset/application")
        if row["topology"] != "directed" or int(row["k"]) != 3:
            raise ValueError(f"{dataset}: expected directed k=3 rows")
        if row["algorithm"] not in algorithms:
            raise ValueError(f"{dataset}: unexpected method {row['algorithm']}")
        if int(row["support"]) > int(row["budget"]):
            raise ValueError(f"{dataset}: support exceeds budget")
        beta = rounded(numeric(row, "budget_fraction"))
        rho = rounded(numeric(row, "rho"))
        replicate = int(row["replicate"])
        if replicate < 0 or replicate >= EXPECTED_REPETITIONS:
            raise ValueError(f"{dataset}: invalid replicate {replicate}")
        for metric_name, metric_column, _, _ in METRICS:
            del metric_name
            key = (row["algorithm"], rho, beta, metric_column)
            grouped[key].append(numeric(row, metric_column))
        seen[(row["algorithm"], rho, beta)].add(replicate)
    for algorithm in algorithms:
        for rho in selected:
            for beta in betas:
                if seen[(algorithm, rho, beta)] != set(range(EXPECTED_REPETITIONS)):
                    raise ValueError(f"{dataset}: incomplete replicate set for {algorithm}, {rho}, {beta}")
                for _, metric_column, _, _ in METRICS:
                    if len(grouped[(algorithm, rho, beta, metric_column)]) != EXPECTED_REPETITIONS:
                        raise ValueError(f"{dataset}: incomplete metric values")
    return rows, selected, betas, grouped


def compact_number(value: float, _position: int | None = None) -> str:
    for scale, suffix in ((1.0e9, "B"), (1.0e6, "M"), (1.0e3, "K")):
        if abs(value) >= scale:
            return f"{value / scale:.1f}".rstrip("0").rstrip(".") + suffix
    if abs(value) >= 100.0:
        return f"{value:.0f}"
    if abs(value) >= 1.0:
        return f"{value:.1f}".rstrip("0").rstrip(".")
    if value == 0.0:
        return "0"
    if abs(value) >= 0.01:
        return f"{value:.2f}".rstrip("0").rstrip(".")
    return f"{value:.1e}"


def finish_axis(axis, ylabel: str, log_scale: bool, floor_zero: bool, betas: list[float]) -> None:
    x_values = [100.0 * beta for beta in betas]
    axis.set_xlabel(r"Budget fraction $\tau$ (%)", fontsize=44.0, labelpad=7)
    axis.set_ylabel(ylabel, fontsize=44.0, labelpad=9)
    axis.set_xticks(x_values)
    axis.set_xticklabels([f"{value:g}%" for value in x_values])
    axis.tick_params(axis="both", labelsize=34.0, pad=4)
    axis.grid(True, which="major", alpha=0.28)
    if log_scale:
        axis.set_yscale("log")
        axis.yaxis.set_major_locator(LogLocator(base=10.0, subs=(1.0,), numticks=7))
        axis.yaxis.set_major_formatter(FuncFormatter(compact_number))
        axis.yaxis.set_minor_locator(NullLocator())
    else:
        axis.yaxis.set_major_locator(MaxNLocator(nbins=6))
        axis.yaxis.set_major_formatter(FuncFormatter(compact_number))
    axis.margins(x=0.04, y=0.10)
    if floor_zero:
        axis.set_ylim(bottom=0)


def draw_metric(axis, grouped, rho: float, betas: list[float], metric_column: str,
                ylabel: str, log_scale: bool, summary_rows: list[dict[str, str]],
                dataset: str) -> None:
    x_values = [100.0 * beta for beta in betas]
    for algorithm, label, color, marker, linestyle in ALGORITHMS:
        intervals = [mean_interval(grouped[(algorithm, rho, beta, metric_column)])
                     for beta in betas]
        means = [entry[0] for entry in intervals]
        lowers = [entry[1] for entry in intervals]
        uppers = [entry[2] for entry in intervals]
        if log_scale:
            observed_floor = min(
                value
                for beta in betas
                for value in grouped[(algorithm, rho, beta, metric_column)]
                if value > 0.0
            )
            clipped = [value < observed_floor for value in lowers]
            lowers = [max(observed_floor, value) for value in lowers]
            uppers = [max(observed_floor, value) for value in uppers]
        elif metric_column == "queries":
            lowers = [max(0.0, value) for value in lowers]
            clipped = [False] * len(lowers)
        axis.plot(x_values, means, color=color, marker=marker, markerfacecolor="none",
                  markeredgewidth=1.5, markersize=25.0, linewidth=1.6,
                  linestyle=linestyle, label=label)
        axis.fill_between(x_values, lowers, uppers, color=color, alpha=0.10)
        if log_scale and any(clipped):
            axis.scatter(
                [x for x, was_clipped in zip(x_values, clipped) if was_clipped],
                [observed_floor] * sum(clipped), marker="v", s=42.0,
                color=color, edgecolors="none", zorder=4,
            )
        for beta, interval in zip(betas, intervals):
            summary_rows.append({
                "dataset": dataset,
                "metric": metric_column,
                "algorithm": algorithm,
                "rho": f"{rho:.2f}",
                "budget_fraction": f"{beta:.2f}",
                "n": str(EXPECTED_REPETITIONS),
                "mean": f"{interval[0]:.9f}",
                "sample_sd": f"{interval[3]:.9f}",
                "ci95_lower": f"{interval[1]:.9f}",
                "ci95_upper": f"{interval[2]:.9f}",
            })
    finish_axis(axis, ylabel, log_scale, metric_column == "queries", betas)


def legend_figure() -> plt.Figure:
    figure = plt.figure(figsize=(8.0, 1.55))
    handles = [Line2D([0], [0], color=color, marker=marker, markerfacecolor="none",
                      markeredgewidth=1.5, markersize=22.0, linewidth=1.6,
                      linestyle=linestyle, label=label)
               for _, label, color, marker, linestyle in ALGORITHMS]
    figure.legend(handles=handles, loc="center", ncol=2, frameon=False,
                  fontsize=28.0, handlelength=2.1, columnspacing=1.4)
    return figure


def metric_figure(dataset, rhos, betas, grouped, metric, summary_rows, compact=False):
    _name, metric_column, ylabel, log_scale = metric
    figure_size = (4.2, 3.0) if compact else (13.0, 8.0)
    figure, axes = plt.subplots(1, len(rhos), figsize=figure_size, squeeze=False)
    if compact:
        ylabel = {"final_objective": r"$F_A$", "queries": "Queries",
                  "running_seconds": "Time (s)"}[metric_column]
    for index, rho in enumerate(rhos):
        draw_metric(axes[0][index], grouped, rho, betas, metric_column, ylabel,
                    log_scale, summary_rows, dataset)
    if compact:
        figure.tight_layout()
    else:
        figure.tight_layout(rect=(0.16, 0.18, 0.99, 0.98))
    return figure


def write_summary(path: Path, rows: list[dict[str, str]]) -> None:
    fields = ["dataset", "metric", "algorithm", "rho", "budget_fraction", "n",
              "mean", "sample_sd", "ci95_lower", "ci95_upper"]
    with path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--results-root", type=Path, default=DEFAULT_RESULTS_ROOT)
    parser.add_argument("--outdir", type=Path, default=DEFAULT_OUTDIR)
    parser.add_argument("--manuscript-panel-dir", type=Path, default=None)
    parser.add_argument("--datasets", nargs="+", choices=DATASETS, default=list(DATASETS))
    parser.add_argument("--rhos", nargs="+", type=float, default=[0.50])
    parser.add_argument("--prefix", default="product")
    args = parser.parse_args()
    args.outdir.mkdir(parents=True, exist_ok=True)
    if args.manuscript_panel_dir is not None:
        args.manuscript_panel_dir.mkdir(parents=True, exist_ok=True)
    datasets = tuple(dict.fromkeys(args.datasets))
    requested_rhos = sorted({rounded(value) for value in args.rhos})
    loaded = {}
    raw_counts = {}
    for dataset in datasets:
        rows, rhos, betas, grouped = load_dataset(dataset, args.results_root, requested_rhos)
        loaded[dataset] = (rhos, betas, grouped)
        raw_counts[dataset] = len(rows)

    all_summary: list[dict[str, str]] = []
    legend_saved = False
    for dataset in datasets:
        rhos, betas, grouped = loaded[dataset]
        with PdfPages(args.outdir / f"{args.prefix}_{dataset}.pdf") as pdf:
            legend = legend_figure()
            if not legend_saved:
                legend.savefig(args.outdir / f"{args.prefix}_legend.png", dpi=300,
                               bbox_inches="tight", transparent=True)
                legend_saved = True
            pdf.savefig(legend, bbox_inches="tight", transparent=True)
            plt.close(legend)
            for metric in METRICS:
                figure = metric_figure(dataset, rhos, betas, grouped, metric, all_summary)
                pdf.savefig(figure, bbox_inches="tight", transparent=True)
                figure.savefig(args.outdir / f"{args.prefix}_{dataset}_{metric[0]}.png",
                               dpi=300, bbox_inches="tight", transparent=True)
                plt.close(figure)
                if args.manuscript_panel_dir is not None:
                    panel = metric_figure(dataset, rhos, betas, grouped, metric, [], compact=True)
                    panel.savefig(args.manuscript_panel_dir / f"{args.prefix}_{dataset}_{metric[0]}.png",
                                  dpi=300, bbox_inches="tight", transparent=True)
                    plt.close(panel)

    all_summary.sort(key=lambda row: (datasets.index(row["dataset"]), row["metric"],
                                      row["algorithm"], float(row["rho"]),
                                      float(row["budget_fraction"])))
    write_summary(args.outdir / f"{args.prefix}_plot_summary.csv", all_summary)
    manifest_results_root = str(args.results_root)
    if args.results_root.is_absolute():
        try:
            manifest_results_root = str(
                args.results_root.resolve().relative_to(ROOT.resolve())
            )
        except ValueError:
            pass
    manifest = {
        "results_root": manifest_results_root, "datasets": list(datasets),
        "rhos": requested_rhos, "raw_rows": raw_counts,
        "algorithms": [algorithm for algorithm, *_ in ALGORITHMS],
        "metrics": [metric[0] for metric in METRICS],
        "ci": "fixed-instance objectives/queries; ten timing repetitions per method",
        "threshold_epsilon": 0.10,
        "threshold_multiplier": 1.90,
        "x_axis": "budget_fraction_percent",
        "log_ci_rendering": (
            "for runtime panels, nonpositive/lower-than-observed CI bounds are "
            "clipped to the minimum observed positive runtime and marked with "
            "downward triangles; summary CSV keeps the full interval"
        ),
    }
    (args.outdir / f"{args.prefix}_plot_manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"Created product-revenue charts in {args.outdir}")
    print(f"Summary rows: {len(all_summary)}")


if __name__ == "__main__":
    main()
