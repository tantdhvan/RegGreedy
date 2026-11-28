#!/usr/bin/env bash
set -euo pipefail

EXP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
make -C "$EXP_DIR"
mkdir -p "$EXP_DIR/results/smoke"

"$EXP_DIR/bin/kic_regularized" \
    --dataset tiny-directed \
    --input "$EXP_DIR/data/tiny-directed.txt" \
    --directed \
    --budget-frac 0.4 \
    --rho 0.5 \
    --replicate 0 \
    --seed 20260907 \
    --mc-select 16 \
    --mc-eval 32 \
    --cost-seed 20260907 \
    --mc-cost 16 \
    --threads 2 \
    --output "$EXP_DIR/results/smoke/tiny.csv"

test "$(wc -l < "$EXP_DIR/results/smoke/tiny.csv")" -eq 5
echo "Smoke test passed: $EXP_DIR/results/smoke/tiny.csv"
