#!/usr/bin/env bash
set -euo pipefail

# Run the locked protocol for one local SNAP dataset.  This script never
# submits to Slurm or contacts the HPC workspace.

EXP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$EXP_DIR"

DATASET="${1:-}"
THREADS="${THREADS:-8}"
REPLICATES="${REPLICATES:-10}"
MC_SELECT="${MC_SELECT:-100}"
MC_EVAL="${MC_EVAL:-1000}"
MC_COST="${MC_COST:-100}"
BASE_SEED="${BASE_SEED:-20260907}"
COST_SEED="${COST_SEED:-20260907}"
# The headline protocol fixes the cost scale at rho=0.50. The executable and
# raw CSV retain the legacy --lambda field name for this cost-scale input.
RHOS=(0.50)
BUDGET_FRACS=(0.01 0.02 0.03 0.04 0.05)

case "$DATASET" in
    email)
        INPUT="data/raw/email-Eu-core.txt"
        TOPOLOGY="--directed"
        ;;
    grqc)
        INPUT="data/raw/ca-GrQc.txt"
        TOPOLOGY="--undirected"
        ;;
    *)
        echo "Usage: $0 {email|grqc}" >&2
        exit 2
        ;;
esac

OUT_DIR="${OUT_DIR:-results/local-${DATASET}-locked}"
if [[ ! -s "$INPUT" ]]; then
    echo "Missing input: $EXP_DIR/$INPUT" >&2
    echo "Run: bash scripts/prepare_datasets.sh" >&2
    exit 2
fi

make
mkdir -p "$OUT_DIR/raw" "$OUT_DIR/costs" "$OUT_DIR/logs"

for rho in "${RHOS[@]}"; do
    cache="$OUT_DIR/costs/${DATASET}_l${rho}.cost"
    if [[ ! -s "$cache" ]]; then
        ./bin/kic_regularized \
            --dataset "$DATASET" \
            --input "$INPUT" \
            "$TOPOLOGY" \
            --rho "$rho" \
            --cost-seed "$COST_SEED" \
            --mc-cost "$MC_COST" \
            --prepare-costs \
            --cost-cache "$cache" \
            --threads "$THREADS"
    fi
done

for beta in "${BUDGET_FRACS[@]}"; do
    for rho in "${RHOS[@]}"; do
        cache="$OUT_DIR/costs/${DATASET}_l${rho}.cost"
        for ((replicate = 0; replicate < REPLICATES; ++replicate)); do
            output="$OUT_DIR/raw/${DATASET}_b${beta}_l${rho}_r${replicate}.csv"
            if [[ -s "$output" ]]; then
                echo "[skip] $output"
                continue
            fi
            echo "[run] dataset=$DATASET beta=$beta rho=$rho replicate=$replicate"
            ./bin/kic_regularized \
                --dataset "$DATASET" \
                --input "$INPUT" \
                "$TOPOLOGY" \
                --budget-frac "$beta" \
                --rho "$rho" \
                --replicate "$replicate" \
                --seed "$BASE_SEED" \
                --mc-select "$MC_SELECT" \
                --mc-eval "$MC_EVAL" \
                --cost-seed "$COST_SEED" \
                --mc-cost "$MC_COST" \
                --cost-cache "$cache" \
                --threads "$THREADS" \
                --output "$output" \
                > "$OUT_DIR/logs/${DATASET}_b${beta}_l${rho}_r${replicate}.log" \
                2>&1
        done
    done
done

echo "Completed $DATASET protocol raw outputs in $EXP_DIR/$OUT_DIR/raw"
