#!/usr/bin/env python3
"""Run the locked exact k-product-revenue grid locally.

The script launches one short C++/OpenMP process per configuration cell.  It
never submits to Slurm and skips a non-empty output unless --force is given.
"""

from __future__ import annotations

import argparse
import shlex
import subprocess
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DATASETS = {
    "hep-th": ROOT / "data" / "raw" / "ca-HepTh.txt",
    "wiki-vote": ROOT / "data" / "raw" / "Wiki-Vote.txt",
}
BUDGET_FRACTIONS = (0.01, 0.02, 0.03, 0.04, 0.05)


def cli() -> argparse.Namespace:
    parser = argparse.ArgumentParser()
    parser.add_argument("--datasets", nargs="+", choices=sorted(DATASETS),
                        default=list(DATASETS))
    parser.add_argument("--threads", type=int, default=16)
    parser.add_argument("--replicates", type=int, default=10)
    parser.add_argument("--rho", type=float, default=0.50)
    parser.add_argument("--run-seed", type=int, default=20260907)
    parser.add_argument("--alpha-seed", type=int, default=20260908)
    parser.add_argument("--cost-seed", type=int, default=20260909)
    parser.add_argument("--out-root", type=Path,
                        default=ROOT / "results" / "local-product-revenue-locked")
    parser.add_argument("--supplemental-only", action="store_true",
                        help="write only Lazy and Threshold RegGreedy rows")
    parser.add_argument("--wsl", action="store_true",
                        help="run the Linux C++ binary through WSL")
    parser.add_argument("--force", action="store_true",
                        help="rerun cells whose output already exists")
    return parser.parse_args()


def executable(use_wsl: bool) -> Path:
    if use_wsl:
        candidate = ROOT / "bin" / "product_revenue_regularized"
        if candidate.is_file():
            return candidate
        raise SystemExit(
            "Linux product-revenue runner is missing; build it before running this script")
    candidates = (ROOT / "bin" / "product_revenue_regularized.exe",
                  ROOT / "bin" / "product_revenue_regularized")
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    raise SystemExit("product runner is missing; build it before running this script")


def wsl_path(value: str) -> str:
    if len(value) >= 3 and value[1:3] == ":\\":
        return f"/mnt/{value[0].lower()}/{value[3:].replace(chr(92), '/')}"
    return value


def main() -> int:
    args = cli()
    if args.threads <= 0 or args.replicates <= 0:
        raise SystemExit("--threads and --replicates must be positive")
    if not 0.0 < args.rho:
        raise SystemExit("--rho must be positive")

    runner = executable(args.wsl)
    out_root = args.out_root.resolve()
    total = len(args.datasets) * len(BUDGET_FRACTIONS) * args.replicates
    completed = 0
    for dataset in args.datasets:
        input_path = DATASETS[dataset]
        if not input_path.is_file():
            raise SystemExit(f"missing input graph: {input_path}")
        dataset_root = out_root / dataset
        raw_dir = dataset_root / "raw"
        log_dir = dataset_root / "logs"
        raw_dir.mkdir(parents=True, exist_ok=True)
        log_dir.mkdir(parents=True, exist_ok=True)

        for beta in BUDGET_FRACTIONS:
            beta_text = f"{beta:.2f}"
            for replicate in range(args.replicates):
                output = raw_dir / f"{dataset}_b{beta_text}_r{replicate}.csv"
                log_path = log_dir / f"{dataset}_b{beta_text}_r{replicate}.log"
                if output.is_file() and output.stat().st_size > 0 and not args.force:
                    completed += 1
                    print(f"[skip {completed}/{total}] {output}", flush=True)
                    continue

                command = [
                    str(runner), "--dataset", dataset, "--input", str(input_path),
                    "--budget-frac", beta_text, "--rho", f"{args.rho:.2f}",
                    "--replicate", str(replicate), "--seed", str(args.run_seed),
                    "--alpha-seed", str(args.alpha_seed),
                    "--cost-seed", str(args.cost_seed),
                    "--threads", str(args.threads), "--output", str(output),
                ]
                if args.supplemental_only:
                    command.append("--supplemental-only")
                if args.wsl:
                    linux_command = [wsl_path(value) for value in command]
                    script = (
                        f"cd {shlex.quote(wsl_path(str(ROOT)))} && "
                        f"{shlex.join(linux_command)}")
                    command = ["bash", "-c", script]
                print(f"[run {completed + 1}/{total}] dataset={dataset} "
                      f"beta={beta_text} replicate={replicate}", flush=True)
                with log_path.open("w", encoding="utf-8", newline="") as log:
                    result = subprocess.run(command, cwd=ROOT, stdout=log,
                                            stderr=subprocess.STDOUT, check=False)
                if result.returncode != 0:
                    print(log_path.read_text(encoding="utf-8"), file=sys.stderr)
                    raise SystemExit(
                        f"runner failed with exit code {result.returncode}: {output}"
                    )
                if not output.is_file() or output.stat().st_size == 0:
                    raise SystemExit(f"runner produced no output: {output}")
                completed += 1

    print(f"Completed {completed} product-revenue task files under {out_root}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
