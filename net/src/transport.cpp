// تنفيذ النقل: DNS عبر getaddrinfo، اتصال TCP غير حاجب مع poll، و TLS عبر OpenSSL.
// التحقق من الشهادة: SSL_VERIFY_PEER + CA النظام (SSL_CTX_set_default_verify_paths — يلتقط
// SSL_CERT_FILE/SSL_CERT_DIR و/etc/ssl/certs تلقائيًا) + SNI (SSL_set_tlsext_host_name) +
// مطابقة اسم المضيف مع CN/SAN (SSL_set1_host). لا تجاوز وشيك — لا يوجد وضع "غير آمن" هنا.
#include "transport.hpp"

#include <netdb.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <poll.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <vector>
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <openssl/err.h>

#include "ultra/log.hpp"

namespace ultra::net::detail {

bool IsTlsScheme(const std::string& scheme) { return scheme == "https" || scheme == "wss"; }

uint64_t RemainingMs(const Clock::time_point& deadline) {
  const auto now = Clock::now();
  if (deadline <= now) return 0;
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count());
}

static int WaitFd(int fd, short events, uint64_t timeout_ms) {
  pollfd pfd{fd, events, 0};
  for (;;) {
    const int rc = ::poll(&pfd, 1, static_cast<int>(timeout_ms));
    if (rc >= 0) return rc;
    if (errno == EINTR) continue;
    return -1;
  }
}

static bool ConnectTcp(const Url& url, const Clock::time_point& deadline, int* out_fd,
                       NetError* err, std::string* detail) {
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  const std::string port_str = std::to_string(url.port);
  addrinfo* res = nullptr;
  const int rc = ::getaddrinfo(url.host.c_str(), port_str.c_str(), &hints, &res);
  if (rc != 0) {
    if (err) *err = NetError::kDnsError;
    if (detail) *detail = ::gai_strerror(rc);
    return false;
  }
  bool connected = false;
  std::string last_err;
  for (addrinfo* it = res; it != nullptr && !connected; it = it->ai_next) {
    const int fd = ::socket(it->ai_family, it->ai_socktype | SOCK_CLOEXEC | SOCK_NONBLOCK, it->ai_protocol);
    if (fd < 0) { last_err = std::strerror(errno); continue; }
    const int crc = ::connect(fd, it->ai_addr, it->ai_addrlen);
    if (crc == 0) { connected = true; *out_fd = fd; break; }
    if (errno == EINPROGRESS) {
      const uint64_t remaining = RemainingMs(deadline);
      if (remaining == 0) { last_err = "deadline exhausted before connect"; ::close(fd); break; }
      const int prc = WaitFd(fd, POLLOUT, remaining);
      if (prc > 0) {
        int soerr = 0;
        socklen_t len = sizeof(soerr);
        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &len) == 0 && soerr == 0) {
          connected = true;
          *out_fd = fd;
          break;
        }
        last_err = soerr ? std::strerror(soerr) : "connect: unknown socket error";
      } else if (prc == 0) {
        last_err = "connect timeout";
      } else {
        last_err = std::strerror(errno);
      }
      ::close(fd);
      continue;
    }
    last_err = std::strerror(errno);
    ::close(fd);
  }
  ::freeaddrinfo(res);
  if (!connected) {
    if (err) *err = (last_err == "connect timeout") ? NetError::kTimeout : NetError::kConnectError;
    if (detail) *detail = last_err.empty() ? "no addresses" : last_err;
    return false;
  }
  int one = 1;
  ::setsockopt(*out_fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  return true;
}

bool ConnectTransport(const Url& url, uint32_t timeout_ms, const std::string& extra_ca_file,
                      Transport* out, NetError* err, std::string* detail) {
  out->Reset();
  const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
  int fd = -1;
  if (!ConnectTcp(url, deadline, &fd, err, detail)) return false;

  if (!IsTlsScheme(url.scheme)) {
    out->fd = fd;
    return true;
  }
  // TLS — OpenSSL النظام. كل التشفير/التحقق من المكتبة؛ Ultra لا يلمس البايتات.
  SSL_CTX* ctx = SSL_CTX_new(TLS_client_method());
  if (!ctx) {
    ::close(fd);
    if (err) *err = NetError::kTlsError;
    if (detail) *detail = "SSL_CTX_new failed";
    return false;
  }
  SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION);  // لا بروتوكولات قديمة
  SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
  if (SSL_CTX_set_default_verify_paths(ctx) != 1) {
    ULTRA_LOG_ERROR("net", "SSL_CTX_set_default_verify_paths failed — using extra_ca_file if set");
  }
  if (!extra_ca_file.empty() &&
      SSL_CTX_load_verify_locations(ctx, extra_ca_file.c_str(), nullptr) != 1) {
    SSL_CTX_free(ctx);
    ::close(fd);
    if (err) *err = NetError::kTlsError;
    if (detail) *detail = "extra_ca_file not loadable as PEM: " + extra_ca_file;
    return false;
  }
  SSL* ssl = SSL_new(ctx);
  if (!ssl) {
    SSL_CTX_free(ctx);
    ::close(fd);
    if (err) *err = NetError::kTlsError;
    if (detail) *detail = "SSL_new failed";
    return false;
  }
  SSL_set_fd(ssl, fd);
  const std::string host = url.host;  // SNI + hostname verification
  if (!SSL_set_tlsext_host_name(ssl, host.c_str())) {
    ULTRA_LOG_ERROR("net", "SNI rejected hostname '%s'", host.c_str());
  }
  SSL_set1_host(ssl, host.c_str());  // يربط التحقق بالاسم في SSL_get_verify_result

  for (;;) {
    const int rc = SSL_connect(ssl);
    if (rc == 1) break;
    const int sslerr = SSL_get_error(ssl, rc);
    const uint64_t remaining = RemainingMs(deadline);
    if (sslerr == SSL_ERROR_WANT_READ || sslerr == SSL_ERROR_WANT_WRITE) {
      if (remaining == 0) {
        SSL_free(ssl); SSL_CTX_free(ctx); ::close(fd);
        if (err) *err = NetError::kTimeout;
        if (detail) *detail = "TLS handshake timeout";
        return false;
      }
      const int prc = WaitFd(fd, sslerr == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, remaining);
      if (prc <= 0) {
        SSL_free(ssl); SSL_CTX_free(ctx); ::close(fd);
        if (err) *err = (prc == 0) ? NetError::kTimeout : NetError::kIoError;
        if (detail) *detail = (prc == 0) ? "TLS handshake timeout" : "poll failed during handshake";
        return false;
      }
      continue;
    }
    // فشل المصافحة — ميّز خطأ التحقق من الشهادة عن فشل البروتوكول
    const long verify = SSL_get_verify_result(ssl);
    if (verify != X509_V_OK) {
      const char* vs = X509_verify_cert_error_string(verify);
      SSL_free(ssl); SSL_CTX_free(ctx); ::close(fd);
      if (err) *err = NetError::kCertVerifyError;
      if (detail) *detail = vs ? vs : "certificate verification failed";
      return false;
    }
    unsigned long ecode = ERR_get_error();
    char errbuf[256] = {};
    if (ecode) ERR_error_string_n(ecode, errbuf, sizeof(errbuf));
    SSL_free(ssl); SSL_CTX_free(ctx); ::close(fd);
    if (err) *err = NetError::kTlsError;
    if (detail) *detail = errbuf[0] ? errbuf : "TLS handshake failed";
    return false;
  }
  out->fd = fd;
  out->ctx = ctx;
  out->ssl = ssl;
  return true;
}

ssize_t ReadSome(Transport* t, void* buf, size_t n, const Clock::time_point& deadline) {
  if (n == 0) return 0;
  for (;;) {
    const uint64_t remaining = RemainingMs(deadline);
    if (remaining == 0) return -2;
    if (t->ssl) {
      const int rc = SSL_read(t->ssl, buf, static_cast<int>(n));
      if (rc > 0) return rc;
      const int sslerr = SSL_get_error(t->ssl, rc);
      if (sslerr == SSL_ERROR_ZERO_RETURN) return 0;  // EOF نظيف
      if (sslerr == SSL_ERROR_WANT_READ || sslerr == SSL_ERROR_WANT_WRITE) {
        const int prc = WaitFd(t->fd, sslerr == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, remaining);
        if (prc > 0) continue;
        return prc == 0 ? -2 : -1;
      }
      if (sslerr == SSL_ERROR_SYSCALL && rc == 0) return 0;
      return -1;
    }
    const int prc = WaitFd(t->fd, POLLIN, remaining);
    if (prc == 0) return -2;
    if (prc < 0) return -1;
    const ssize_t rd = ::read(t->fd, buf, n);
    if (rd > 0) return rd;
    if (rd == 0) return 0;  // EOF
    if (errno == EINTR || errno == EAGAIN) continue;
    return -1;
  }
}

int WriteAll(Transport* t, const void* data, size_t n, const Clock::time_point& deadline) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  size_t off = 0;
  while (off < n) {
    const uint64_t remaining = RemainingMs(deadline);
    if (remaining == 0) return -2;
    if (t->ssl) {
      const int rc = SSL_write(t->ssl, p + off, static_cast<int>(n - off));
      if (rc > 0) { off += static_cast<size_t>(rc); continue; }
      const int sslerr = SSL_get_error(t->ssl, rc);
      if (sslerr == SSL_ERROR_WANT_WRITE || sslerr == SSL_ERROR_WANT_READ) {
        const int prc = WaitFd(t->fd, sslerr == SSL_ERROR_WANT_WRITE ? POLLOUT : POLLIN, remaining);
        if (prc > 0) continue;
        return prc == 0 ? -2 : -1;
      }
      return -1;
    }
    const int prc = WaitFd(t->fd, POLLOUT, remaining);
    if (prc == 0) return -2;
    if (prc < 0) return -1;
    const ssize_t wr = ::send(t->fd, p + off, n - off, MSG_NOSIGNAL);  // لا SIGPIPE من مقابس Ultra
    if (wr > 0) { off += static_cast<size_t>(wr); continue; }
    if (errno == EINTR || errno == EAGAIN) continue;
    return -1;
  }
  return 0;
}

bool SocketReader::ReadUntil(const Clock::time_point& deadline, const std::string& delim,
                             size_t max_bytes, std::string* out, NetError* err,
                             std::string* detail) {
  out->clear();
  char chunk[8192];
  for (;;) {
    const size_t pos = pending_.find(delim);
    if (pos != std::string::npos) {
      const size_t end = pos + delim.size();
      out->assign(pending_, 0, end);
      pending_.erase(0, end);
      return true;
    }
    if (pending_.size() > max_bytes) {
      if (err) *err = NetError::kTooLarge;
      if (detail) *detail = "headers exceed limit";
      return false;
    }
    const ssize_t rd = ReadSome(t_, chunk, sizeof(chunk), deadline);
    if (rd == -2) { if (err) *err = NetError::kTimeout; if (detail) *detail = "read timeout"; return false; }
    if (rd < 0)   { if (err) *err = NetError::kIoError; if (detail) *detail = "read failed"; return false; }
    if (rd == 0)  { if (err) *err = NetError::kIoError; if (detail) *detail = "connection closed before headers end"; return false; }
    pending_.append(chunk, static_cast<size_t>(rd));
  }
}

bool SocketReader::ReadExact(const Clock::time_point& deadline, size_t n,
                             std::string* out, NetError* err, std::string* detail) {
  out->clear();
  out->reserve(n);
  if (pending_.size() >= n) {
    *out = pending_.substr(0, n);
    pending_.erase(0, n);
    return true;
  }
  out->assign(pending_);
  pending_.clear();
  char chunk[8192];
  while (out->size() < n) {
    const size_t want = n - out->size();
    const ssize_t rd = ReadSome(t_, chunk, want < sizeof(chunk) ? want : sizeof(chunk), deadline);
    if (rd == -2) { if (err) *err = NetError::kTimeout; if (detail) *detail = "read timeout"; return false; }
    if (rd < 0)   { if (err) *err = NetError::kIoError; if (detail) *detail = "read failed"; return false; }
    if (rd == 0)  { if (err) *err = NetError::kIoError; if (detail) *detail = "connection closed mid-body"; return false; }
    out->append(chunk, static_cast<size_t>(rd));
  }
  return true;
}

bool SocketReader::ReadToEof(const Clock::time_point& deadline, size_t max_bytes,
                             std::string* out, NetError* err, std::string* detail) {
  out->clear();
  out->swap(pending_);
  char chunk[16384];
  for (;;) {
    if (out->size() > max_bytes) {
      if (err) *err = NetError::kTooLarge;
      if (detail) *detail = "body exceeds limit";
      return false;
    }
    const ssize_t rd = ReadSome(t_, chunk, sizeof(chunk), deadline);
    if (rd == -2) { if (err) *err = NetError::kTimeout; if (detail) *detail = "read timeout"; return false; }
    if (rd < 0)   { if (err) *err = NetError::kIoError; if (detail) *detail = "read failed"; return false; }
    if (rd == 0) return true;  // EOF نظيف
    out->append(chunk, static_cast<size_t>(rd));
  }
}

}  // namespace ultra::net::detail
