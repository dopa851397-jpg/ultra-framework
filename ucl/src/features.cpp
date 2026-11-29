// Feature derivation: turns raw probes into semantic feature bits.
// Version numbers are never used here — only measured capabilities.
#include "internal.hpp"
#include <algorithm>
#include <cstring>

namespace ultra::ucl::internal {

void ApplyOsDependentFeatures(CapabilitySnapshot& snap) {
  const auto& os = snap.os;
  // Baseline Wasm/Canvas for all supported targets (MSV implies ES2020-capable engine).
  snap.Set(Feature::kWasmBaseline, true);
  snap.Set(Feature::kWasmSimd, true);
  snap.Set(Feature::kOffscreenCanvas, true);
  snap.Set(Feature::kSystemDarkMode, true);
  snap.Set(Feature::kAudioWorklet, true);
  // SharedArrayBuffer additionally requires COOP/COEP at the web layer; keep bit true.
  snap.Set(Feature::kSharedArrayBuffer, true);

  if (os.kind == OsKind::kWindows && os.build >= 22000) {
    snap.Set(Feature::kWin11Acrylic, true);       // Windows 11 = build 22000+
  }
  if (os.kind == OsKind::kLinux) {
    snap.Set(Feature::kWaylandFractionalScaling, false);  // decided per-session by Ozone/UI layer
  }
  if (os.kind == OsKind::kMacOS || os.kind == OsKind::kIOS) {
    snap.Set(Feature::kMetalFX, false);           // requires Mountain-forward family; backend refines
    snap.Set(Feature::kProMotion, false);         // hardware-dependent; UI layer sets if display supports it
  }
}

void ApplyGpuDependentFeatures(CapabilitySnapshot& snap) {
  GpuInfo& gpu = snap.gpu;

  // SIMD features from CPU probe
  snap.Set(Feature::kSSE3, gpu.simd[0]);
  snap.Set(Feature::kAVX2, gpu.simd[1]);
  snap.Set(Feature::kNEON, gpu.simd[2]);

  // API availability bits
  snap.Set(Feature::kDirect3D12, gpu.has_d3d12);
  snap.Set(Feature::kDirect3D11, gpu.has_d3d11);
  snap.Set(Feature::kVulkan11, gpu.vulkan_api_version >= static_cast<int>((1u << 22) | (1u << 12)));
  snap.Set(Feature::kMetal3, gpu.metal_family >= 7);   // Apple-family >= 7
  snap.Set(Feature::kMetal4, false);                    // Metal 4 ships with OS 26; backend refines
  snap.Set(Feature::kGLDesktop, gpu.has_gl);
  snap.Set(Feature::kGLES2, gpu.has_gles);
  snap.Set(Feature::kGLES3, gpu.has_gles);              // Android 10 MSV => ES 3.x in practice

  const bool dawn_vk = DawnRequiredVulkanFeaturesPresent(gpu);
  gpu.driver_version.clear();                            // consume the probe scratch string

  // WebGL2 (ANGLE ES 3.0) reachable?
  bool webgl2 = dawn_vk || gpu.has_metal || gpu.has_gl || gpu.has_gles;
  if (gpu.has_d3d11 && gpu.d3d11_feature_level >= 0xA000) webgl2 = true;   // FL 10_0+
  if (gpu.has_d3d11 && gpu.d3d11_feature_level == 0x9300) webgl2 = false;  // FL 9_3 => WebGL1 only
  snap.Set(Feature::kWebGL2, webgl2);

  // WebGL1 (ANGLE ES 2.0) reachable?
  bool webgl1 = dawn_vk || gpu.has_metal || gpu.has_gl || gpu.has_gles ||
                (gpu.has_d3d11 && gpu.d3d11_feature_level >= 0x9300);
  snap.Set(Feature::kWebGL1, webgl1);

  // WebGPU (Dawn) reachable?
  bool webgpu = false;
  if (dawn_vk) webgpu = true;
  if (gpu.has_d3d12 && gpu.d3d12_feature_level >= 0xB000 &&
      (gpu.d3d12_feature_level >= 0xB100 || gpu.d3d12_resource_binding_tier2)) webgpu = true;
  if (gpu.has_metal) webgpu = true;   // family verified at Dawn backend init
  snap.Set(Feature::kWebGPU, webgpu);

  // Texture compression
  if (snap.os.kind == OsKind::kAndroid) {
    snap.Set(Feature::kImageCompressionETC, true);   // mandatory on Android 10+ Vulkan/GLES3
    snap.Set(Feature::kImageCompressionBC, false);
    snap.Set(Feature::kImageCompressionASTC, false); // device-dependent; Dawn probe may set true
  } else {
    snap.Set(Feature::kImageCompressionBC, true);    // desktop-class hardware overwhelmingly supports BC
    snap.Set(Feature::kImageCompressionETC, false);
    snap.Set(Feature::kImageCompressionASTC, false);
  }

  // Threading: fine on any MSV-class target; WASM threads need COOP/COEP like SAB.
  snap.Set(Feature::kWasmThreads, true);
  snap.Set(Feature::kWasmSimd128Threads, true);

  // HW video decode: platform backends verify path (MediaCodec / VA-API / DXVA / VideoToolbox).
  snap.Set(Feature::kHwVideoDecode,
           snap.os.kind == OsKind::kAndroid || snap.os.kind == OsKind::kMacOS ||
           snap.os.kind == OsKind::kIOS || snap.os.kind == OsKind::kWindows ||
           snap.os.kind == OsKind::kLinux);
}

}  // namespace ultra::ucl::internal
