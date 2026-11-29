// Ultra Compatibility Layer — public API
// Single entry point for ALL "can we run this feature?" questions.
#pragma once
#include "types.hpp"

namespace ultra::ucl {

// Probes OS, CPU, GPU and graphics APIs exactly once (cached) and returns the
// immutable snapshot every other module reads from.
CapabilitySnapshot ProbeOnce();

// The cached snapshot (calls ProbeOnce() on first use).
const CapabilitySnapshot& GetCapabilities();

// True iff the feature bit is set AND not overridden off at runtime.
// This is O(1): a bitmask read, never a syscall or API call.
bool IsEnabled(Feature f);

// Pure function: selects the graphics backend for a snapshot. Exposed for UCL
// unit tests; returns kSafeMode when nothing usable exists.
BackendDecision SelectBackend(const CapabilitySnapshot& snap, Backend hint);

// Runtime overrides (mirrors --ucl-disable=webgpu,vulkan11 and UCL_DISABLE env).
void SetOverride(Feature f, bool enabled);
void ClearOverrides();

// Serialize the snapshot + backend decision as the machine-readable
// compatibility report embedded in crash bundles and CI artifacts.
std::string GenerateCompatibilityReportJson(const CapabilitySnapshot& snap,
                                            const BackendDecision& decision);

// Process-wide overrides parsed from the environment once at startup:
//   UCL_DISABLE="webgpu,wayland-fractional-scaling"
//   UCL_FORCE_BACKEND="sk-cpu"   (see ToString(Backend) for names)
void ApplyEnvironmentOverrides();

}  // namespace ultra::ucl
