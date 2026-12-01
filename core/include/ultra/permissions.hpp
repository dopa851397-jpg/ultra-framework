// Host-controlled, revocable capability policy. Not an OS/process sandbox.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ultra {
// Existing numeric values are retained; append new capabilities, never renumber.
enum class Permission : uint8_t {
  kNetwork = 0,
  kFileSystemRead,
  kNotifications,
  kClipboard,
  kCameraMic,
  kGeolocation,
  kGpu,
  kLocalStorage,
  kCookies,
  kIndexedDb,
  kFileSystemWrite,
  kDownloads,
  kBackgroundTasks,
  kWindowCreation,
  kExternalUrlOpen,
  kSystemApis,
  kLocalNetwork,
  kCamera,
  kMicrophone,
  kAudioOutput,
  kDeviceInfo,
  kCount
};
const char* PermissionName(Permission p);
bool ParsePermission(const std::string& name, Permission* out);

enum class PermissionDecision : uint8_t { kGranted, kDenied, kUnsupported, kInvalid };
const char* ToString(PermissionDecision decision);
struct Capability {
  Permission permission;
  const char* name;
  bool supported;
};
class CapabilityRegistry {
 public:
  static bool Supported(Permission p);
  static std::vector<Capability> Enumerate();
};
struct ApplicationIdentity {
  std::string app_id;
  uint64_t instance = 0;  // process-local unique identity, NOT publisher authentication
  static bool ValidId(const std::string& app_id);
};
struct PermissionAuditEntry {
  uint64_t sequence;
  Permission permission;
  PermissionDecision decision;
  std::string action;  // check/grant/revoke, no resource names or secrets
};

// Copies intentionally share revocation/audit state, safe across threads. Clone()
// creates an independent policy for a different application, never implicit sharing.
class PermissionPolicy {
 public:
  PermissionPolicy();
  explicit PermissionPolicy(const std::string& app_id);
  PermissionDecision Grant(Permission p);  // trusted host only; unsupported fails closed
  void Deny(Permission p);
  bool IsGranted(Permission p) const;
  PermissionDecision Check(Permission p) const;
  uint64_t Revision() const;
  ApplicationIdentity Identity() const;
  std::vector<PermissionAuditEntry> Audit() const;  // last 256 events
  PermissionPolicy Clone(const std::string& app_id) const;
  std::string Describe() const;

 private:
  struct State;
  std::shared_ptr<State> state_;
};
class PermissionManager {
 public:
  explicit PermissionManager(const std::string& app_id) : policy_(app_id) {}
  PermissionDecision Request(Permission p) const { return policy_.Check(p); }
  PermissionDecision Grant(Permission p) { return policy_.Grant(p); }
  void Revoke(Permission p) { policy_.Deny(p); }
  const PermissionPolicy& Policy() const { return policy_; }
  ApplicationIdentity Identity() const { return policy_.Identity(); }
  std::vector<PermissionAuditEntry> Audit() const { return policy_.Audit(); }

 private:
  PermissionPolicy policy_;
};
}  // namespace ultra
