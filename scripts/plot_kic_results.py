#!/usr/bin/env python3
"""Create the existing per-dataset k-IC charts from the extended results."""

from __future__ import annotations

import argparse
import json
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.backends.backend_pdf import PdfPages

from plot_application_results import (
    ALGORITHMS,
    METRICS,
    TRACKS,
    load_track,
)
from plot_product_revenue_results import (
    legend_figure,
    metric_figure,
    write_summary,
)


ROOT = Path(__file__).resolve().parents[1]
DEFAULT_RESULTS_ROOT = ROOT / "results" / "combined-lazy-threshold" / "kic"
DEFAULT_OUTDIR = ROOT / "charts" / "kic"
BUDGETS = (0.01, 0.02, 0.03, 0.04, 0.05)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--results-root", type=Path, default=DEFAULT_RESULTS_ROOT)
    parser.add_argument("--outdir", type=Path, default=DEFAULT_OUTDIR)
    parser.add_argument("--manuscript-panel-dir", type=Path,
                        default=ROOT / "latex" / "figures" / "kic")
    parser.add_argument("--rho", type=float, default=0.50)
    args = parser.parse_args()
    args.outdir.mkdir(parents=True, exist_ok=True)
    args.manuscript_panel_dir.mkdir(parents=True, exist_ok=True)

    config, rho, all_grouped, raw_counts = load_track(
        "kic", args.results_root, args.rho)
    summary_rows: list[dict[str, str]] = []
    for dataset in config["datasets"]:
        grouped = {}
        for algorithm, *_ in ALGORITHMS:
            for beta in BUDGETS:
                for _, metric_column, _, _ in METRICS:
                    grouped[(algorithm, rho, beta, metric_column)] = all_grouped[
                        (dataset, algorithm, beta, metric_column)]

        prefix = f"kic_{dataset}"
        with PdfPages(args.outdir / f"{prefix}.pdf") as pdf:
            legend = legend_figure()
            pdf.savefig(legend, bbox_inches="tight", transparent=True)
            legend.savefig(args.outdir / "kic_legend.png", dpi=300,
                           bbox_inches="tight", transparent=True)
            plt.close(legend)
            for metric in METRICS:
                figure = metric_figure(
                    dataset, [rho], list(BUDGETS), grouped, metric,
                    summary_rows)
                pdf.savefig(figure, bbox_inches="tight", transparent=True)
                figure.savefig(
                    args.outdir / f"{prefix}_{metric[0]}.png",
                    dpi=300, bbox_inches="tight", transparent=True)
                plt.close(figure)
                panel = metric_figure(
                    dataset, [rho], list(BUDGETS), grouped, metric, [],
                    compact=True)
                panel.savefig(
                    args.manuscript_panel_dir / f"{prefix}_{metric[0]}.png",
                    dpi=300, bbox_inches="tight", transparent=True)
                plt.close(panel)

    summary_rows.sort(key=lambda row: (
        row["dataset"], row["metric"], row["algorithm"],
        float(row["budget_fraction"])))
    write_summary(args.outdir / "kic_plot_summary.csv", summary_rows)
    manifest = {
        "application": config["application"],
        "results_root": str(args.results_root),
        "datasets": list(config["datasets"]),
        "dataset_display": config["display"],
        "rho": rho,
        "raw_rows": raw_counts,
        "algorithms": [algorithm for algorithm, *_ in ALGORITHMS],
        "metrics": [metric[0] for metric in METRICS],
        "ci": "two-sided 95% Student-t interval over ten replicates",
        "threshold_epsilon": 0.10,
        "threshold_multiplier": 1.90,
        "log_ci_rendering": (
            "for runtime panels, nonpositive/lower-than-observed CI bounds are "
            "clipped to the minimum observed positive runtime and marked with "
            "downward triangles; summary CSV keeps the full interval"
        ),
    }
    (args.outdir / "kic_plot_manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"Created per-dataset k-IC charts in {args.outdir}")
    print(f"Input rows: {sum(raw_counts.values())}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
