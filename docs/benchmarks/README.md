# Performance evidence — no extrapolation

Environment: Debian 13/Linux x86_64, GCC14.2, Python3.13.18, 2 vCPU, ~1.94GiB RAM, no swap. See testing/evidence/2026-12-01/environment.json. Virtualized CPU/storage; no comparable native hardware lab.

## Initial observations (one run, not an optimization claim)

| Workload at 447fab7e | Wall | Memory metric | Caveat |
|---|---:|---:|---|
| Build + run 6 native suites from no local objects | 64.589 s | 338,972 KiB child ru_maxrss | Includes compilation and tests; environment package install overlapped part of run; **not clean-build-only baseline** |
| Build + run X11/Vulkan suites with core cache warm | 5.71 s | 177,132 KiB max RSS by GNU time | X11 via Xvfb; Wayland skipped |
| Build ICU457 sources + hello_ultra, other libs warm | 119.57 s | 227,368 KiB max RSS by GNU time | No full engine or SDK build; 2 compile jobs |
| hello_ultra execution | 46 ms reported by Application | RSS snapshot 57,131,008 B | Single run, includes UCL probe; not cold startup benchmark |

No before/after speedup is claimed from these observations. Child ru_maxrss is the largest child high-water mark, **not sum of concurrent processes** or peak total process-tree RSS.

## Current controlled results

See [MEASUREMENTS-2026-12-01.md](MEASUREMENTS-2026-12-01.md): 42 commands on a clean committed tree, 3 repetitions per jobs=1/2 scenario, actual source/header/output recovery and link/package counters. All six clean native builds have identical artifacts; two independent 494-object full SDK builds also have identical tar bytes at fixed epoch. No cross-host/MSV or old-UBuild speedup claim.

## Measurement contract

The committed dedicated driver separately records clean, no-change, one-source edit, one-header/API edit, cache hit/miss, deleted artifact restoration, parallel jobs=1/2 (4+ only on real resources), link/package time and output hash. Include repeated samples and medians; record command, baseline/result commit and flags. Never compare against historical numbers on a different project/host. No claim of hermetic or cross-host reproducibility from same-host byte identity alone.
