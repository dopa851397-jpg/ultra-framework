// Dumps the live UCL compatibility report for the current machine to stdout.
#include "ucl/ucl.hpp"
#include <cstdio>
int main() {
  ultra::ucl::ApplyEnvironmentOverrides();
  const auto& snap = ultra::ucl::GetCapabilities();
  const auto decision = ultra::ucl::SelectBackend(snap, ultra::ucl::Backend::kAuto);
  std::puts(ultra::ucl::GenerateCompatibilityReportJson(snap, decision).c_str());
  return 0;
}
