// OS discovery: reads the REAL running system (never compile-time constants).
#include "internal.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#if defined(_WIN32)
  #include <windows.h>
  #include <versionhelpers.h>
#elif defined(__APPLE__)
  #include <TargetConditionals.h>
  #include <sys/utsname.h>
  #include <sys/sysctl.h>
#elif defined(__linux__) || defined(__ANDROID__)
  #include <sys/utsname.h>
  #if defined(__aarch64__) || defined(__arm__)
    #include <sys/auxv.h>
    #include <asm/hwcap.h>
  #endif
  #if defined(__ANDROID__)
    #include <sys/system_properties.h>
  #endif
  #include <cstdlib>
#endif

namespace ultra::ucl::internal {

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#define UCL_X86 1
#endif

OsInfo DiscoverOs() {
  OsInfo info;

#if defined(UCL_X86)
  info.arch = (sizeof(void*) == 8) ? Arch::kX64 : Arch::kX86;
#elif defined(__aarch64__) || defined(_M_ARM64)
  info.arch = Arch::kArm64;
#elif defined(__arm__) || defined(_M_ARM)
  info.arch = Arch::kArm32;
#endif

#if defined(_WIN32)
  // RtlGetVersion is unaffected by the application manifest (unlike GetVersionEx).
  using RtlGetVersion_t = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
  HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
  if (ntdll) {
    auto rtlGetVersion = reinterpret_cast<RtlGetVersion_t>(
        reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion")));
    if (rtlGetVersion) {
      RTL_OSVERSIONINFOW ver{};
      ver.dwOSVersionInfoSize = sizeof(ver);
      if (rtlGetVersion(&ver) == 0 /* STATUS_SUCCESS */) {
        info.kind = OsKind::kWindows;
        info.major = static_cast<int>(ver.dwMajorVersion);
        info.minor = static_cast<int>(ver.dwMinorVersion);
        info.patch = static_cast<int>(ver.dwBuildNumber);
        info.build = ver.dwBuildNumber;
      }
    }
  }
  // Distinguish ARM64 via IsWow64Process2.
  USHORT os_machine = 0, process_machine = 0;
  if (IsWow64Process2(GetCurrentProcess(), &process_machine, &os_machine)) {
    if (os_machine == IMAGE_FILE_MACHINE_ARM64) info.arch = Arch::kArm64;
  }
#elif defined(__APPLE__)
  struct utsname u{};
  if (uname(&u) == 0) info.kernel_release = u.release;
  // kern.osproductversion: "13.7.2" (macOS) / "17.0.3" (iOS). Best-effort; the
  // authoritative iOS check is the NSProcessInfo/WKWebView pair in the app shell.
  char pv[64] = {0};
  size_t plen = sizeof(pv);
  if (sysctlbyname("kern.osproductversion", pv, &plen, nullptr, 0) == 0 &&
      std::sscanf(pv, "%d.%d.%d", &info.major, &info.minor, &info.patch) >= 2) {
    info.build = static_cast<uint64_t>(info.major) * 10000 +
                 static_cast<uint64_t>(info.minor) * 100 + info.patch;
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    info.kind = OsKind::kIOS;   // iPad idiom is a UI-layer concern (UIDevice); UCL stays family-level
#else
    info.kind = OsKind::kMacOS;
#endif
  }
#elif defined(__linux__) || defined(__ANDROID__)
  struct utsname u{};
  if (uname(&u) == 0) info.kernel_release = u.release;
  // distro-id (display only)
  if (std::ifstream f{"/etc/os-release"}) {
    std::string line;
    while (std::getline(f, line)) {
      const char* k = "ID=";
      if (line.rfind(k, 0) == 0) {
        std::string v = line.substr(std::strlen("ID="));
        while (!v.empty() && (v.front() == '"' || v.front() == '\'')) v.erase(v.begin());
        while (!v.empty() && (v.back() == '"' || v.back() == '\'')) v.pop_back();
        info.distro_id = v;
        break;
      }
    }
  }
#if defined(__ANDROID__)
  char sdk[PROP_VALUE_MAX] = {0};
  const int n = __system_property_get("ro.build.version.sdk", sdk);
  const int api = (n > 0) ? std::atoi(sdk) : static_cast<int>(__ANDROID_API__);
  info.kind = OsKind::kAndroid;
  info.major = api / 1000;          // informational only; SDK_INT is authoritative in `build`
  info.minor = 0; info.patch = 0;
  info.build = static_cast<uint64_t>(api);
#else
  info.kind = OsKind::kLinux;
  std::sscanf(info.kernel_release.c_str(), "%d.%d.%d", &info.major, &info.minor, &info.patch);
  info.build = 0;
#endif
#endif
  return info;
}

void ApplyCpuSimd(GpuInfo& gpu) {
#if defined(UCL_X86)
  __builtin_cpu_init();
  gpu.simd[0] = __builtin_cpu_supports("sse3");
  gpu.simd[1] = __builtin_cpu_supports("avx2");
#elif defined(__aarch64__)
  #if defined(__linux__) || defined(__ANDROID__)
    #if defined(__aarch64__) || defined(__arm__)
      const unsigned long hwcap = getauxval(AT_HWCAP);
      gpu.simd[2] = (hwcap & HWCAP_ASIMD) != 0;      // NEON mandatory on ARMv8
      gpu.simd[3] = (hwcap & HWCAP_ASIMDDP) != 0;    // NEON dot product
      gpu.simd[4] = (hwcap & HWCAP_ASIMDHP) != 0;    // FP16 arithmetic
    #endif
  #else
    gpu.simd[2] = true;   // ARMv8 baseline guarantees ASIMD
  #endif
#endif
}

}  // namespace ultra::ucl::internal
