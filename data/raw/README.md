# Raw dataset inputs

The headline artifact uses official SNAP edge lists downloaded by
`bash scripts/prepare_datasets.sh`. Raw downloads are intentionally ignored
by Git; this file records their provenance and the representation expected by
the runners. The downloaded graph SHA-256 values are recorded in
[`../SHA256SUMS.txt`](../SHA256SUMS.txt), and the preparation script verifies
them before the experiment runners start.

- `email-Eu-core.txt` is directed and is used directly for k-IC.
- `ca-GrQc.txt` is an undirected collaboration edge list. The k-IC loader
  inserts both orientations and deduplicates ordered arcs; each of its 12
  self-loops contributes one retained arc. This yields 28,980 arcs from 14,496
  source edges before assigning (p_{uv}=1/\deg^-(v)).
- `ca-HepTh.txt` is an undirected collaboration edge list whose downloaded
  records contain both endpoint directions for each non-self edge. The
  product-revenue loader deduplicates directed records and removes the 25
  self-loops, yielding 51,946 experimental arcs; this is not a claim that the
  original collaboration relation is semantically directed.
- `Wiki-Vote.txt` is directed and is used directly for product revenue.

Download URLs:

- <https://snap.stanford.edu/data/email-Eu-core.txt.gz>
- <https://snap.stanford.edu/data/ca-GrQc.txt.gz>
- <https://snap.stanford.edu/data/ca-HepTh.txt.gz>
- <https://snap.stanford.edu/data/wiki-Vote.txt.gz>

Do not substitute a legacy edge list without recording its URL, checksum,
topology interpretation, preprocessing, and resulting node/edge counts.
