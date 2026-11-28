# Locked experimental protocol

This is the self-contained version of the protocol used by the headline
experiments. It is separate from the manuscript source so that this directory
can be copied to another repository without a broken parent-directory link.

## Scope and common settings

- labels: \(k=3\);
- applications: standard independent-cascade influence (k-IC) and exact
  k-product revenue;
- headline datasets: Email-Eu-core, ca-GrQc, ca-HepTh, and Wiki-Vote;
- support budgets: \(B_\tau=\lfloor\tau|V|\rfloor\), with
  \(\tau\in\{0.01,0.02,0.03,0.04,0.05\}\);
- algorithms: RegGreedy, support-indexed Lazy RegGreedy, Threshold RegGreedy,
  and feasible Random;
- cost scale: \(\rho=0.50\);
- greedy score: \(\Delta_{e,i}f(\mathbf{s})-2c_e\);
- Threshold RegGreedy parameters: \(\varepsilon=0.10\),
  \(A=(1-\varepsilon)^{-1}\), and \(\lambda=2-\varepsilon=1.90\);
- criteria: regularized objective, calls to \(f(\cdot)\), and construction
  wall-clock time.

No sensitivity analysis for \(\rho\), \(\alpha\), or the greedy coefficient
is part of the headline study.

The k-IC runner retains the legacy field name `lambda` in CSV and cost-cache
metadata for the cost scale. It is an alias for \(\rho\), not an algorithmic
greedy parameter. Product-revenue CSV files use the explicit fields `rho` and
`lambda_greedy`.
The implementation field `budget_fraction` and local script variables named
`beta` both represent the manuscript quantity \(\tau\).

Every assignment uses

\[
F(\mathbf{x})=f(\mathbf{x})-c(\mathbf{x}),
\qquad
c(\mathbf{x})=\sum_{e\in\operatorname{supp}(\mathbf{x})}c_e.
\]

RegGreedy selects an unassigned element-label pair with largest positive

\[
\Delta_{e,i}f(\mathbf{s})-2c_e,
\]

and stops at a nonpositive score or when the support budget is full. Random
selects exactly \(B_\tau\) distinct vertices uniformly without replacement
and assigns each selected vertex an independent uniform label. Random is a
feasible reference, not a competitive state-of-the-art baseline.

The existing k-IC RegGreedy runner uses a pair-indexed lazy heap to implement
the same greedy ordering. The additional support-indexed Lazy RegGreedy stores
one upper bound per unassigned support, refreshes all \(k\) labels together,
uses a stale-first tie rule, and must return exactly the RegGreedy assignment.
Threshold RegGreedy computes \(M\) from singleton scores, sets
\(T=\lceil\log(B/\varepsilon)/[-\log(1-\varepsilon)]\rceil\), scans
\(\theta_r=M(1-\varepsilon)^r\) for \(r=0,\ldots,T\) in fixed element-label
order, and applies its residual stopping test only after a complete pass.
Its experiment fixes \(\varepsilon=0.10\) and \(\lambda=1.90\); no parameter
sweep is run.

## Track A: standard k-IC

Email-Eu-core is used as directed. The ca-GrQc input is treated as
undirected: the loader inserts both orientations and deduplicates ordered
pairs before computing incoming degrees and probabilities. Its 12 self-loops
each contribute one retained arc, yielding 28,980 arcs from 14,496 source
edges. For every retained arc \((u,v)\),

\[
p_{uv}=1/\deg^-(v).
\]

For each Monte Carlo world and label \(i\), an independent live-edge
realization is sampled. A vertex activated by at least one label is counted
once in the union spread. The selector uses `mc_select=100` worlds and the
held-out estimate uses `mc_eval=1000` disjoint worlds. Selection and held-out
worlds are shared by all four methods within a replicate. The support-indexed
Lazy RegGreedy assignment and held-out objective must match RegGreedy within
each replicate.

Cost calibration uses `mc_cost=100` fixed worlds. For each dataset,

\[
q_{\mathrm{IC}}=\operatorname{median}_{e\in V}\max_{i\in[3]}
\widehat f_{\mathrm{cost}}(\mathbf{0}+(e,i)),
\qquad
c_e=\rho q_{\mathrm{IC}}(0.5+U_e),
\]

where \(U_e\) is the deterministic hash-based \(\operatorname{Unif}([0,1))\)
draw assigned by the locked dataset-level cost seed. It is generated once and
the resulting label-independent cost vector is reused for every budget, method,
and replicate. The headline track uses ten independent replicates with fixed
deterministic seeds.

The 100 selection worlds are fixed and shared by all candidate evaluations
within a replicate. Thus construction has exact access to the sampled
surrogate \(\widehat f_{\mathrm{sel}}(\mathbf{x})=100^{-1}\sum_{r=1}^{100}
f_r(\mathbf{x})\), where each \(f_r\) is a world-wise union spread. The
theorem applies to this fixed normalized, monotone \(k\)-submodular
surrogate, but not directly to the true expected influence or the disjoint
held-out estimate.

## Track B: exact k-product revenue

For \(\mathbf{x}=(X_1,X_2,X_3)\),

\[
f_{\mathrm{PR}}(\mathbf{x})
=\sum_{u\in V}\sum_{i=1}^{3}
\left(\sum_{v\in X_i}w_{uv}\right)^{\alpha_{u,i}},
\qquad
 w_{uv}\ge0,\quad 0<\alpha_{u,i}<1.
\]

For each retained experimental arc \(v\to u\),

\[
w_{uv}=1/\deg^-(u),
\]

and \(w_{uv}=0\) for non-arcs. The alpha matrix is sampled once per dataset
from \(\operatorname{Unif}(0.25,0.75)\) with a recorded seed and reused for
all methods and budgets.

ca-HepTh is an undirected collaboration graph. The downloaded file contains
both endpoint directions for each non-self edge; the product-revenue loader
deduplicates directed records and removes the 25 self-loops, yielding 51,946
experimental arcs. It does not claim that the original collaboration relation
is semantically directed. Wiki-Vote is used as a
directed graph.

Exact singleton calibration is

\[
q_{\mathrm{PR}}=\operatorname{median}_{e\in V}\max_{i\in[3]}
f_{\mathrm{PR}}(\mathbf{0}+(e,i)),
\qquad
c_e=\rho q_{\mathrm{PR}}(0.5+U_e),
\]

where $\rho=0.50$ and $U_e$ is the deterministic hash-based
$\operatorname{Unif}([0,1))$ draw assigned by the locked dataset-level cost
seed, generated once and reused across budgets and repetitions. There are no
Monte Carlo worlds in
this track. RegGreedy, Lazy RegGreedy, and Threshold RegGreedy are
deterministic after fixing the instance and tie-breaking. Ten repetitions
provide Random assignments and timing repetitions; the three greedy methods'
objective and query counts are fixed for each dataset-budget cell.

## Query and time accounting

For k-IC, each actual value-oracle call to the fixed selection surrogate
counts as one query; per-method singleton initialization is included. For
product revenue, the counter records exact candidate-marginal evaluations.
Each is counted as one value-oracle-equivalent query because, with the current
value cached, evaluating a marginal requires one value-oracle call at the
candidate assignment. The runner computes these marginals incrementally from
the application state rather than invoking a black-box value function.
Arithmetic, explicit cost lookups, comparisons, and post-run objective
evaluation are not additional queries. Random makes zero value-oracle queries.

The greedy-method runtimes cover solution construction; for k-IC, each
method's singleton initialization is timed separately and added to its
construction time. Shared graph/application setup, live-world generation,
alpha/weight generation, cost calibration/loading, and final objective
evaluation are excluded. The exact start/stop points are implemented in the
two runner sources. Random's timers start before candidate and output storage
is allocated. The k-IC Random timer includes selected-cost aggregation before
it stops, whereas the product-revenue Random timer stops after assignment
construction and before objective/cost evaluation. Thus these Random timing
boundaries differ slightly by application; Random is only a feasibility
reference. Record CPU, compiler, optimization flags, and OpenMP thread count
for timing reports.

## Aggregation and uncertainty

The aggregators reject incomplete or duplicate replicate sets, unexpected
algorithms, budget violations, nonzero Random query counts, and inconsistent
shared metadata. The combined result files preserve the original RegGreedy
and Random rows and add two rows for the supplemental methods. k-IC reports
means, sample standard deviations, and
two-sided 95% Student-t intervals over ten independent replicates. Product
revenue reports fixed objective/query values for all deterministic methods,
Random objective statistics over ten assignments, and timing statistics for
all four methods.

For the fixed product-revenue instance, RegGreedy objective/query intervals
are zero-width because those quantities are deterministic.

Plot bands show two-sided 95% Student-t confidence intervals for means,
computed as mean +/- t_(0.975,n-1) times sample standard deviation divided by
sqrt(n). Each k-IC mean uses ten independent replicates. For product revenue,
deterministic objective and query means have zero-width intervals, while
Random outcomes and construction times vary across ten runs. On logarithmic
runtime axes, an interval endpoint below the minimum positive observed runtime
for that method and dataset is drawn at that floor and marked with a downward
triangle. The aggregate CSV retains the untruncated confidence limits.

## Default seeds and threads

| Track | Run/replicate seed | Instance/cost seed | Default threads |
|---|---:|---:|---:|
| k-IC | 20260907 | 20260907 | 8 |
| product revenue | 20260907 | alpha 20260908; cost 20260909 | 16 |

Changing seeds or preprocessing creates a new experiment instance and should
be recorded separately from the headline results.
