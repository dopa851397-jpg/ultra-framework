// GPU / graphics API probing. Everything here is load-time dynamic:
// a missing library or driver is recorded, never fatal.
#include "internal.hpp"
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <array>

#if defined(_WIN32)
  #define UCL_WIN 1
  #include <windows.h>
  #include <d3d12.h>
  #include <d3d11.h>
  #pragma comment(lib, "d3d12.lib")
  #pragma comment(lib, "d3d11.lib")
  #pragma comment(lib, "dxgi.lib")
#elif defined(__APPLE__)
  #include <dlfcn.h>
  #include <objc/runtime.h>
  #include <objc/message.h>
#else
  #include <dlfcn.h>
#endif

namespace ultra::ucl::internal {

// --- Vulkan (all platforms, via dynamic loading) --------------------------
namespace {
using VkResult_ = int32_t;
using PFN_vkEnumerateInstanceVersion_ = VkResult_(*)(uint32_t*);
using PFN_vkCreateInstance_ = int32_t(*)(const struct VkInstanceCreateInfoLocal*, const void*, void**);
using PFN_vkEnumeratePhysicalDevices_ = int32_t(*)(void*, uint32_t*, void**);
using PFN_vkGetPhysicalDeviceFeatures_ = void(*)(void*, struct VkPhysicalDeviceFeaturesLocal*);
using PFN_vkGetPhysicalDeviceProperties_ = void(*)(void*, void*);
using PFN_vkDestroyInstance_ = void(*)(void*, const void*);

struct VkInstanceCreateInfoLocal {
  uint32_t sType;          // VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO = 1
  const void* pNext;
  uint32_t flags;
  const char* pApplicationName;
  uint32_t applicationVersion;
  const char* pEngineName;
  uint32_t engineVersion;
  uint32_t apiVersion;
};

struct VkPhysicalDeviceFeaturesLocal : std::array<uint32_t, 53> {};
constexpr size_t kFeat_fullDrawIndexUint32 = 1, kFeat_imageCubeArray = 2,
                 kFeat_independentBlend = 3, kFeat_sampleRateShading = 6,
                 kFeat_depthBiasClamp = 12, kFeat_textureCompressionETC2 = 20,
                 kFeat_textureCompressionASTC_LDR = 21, kFeat_textureCompressionBC = 22,
                 kFeat_fragmentStoresAndAtomics = 26;

constexpr uint32_t VK_API_VERSION_1_0 = (1u << 22);
constexpr uint32_t VK_API_VERSION_1_1 = (1u << 22) | (1u << 12);

void* OpenLibrary(const char* const* names) {
  for (const char* n : {names[0], names[1], names[2]}) {
    if (!n) continue;
#if defined(UCL_WIN)
    if (HMODULE h = LoadLibraryA(n)) return reinterpret_cast<void*>(h);
#else
    if (void* h = dlopen(n, RTLD_NOW | RTLD_LOCAL)) return h;
#endif
  }
  return nullptr;
}

void* Symbol(void* h, const char* name) {
#if defined(UCL_WIN)
  return reinterpret_cast<void*>(GetProcAddress(reinterpret_cast<HMODULE>(h), name));
#else
  return dlsym(h, name);
#endif
}

void CloseLibrary(void* h) {
  if (!h) return;
#if defined(UCL_WIN)
  FreeLibrary(reinterpret_cast<HMODULE>(h));
#else
  dlclose(h);
#endif
}

void ProbeVulkan(GpuInfo& gpu) {
#if defined(UCL_WIN)
  const char* names[] = {"vulkan-1.dll", nullptr, nullptr};
#elif defined(__APPLE__)
  const char* names[] = {nullptr, nullptr, nullptr};   // macOS: MoltenVK only if bundled — not assumed
#else
  const char* names[] = {"libvulkan.so.1", "libvulkan.so", nullptr};
#endif
  void* lib = OpenLibrary(names);
  if (!lib) return;

  auto enumerateInstanceVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion_>(Symbol(lib, "vkEnumerateInstanceVersion"));
  auto createInstance  = reinterpret_cast<PFN_vkCreateInstance_>(Symbol(lib, "vkCreateInstance"));
  auto enumPhys        = reinterpret_cast<PFN_vkEnumeratePhysicalDevices_>(Symbol(lib, "vkEnumeratePhysicalDevices"));
  auto getFeatures     = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures_>(Symbol(lib, "vkGetPhysicalDeviceFeatures"));
  auto getProperties   = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties_>(Symbol(lib, "vkGetPhysicalDeviceProperties"));
  auto destroyInstance = reinterpret_cast<PFN_vkDestroyInstance_>(Symbol(lib, "vkDestroyInstance"));

  uint32_t apiVersion = VK_API_VERSION_1_0;
  if (enumerateInstanceVersion && enumerateInstanceVersion(&apiVersion) == 0 && apiVersion >= VK_API_VERSION_1_1) {
    gpu.vulkan_api_version = static_cast<int>(apiVersion);
  } else if (createInstance) {
    gpu.vulkan_api_version = static_cast<int>(VK_API_VERSION_1_0);  // loader present but ancient
  }

  // Deep probe: create an instance and inspect the first physical device against
  // Dawn's mandatory feature set (all fields live in the *base* feature struct).
  if (createInstance && enumPhys && getFeatures && destroyInstance && gpu.vulkan_api_version > 0) {
    VkInstanceCreateInfoLocal ci{};
    ci.sType = 1; ci.apiVersion = static_cast<uint32_t>(gpu.vulkan_api_version);
    void* instance = nullptr;
    if (createInstance(&ci, nullptr, &instance) == 0 && instance) {
      uint32_t count = 0;
      if (enumPhys(instance, &count, nullptr) == 0 && count > 0) {
        std::array<void*, 8> devices{};
        uint32_t actual = count > devices.size() ? static_cast<uint32_t>(devices.size()) : count;
        if (enumPhys(instance, &actual, devices.data()) == 0 && actual > 0) {
          gpu.has_vulkan = true;
          VkPhysicalDeviceFeaturesLocal f{};
          getFeatures(devices[0], &f);
          gpu.renderer = gpu.renderer.empty() ? "vulkan-physical-device" : gpu.renderer;
          // stash Dawn-relevant features in driver_version-adjacent flags via gpu fields:
          // (We encode BC/ETC/ASTC into simd-like storage is not possible; caller re-derives.)
          // Store raw feature word in a temp global-free way: reuse driver_version string.
          char featbuf[160];
          std::snprintf(featbuf, sizeof(featbuf),
                        "dawn:fullDrawIndexUint32=%u,imageCubeArray=%u,independentBlend=%u,"
                        "sampleRateShading=%u,depthBiasClamp=%u,etc2=%u,astc=%u,bc=%u,fragStores=%u",
                        f[kFeat_fullDrawIndexUint32], f[kFeat_imageCubeArray],
                        f[kFeat_independentBlend], f[kFeat_sampleRateShading],
                        f[kFeat_depthBiasClamp], f[kFeat_textureCompressionETC2],
                        f[kFeat_textureCompressionASTC_LDR], f[kFeat_textureCompressionBC],
                        f[kFeat_fragmentStoresAndAtomics]);
          gpu.driver_version = featbuf;   // consumed & cleared by ApplyGpuDependentFeatures
          if (getProperties) {
            alignas(8) unsigned char props[4096] = {0};
            getProperties(devices[0], props);
            uint32_t vid = 0;
            std::memcpy(&vid, props + 8, sizeof(vid));          // vendorID @ offset 8
            char name[257] = {0};
            std::memcpy(name, props + 20, 256);                  // deviceName @ offset 20
            gpu.vendor = vid ? std::to_string(vid) : "unknown";
            if (name[0]) gpu.renderer = name;
          }
        }
      }
      destroyInstance(instance, nullptr);
    }
  }
  CloseLibrary(lib);
}

// Extract a bool the deep-probe encoded in driver_version ("...etc2=1,...").
bool DawnFeature(const GpuInfo& gpu, const char* key) {
  const std::string needle = std::string("dawn:") + key + "=";
  size_t pos = gpu.driver_version.find(needle);
  if (pos == std::string::npos) pos = gpu.driver_version.find(std::string(",") + key + "=");
  if (pos == std::string::npos) return false;
  const size_t vs = gpu.driver_version.find('=', pos) + 1;
  return gpu.driver_version.at(vs) == '1';
}
}  // namespace

bool DawnRequiredVulkanFeaturesPresent(const GpuInfo& gpu) {
  if (gpu.vulkan_api_version < static_cast<int>(VK_API_VERSION_1_1)) return false;
  return DawnFeature(gpu, "fullDrawIndexUint32") && DawnFeature(gpu, "imageCubeArray") &&
         DawnFeature(gpu, "independentBlend") && DawnFeature(gpu, "sampleRateShading") &&
         DawnFeature(gpu, "depthBiasClamp") && DawnFeature(gpu, "fragStores") &&
         (DawnFeature(gpu, "bc") || (DawnFeature(gpu, "etc2") && DawnFeature(gpu, "astc")));
}

#if defined(UCL_WIN)
static void ProbeD3D12(GpuInfo& gpu) {
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
  ID3D12Device* dev = nullptr;
  for (D3D_FEATURE_LEVEL fl : levels) {
    if (SUCCEEDED(D3D12CreateDevice(nullptr, fl, IID_PPV_ARGS(&dev))) && dev) {
      gpu.has_d3d12 = true;
      gpu.d3d12_feature_level = static_cast<int>(fl);
      D3D12_FEATURE_DATA_D3D12_OPTIONS opts{};
      if (SUCCEEDED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &opts, sizeof(opts)))) {
        gpu.d3d12_resource_binding_tier2 =
            opts.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_2;
      }
      dev->Release();
      return;
    }
  }
}
static void ProbeD3D11(GpuInfo& gpu) {
  const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1,
                                      D3D_FEATURE_LEVEL_10_0, D3D_FEATURE_LEVEL_9_3};
  ID3D11Device* dev = nullptr;
  D3D_FEATURE_LEVEL got{};
  if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                  levels, 4, D3D11_SDK_VERSION, &dev, &got, nullptr)) && dev) {
    gpu.has_d3d11 = true;
    gpu.d3d11_feature_level = static_cast<int>(got);
    dev->Release();
    return;
  }
  // WARP: software D3D11 — always present on Windows, performance floor only.
  if (SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
                                  levels, 4, D3D11_SDK_VERSION, &dev, &got, nullptr)) && dev) {
    gpu.has_d3d11 = true;
    gpu.d3d11_feature_level = static_cast<int>(got);  // WARP reports 11_0/11_1 typically
    if (gpu.renderer == "unknown") gpu.renderer = "Microsoft WARP (software)";
    dev->Release();
  }
}
#endif  // UCL_WIN

#if defined(__APPLE__)
static void ProbeMetal(GpuInfo& gpu) {
  // MTLCreateSystemDefaultDevice is a plain C entry point exported by Metal.framework.
  void* metal = dlopen("/System/Library/Frameworks/Metal.framework/Metal", RTLD_NOW);
  if (!metal) return;
  using create_fn = id (*)(void);
  auto create = reinterpret_cast<create_fn>(dlsym(metal, "MTLCreateSystemDefaultDevice"));
  if (!create) { dlclose(metal); return; }
  id dev = create();
  if (dev) {
    gpu.has_metal = true;
    gpu.renderer = "Metal device";
    // Release via Objective-C runtime (id is opaque here; ABI-compatible with C).
    ((void (*)(id, SEL))objc_msgSend)(dev, sel_registerName("release"));
  }
  dlclose(metal);
}
#endif  // __APPLE__

#if defined(__linux__) && !defined(__ANDROID__)
static void ProbeGL(GpuInfo& gpu) {
  if (void* gl = dlopen("libGL.so.1", RTLD_NOW)) {
    gpu.has_gl = true;
    if (gpu.renderer == "unknown") gpu.renderer = "desktop GL present";
    dlclose(gl);
  }
  if (void* egl = dlopen("libEGL.so.1", RTLD_NOW)) dlclose(egl);
}
#endif

#if defined(__ANDROID__)
static void ProbeEGL(GpuInfo& gpu) {
  if (dlopen("libGLESv2.so", RTLD_NOW)) gpu.has_gles = true;   // ES >= 2 implied (Android 10 MSV ships ES 3.x)
  if (dlopen("libGLESv3.so", RTLD_NOW)) gpu.has_gles = true;
}
#endif

GpuInfo ProbeGpu() {
  GpuInfo gpu;
  gpu.simd.fill(false);
  ApplyCpuSimd(gpu);   // internal.hpp
#if defined(UCL_WIN)
  ProbeD3D12(gpu);
  ProbeD3D11(gpu);
  ProbeVulkan(gpu);
#elif defined(__APPLE__)
  ProbeMetal(gpu);
  // Vulkan on Apple only via bundled MoltenVK — deliberately not probed (not shipped).
#elif defined(__ANDROID__)
  ProbeVulkan(gpu);
  ProbeEGL(gpu);
#else
  ProbeVulkan(gpu);
  ProbeGL(gpu);
#endif
  return gpu;
}

}  // namespace ultra::ucl::internal
