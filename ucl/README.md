# Ultra Compatibility Layer — reference implementation

See `../README.md` for the full package. Build & test:

```bash
cmake -B build && cmake --build build && ctest --test-dir build --output-on-failure
# or plain g++:
g++ -std=c++20 -I include -Isrc src/*.cpp tests/ucl_tests.cpp -ldl -o /tmp/ucl_tests && /tmp/ucl_tests
```

Public API: `include/ucl/ucl.hpp`. All capability decisions in Ultra must flow through
`IsEnabled(Feature::kX)` — never through OS-version checks (ADR-007).

Overrides at runtime: `UCL_DISABLE="webgpu,wasm-threads" ./app` — matches `--ucl-disable=` CLI flag.
