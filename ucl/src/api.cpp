// ProbeOnce / caching / overrides / environment parsing.
#include "ucl/ucl.hpp"
#include "internal.hpp"
#include <cstdlib>
#include <mutex>
#include <string>
#include <unordered_map>
#include <sstream>

namespace ultra::ucl {

namespace {
std::mutex g_mutex;
CapabilitySnapshot g_base;     // raw probe, before overrides
CapabilitySnapshot g_current;  // base + overrides applied
bool g_probed = false;
std::unordered_map<Feature, bool> g_overrides;   // explicit app/env overrides

void ApplyOverridesLocked() {
  g_current = g_base;
  for (const auto& [f, v] : g_overrides) g_current.Set(f, v);
}

CapabilitySnapshot Probe() {
  CapabilitySnapshot snap;
  snap.os = internal::DiscoverOs();
  snap.gpu = internal::ProbeGpu();
  snap.probe_ok = true;   // individual probes record "absent"; hard failure only if OS itself is unknown
  internal::ApplyCpuSimd(snap.gpu);
  internal::ApplyOsDependentFeatures(snap);
  internal::ApplyGpuDependentFeatures(snap);
  if (snap.os.kind == OsKind::kUnknown) snap.probe_ok = false;
  return snap;
}
}  // namespace

CapabilitySnapshot ProbeOnce() {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_probed) {
    g_base = Probe();
    ApplyOverridesLocked();
    g_probed = true;
  }
  return g_current;
}

const CapabilitySnapshot& GetCapabilities() {
  // Return reference to cached snapshot; ProbeOnce must run first.
  static const CapabilitySnapshot* unused = nullptr;
  (void)unused;
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_probed) {
    g_base = Probe();
    ApplyOverridesLocked();
    g_probed = true;
  }
  return g_current;
}

bool IsEnabled(Feature f) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (!g_probed) {
    g_base = Probe();
    ApplyOverridesLocked();
    g_probed = true;
  }
  return g_current.Has(f);
}

void SetOverride(Feature f, bool enabled) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_overrides[f] = enabled;
  ApplyOverridesLocked();
}

void ClearOverrides() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_overrides.clear();
  ApplyOverridesLocked();
}

void ApplyEnvironmentOverrides() {
  const char* disable = std::getenv("UCL_DISABLE");
  if (disable && *disable) {
    std::stringstream ss(disable);
    std::string item;
    while (std::getline(ss, item, ',')) {
      while (!item.empty() && item.front() == ' ') item.erase(item.begin());
      while (!item.empty() && item.back() == ' ') item.pop_back();
      const Feature f = internal::FeatureFromName(item);
      if (f != Feature::kCount) SetOverride(f, false);
    }
  }
  const char* force = std::getenv("UCL_FORCE_BACKEND");
  if (force && *force) {
    // Backend forcing is intentionally NOT applied to the snapshot bits; it is
    // consumed by the app/engine via SelectBackend(snap, hint). Kept here so the
    // environment contract lives in one place.
    (void)force;
  }
}

}  // namespace ultra::ucl
