#!/usr/bin/env python3
"""Create one two-column application figure for each experiment track.

Each output has a shared legend row followed by one row per criterion
(objective, value-oracle queries, and construction time).  The two columns are
the datasets for the application.  Existing per-dataset PDFs are left intact
as diagnostic artifacts.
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
EXPECTED_REPETITIONS = 10
ALGORITHMS = (
    ("RegGreedy", "RegGreedy", "#1f77b4", "o", "-"),
    ("Random", "Random", "#d62728", "D", "-"),
    ("Lazy RegGreedy", "Lazy RegGreedy", "#2ca02c", "^", "--"),
    ("Threshold RegGreedy", r"Threshold RegGreedy ($\varepsilon=0.1$)",
     "#9467bd", "s", ":"),
)
EXPECTED_ALGORITHMS = frozenset(method for method, *_ in ALGORITHMS)
METRICS = (
    ("objective", "final_objective", "Regularized objective", False),
    ("queries", "queries", r"Queries $f(\cdot)$", False),
    ("runtime", "running_seconds", "Running time (s)", True),
)
BUDGETS = (0.01, 0.02, 0.03, 0.04, 0.05)
TRACKS = {
    "kic": {
        "application": "k-IC",
        "results_root": ROOT / "results" / "combined-lazy-threshold" / "kic",
        "dataset_dirs": {
            "email": "local-email-locked",
            "grqc": "local-grqc-locked",
        },
        "datasets": ("email", "grqc"),
        "display": {"email": "Email-Eu-core", "grqc": "ca-GrQc"},
        "parameter": "lambda",
        "objective_label": "Objective",
        "output_dir": ROOT / "charts" / "kic",
        "prefix": "kic_application",
    },
    "product": {
        "application": "k-product revenue",
        "results_root": ROOT / "results" / "combined-lazy-threshold" / "product",
        "dataset_dirs": {"hep-th": "hep-th", "wiki-vote": "wiki-vote"},
        "datasets": ("hep-th", "wiki-vote"),
        "display": {"hep-th": "ca-HepTh", "wiki-vote": "Wiki-Vote"},
        "parameter": "rho",
        "objective_label": "Objective",
        "output_dir": ROOT / "charts" / "product-revenue",
        "prefix": "product_application",
    },
}


def rounded(value: float) -> float:
    return round(value, 10)


def numeric(row: dict[str, str], column: str) -> float:
    value = row.get(column, "")
    if value in ("", "nan", "None"):
        raise ValueError(f"missing numeric value in {column}")
    return float(value)


def read_dataset_rows(directory: Path) -> list[dict[str, str]]:
    files = sorted(path for path in directory.rglob("*.csv")
                   if path.name != "summary.csv")
    if not files:
        raise ValueError(f"no raw CSV files found under {directory}")
    rows: list[dict[str, str]] = []
    for path in files:
        with path.open(newline="", encoding="utf-8-sig") as handle:
            file_rows = list(csv.DictReader(handle))
        if len(file_rows) != len(EXPECTED_ALGORITHMS):
            raise ValueError(
                f"{path}: expected {len(EXPECTED_ALGORITHMS)} algorithm rows")
        if {row.get("algorithm") for row in file_rows} != EXPECTED_ALGORITHMS:
            raise ValueError(f"{path}: unexpected algorithm rows")
        rows.extend(file_rows)
    return rows


def load_track(track: str, results_root: Path, rho: float):
    config = TRACKS[track]
    selected_rho = rounded(rho)
    grouped: dict[tuple[str, str, float, str], list[float]] = defaultdict(list)
    raw_counts: dict[str, int] = {}
    for dataset in config["datasets"]:
        directory = results_root / config["dataset_dirs"][dataset] / "raw"
        rows = read_dataset_rows(directory)
        raw_counts[dataset] = len(rows)
        required = {
            "dataset", "budget_fraction", "budget", config["parameter"],
            "algorithm", "replicate", "k", "support", "final_objective",
            "queries", "running_seconds",
        }
        missing = required - set(rows[0])
        if missing:
            raise ValueError(f"{dataset}: missing columns {sorted(missing)}")
        selected_rows = [
            row for row in rows
            if rounded(numeric(row, config["parameter"])) == selected_rho
        ]
        if not selected_rows:
            raise ValueError(f"{dataset}: no rows at {config['parameter']}={rho}")
        seen: dict[tuple[str, float], set[int]] = defaultdict(set)
        for row in selected_rows:
            if row["dataset"] != dataset:
                raise ValueError(f"{dataset}: inconsistent dataset name")
            if int(row["k"]) != 3:
                raise ValueError(f"{dataset}: expected k=3")
            beta = rounded(numeric(row, "budget_fraction"))
            if beta not in BUDGETS:
                raise ValueError(f"{dataset}: unexpected budget fraction {beta}")
            budget = int(row["budget"])
            if int(row["support"]) > budget:
                raise ValueError(f"{dataset}: support exceeds budget")
            if row["algorithm"] == "Random" and int(row["queries"]) != 0:
                raise ValueError(f"{dataset}: Random has nonzero queries")
            replicate = int(row["replicate"])
            if not 0 <= replicate < EXPECTED_REPETITIONS:
                raise ValueError(f"{dataset}: invalid replicate {replicate}")
            seen[(row["algorithm"], beta)].add(replicate)
            for _, column, _, _ in METRICS:
                grouped[(dataset, row["algorithm"], beta, column)].append(
                    numeric(row, column)
                )
        for algorithm, *_ in ALGORITHMS:
            for beta in BUDGETS:
                if seen[(algorithm, beta)] != set(range(EXPECTED_REPETITIONS)):
                    raise ValueError(
                        f"{dataset}: incomplete replicates for {algorithm}, beta={beta}"
                    )
                for _, column, _, _ in METRICS:
                    key = (dataset, algorithm, beta, column)
                    if len(grouped[key]) != EXPECTED_REPETITIONS:
                        raise ValueError(f"{dataset}: incomplete values for {key}")
    return config, selected_rho, grouped, raw_counts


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


def finish_axis(axis, ylabel: str, log_scale: bool, floor_zero: bool) -> None:
    x_values = [100.0 * beta for beta in BUDGETS]
    axis.set_xlabel(r"Budget fraction $\tau$ (%)", fontsize=20.0, labelpad=6)
    axis.set_ylabel(ylabel, fontsize=20.0, labelpad=7)
    axis.set_xticks(x_values)
    axis.set_xticklabels([f"{value:g}%" for value in x_values])
    axis.tick_params(axis="both", labelsize=15.5, pad=3)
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


def draw_metric(axis, grouped, dataset: str, metric_column: str,
                ylabel: str, log_scale: bool, summary_rows: list[dict[str, str]],
                rho: float) -> None:
    x_values = [100.0 * beta for beta in BUDGETS]
    for algorithm, label, color, marker, linestyle in ALGORITHMS:
        intervals = [
            mean_interval(grouped[(dataset, algorithm, beta, metric_column)])
            for beta in BUDGETS
        ]
        means = [entry[0] for entry in intervals]
        lowers = [entry[1] for entry in intervals]
        uppers = [entry[2] for entry in intervals]
        if log_scale:
            observed_floor = min(
                value
                for beta in BUDGETS
                for value in grouped[(dataset, algorithm, beta, metric_column)]
                if value > 0.0
            )
            clipped = [value < observed_floor for value in lowers]
            lowers = [max(observed_floor, value) for value in lowers]
            uppers = [max(observed_floor, value) for value in uppers]
        elif metric_column == "queries":
            lowers = [max(0.0, value) for value in lowers]
            clipped = [False] * len(lowers)
        axis.plot(x_values, means, color=color, marker=marker,
                  markerfacecolor="none", markeredgewidth=1.5,
                  markersize=11.5, linewidth=1.7, linestyle=linestyle,
                  label=label)
        axis.fill_between(x_values, lowers, uppers, color=color, alpha=0.10)
        if log_scale and any(clipped):
            axis.scatter(
                [x for x, was_clipped in zip(x_values, clipped) if was_clipped],
                [observed_floor] * sum(clipped), marker="v", s=25.0,
                color=color, edgecolors="none", zorder=4,
            )
        for beta, interval in zip(BUDGETS, intervals):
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
    finish_axis(axis, ylabel, log_scale, metric_column == "queries")


def application_figure(config, grouped, rho: float,
                       summary_rows: list[dict[str, str]]) -> plt.Figure:
    figure, axes = plt.subplots(
        4, 2, figsize=(13.4, 11.2), squeeze=False,
        gridspec_kw={"height_ratios": (0.34, 1.0, 1.0, 1.0)},
    )
    for axis in axes[0]:
        axis.axis("off")
    handles = [
        Line2D([0], [0], color=color, marker=marker, markerfacecolor="none",
               markeredgewidth=1.5, markersize=13.0, linewidth=1.7,
               linestyle=linestyle, label=label)
        for _, label, color, marker, linestyle in ALGORITHMS
    ]
    figure.legend(handles=handles, loc="center", bbox_to_anchor=(0.5, 0.955),
                  ncol=2, frameon=False, fontsize=16.0, handlelength=2.1,
                  columnspacing=2.8)

    for row_index, (_, metric_column, ylabel, log_scale) in enumerate(METRICS, start=1):
        if metric_column == "final_objective":
            ylabel = config["objective_label"]
        for column_index, dataset in enumerate(config["datasets"]):
            axis = axes[row_index][column_index]
            draw_metric(axis, grouped, dataset, metric_column, ylabel, log_scale,
                        summary_rows, rho)
            if row_index == 1:
                axis.set_title(config["display"][dataset], fontsize=20.0, pad=8)
    figure.subplots_adjust(left=0.075, right=0.985, bottom=0.055, top=0.915,
                           wspace=0.26, hspace=0.62)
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
    parser.add_argument("--track", choices=tuple(TRACKS), required=True)
    parser.add_argument("--results-root", type=Path, default=None)
    parser.add_argument("--outdir", type=Path, default=None)
    parser.add_argument("--manuscript-figure", type=Path, default=None)
    parser.add_argument("--rho", "--lambda", dest="rho", type=float, default=0.50)
    args = parser.parse_args()
    config = TRACKS[args.track]
    results_root = args.results_root or config["results_root"]
    outdir = args.outdir or config["output_dir"]
    outdir.mkdir(parents=True, exist_ok=True)
    config, rho, grouped, raw_counts = load_track(args.track, results_root, args.rho)
    summary_rows: list[dict[str, str]] = []
    figure = application_figure(config, grouped, rho, summary_rows)
    pdf_path = outdir / f"{config['prefix']}.pdf"
    png_path = outdir / f"{config['prefix']}.png"
    with PdfPages(pdf_path) as pdf:
        pdf.savefig(figure, bbox_inches="tight", transparent=True)
    figure.savefig(png_path, dpi=300, bbox_inches="tight", transparent=True)
    plt.close(figure)
    summary_rows.sort(key=lambda row: (
        row["dataset"], row["metric"], row["algorithm"],
        float(row["budget_fraction"]),
    ))
    write_summary(outdir / f"{config['prefix']}_plot_summary.csv", summary_rows)
    manifest_results_root = str(results_root)
    if results_root.is_absolute():
        try:
            manifest_results_root = str(results_root.resolve().relative_to(ROOT.resolve()))
        except ValueError:
            pass
    manifest = {
        "application": config["application"],
        "track": args.track,
        "results_root": manifest_results_root,
        "datasets": list(config["datasets"]),
        "dataset_display": config["display"],
        "rho": rho,
        "raw_rows": raw_counts,
        "layout": "legend row, then objective/queries/runtime rows; datasets as columns",
        "algorithms": [algorithm for algorithm, *_ in ALGORITHMS],
        "metrics": [metric[0] for metric in METRICS],
        "ci": "two-sided 95% Student-t interval over ten repetitions",
        "log_ci_rendering": (
            "for runtime panels, nonpositive/lower-than-observed CI bounds are "
            "clipped to the minimum observed positive runtime and marked with "
            "downward triangles; summary CSV keeps the full interval"
        ),
        "threshold_epsilon": 0.10,
        "threshold_multiplier": 1.90,
    }
    (outdir / f"{config['prefix']}_plot_manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    if args.manuscript_figure is not None:
        args.manuscript_figure.parent.mkdir(parents=True, exist_ok=True)
        # The application PNG is the manuscript-ready six-panel matrix.
        figure = application_figure(config, grouped, rho, [])
        figure.savefig(args.manuscript_figure, dpi=300, bbox_inches="tight",
                       transparent=True)
        plt.close(figure)
    print(f"Created {config['application']} application figure: {pdf_path}")
    print(f"Validated raw rows: {sum(raw_counts.values())}")


if __name__ == "__main__":
    main()
