#!/usr/bin/env python3
"""Aggregate one two-row CSV per experiment run into mean/stdev tables."""

import argparse
import csv
import math
from collections import defaultdict
from pathlib import Path


BASE_FIELDS = ("dataset", "budget_fraction", "budget", "lambda")
KEY_FIELDS = (*BASE_FIELDS, "algorithm")
EXPECTED_ALGORITHMS = frozenset({
    "RegGreedy", "Random", "Lazy RegGreedy", "Threshold RegGreedy"
})
COMMON_FILE_FIELDS = (
    "dataset",
    "input",
    "topology",
    "n",
    "m",
    "k",
    "budget_fraction",
    "budget",
    "lambda",
    "replicate",
    "run_seed",
    "cost_seed_base",
    "cost_seed",
    "cost_world_seed",
    "mc_select",
    "mc_eval",
    "mc_cost",
)
METRICS = (
    "final_objective",
    "queries",
    "running_seconds",
)


def mean_std(values):
    mean = sum(values) / len(values)
    if len(values) < 2:
        return mean, 0.0
    variance = sum((value - mean) ** 2 for value in values) / (len(values) - 1)
    return mean, math.sqrt(variance)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--input-dir", default="results/raw")
    parser.add_argument("--output", default="results/summary.csv")
    parser.add_argument("--expected-replicates", type=int, default=10)
    args = parser.parse_args()
    if args.expected_replicates <= 0:
        raise SystemExit("--expected-replicates must be positive")

    source_dir = Path(args.input_dir)
    files = sorted(source_dir.glob("*.csv"))
    if not files:
        raise SystemExit(f"no CSV files found in {source_dir}")

    completed = defaultdict(dict)
    for path in files:
        with path.open(newline="", encoding="utf-8") as handle:
            rows = list(csv.DictReader(handle))
        if len(rows) != len(EXPECTED_ALGORITHMS):
            raise SystemExit(
                f"expected {len(EXPECTED_ALGORITHMS)} algorithms in {path}, "
                f"found {len(rows)}")

        missing_fields = set(COMMON_FILE_FIELDS) - set(rows[0])
        if missing_fields:
            raise SystemExit(f"missing columns in {path}: {sorted(missing_fields)}")
        algorithms = {row.get("algorithm") for row in rows}
        if algorithms != EXPECTED_ALGORITHMS:
            raise SystemExit(
                f"unexpected algorithms in {path}: {sorted(algorithms)}; "
                f"expected {sorted(EXPECTED_ALGORITHMS)}"
            )
        reference = rows[0]
        for row in rows[1:]:
            if any(row[field] != reference[field] for field in COMMON_FILE_FIELDS):
                raise SystemExit(f"inconsistent shared configuration in {path}")

        base_key = tuple(reference[field] for field in BASE_FIELDS)
        try:
            replicate = int(reference["replicate"])
        except ValueError as error:
            raise SystemExit(f"invalid replicate in {path}: {reference['replicate']}") from error
        if replicate < 0 or replicate >= args.expected_replicates:
            raise SystemExit(
                f"replicate {replicate} in {path} is outside "
                f"[0,{args.expected_replicates - 1}]"
            )
        if replicate in completed[base_key]:
            raise SystemExit(
                f"duplicate replicate {replicate} for {base_key}: "
                f"{completed[base_key][replicate][0]} and {path}"
            )
        completed[base_key][replicate] = (path, rows)

    expected_replicates = set(range(args.expected_replicates))
    for base_key, by_replicate in completed.items():
        actual_replicates = set(by_replicate)
        if actual_replicates != expected_replicates:
            missing = sorted(expected_replicates - actual_replicates)
            extra = sorted(actual_replicates - expected_replicates)
            raise SystemExit(
                f"incomplete replicate set for {base_key}: "
                f"missing={missing}, extra={extra}"
            )

    paired_stats = {}
    for base_key, by_replicate in completed.items():
        differences = []
        for _, rows in by_replicate.values():
            by_algorithm = {row["algorithm"]: row for row in rows}
            differences.append(
                float(by_algorithm["RegGreedy"]["final_objective"])
                - float(by_algorithm["Random"]["final_objective"])
            )
        paired_stats[base_key] = mean_std(differences)

    groups = defaultdict(list)
    for by_replicate in completed.values():
        for _, rows in by_replicate.values():
            for row in rows:
                key = tuple(row[field] for field in KEY_FIELDS)
                groups[key].append(row)

    output_path = Path(args.output)
    output_path.parent.mkdir(parents=True, exist_ok=True)
    fields = [*KEY_FIELDS, "replicates"]
    fields.extend(("paired_objective_mean", "paired_objective_std"))
    for metric in METRICS:
        fields.extend((f"{metric}_mean", f"{metric}_std"))

    with output_path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.DictWriter(handle, fieldnames=fields)
        writer.writeheader()
        for key in sorted(groups):
            rows = groups[key]
            summary = dict(zip(KEY_FIELDS, key))
            summary["replicates"] = len(rows)
            paired_mean, paired_std = paired_stats[tuple(key[:len(BASE_FIELDS)])]
            summary["paired_objective_mean"] = paired_mean
            summary["paired_objective_std"] = paired_std
            for metric in METRICS:
                mean, std = mean_std([float(row[metric]) for row in rows])
                summary[f"{metric}_mean"] = mean
                summary[f"{metric}_std"] = std
            writer.writerow(summary)

    print(
        f"Wrote {len(groups)} grouped rows from {len(files)} complete task files "
        f"to {output_path}"
    )


if __name__ == "__main__":
    main()
