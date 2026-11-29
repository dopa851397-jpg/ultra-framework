#include "ultra/version.hpp"
namespace ultra {
const char* VersionString()     { return ULTRA_VERSION_STRING; }
const char* UclCompatVersion()  { return ULTRA_UCL_MIN_COMPAT; }
const char* BuildStamp() {
#ifdef ULTRA_BUILD_STAMP
  return ULTRA_BUILD_STAMP;
#else
  return "source";
#endif
}
}  // namespace ultra
