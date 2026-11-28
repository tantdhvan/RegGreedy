# Released Run Metadata

## Run identity

- Run identifier: `timer-rerun-20261128`
- Run date: 2026-11-28 (Asia/Saigon)
- Execution: local Windows machine through MSYS2 UCRT64 Bash; no Slurm job
- Output root: `results/timer-rerun-20261128/`

## Hardware and software

- OS: Microsoft Windows 10 Pro
- CPU: AMD Ryzen 5 3600 6-Core Processor
- Installed RAM: 15.9 GiB
- C++ compiler: `g++.exe (Rev3, Built by MSYS2 project) 14.2.0`
- C++ build flags: `-O3 -std=c++17 -Wall -Wextra -Wpedantic -fopenmp`
- Link flag: `-lstdc++fs`
- Python: 3.13.2
- Matplotlib: 3.10.1

Absolute runtimes depend on the host, compiler, OpenMP runtime, and thread
count. The run settings below define the released observations.

## Locked settings

| Setting | k-IC | k-product revenue |
|---|---:|---:|
| Labels `k` | 3 | 3 |
| Budget fractions | 0.01, 0.02, 0.03, 0.04, 0.05 | 0.01, 0.02, 0.03, 0.04, 0.05 |
| Replicates | 10 | 10 |
| Cost scale `rho` | 0.50 | 0.50 |
| OpenMP threads | 8 | 16 |
| Run seed | 20260907 | 20260907 |
| Cost seed | 20260907 | 20260909 |
| Selection / alpha seed | selection: 20260907 | alpha: 20260908 |
| Cost calibration worlds | 100 | exact calibration |
| Selection worlds | 100 | exact oracle |
| Held-out evaluation worlds | 1,000 | exact oracle |

The support budget is `floor(tau * n)`. RegGreedy uses score multiplier 2;
Threshold RegGreedy uses epsilon 0.10 and multiplier 1.90. No parameter sweep
is part of this run.

The C++ code and shell runners are the source of truth for output generation.
The output rows also record the configuration fields used for each task.
