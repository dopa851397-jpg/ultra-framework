#include "ultra/file_service.hpp"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
#include <limits>
namespace ultra {
namespace {
struct Fd {
  int fd = -1;
  explicit Fd(int n = -1) : fd(n) {}
  ~Fd() {
    if (fd >= 0) ::close(fd);
  }
  Fd(const Fd&) = delete;
};
bool Fail(std::string* e, const char* text) {
  if (e) *e = text;
  return false;
}
}  // namespace
struct FileService::Impl {
  Fd root;
  PermissionPolicy policy;
  std::string root_name;
  Impl(const std::string& path, const PermissionPolicy& p)
      : root((path.empty() || path.find('\0') != std::string::npos)
                 ? -1
                 : ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW)),
        policy(p),
        root_name(path) {}
  int Open(const std::string& path, int flags) const {
    if (root.fd < 0 || !FileService::ValidPath(path)) return -1;
    int dir = ::fcntl(root.fd, F_DUPFD_CLOEXEC, 0);
    if (dir < 0) return -1;
    size_t start = 0;
    for (;;) {
      size_t slash = path.find('/', start);
      const auto part = path.substr(start, slash == std::string::npos ? slash : slash - start);
      if (slash == std::string::npos) {
        int fd = ::openat(dir, part.c_str(), flags | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
        ::close(dir);
        return fd;
      }
      int next = ::openat(dir, part.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
      ::close(dir);
      if (next < 0) return -1;
      dir = next;
      start = slash + 1;
    }
  }
};
FileService::FileService(const std::string& root, const PermissionPolicy& policy)
    : impl_(std::make_unique<Impl>(root, policy)) {}
FileService::~FileService() = default;
std::string FileService::RootName() const { return impl_->root_name; }
bool FileService::Ready() const { return impl_->root.fd >= 0; }
bool FileService::ValidPath(const std::string& path) {
  if (path.empty() || path.size() > 4096 || path.front() == '/' || path.back() == '/') return false;
  for (unsigned char c : path)
    if (c < 32 || c == 127 || c == '\\') return false;
  size_t pos = 0;
  while (pos < path.size()) {
    size_t end = path.find('/', pos);
    auto p = path.substr(pos, end == std::string::npos ? end : end - pos);
    if (p.empty() || p == "." || p == ".." || p.size() > 255) return false;
    if (end == std::string::npos) break;
    pos = end + 1;
  }
  return true;
}
bool FileService::Read(const std::string& path, uint64_t max, std::vector<uint8_t>* out,
                       std::string* err) const {
  if (err) err->clear();
  if (!out) return Fail(err, "null output");
  out->clear();
  if (impl_->policy.Check(Permission::kFileSystemRead) != PermissionDecision::kGranted)
    return Fail(err, "filesystem-read denied");
  Fd fd(impl_->Open(path, O_RDONLY));
  if (fd.fd < 0) return Fail(err, "invalid path or open failed");
  struct stat st{};
  if (::fstat(fd.fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_size < 0)
    return Fail(err, "not a regular file");
  auto size = static_cast<uint64_t>(st.st_size);
  if (size > max || size > static_cast<uint64_t>(std::numeric_limits<size_t>::max()))
    return Fail(err, "file exceeds byte limit");
  try {
    out->resize(static_cast<size_t>(size));
  } catch (const std::bad_alloc&) {
    return Fail(err, "allocation failed");
  }
  size_t off = 0;
  while (off < out->size()) {
    if (!impl_->policy.IsGranted(Permission::kFileSystemRead)) {
      out->clear();
      return Fail(err, "permission revoked");
    }
    ssize_t n = ::read(fd.fd, out->data() + off, std::min<size_t>(out->size() - off, 65536));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) {
      out->clear();
      return Fail(err, "file changed or read failed");
    }
    off += static_cast<size_t>(n);
  }
  unsigned char extra;
  const auto n = ::read(fd.fd, &extra, 1);
  if (n != 0 || !impl_->policy.IsGranted(Permission::kFileSystemRead)) {
    out->clear();
    return Fail(err, "file changed or permission revoked");
  }
  return true;
}
bool FileService::Write(const std::string& path, const std::vector<uint8_t>& bytes,
                        std::string* err) const {
  if (err) err->clear();
  if (impl_->policy.Check(Permission::kFileSystemWrite) != PermissionDecision::kGranted)
    return Fail(err, "filesystem-write denied");
  Fd fd(impl_->Open(path, O_WRONLY | O_CREAT));
  if (fd.fd < 0) return Fail(err, "invalid path or open failed");
  struct stat st{};
  if (::fstat(fd.fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1)
    return Fail(err, "not a private regular file");
  if (!impl_->policy.IsGranted(Permission::kFileSystemWrite))
    return Fail(err, "permission revoked");
  if (::ftruncate(fd.fd, 0)) return Fail(err, "truncate failed");
  size_t off = 0;
  while (off < bytes.size()) {
    if (!impl_->policy.IsGranted(Permission::kFileSystemWrite))
      return Fail(err, "permission revoked; write may be partial");
    ssize_t n = ::write(fd.fd, bytes.data() + off, std::min<size_t>(bytes.size() - off, 65536));
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return Fail(err, "write failed; file may be partial");
    off += static_cast<size_t>(n);
  }
  return true;  // not a durable/transactional commit: no implicit fsync
}
}  // namespace ultra
