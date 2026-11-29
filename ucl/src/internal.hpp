// Internal declarations shared across UCL translation units. NOT public API.
#pragma once
#include "ucl/types.hpp"
namespace ultra::ucl::internal {

OsInfo  DiscoverOs();
GpuInfo ProbeGpu();
void    ApplyCpuSimd(GpuInfo& gpu);   // fills gpu.simd[] via cpuid / getauxval
void    ApplyOsDependentFeatures(CapabilitySnapshot& snap);
void    ApplyGpuDependentFeatures(CapabilitySnapshot& snap);
std::string JsonEscape(const std::string& in);
// True iff the probed physical Vulkan device exposes every feature Dawn requires.
bool DawnRequiredVulkanFeaturesPresent(const GpuInfo& gpu);
Feature FeatureFromName(const std::string& name);   // sentinel Feature::kCount when absent

}  // namespace ultra::ucl::internal
