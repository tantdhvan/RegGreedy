#!/usr/bin/env bash
set -euo pipefail

# Rebuild every headline result from the public source datasets, using fresh
# raw task outputs and no historical result files or cost caches.

EXP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$EXP_DIR"

OUT_ROOT="${OUT_ROOT:-$EXP_DIR/results/headline-reproduction}"
CHART_ROOT="$OUT_ROOT/charts"
PYTHON="${PYTHON:-python3}"
REPLICATES="${REPLICATES:-10}"
KIC_THREADS="${KIC_THREADS:-8}"
PRODUCT_THREADS="${PRODUCT_THREADS:-16}"
MC_SELECT="${MC_SELECT:-100}"
MC_EVAL="${MC_EVAL:-1000}"
MC_COST="${MC_COST:-100}"

bash scripts/prepare_datasets.sh
make
bash scripts/smoke_test.sh

OUT_DIR="$OUT_ROOT/kic/local-email-locked" \
THREADS="$KIC_THREADS" REPLICATES="$REPLICATES" \
MC_SELECT="$MC_SELECT" MC_EVAL="$MC_EVAL" MC_COST="$MC_COST" \
  bash scripts/run_dataset_local.sh email
OUT_DIR="$OUT_ROOT/kic/local-grqc-locked" \
THREADS="$KIC_THREADS" REPLICATES="$REPLICATES" \
MC_SELECT="$MC_SELECT" MC_EVAL="$MC_EVAL" MC_COST="$MC_COST" \
  bash scripts/run_dataset_local.sh grqc

"$PYTHON" scripts/aggregate_results.py \
  --input-dir "$OUT_ROOT/kic/local-email-locked/raw" \
  --output "$OUT_ROOT/kic/local-email-locked/summary.csv" \
  --expected-replicates "$REPLICATES"
"$PYTHON" scripts/aggregate_results.py \
  --input-dir "$OUT_ROOT/kic/local-grqc-locked/raw" \
  --output "$OUT_ROOT/kic/local-grqc-locked/summary.csv" \
  --expected-replicates "$REPLICATES"

"$PYTHON" scripts/run_product_revenue_local.py \
  --threads "$PRODUCT_THREADS" --replicates "$REPLICATES" \
  --out-root "$OUT_ROOT/product"
"$PYTHON" scripts/aggregate_product_revenue.py \
  --input-root "$OUT_ROOT/product" \
  --output "$OUT_ROOT/product/summary.csv" \
  --expected-replicates "$REPLICATES"

"$PYTHON" scripts/plot_kic_results.py \
  --results-root "$OUT_ROOT/kic" \
  --outdir "$CHART_ROOT/kic" \
  --manuscript-panel-dir "$CHART_ROOT/manuscript/kic"
"$PYTHON" scripts/plot_product_revenue_results.py \
  --results-root "$OUT_ROOT/product" \
  --outdir "$CHART_ROOT/product-revenue" \
  --manuscript-panel-dir "$CHART_ROOT/manuscript/product-revenue" \
  --rhos 0.50 --prefix product

echo "Headline pipeline completed. Raw results, summaries, logs, and charts: $OUT_ROOT"
