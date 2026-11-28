#!/usr/bin/env python3
"""Validate and aggregate exact k-product-revenue task CSVs."""

from __future__ import annotations

import argparse
import csv
import math
from collections import defaultdict
from pathlib import Path


EXPECTED_ALGORITHMS = frozenset({
    "RegGreedy", "Random", "Lazy RegGreedy", "Threshold RegGreedy"
})
BASE_FIELDS = ("dataset", "budget_fraction", "budget", "rho")
KEY_FIELDS = (*BASE_FIELDS, "algorithm")
COMMON_FIELDS = (
    "dataset", "application", "input", "topology", "n", "m", "k",
    "budget_fraction", "budget", "rho", "lambda_greedy", "replicate",
    "run_seed", "alpha_seed", "cost_seed", "threads", "alpha_min",
    "alpha_max", "cost_calibration_scale",
)
METRICS = (
    "final_benefit", "final_cost", "final_objective", "queries",
    "running_seconds", "support",
)


def mean_std(values: list[float]) -> tuple[float, float]:
    mean = sum(values) / len(values)
    if len(values) < 2:
        return mean, 0.0
    variance = sum((value - mean) ** 2 for value in values) / (len(values) - 1)
    return mean, math.sqrt(variance)


def read_files(source: Path, expected_replicates: int):
    files = sorted(path for path in source.rglob("*.csv")
                   if path.name != "summary.csv")
    if not files:
        raise SystemExit(f"no CSV files found under {source}")
    completed: dict[tuple[str, ...], dict[int, tuple[Path, list[dict[str, str]]]]] = defaultdict(dict)
    for path in files:
        with path.open(newline="", encoding="utf-8") as handle:
            rows = list(csv.DictReader(handle))
        if len(rows) != len(EXPECTED_ALGORITHMS):
            raise SystemExit(
                f"expected {len(EXPECTED_ALGORITHMS)} algorithms in {path}, "
                f"found {len(rows)}")
        missing = set(COMMON_FIELDS) - set(rows[0])
        if missing:
            raise SystemExit(f"missing columns in {path}: {sorted(missing)}")
        if {row.get("algorithm") for row in rows} != EXPECTED_ALGORITHMS:
            raise SystemExit(f"unexpected algorithms in {path}")
        reference = rows[0]
        if any(row[field] != reference[field] for row in rows[1:] for field in COMMON_FIELDS):
            raise SystemExit(f"inconsistent shared configuration in {path}")
        try:
            replicate = int(reference["replicate"])
        except ValueError as error:
            raise SystemExit(f"invalid replicate in {path}") from error
        if not 0 <= replicate < expected_replicates:
            raise SystemExit(f"replicate {replicate} outside expected range in {path}")
        if reference["application"] != "k-product-revenue" or reference["topology"] != "directed":
            raise SystemExit(f"unexpected application/topology in {path}")
        if int(reference["k"]) != 3:
            raise SystemExit(f"expected k=3 in {path}")
        budget = int(reference["budget"])
        for row in rows:
            support = int(row["support"])
            if support > budget:
                raise SystemExit(f"support exceeds budget in {path}")
            if row["algorithm"] == "Random" and int(row["queries"]) != 0:
                raise SystemExit(f"Random must use zero value queries in {path}")
            if float(row["running_seconds"]) < 0.0:
                raise SystemExit(f"negative running time in {path}")
        base_key = tuple(reference[field] for field in BASE_FIELDS)
        if replicate in completed[base_key]:
            raise SystemExit(f"duplicate replicate {replicate} for {base_key}")
        completed[base_key][replicate] = (path, rows)

    expected = set(range(expected_replicates))
    for base_key, by_replicate in completed.items():
        actual = set(by_replicate)
        if actual != expected:
            raise SystemExit(
                f"incomplete replicate set for {base_key}: "
                f"missing={sorted(expected - actual)}, extra={sorted(actual - expected)}"
            )
    return files, completed


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--input-root", type=Path,
                        default=Path("results/local-product-revenue-locked"))
    parser.add_argument("--output", type=Path,
                        default=Path("results/local-product-revenue-locked/summary.csv"))
    parser.add_argument("--expected-replicates", type=int, default=10)
    args = parser.parse_args()
    if args.expected_replicates <= 0:
        raise SystemExit("--expected-replicates must be positive")

    files, completed = read_files(args.input_root, args.expected_replicates)
    groups: dict[tuple[str, ...], list[dict[str, str]]] = defaultdict(list)
    paired: dict[tuple[str, ...], tuple[float, float]] = {}
    for base_key, by_replicate in completed.items():
        differences = []
        for _, rows in by_replicate.values():
            by_algorithm = {row["algorithm"]: row for row in rows}
            differences.append(
                float(by_algorithm["RegGreedy"]["final_objective"])
                - float(by_algorithm["Random"]["final_objective"])
            )
            for row in rows:
                groups[(*base_key, row["algorithm"])].append(row)
        paired[base_key] = mean_std(differences)

    fields = [*KEY_FIELDS, "replicates", "paired_objective_mean", "paired_objective_std"]
    for metric in METRICS:
        fields.extend((f"{metric}_mean", f"{metric}_std"))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=fields)
        writer.writeheader()
        for key in sorted(groups):
            base_key = key[:len(BASE_FIELDS)]
            rows = groups[key]
            summary = dict(zip(KEY_FIELDS, key))
            summary["replicates"] = len(rows)
            summary["paired_objective_mean"], summary["paired_objective_std"] = paired[base_key]
            for metric in METRICS:
                summary[f"{metric}_mean"], summary[f"{metric}_std"] = mean_std(
                    [float(row[metric]) for row in rows]
                )
            writer.writerow(summary)

    print(f"Validated {len(files)} complete task files and wrote {len(groups)} rows to {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
