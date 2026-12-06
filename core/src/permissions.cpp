#include "ultra/permissions.hpp"
#include <atomic>
#include <deque>
#include <mutex>
#include <sstream>
#include <stdexcept>

namespace ultra {
namespace {
constexpr const char* names[] = {"network",
                                 "filesystem-read",
                                 "notifications",
                                 "clipboard",
                                 "camera-mic",
                                 "geolocation",
                                 "gpu",
                                 "local-storage",
                                 "cookies",
                                 "indexeddb",
                                 "filesystem-write",
                                 "downloads",
                                 "background-tasks",
                                 "window-creation",
                                 "external-url-open",
                                 "system-apis",
                                 "local-network",
                                 "camera",
                                 "microphone",
                                 "audio-output",
                                 "device-info"};
static_assert(sizeof(names) / sizeof(names[0]) == static_cast<size_t>(Permission::kCount));
std::atomic<uint64_t> next_identity{1};
bool Valid(Permission p) {
  return static_cast<unsigned>(p) < static_cast<unsigned>(Permission::kCount);
}
}  // namespace
const char* PermissionName(Permission p) {
  return Valid(p) ? names[static_cast<unsigned>(p)] : "unknown";
}
bool ParsePermission(const std::string& name, Permission* out) {
  if (!out) return false;
  for (unsigned i = 0; i < static_cast<unsigned>(Permission::kCount); ++i)
    if (name == names[i]) {
      *out = static_cast<Permission>(i);
      return true;
    }
  return false;
}
const char* ToString(PermissionDecision d) {
  switch (d) {
    case PermissionDecision::kGranted:
      return "granted";
    case PermissionDecision::kDenied:
      return "denied";
    case PermissionDecision::kUnsupported:
      return "unsupported";
    case PermissionDecision::kInvalid:
      return "invalid";
  }
  return "invalid";
}
bool CapabilityRegistry::Supported(Permission p) {
  switch (p) {
    case Permission::kNetwork:
    case Permission::kLocalNetwork:
    case Permission::kFileSystemRead:
    case Permission::kFileSystemWrite:
    case Permission::kLocalStorage:
    case Permission::kCookies:
    case Permission::kWindowCreation:
    case Permission::kDeviceInfo:
      return true;
    default:
      return false;
  }
}
std::vector<Capability> CapabilityRegistry::Enumerate() {
  std::vector<Capability> out;
  for (unsigned i = 0; i < static_cast<unsigned>(Permission::kCount); ++i) {
    auto p = static_cast<Permission>(i);
    out.push_back({p, PermissionName(p), Supported(p)});
  }
  return out;
}
bool ApplicationIdentity::ValidId(const std::string& s) {
  if (s.empty() || s.size() > 128) return false;
  for (unsigned char c : s)
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
          c == '_' || c == '-'))
      return false;
  const auto c = s.front();
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}
struct PermissionPolicy::State {
  ApplicationIdentity identity;
  std::atomic<uint64_t> granted{0}, revision{0};
  mutable std::mutex mu;
  mutable std::deque<PermissionAuditEntry> audit;
  mutable uint64_t sequence = 0;
  explicit State(const std::string& name) : identity{name, next_identity.fetch_add(1)} {}
  void Record(Permission p, PermissionDecision d, const char* action) const {
    // Caller holds mu. Audit allocation failure must not change an authorization decision.
    try {
      if (audit.size() == 256) audit.pop_front();
      audit.push_back({++sequence, p, d, action});
    } catch (const std::bad_alloc&) {
    }
  }
};
PermissionPolicy::PermissionPolicy() : PermissionPolicy("ultra.host") {}
PermissionPolicy::PermissionPolicy(const std::string& id) {
  if (!ApplicationIdentity::ValidId(id))
    throw std::invalid_argument("invalid application identity");
  state_ = std::make_shared<State>(id);
}
PermissionDecision PermissionPolicy::Grant(Permission p) {
  std::lock_guard<std::mutex> lock(state_->mu);
  auto d = !Valid(p)                           ? PermissionDecision::kInvalid
           : !CapabilityRegistry::Supported(p) ? PermissionDecision::kUnsupported
                                               : PermissionDecision::kGranted;
  if (d == PermissionDecision::kGranted) {
    state_->granted.fetch_or(uint64_t(1) << static_cast<unsigned>(p));
    state_->revision.fetch_add(1);
  }
  state_->Record(p, d, "grant");
  return d;
}
void PermissionPolicy::Deny(Permission p) {
  std::lock_guard<std::mutex> lock(state_->mu);
  if (Valid(p)) {
    state_->granted.fetch_and(~(uint64_t(1) << static_cast<unsigned>(p)));
    state_->revision.fetch_add(1);
  }
  state_->Record(p, Valid(p) ? PermissionDecision::kDenied : PermissionDecision::kInvalid,
                 "revoke");
}
bool PermissionPolicy::IsGranted(Permission p) const {
  return Valid(p) && CapabilityRegistry::Supported(p) &&
         (state_->granted.load() & (uint64_t(1) << static_cast<unsigned>(p)));
}
PermissionDecision PermissionPolicy::Check(Permission p) const {
  std::lock_guard<std::mutex> lock(state_->mu);
  auto d = !Valid(p)                           ? PermissionDecision::kInvalid
           : !CapabilityRegistry::Supported(p) ? PermissionDecision::kUnsupported
           : IsGranted(p)                      ? PermissionDecision::kGranted
                                               : PermissionDecision::kDenied;
  state_->Record(p, d, "check");
  return d;
}
uint64_t PermissionPolicy::Revision() const { return state_->revision.load(); }
ApplicationIdentity PermissionPolicy::Identity() const { return state_->identity; }
std::vector<PermissionAuditEntry> PermissionPolicy::Audit() const {
  std::lock_guard<std::mutex> lock(state_->mu);
  return {state_->audit.begin(), state_->audit.end()};
}
PermissionPolicy PermissionPolicy::Clone(const std::string& id) const {
  PermissionPolicy copy(id);
  copy.state_->granted.store(state_->granted.load());
  return copy;
}
std::string PermissionPolicy::Describe() const {
  std::ostringstream out;
  for (unsigned i = 0; i < static_cast<unsigned>(Permission::kCount); ++i) {
    if (i) out << ',';
    auto p = static_cast<Permission>(i);
    out << PermissionName(p) << '=' << (IsGranted(p) ? "grant" : "deny");
  }
  return out.str();
}
}  // namespace ultra
