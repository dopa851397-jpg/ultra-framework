// Backend selection — pure, deterministic, no I/O, unit-testable.
#include "ucl/ucl.hpp"

namespace ultra::ucl {

static void Reject(BackendDecision& d, const char* what) {
  d.rejected.emplace_back(what);
}

BackendDecision SelectBackend(const CapabilitySnapshot& snap, Backend hint) {
  BackendDecision d;
  if (hint != Backend::kAuto) { d.chosen = hint; return d; }   // explicit override wins
  if (!snap.probe_ok) {
    d.chosen = Backend::kSafeMode;
    Reject(d, "all GPU probes failed (no driver / black-listed GPU / headless)");
    return d;
  }

  const bool webgpu = snap.Has(Feature::kWebGPU);
  const bool webgl2 = snap.Has(Feature::kWebGL2);
  const bool webgl1 = snap.Has(Feature::kWebGL1);

  switch (snap.os.kind) {
    case OsKind::kWindows:
      if (webgpu && snap.Has(Feature::kDirect3D12)) { d.chosen = Backend::kDawnD3D12; return d; }
      if (webgpu && snap.Has(Feature::kVulkan11))   { d.chosen = Backend::kDawnVulkan; return d; }
      if (webgl2 && snap.gpu.has_d3d11 && snap.gpu.d3d11_feature_level >= 0xA000) { d.chosen = Backend::kAngleD3D11; return d; }
      if (webgl2 && snap.Has(Feature::kVulkan11))   { d.chosen = Backend::kAngleVulkan; return d; }
      if (webgl1 && snap.gpu.has_d3d11)             { d.chosen = Backend::kAngleD3D11; return d; }
      if (webgl1 && snap.Has(Feature::kGLDesktop))  { d.chosen = Backend::kAngleGL;    return d; }
      Reject(d, "Windows: no D3D11/Vulkan/GL path for WebGL");
      break;
    case OsKind::kMacOS:
      if (webgpu && snap.gpu.has_metal)  { d.chosen = Backend::kDawnMetal;  return d; }
      if (webgl2 && snap.gpu.has_metal)  { d.chosen = Backend::kAngleMetal; return d; }
      if (webgl1 && snap.Has(Feature::kGLDesktop)) { d.chosen = Backend::kAngleGL; return d; }
      Reject(d, "macOS: Metal unavailable (very old Intel GPU?)");
      break;
    case OsKind::kIOS:
      if (snap.gpu.has_metal)            { d.chosen = webgpu ? Backend::kDawnMetal : Backend::kAngleMetal; return d; }
      Reject(d, "iOS: Metal mandatory but absent");
      break;
    case OsKind::kAndroid:
      if (webgpu && snap.Has(Feature::kVulkan11)) { d.chosen = Backend::kDawnVulkan; return d; }
      if (webgl2 && snap.Has(Feature::kGLES3))    { d.chosen = Backend::kAngleGLES;  return d; }
      if (webgl1 && snap.Has(Feature::kGLES2))    { d.chosen = Backend::kAngleGLES;  return d; }
      Reject(d, "Android: no Vulkan 1.1 nor GLES2/3 path");
      break;
    case OsKind::kLinux:
      if (webgpu && snap.Has(Feature::kVulkan11)) { d.chosen = Backend::kDawnVulkan; return d; }
      if (webgl2 && snap.Has(Feature::kVulkan11)) { d.chosen = Backend::kAngleVulkan; return d; }
      if (webgl2 && snap.Has(Feature::kGLDesktop)){ d.chosen = Backend::kAngleGL;    return d; }
      if (webgl1 && snap.Has(Feature::kGLDesktop)){ d.chosen = Backend::kAngleGL;    return d; }
      Reject(d, "Linux: no Vulkan/GL path (llvmpipe not installed?)");
      break;
    default:
      Reject(d, "unknown OS family");
      break;
  }
  d.chosen = Backend::kSkiaCPU;   // 2D-only software raster; app may continue in degraded mode
  return d;
}

}  // namespace ultra::ucl
