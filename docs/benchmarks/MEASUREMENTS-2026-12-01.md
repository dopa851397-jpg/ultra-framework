# Controlled local build measurements — 2026-12-01

Source commit: `a1408eef1dbd16ac8b3c9b1a0c95f7c6bed04167`, working tree **clean**. Driver: `tools/benchmarks/ubuild_matrix.py` (SHA in raw JSON). Host: Debian13/Linux x86_64, GCC14.2, Python3.13.18, 2 vCPU, ~1.94GiB RAM, no swap. Timestamps UTC; user's audit date is 2026-12-01 Asia/Riyadh.

```sh
python3 tools/benchmarks/ubuild_matrix.py --repeats 3 --output build/ubuild-benchmark.json
```

The fixture copies **real** core/UCL/GFX source and manifests. It builds actual core/ucl tests and GFX's real test main as a packable executable: **21 translation units, 3 static archives, 3 executables**. No implementation is mocked. Every repetition executes all three binaries; 18/18 execution checks succeeded. This is a small native workload, not Blink/ICU/the full product.

## Measured matrix

Three samples per cell; all 42 commands and per-module hashes/timings are in `../testing/evidence/2026-12-01/ubuild-benchmark-final.json`.

| Scenario | jobs=1 median s | jobs=2 median s | Compiled / reused / linked-or-archived (jobs2) | max child RSS KiB (jobs2) |
|---|---:|---:|---|---:|
| Clean outputs / 21 TUs | 18.593 | 12.410 | 21 / 0 / 6 | 219,680 |
| No change / verified local reuse | 1.129 | 1.142 | 0 / 21 / 0 | 25,900 |
| One real glyph-source change | 1.227 | 1.233 | 1 / 20 / 2 | 26,296 |
| One consumed header, unused declaration added | 2.882 | 2.833 | 2 / 19 / 0 | 135,084 |
| Delete executable, relink only | 1.214 | 1.285 | 0 / 21 / 1 | 25,844 |
| Same-size corrupted object, recompile | 1.168 | 1.171 | 1 / 20 / 0 | 25,836 |
| Legacy uboot package of the test driver | 0.088 | 0.080 | not a build | 21,428 |

Clean jobs1 range: 18.164–18.976s; jobs2: 12.356–12.773s. The observed clean median ratio is 1.50× for **jobs2 vs jobs1 on this workload**, not an improvement ratio over the old UBuild and not a promise for other machines/workloads.

Pure `ar`/link subprocess durations (median sums, excluding dependency/output validation) at jobs2: clean **0.1840s**, changed-source **0.0550s**, executable-only relink **0.0553s**. End-to-end relink includes UBuild startup, tool/input verification and directory inventory. No-change overhead is material (~1.14s here); a future daemon/CAS is a roadmap item, not delivered performance.

The header mutation is explicitly an **unused declaration**: two dependent TUs recompile, but identical object bytes correctly avoid relinking. Corrupt-object recovery restores identical content, so other link outputs stay valid. Source mutation changes a real font glyph and triggers its library and executable link. Local action hits/misses are measured, not remote CAS restores.

## Same-host byte reproducibility

- All **six clean builds** (jobs1/2 × 3) produced identical SHA-256 values for all 6 archives/executables. `SOURCE_DATE_EPOCH=0`; no debug-prefix/cross-directory/cross-host guarantee.
- Native-static package byte identity and moved-package execution are independently covered by compiler E2E tests.
- **Two independent full SDK builds**, each 494 objects at the same clean commit with `SOURCE_DATE_EPOCH=0`, produced the exact same tar.gz:
  - size **12,153,384 bytes**; staged payload **34,435,550 bytes**, 33 files;
  - SHA-256 `ef3bbed06e3d3ed3601031f90172e0c3f74563c489fbcb19fafb2956738a8f8f`;
  - wall **157.32s / 157.56s**; largest-child max RSS **338048 / 341792 KiB**;
  - `.so` 9,287,392B; `.a` 14,216,004B; ICU data 10,824,576B.

```sh
for part in a b; do
  SOURCE_DATE_EPOCH=0 python3 tools/sdk/pack_sdk.py --jobs 2 \
    --renderer "$ULTRA_RENDERER_ROOT" --out-dir "build/sdk-repro-$part"
done
cmp build/sdk-repro-a/ultra-sdk-0.1.0-linux-x64.tar.gz \
    build/sdk-repro-b/ultra-sdk-0.1.0-linux-x64.tar.gz
```

Renderer pinned to `28d1a809b2a1ee6ec9434d8b9c56c205c1c3ae48`. Epoch0 controls manifest/compiler timestamps for this test; it is **not the real wall-clock build date**. SDK receipt/data evidence: `sdk-repro.json`, `sdk-repro-{a,b}.log`. This is host-local reproducibility, not hermeticity, independently reproduced binary provenance or a signed release.

Legacy `uboot pack` still embeds wall-clock timestamps and is **not** asserted byte-reproducible. The measured package is the small GFX test driver, not the full SDK. This gap is not hidden by the separate new native/SDK results.

## Interpretation limits

No kernel filesystem-cache flush, CPU pinning, physical performance lab or jobs>2 claim. No other build/test job was run concurrently during this final matrix or the two SDK rebuilds. GNU time max RSS is the **largest child high-water mark**, not concurrent process-tree peak. The benchmark copies sources, never modifies the work branch. Old incorrect cache behavior is not a valid speed baseline; no before/after speedup is claimed.

Additional non-comparative observation: after schema migration, the real ICU457-source hello rebuilt in **131.01s**, max child RSS227308KiB, then ICU/QuickJS/render passed. Initial 119.57s observation used the old executor/environment state; neither sample establishes a general speedup/regression claim.
