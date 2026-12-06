# Ultra Runtime C ABI (`1.0` / `0x00010000`)

**Status:** `IMPLEMENTED` (C ABI `1.0` + `native-static-v0` preserved)  
**Header:** `core/include/ultra/runtime_abi.h`  
**Implementation:** `core/src/runtime_abi.cpp`

## 1. Versioning & Compatibility
- `ULTRA_RUNTIME_ABI_VERSION`: `0x00010000` (major `1`, minor `0`).
- `ultra_runtime_check_abi(uint32_t expected_version)`:
  - Returns `ULTRA_OK` (`0`) when major matches and minor is compatible.
  - Returns `ULTRA_ERR_ABI_MISMATCH` (`2`) on mismatch.
- Generated native-static executables (`compiler/ultra/codegen.py`) and SDK minimal host (`sdk/templates/minimal/native/host.cpp`) call `ultra_runtime_check_abi(ULTRA_RUNTIME_ABI_VERSION)` before initializing the runtime and exit with code `78` on mismatch (verified by `test_incompatible_abi_stops_generated_app_before_initialization`).
- `native-static-v0` profile and compiler/package metadata are preserved; C++ ABI consumers require a source rebuild against `0.1.0` headers.

## 2. Types, Handles, and Ownership
- **C POD structs only** at the C ABI boundary (`ultra_app_options_t`, `ultra_memory_stats_t`, `ultra_runtime_info_t`).
- **Opaque handles:** `uint64_t` (`ultra_app_handle_t`, `0` = invalid).
- **Owner-thread discipline:**
  - Creation, `initialize`, `run`, `suspend`, `resume`, and `destroy` are owner-thread operations.
  - `ultra_app_request_stop(handle)` is thread-safe and may be called from non-owner threads.
  - Concurrent-owner or reentrant `destroy` calls are rejected with `ULTRA_ERR_BUSY` / `ULTRA_ERR_INVALID_STATE`.
  - Exceptions thrown during cleanup/teardown are contained at the C ABI boundary and mapped to status codes (never propagated across `extern "C"`).

## 3. Status Codes (`0–11`)
| Code | Name | Meaning |
|---:|---|---|
| `0` | `ULTRA_OK` | Success |
| `1` | `ULTRA_ERR_INVALID_ARG` | Null pointer, invalid option, or malformed handle/ID |
| `2` | `ULTRA_ERR_ABI_MISMATCH` | Incompatible `ULTRA_RUNTIME_ABI_VERSION` |
| `3` | `ULTRA_ERR_INIT_FAILED` | Initialization failed (partial state rolled back) |
| `4` | `ULTRA_ERR_INVALID_STATE` | Operation invalid for current lifecycle phase |
| `5` | `ULTRA_ERR_PERMISSION_DENIED` | Capability not granted or revoked |
| `6` | `ULTRA_ERR_UNSUPPORTED` | Capability or operation unsupported on platform |
| `7` | `ULTRA_ERR_WRONG_THREAD` | Owner-thread operation called from wrong thread |
| `8` | `ULTRA_ERR_BUSY` | Concurrent/reentrant lifecycle or destroy in progress |
| `9` | `ULTRA_ERR_OUT_OF_MEMORY` | Allocation or per-app ledger budget exceeded |
| `10` | `ULTRA_ERR_IO` | Filesystem or I/O failure |
| `11` | `ULTRA_ERR_INTERNAL` | Contained internal/cleanup exception |

## 4. Permission Constants (`0–20`)
Stable C permission constants `ULTRA_PERM_*` (`0` through `20`) are exposed in `runtime_abi.h` and verified against `ultra::Permission` via C++ `static_assert`s in `runtime_abi.cpp`.
Supported capabilities on Linux: `network`, `local-network`, `filesystem-read`, `filesystem-write`, `local-storage`, `cookies`, `window-creation`, `device-info`. Unsupported capabilities are explicitly rejected.

## 5. Verification
- `runtime_tests`: 1969+ checks plus C ABI (`tests/runtime/abi_c_test.c`) — PASS (plain, ASan+UBSan+LSan, TSan).
- `tests/compiler`: 23/23 PASS, including `test_incompatible_abi_stops_generated_app_before_initialization` (`--wrap=ultra_runtime_check_abi` -> exit `78`, no frame).
