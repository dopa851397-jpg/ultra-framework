// Ultra Framework — version identity
#pragma once
#define ULTRA_VERSION_MAJOR 0
#define ULTRA_VERSION_MINOR 1
#define ULTRA_VERSION_PATCH 0
#define ULTRA_VERSION_STRING "0.1.0"
#define ULTRA_UCL_MIN_COMPAT "1.0.0"   // minimum UCL this core was built against

namespace ultra {
const char* VersionString();          // "0.1.0"
const char* UclCompatVersion();       // UCL version requirement
const char* BuildStamp();             // UTC build stamp (set by build) or "source"
}  // namespace ultra
