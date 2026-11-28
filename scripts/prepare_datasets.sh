#!/usr/bin/env bash
set -euo pipefail

# Download the four headline SNAP edge lists used by this artifact.  The C++
# runners handle remapping and deduplication; the k-IC runner additionally
# expands undirected inputs, and assigns p_uv=1/indegree(v). This script
# deliberately leaves edges raw.

EXP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
RAW_DIR="$EXP_DIR/data/raw"
mkdir -p "$RAW_DIR"

download_and_extract() {
    local url="$1"
    local name="$2"
    local compressed="$RAW_DIR/$name.gz"
    local plain="$RAW_DIR/$name"

    if [[ -s "$plain" ]]; then
        echo "[skip] $plain"
        return
    fi
    echo "[download] $url"
    curl -fL --retry 3 --connect-timeout 30 -o "$compressed" "$url"
    gzip -dc "$compressed" > "$plain"
}

download_and_extract \
    "https://snap.stanford.edu/data/email-Eu-core.txt.gz" \
    "email-Eu-core.txt"
download_and_extract \
    "https://snap.stanford.edu/data/ca-GrQc.txt.gz" \
    "ca-GrQc.txt"
download_and_extract \
    "https://snap.stanford.edu/data/ca-HepTh.txt.gz" \
    "ca-HepTh.txt"
download_and_extract \
    "https://snap.stanford.edu/data/wiki-Vote.txt.gz" \
    "Wiki-Vote.txt"

if [[ -s "$EXP_DIR/data/SHA256SUMS.txt" ]]; then
    if command -v sha256sum >/dev/null 2>&1; then
        (cd "$EXP_DIR/data" && sha256sum --check SHA256SUMS.txt)
    elif command -v shasum >/dev/null 2>&1; then
        (cd "$EXP_DIR/data" && shasum -a 256 -c SHA256SUMS.txt)
    else
        echo "Need sha256sum or shasum to verify SNAP inputs" >&2
        exit 2
    fi
fi

{
    printf 'dataset\tpath\tinput_topology\texperimental_representation\tk\tmodel\n'
    printf 'email\temail-Eu-core.txt\tdirected\tretained-arcs\t3\tk-IC, p=1/indegree(v)\n'
    printf 'grqc\tca-GrQc.txt\tundirected\tboth-arc-directions\t3\tk-IC, p=1/indegree(v)\n'
    printf 'hep-th\tca-HepTh.txt\tundirected-collaboration\tboth-endpoint-directions-retained-after-dedup-and-self-loop-removal\t3\texact-product-revenue\n'
    printf 'wiki-vote\tWiki-Vote.txt\tdirected\tretained-arcs\t3\texact-product-revenue\n'
} > "$RAW_DIR/manifest.tsv"

echo "Prepared raw datasets in $RAW_DIR"
