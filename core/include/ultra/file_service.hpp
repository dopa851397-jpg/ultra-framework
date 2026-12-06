// Linux/POSIX descriptor-relative file access; trusted host chooses a root.
#pragma once
#include "ultra/permissions.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
namespace ultra {
class FileService {
 public:
  FileService(const std::string& root, const PermissionPolicy& policy);
  ~FileService();
  FileService(const FileService&) = delete;
  FileService& operator=(const FileService&) = delete;
  static bool ValidPath(const std::string& relative);
  bool Ready() const;
  std::string RootName() const;  // trusted host configuration, not a resolved untrusted path
  bool Read(const std::string& relative, uint64_t max_bytes, std::vector<uint8_t>* bytes,
            std::string* error) const;
  bool Write(const std::string& relative, const std::vector<uint8_t>& bytes,
             std::string* error) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
}  // namespace ultra
