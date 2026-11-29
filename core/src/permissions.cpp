#include "ultra/permissions.hpp"
#include <sstream>

namespace ultra {

const char* PermissionName(Permission p) {
  switch (p) {
    case Permission::kNetwork: return "network";
    case Permission::kFileSystemRead: return "filesystem-read";
    case Permission::kNotifications: return "notifications";
    case Permission::kClipboard: return "clipboard";
    case Permission::kCameraMic: return "camera-mic";
    case Permission::kGeolocation: return "geolocation";
    case Permission::kGpu: return "gpu";
    case Permission::kLocalStorage: return "local-storage";
    case Permission::kCookies: return "cookies";
    case Permission::kIndexedDb: return "indexeddb";
    case Permission::kFileSystemWrite: return "filesystem-write";
    case Permission::kDownloads: return "downloads";
    case Permission::kBackgroundTasks: return "background-tasks";
    case Permission::kWindowCreation: return "window-creation";
    case Permission::kExternalUrlOpen: return "external-url-open";
    case Permission::kSystemApis: return "system-apis";
    default: return "unknown";
  }
}

PermissionPolicy::PermissionPolicy() { granted_.fill(false); }

void PermissionPolicy::Grant(Permission p) {
  if (static_cast<size_t>(p) < granted_.size()) granted_[static_cast<size_t>(p)] = true;
}
void PermissionPolicy::Deny(Permission p) {
  if (static_cast<size_t>(p) < granted_.size()) granted_[static_cast<size_t>(p)] = false;
}
bool PermissionPolicy::IsGranted(Permission p) const {
  const size_t i = static_cast<size_t>(p);
  return i < granted_.size() && granted_[i];
}
std::string PermissionPolicy::Describe() const {
  std::ostringstream o;
  for (size_t i = 0; i < granted_.size(); ++i) {
    if (i) o << ',';
    o << PermissionName(static_cast<Permission>(i)) << '=' << (granted_[i] ? "grant" : "deny");
  }
  return o.str();
}

}  // namespace ultra
