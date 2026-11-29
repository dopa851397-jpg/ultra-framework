// Ultra Compatibility Layer — public types
// Reference implementation of Ultra Framework's central compatibility system (UCL).
// All capability decisions go through these types; never via OS-version sniffing.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ultra::ucl {

enum class OsKind { kWindows, kMacOS, kLinux, kAndroid, kIOS, kIPadOS, kUnknown };
enum class Arch   { kX64, kArm64, kX86, kArm32, kUnknown };

struct OsInfo {
  OsKind kind   = OsKind::kUnknown;
  Arch   arch   = Arch::kUnknown;
  int    major  = 0, minor = 0, patch = 0;
  uint64_t build = 0;               // Windows build / Darwin kernel / Android SDK_INT
  std::string distro_id;            // Linux: ubuntu|debian|fedora|arch|… (display only)
  std::string kernel_release;       // uname -r
};

struct GpuInfo {
  std::string vendor  = "unknown";
  std::string renderer = "unknown";
  std::string driver_version;
  bool has_d3d12 = false;
  bool has_d3d11 = false;
  bool has_vulkan = false;
  bool has_metal  = false;
  bool has_gl     = false;   // desktop OpenGL (Linux)
  bool has_gles   = false;   // OpenGL ES (Android)
  int  vulkan_api_version = 0;      // 0 = absent; VK_API_VERSION_1_1 == (1<<22)|(1<<12)
  int  d3d12_feature_level = 0;     // 0 absent; 0xB000=11_0, 0xB100=11_1, 0xC000=12_0
  bool d3d12_resource_binding_tier2 = false;
  int  d3d11_feature_level = 0;     // 0x9300=9_3, 0xa000=10_0, 0xb000=11_0
  int  metal_family = -1;           // -1 absent; 3=Apple3 … 7=Apple7 … 9=Apple9 (or 2002=Mac2)
  std::array<bool, 8> simd{};       // 0:SSE3 1:AVX2 2:NEON 3:NEON_DOTPROD 4:ASIMD16 5-7:reserved
};

// Bit flags for ~256 features. Stable numeric IDs — never renumber.
enum class Feature : uint16_t {
  kWebGL1 = 0,
  kWebGL2 = 1,
  kWebGPU = 2,
  kWasmBaseline = 3,
  kWasmSimd = 4,
  kWasmThreads = 5,
  kSharedArrayBuffer = 6,
  kOffscreenCanvas = 7,
  kHwVideoDecode = 8,
  kAudioWorklet = 9,
  kSystemDarkMode = 10,
  kWin11Acrylic = 11,
  kWaylandFractionalScaling = 12,
  kProMotion = 13,
  kMetalFX = 14,
  kImageCompressionBC = 15,
  kImageCompressionETC = 16,
  kImageCompressionASTC = 17,
  kDirect3D12 = 20,
  kDirect3D11 = 21,
  kVulkan11 = 22,
  kMetal3 = 23,
  kMetal4 = 24,
  kGLES2 = 30,
  kGLES3 = 31,
  kGLDesktop = 32,
  kSSE3 = 40,
  kAVX2 = 41,
  kNEON = 42,
  kWasmSimd128Threads = 43,
  kCount
};

struct CapabilitySnapshot {
  OsInfo  os;
  GpuInfo gpu;
  std::array<uint64_t, 4> feature_bits{};   // 256 feature flags
  bool probe_ok = false;                    // false ⇒ all probes failed ⇒ SafeMode

  bool Has(Feature f) const {
    const uint16_t i = static_cast<uint16_t>(f);
    return (feature_bits[i >> 6] >> (i & 63)) & 1u;
  }
  void Set(Feature f, bool v) {
    const uint16_t i = static_cast<uint16_t>(f);
    if (v) feature_bits[i >> 6] |= (1ull << (i & 63));
    else   feature_bits[i >> 6] &= ~(1ull << (i & 63));
  }
  std::string ToJson() const;   // implemented in report.cpp
};

enum class Backend {
  kAuto,
  kDawnD3D12,
  kDawnVulkan,
  kDawnMetal,
  kAngleD3D11,
  kAngleVulkan,
  kAngleGL,
  kAngleGLES,
  kAngleMetal,
  kSkiaCPU,
  kSafeMode
};

struct BackendDecision {
  Backend chosen = Backend::kSafeMode;
  std::vector<std::string> rejected;   // human-readable reasons, for diagnostics
};

const char* ToString(Backend b);
const char* ToString(OsKind k);
const char* ToString(Feature f);   // nullptr if unknown id

}  // namespace ultra::ucl
