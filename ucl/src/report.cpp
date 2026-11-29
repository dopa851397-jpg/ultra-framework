// JSON report + enum <-> string mappings. Hand-rolled (zero dependencies).
#include "ucl/ucl.hpp"
#include "internal.hpp"
#include <sstream>
#include <iomanip>
#include <cstdio>

namespace ultra::ucl {

const char* ToString(Backend b) {
  switch (b) {
    case Backend::kAuto:       return "auto";
    case Backend::kDawnD3D12:  return "dawn-d3d12";
    case Backend::kDawnVulkan: return "dawn-vulkan";
    case Backend::kDawnMetal:  return "dawn-metal";
    case Backend::kAngleD3D11: return "angle-d3d11";
    case Backend::kAngleVulkan:return "angle-vulkan";
    case Backend::kAngleGL:    return "angle-gl";
    case Backend::kAngleGLES:  return "angle-gles";
    case Backend::kAngleMetal: return "angle-metal";
    case Backend::kSkiaCPU:    return "skia-cpu";
    case Backend::kSafeMode:   return "safe-mode";
  }
  return "unknown";
}

const char* ToString(OsKind k) {
  switch (k) {
    case OsKind::kWindows: return "windows";
    case OsKind::kMacOS:   return "macos";
    case OsKind::kLinux:   return "linux";
    case OsKind::kAndroid: return "android";
    case OsKind::kIOS:     return "ios";
    case OsKind::kIPadOS:  return "ipados";
    case OsKind::kUnknown: return "unknown";
  }
  return "unknown";
}

struct FeatureName { Feature f; const char* name; };
static const FeatureName kFeatureNames[] = {
    {Feature::kWebGL1, "webgl1"}, {Feature::kWebGL2, "webgl2"}, {Feature::kWebGPU, "webgpu"},
    {Feature::kWasmBaseline, "wasm-baseline"}, {Feature::kWasmSimd, "wasm-simd"},
    {Feature::kWasmThreads, "wasm-threads"}, {Feature::kSharedArrayBuffer, "shared-array-buffer"},
    {Feature::kOffscreenCanvas, "offscreen-canvas"}, {Feature::kHwVideoDecode, "hw-video-decode"},
    {Feature::kAudioWorklet, "audio-worklet"}, {Feature::kSystemDarkMode, "system-dark-mode"},
    {Feature::kWin11Acrylic, "win11-acrylic"},
    {Feature::kWaylandFractionalScaling, "wayland-fractional-scaling"}, {Feature::kProMotion, "promotion-120hz"},
    {Feature::kMetalFX, "metalfx"}, {Feature::kImageCompressionBC, "bc-texture-compression"},
    {Feature::kImageCompressionETC, "etc2-texture-compression"}, {Feature::kImageCompressionASTC, "astc-texture-compression"},
    {Feature::kDirect3D12, "direct3d12"}, {Feature::kDirect3D11, "direct3d11"}, {Feature::kVulkan11, "vulkan11"},
    {Feature::kMetal3, "metal3"}, {Feature::kMetal4, "metal4"},
    {Feature::kGLES2, "gles2"}, {Feature::kGLES3, "gles3"}, {Feature::kGLDesktop, "gl-desktop"},
    {Feature::kSSE3, "sse3"}, {Feature::kAVX2, "avx2"}, {Feature::kNEON, "neon"},
    {Feature::kWasmSimd128Threads, "wasm-simd128-threads"},
};

const char* ToString(Feature f) {
  for (const auto& e : kFeatureNames) if (e.f == f) return e.name;
  return nullptr;
}

namespace internal {

Feature FeatureFromName(const std::string& name) {
  for (const auto& e : kFeatureNames) if (name == e.name) return e.f;
  return Feature::kCount;   // sentinel "not found"
}

std::string JsonEscape(const std::string& in) {
  std::string out; out.reserve(in.size() + 8);
  for (char c : in) {
    switch (c) {
      case '"':  out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n";  break;
      case '\r': out += "\\r";  break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          char buf[8]; std::snprintf(buf, sizeof(buf), "\\u%04x", c); out += buf;
        } else out += c;
    }
  }
  return out;
}

static void AppendFeatureList(std::ostringstream& o, const CapabilitySnapshot& snap) {
  bool first = true;
  for (const auto& e : kFeatureNames) {
    if (!snap.Has(e.f)) continue;
    if (!first) o << ", ";
    o << '"' << e.name << '"';
    first = false;
  }
}

}  // namespace internal

std::string CapabilitySnapshot::ToJson() const {
  std::ostringstream o;
  o << "{\"os\":{\"kind\":\"" << ToString(os.kind) << "\",\"arch\":"
    << "\"" << (os.arch == Arch::kX64 ? "x64" : os.arch == Arch::kArm64 ? "arm64" : os.arch == Arch::kX86 ? "x86" : os.arch == Arch::kArm32 ? "arm32" : "unknown") << "\",\"version\":\"" << os.major << '.' << os.minor << '.' << os.patch
    << "\",\"build\":" << os.build << ",\"distro\":\"" << internal::JsonEscape(os.distro_id)
    << "\",\"kernel\":\"" << internal::JsonEscape(os.kernel_release) << "\"},"
    << "\"gpu\":{\"vendor\":\"" << internal::JsonEscape(gpu.vendor) << "\",\"renderer\":\""
    << internal::JsonEscape(gpu.renderer) << "\",\"d3d12_fl\":" << gpu.d3d12_feature_level
    << ",\"d3d12_rbt2\":" << (gpu.d3d12_resource_binding_tier2 ? "true" : "false")
    << ",\"d3d11_fl\":" << gpu.d3d11_feature_level
    << ",\"vulkan_api\":\"0x" << std::hex << gpu.vulkan_api_version << std::dec << "\""
    << ",\"metal_family\":" << gpu.metal_family << "},"
    << "\"features\":[";
  internal::AppendFeatureList(o, *this);
  o << "],\"probe_ok\":" << (probe_ok ? "true" : "false") << '}';
  return o.str();
}

std::string GenerateCompatibilityReportJson(const CapabilitySnapshot& snap,
                                            const BackendDecision& decision) {
  std::ostringstream o;
  o << "{\"ucl_version\":\"1.0.0\",\"capabilities\":" << snap.ToJson()
    << ",\"backend\":{\"chosen\":\"" << ToString(decision.chosen) << "\",\"rejected\":[";
  for (size_t i = 0; i < decision.rejected.size(); ++i) {
    if (i) o << ", ";
    o << '"' << internal::JsonEscape(decision.rejected[i]) << '"';
  }
  o << "]}}";
  return o.str();
}

}  // namespace ultra::ucl
