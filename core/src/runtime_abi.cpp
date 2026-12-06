#include "ultra/runtime_abi.h"
#include "ultra/application.hpp"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
namespace {
static_assert(ULTRA_PERMISSION_DEVICE_INFO == static_cast<int>(ultra::Permission::kDeviceInfo));
static_assert(ULTRA_PERMISSION_LOCAL_NETWORK == static_cast<int>(ultra::Permission::kLocalNetwork));
struct Runtime {
  ultra::Application app;
  ultra::ApplicationOptions options;
  std::thread::id owner = std::this_thread::get_id();
  std::shared_ptr<std::atomic<bool>> cleanup_failed = std::make_shared<std::atomic<bool>>(false);
};
std::mutex registry_mu;
std::map<uint64_t, std::shared_ptr<Runtime>> registry;
uint64_t next_handle = 1;
std::shared_ptr<Runtime> Get(uint64_t h) {
  std::lock_guard<std::mutex> lock(registry_mu);
  auto it = registry.find(h);
  return it == registry.end() ? nullptr : it->second;
}
template <class F>
ultra_status Boundary(F f) noexcept {
  try {
    return f();
  } catch (const std::bad_alloc&) {
    return ULTRA_OUT_OF_MEMORY;
  } catch (const std::logic_error&) {
    return ULTRA_INVALID_STATE;
  } catch (...) {
    return ULTRA_INTERNAL_ERROR;
  }
}
template <class F>
ultra_status Owned(uint64_t h, F f) noexcept {
  return Boundary([&]() -> ultra_status {
    auto r = Get(h);
    if (!r) return ULTRA_INVALID_HANDLE;
    if (r->owner != std::this_thread::get_id()) return ULTRA_WRONG_THREAD;
    return f(*r);
  });
}
ultra_status Decision(ultra::PermissionDecision d) {
  switch (d) {
    case ultra::PermissionDecision::kGranted:
      return ULTRA_OK;
    case ultra::PermissionDecision::kDenied:
      return ULTRA_DENIED;
    case ultra::PermissionDecision::kUnsupported:
      return ULTRA_UNSUPPORTED;
    default:
      return ULTRA_INVALID_ARGUMENT;
  }
}
bool Live(Runtime& r) {
  auto phase = r.app.Phase();
  return phase == ultra::AppPhase::kInitialized || phase == ultra::AppPhase::kRunning ||
         phase == ultra::AppPhase::kSuspended;
}
}  // namespace
extern "C" {
uint32_t ultra_runtime_abi_version(void) { return ULTRA_RUNTIME_ABI_VERSION; }
ultra_status ultra_runtime_check_abi(uint32_t v) {
  return (v >> 16) == 1 && (v & 65535) == 0 ? ULTRA_OK : ULTRA_INCOMPATIBLE_ABI;
}
ultra_status ultra_runtime_create(const ultra_runtime_options* o, ultra_runtime_handle* out) {
  return Boundary([&]() -> ultra_status {
    if (!out) return ULTRA_INVALID_ARGUMENT;
    *out = 0;
    if (!o || o->struct_size < sizeof(*o)) return ULTRA_INVALID_ARGUMENT;
    if (ultra_runtime_check_abi(o->abi_version) != ULTRA_OK) return ULTRA_INCOMPATIBLE_ABI;
    if (!o->app_id || !o->app_id_size || o->app_id_size > 128 || o->reserved || o->workers > 16 ||
        o->filesystem_root_size > 4096 || (!o->filesystem_root && o->filesystem_root_size))
      return ULTRA_INVALID_ARGUMENT;
    if (o->permission_mask >> static_cast<unsigned>(ultra::Permission::kCount))
      return ULTRA_INVALID_ARGUMENT;
    std::string id(o->app_id, static_cast<size_t>(o->app_id_size));
    if (!ultra::ApplicationIdentity::ValidId(id)) return ULTRA_INVALID_ARGUMENT;
    auto r = std::make_shared<Runtime>();
    r->options.app_id = id;
    r->options.headless = true;
    r->options.ucl_report_out = "";
    r->options.worker_threads = o->workers;
    r->options.memory_budget_bytes = o->memory_budget;
    r->options.resource_budget_bytes = o->resource_budget;
    if (o->filesystem_root_size)
      r->options.filesystem_root.assign(o->filesystem_root, o->filesystem_root_size);
    if (r->options.filesystem_root.find('\0') != std::string::npos) return ULTRA_INVALID_ARGUMENT;
    for (unsigned i = 0; i < static_cast<unsigned>(ultra::Permission::kCount); ++i)
      if (o->permission_mask & (uint64_t(1) << i)) {
        auto p = static_cast<ultra::Permission>(i);
        if (!ultra::CapabilityRegistry::Supported(p)) return ULTRA_UNSUPPORTED;
        r->options.initial_grants.push_back(p);
      }
    std::lock_guard<std::mutex> lock(registry_mu);
    if (next_handle == UINT64_MAX) return ULTRA_OUT_OF_MEMORY;
    auto idn = next_handle++;
    registry.emplace(idn, std::move(r));
    *out = idn;
    return ULTRA_OK;
  });
}
ultra_status ultra_runtime_initialize(uint64_t h) {
  return Owned(h, [](Runtime& r) -> ultra_status {
    if (!r.app.Initialize(r.options)) return ULTRA_INVALID_STATE;
    r.cleanup_failed->store(false);
    return ULTRA_OK;
  });
}
ultra_status ultra_runtime_post(uint64_t h, ultra_task_fn fn, void* data,
                                ultra_cleanup_fn cleanup) {
  return Owned(h, [&](Runtime& r) -> ultra_status {
    if (!fn) return ULTRA_INVALID_ARGUMENT;
    if (!Live(r)) return ULTRA_INVALID_STATE;
    struct Capture {
      void* data;
      ultra_cleanup_fn cleanup;
      std::shared_ptr<std::atomic<bool>> failed;
      bool accepted = false;
      ~Capture() noexcept {
        if (accepted && cleanup) try {
            cleanup(data);
          } catch (...) {
            failed->store(true);
          }
      }
    };
    auto c = std::make_shared<Capture>(Capture{data, cleanup, r.cleanup_failed, false});
    bool ok = r.app.Context().loop.Post([c, fn] { fn(c->data); });
    c->accepted = ok;
    return ok ? ULTRA_OK : ULTRA_QUEUE_CLOSED;
  });
}
ultra_status ultra_runtime_run(uint64_t h, int32_t* code) {
  return Owned(h, [&](Runtime& r) -> ultra_status {
    if (!code) return ULTRA_INVALID_ARGUMENT;
    if (r.app.Phase() != ultra::AppPhase::kInitialized) return ULTRA_INVALID_STATE;
    *code = r.app.Run();
    if (r.cleanup_failed->load() && !*code) *code = 1;
    return ULTRA_OK;
  });
}
ultra_status ultra_runtime_request_stop(uint64_t h) {
  return Boundary([&]() -> ultra_status {
    auto r = Get(h);
    if (!r) return ULTRA_INVALID_HANDLE;
    return r->app.RequestStop() ? ULTRA_OK : ULTRA_INVALID_STATE;
  });
}
ultra_status ultra_runtime_shutdown(uint64_t h) {
  return Owned(h, [](Runtime& r) -> ultra_status {
    r.app.Shutdown();
    return r.cleanup_failed->load() ? ULTRA_INTERNAL_ERROR : ULTRA_OK;
  });
}
ultra_status ultra_runtime_destroy(uint64_t h) {
  return Owned(h, [&](Runtime& r) -> ultra_status {
    auto p = r.app.Phase();
    if (p == ultra::AppPhase::kRunning || p == ultra::AppPhase::kSuspended ||
        p == ultra::AppPhase::kInitializing || p == ultra::AppPhase::kShuttingDown)
      return ULTRA_INVALID_STATE;
    r.app.Shutdown();
    std::lock_guard<std::mutex> lock(registry_mu);
    // registry + Owned's local reference must be the only owners. A concurrent
    // request_stop may still be running capture cleanup on its calling thread.
    // Refuse destruction until it returns, so Application is destroyed by its owner.
    auto it = registry.find(h);
    if (it == registry.end()) return ULTRA_INVALID_HANDLE;
    if (it->second.use_count() != 2) return ULTRA_INVALID_STATE;
    bool failed = r.cleanup_failed->load();
    registry.erase(it);
    return failed ? ULTRA_INTERNAL_ERROR : ULTRA_OK;
  });
}
ultra_status ultra_permission_check(uint64_t h, uint32_t p) {
  return Owned(h, [&](Runtime& r) -> ultra_status {
    if (p >= static_cast<unsigned>(ultra::Permission::kCount)) return ULTRA_INVALID_ARGUMENT;
    if (!Live(r)) return ULTRA_INVALID_STATE;
    return Decision(r.app.Context().permissions.Request(static_cast<ultra::Permission>(p)));
  });
}
ultra_status ultra_permission_grant(uint64_t h, uint32_t p) {
  return Owned(h, [&](Runtime& r) -> ultra_status {
    if (p >= static_cast<unsigned>(ultra::Permission::kCount)) return ULTRA_INVALID_ARGUMENT;
    if (!Live(r)) return ULTRA_INVALID_STATE;
    return Decision(r.app.Context().permissions.Grant(static_cast<ultra::Permission>(p)));
  });
}
ultra_status ultra_permission_revoke(uint64_t h, uint32_t p) {
  return Owned(h, [&](Runtime& r) -> ultra_status {
    if (p >= static_cast<unsigned>(ultra::Permission::kCount)) return ULTRA_INVALID_ARGUMENT;
    if (!Live(r)) return ULTRA_INVALID_STATE;
    r.app.Context().permissions.Revoke(static_cast<ultra::Permission>(p));
    return ULTRA_OK;
  });
}
ultra_status ultra_resource_register(uint64_t h, const uint8_t* data, uint64_t n,
                                     ultra_resource_handle* out) {
  return Owned(h, [&](Runtime& r) -> ultra_status {
    if (!out || (!data && n) || n > 256ull * 1024 * 1024) return ULTRA_INVALID_ARGUMENT;
    *out = 0;
    if (!Live(r)) return ULTRA_INVALID_STATE;
    // Check before allocating the copy; registry rechecks under its lock.
    auto stats = r.app.Context().resources.Stats();
    auto budget = r.options.resource_budget_bytes;
    if (budget && (stats.live_bytes > budget || n > budget - stats.live_bytes))
      return ULTRA_OUT_OF_MEMORY;
    std::vector<uint8_t> bytes;
    if (n) bytes.assign(data, data + n);
    auto result = r.app.Context().resources.Register("abi-buffer", std::move(bytes));
    if (!result.ok) return ULTRA_OUT_OF_MEMORY;
    *out = result.id;
    return ULTRA_OK;
  });
}
ultra_status ultra_resource_load_file(uint64_t h, const char* path, uint64_t n,
                                      ultra_resource_handle* out) {
  return Owned(h, [&](Runtime& r) -> ultra_status {
    if (!out || !path || !n || n > 4096) return ULTRA_INVALID_ARGUMENT;
    *out = 0;
    if (!Live(r)) return ULTRA_INVALID_STATE;
    if (r.app.Context().permissions.Request(ultra::Permission::kFileSystemRead) !=
        ultra::PermissionDecision::kGranted)
      return ULTRA_DENIED;
    auto result = r.app.Context().resources.LoadFile(std::string(path, n));
    if (!result.ok) return ULTRA_IO_ERROR;
    *out = result.id;
    return ULTRA_OK;
  });
}
ultra_status ultra_resource_read(uint64_t h, uint64_t id, uint64_t offset, uint8_t* dest,
                                 uint64_t cap, uint64_t* written) {
  return Owned(h, [&](Runtime& r) -> ultra_status {
    if (!written || (!dest && cap)) return ULTRA_INVALID_ARGUMENT;
    *written = 0;
    if (!Live(r)) return ULTRA_INVALID_STATE;
    auto lease = r.app.Context().resources.Get(id);
    if (!lease) return ULTRA_INVALID_HANDLE;
    if (offset > lease->bytes.size()) return ULTRA_INVALID_ARGUMENT;
    auto n = std::min<uint64_t>(cap, lease->bytes.size() - offset);
    if (n) std::memcpy(dest, lease->bytes.data() + offset, n);
    *written = n;
    return ULTRA_OK;
  });
}
ultra_status ultra_resource_release(uint64_t h, uint64_t id) {
  return Owned(h, [&](Runtime& r) -> ultra_status {
    if (!Live(r)) return ULTRA_INVALID_STATE;
    return r.app.Context().resources.Release(id) ? ULTRA_OK : ULTRA_INVALID_HANDLE;
  });
}
}
