// UCL unit tests — no external test framework required.
#include "ucl/ucl.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>

using namespace ultra::ucl;

static int g_failures = 0;
#define CHECK(cond, msg) do { \
    if (!(cond)) { std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); ++g_failures; } \
  } while (0)

static CapabilitySnapshot MakeSnap(OsKind kind) {
  CapabilitySnapshot s;
  s.os.kind = kind;
  s.os.arch = Arch::kX64;
  s.os.major = 10; s.os.minor = 0; s.os.patch = 19045; s.os.build = 19045;
  s.gpu.vendor = "test"; s.gpu.renderer = "synthetic";
  s.probe_ok = true;
  return s;
}

int main() {
  // --- 1. Bitmask mechanics ---
  {
    CapabilitySnapshot s;
    CHECK(!s.Has(Feature::kWebGPU), "fresh snapshot: webgpu must be false");
    s.Set(Feature::kWebGPU, true);
    CHECK(s.Has(Feature::kWebGPU), "set: webgpu must be true");
    s.Set(Feature::kWebGPU, false);
    CHECK(!s.Has(Feature::kWebGPU), "clear: webgpu must be false");
  }

  // --- 2. Backend decision: Windows + D3D12 FL 11.1 -> DawnD3D12 ---
  {
    auto s = MakeSnap(OsKind::kWindows);
    s.gpu.has_d3d12 = true; s.gpu.d3d12_feature_level = 0xB100; s.gpu.d3d12_resource_binding_tier2 = true;
    s.gpu.has_d3d11 = true; s.gpu.d3d11_feature_level = 0xB000;
    s.Set(Feature::kWebGPU, true); s.Set(Feature::kDirect3D12, true);
    s.Set(Feature::kWebGL2, true); s.Set(Feature::kWebGL1, true); s.Set(Feature::kDirect3D11, true);
    auto d = SelectBackend(s, Backend::kAuto);
    CHECK(d.chosen == Backend::kDawnD3D12, "win+d3d12/fl11.1+webgpu -> DawnD3D12");
  }
  // FL 11.0 + RBT2 is accepted; FL 11.0 alone (RBT1) must fall back to WebGL path
  {
    auto s = MakeSnap(OsKind::kWindows);
    s.gpu.has_d3d12 = true; s.gpu.d3d12_feature_level = 0xB000; s.gpu.d3d12_resource_binding_tier2 = true;
    s.gpu.has_d3d11 = true; s.gpu.d3d11_feature_level = 0xB000;
    s.Set(Feature::kWebGPU, true); s.Set(Feature::kDirect3D12, true); s.Set(Feature::kWebGL2, true);
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kDawnD3D12, "win+fl11.0+rbt2 -> DawnD3D12");
    s.gpu.d3d12_resource_binding_tier2 = false; s.Set(Feature::kWebGPU, false);   // Dawn ineligible
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kAngleD3D11, "win no-webgpu -> ANGLE D3D11");
  }
  // FL 9_3-only hardware: WebGL1 only, lands on ANGLE D3D11 (WebGL1 path)
  {
    auto s = MakeSnap(OsKind::kWindows);
    s.gpu.has_d3d11 = true; s.gpu.d3d11_feature_level = 0x9300;
    s.Set(Feature::kWebGL1, true);
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kAngleD3D11, "win FL9.3 -> ANGLE D3D11 (WebGL1)");
  }
  // Windows with nothing usable
  {
    auto s = MakeSnap(OsKind::kWindows);
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kSkiaCPU, "win dead GPU -> SkiaCPU");
  }
  // probe failure -> SafeMode, regardless of other bits
  {
    auto s = MakeSnap(OsKind::kWindows);
    s.probe_ok = false;
    s.Set(Feature::kWebGPU, true);
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kSafeMode, "probe failure -> SafeMode");
  }

  // --- 3. Android: Vulkan-first, GLES fallback, never assume Vulkan ---
  {
    auto s = MakeSnap(OsKind::kAndroid);
    s.os.build = 29;  // API 29
    s.gpu.has_vulkan = true; s.gpu.vulkan_api_version = (1 << 22) | (1 << 12);
    s.gpu.has_gles = true;
    s.Set(Feature::kVulkan11, true); s.Set(Feature::kGLES3, true); s.Set(Feature::kGLES2, true);
    s.Set(Feature::kWebGPU, true); s.Set(Feature::kWebGL2, true); s.Set(Feature::kWebGL1, true);
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kDawnVulkan, "android vulkan -> DawnVulkan");
    s.Set(Feature::kWebGPU, false);   // GPU lacks Dawn feature set
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kAngleGLES, "android no webgpu -> ANGLE GLES");
    s.Set(Feature::kGLES3, false);
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kAngleGLES, "android gles2 -> ANGLE GLES");
  }
  // Android API 29 device WITHOUT Vulkan (PowerVR-class)
  {
    auto s = MakeSnap(OsKind::kAndroid);
    s.os.build = 29;
    s.gpu.has_gles = true;
    s.Set(Feature::kGLES2, true); s.Set(Feature::kWebGL1, true);
    auto d = SelectBackend(s, Backend::kAuto);
    CHECK(d.chosen == Backend::kAngleGLES, "android no-vulkan GLES2 -> ANGLE GLES");
  }

  // --- 4. Linux ---
  {
    auto s = MakeSnap(OsKind::kLinux);
    s.Set(Feature::kVulkan11, true); s.Set(Feature::kWebGPU, true); s.Set(Feature::kWebGL2, true);
    s.gpu.has_vulkan = true;
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kDawnVulkan, "linux vulkan -> DawnVulkan");
    s.Set(Feature::kVulkan11, false); s.Set(Feature::kWebGPU, false); s.gpu.has_vulkan = false;
    s.gpu.has_gl = true; s.Set(Feature::kGLDesktop, true);
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kAngleGL, "linux gl-only -> ANGLE GL");
  }

  // --- 5. Apple ---
  {
    auto s = MakeSnap(OsKind::kMacOS);
    s.gpu.has_metal = true;
    s.Set(Feature::kWebGPU, true); s.Set(Feature::kWebGL2, true); s.Set(Feature::kWebGL1, true);
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kDawnMetal, "macos metal -> DawnMetal");
    s.Set(Feature::kWebGPU, false);
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kAngleMetal, "macos webgl -> ANGLE Metal");
  }
  {
    auto s = MakeSnap(OsKind::kIOS);
    s.gpu.has_metal = true;
    s.Set(Feature::kWebGPU, true); s.Set(Feature::kWebGL2, true);
    CHECK(SelectBackend(s, Backend::kAuto).chosen == Backend::kDawnMetal, "ios metal -> DawnMetal");
  }

  // --- 6. Explicit hint (CLI override) always wins ---
  {
    auto s = MakeSnap(OsKind::kLinux);
    s.gpu.has_vulkan = true; s.Set(Feature::kWebGPU, true); s.Set(Feature::kVulkan11, true);
    CHECK(SelectBackend(s, Backend::kSkiaCPU).chosen == Backend::kSkiaCPU, "hint wins over probe");
  }

  // --- 7. Live probe smoke test (must not crash on headless CI) ---
  {
    const auto& snap = GetCapabilities();       // runs the real probe
    CHECK(snap.os.kind != OsKind::kUnknown, "live probe: OS kind known");
    const auto d = SelectBackend(snap, Backend::kAuto);
    CHECK(ToString(d.chosen) != nullptr, "live probe: backend name resolvable");
    std::fprintf(stderr, "[live probe] os=%s gpu_renderer=\"%s\" chosen_backend=%s probe_ok=%s\n",
                 ToString(snap.os.kind), snap.gpu.renderer.c_str(),
                 ToString(d.chosen), snap.probe_ok ? "true" : "false");
    const std::string report = GenerateCompatibilityReportJson(snap, d);
    CHECK(report.find("\"chosen\"") != std::string::npos, "report contains chosen backend");
    CHECK(report.find("\"capabilities\"") != std::string::npos, "report contains capabilities");
    CHECK(report.find("\"features\"") != std::string::npos, "report contains features");
  }

  // --- 8. Runtime override of a baseline feature, then restore ---
  {
    const bool before = IsEnabled(Feature::kWasmBaseline);
    SetOverride(Feature::kWasmBaseline, false);
    CHECK(!IsEnabled(Feature::kWasmBaseline), "override disables wasm-baseline");
    ClearOverrides();
    CHECK(IsEnabled(Feature::kWasmBaseline) == before, "clear overrides restores baseline");
  }

  if (g_failures == 0) { std::fprintf(stderr, "ALL UCL TESTS PASSED\n"); return 0; }
  std::fprintf(stderr, "%d UCL TEST(S) FAILED\n", g_failures);
  return 1;
}
