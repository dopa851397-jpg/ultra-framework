// عميل WebSocket (RFC 6455) حقيقي فوق ultra::net transport.
//   * ws:// و wss:// (TLS عبر OpenSSL مع تحقق صارم — نفس مسار HTTPS).
//   * مصافحة Upgrade مع Sec-WebSocket-Accept متحقق منه (SHA-1 إلزامي بالبروتوكول؛ عبر EVP).
//   * إطارات: إعادة تجميع الرسائل المُجزأة (FIN=0)، ping←pong تلقائي، إغلاق منظَّم (1000).
//   * أقنعة الإطارات من RAND_bytes (العميل يُلزم بالإخفاء) — لا عشوائية منزلية.
//   * حدود: 16 MB لكل إطار، 16 MB لكل رسالة مجمّعة، 16 KB للترويسات.
#include "ultra/net/net.hpp"
#include "ultra/net/cors.hpp"
#include "transport.hpp"
#include "base64.hpp"

#include <openssl/evp.h>
#include <openssl/rand.h>
#include <strings.h>

#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <mutex>
#include <atomic>
#include <condition_variable>
#include <vector>

namespace ultra::net {

const char* WsErrorName(WsError e) {
  switch (e) {
    case WsError::kNone:
      return "None";
    case WsError::kConnectFailed:
      return "ConnectFailed";
    case WsError::kHandshakeFailed:
      return "HandshakeFailed";
    case WsError::kProtocolError:
      return "ProtocolError";
    case WsError::kTimeout:
      return "Timeout";
    case WsError::kClosed:
      return "Closed";
    case WsError::kIoError:
      return "IoError";
  }
  return "Unknown";
}

namespace {
std::string ToLower(const std::string& s) {
  std::string r = s;
  for (auto& c : r) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  return r;
}
std::string Trim(const std::string& s) {
  size_t b = 0, e = s.size();
  while (b < e && (s[b] == ' ' || s[b] == '\t')) ++b;
  while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r')) --e;
  return s.substr(b, e - b);
}
bool HasUpgradeToken(const std::string& value) {
  size_t pos = 0;
  bool found = false;
  for (;;) {
    auto end = value.find(',', pos);
    auto token = ToLower(Trim(value.substr(pos, end == std::string::npos ? end : end - pos)));
    if (!ValidHeader(token, "")) return false;
    if (token == "upgrade") found = true;
    if (end == std::string::npos) return found;
    pos = end + 1;
  }
}
std::string Sha1Base64(const std::string& in) {
  unsigned char md[EVP_MAX_MD_SIZE];
  unsigned int mdlen = 0;
  EVP_Digest(in.data(), in.size(), md, &mdlen, EVP_sha1(), nullptr);
  return Base64Encode(std::string(reinterpret_cast<char*>(md), mdlen));
}
bool RandBytes(void* dst, size_t n) {
  return RAND_bytes(static_cast<unsigned char*>(dst), static_cast<int>(n)) == 1;
}

// تحليل ترويسات HTTP — يعيد status + خريطة (name_lc → value_first)
struct HeadParts {
  int status = 0;
  std::vector<std::pair<std::string, std::string>> headers;
};
bool ParseHandshakeHead(const std::string& head, HeadParts* out, std::string* err) {
  HttpResponse parsed;
  if (!ParseResponseHead(head, &parsed, err)) return false;
  out->status = parsed.status;
  out->headers = std::move(parsed.headers);
  return true;
}
std::string FindHeader(const HeadParts& h, const char* name_lc) {
  for (const auto& [k, v] : h.headers)
    if (k == name_lc) return v;
  return {};
}
bool Utf8(const std::string& text) {
  for (size_t i = 0; i < text.size();) {
    unsigned char c = text[i++];
    if (c < 128) continue;
    unsigned cp = 0, extra = 0, min = 0;
    if (c >= 0xc2 && c <= 0xdf) {
      cp = c & 31;
      extra = 1;
      min = 0x80;
    } else if (c >= 0xe0 && c <= 0xef) {
      cp = c & 15;
      extra = 2;
      min = 0x800;
    } else if (c >= 0xf0 && c <= 0xf4) {
      cp = c & 7;
      extra = 3;
      min = 0x10000;
    } else
      return false;
    if (extra > text.size() - i) return false;
    for (unsigned j = 0; j < extra; ++j) {
      unsigned char n = text[i++];
      if ((n & 0xc0) != 0x80) return false;
      cp = (cp << 6) | (n & 63);
    }
    if (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) return false;
  }
  return true;
}
constexpr size_t kMaxFrame = 16u * 1024u * 1024u;
}  // namespace

struct WebSocket::Impl {
  detail::Transport transport;
  std::unique_ptr<detail::SocketReader> reader;  // أُنشئ بعد المصافحة — يحمل pending leftover
  bool open = false;
  bool close_sent = false;
  mutable std::recursive_mutex io_mu;  // serializes frame writes
  std::atomic<unsigned> writers_waiting{0};
  std::condition_variable_any io_cv;
  struct Access {
    Impl& p;
    std::unique_lock<std::recursive_mutex> lock;
    Access(Impl& state, bool writer) : p(state), lock(p.io_mu, std::defer_lock) {
      if (writer) p.writers_waiting.fetch_add(1);
      lock.lock();
      if (writer)
        p.writers_waiting.fetch_sub(1);
      else
        p.io_cv.wait(lock, [&] { return p.writers_waiting.load() == 0; });
    }
    ~Access() {
      lock.unlock();
      p.io_cv.notify_all();
    }
  };
  uint8_t frag_opcode = 0;  // إعادة تجميع الرسائل المُجزأة
  std::string frag_payload;
  bool fragmenting = false;

  // إطار ب FIN=1 + قناع عميل (العميل يُلزم بالإخفاء). يستدعيها caller تحت send_mu.
  int SendFrame(uint8_t opcode, const std::string& payload,
                const detail::Clock::time_point& deadline) {
    unsigned char header[14];
    size_t hlen = 0;
    header[hlen++] = static_cast<unsigned char>(0x80 | opcode);  // FIN=1
    const size_t n = payload.size();
    const unsigned char len_bit = 0x80;  // MASK bit
    if (n < 126) {
      header[hlen++] = static_cast<unsigned char>(len_bit | n);
    } else if (n <= 0xFFFF) {
      header[hlen++] = len_bit | 126;
      header[hlen++] = static_cast<unsigned char>((n >> 8) & 0xFF);
      header[hlen++] = static_cast<unsigned char>(n & 0xFF);
    } else {
      header[hlen++] = len_bit | 127;
      for (int i = 7; i >= 0; --i)
        header[hlen++] = static_cast<unsigned char>((n >> (i * 8)) & 0xFF);
    }
    unsigned char mask[4];
    if (!RandBytes(mask, sizeof(mask))) return -1;
    std::memcpy(header + hlen, mask, 4);
    hlen += 4;
    std::string frame(reinterpret_cast<char*>(header), hlen);
    frame.reserve(hlen + n);
    for (size_t i = 0; i < n; ++i) frame.push_back(static_cast<char>(payload[i] ^ mask[i & 3]));
    return detail::WriteAll(&transport, frame.data(), frame.size(), deadline);
  }
};

WebSocket::WebSocket() : impl_(std::make_unique<Impl>()) {}
WebSocket::~WebSocket() { Close(); }

bool WebSocket::Connect(const std::string& url, uint32_t timeout_ms, std::string* error,
                        const std::string& extra_ca_file,
                        std::shared_ptr<const NetworkPolicy> policy, const std::string& origin) {
  Impl::Access io(*impl_, true);
  if (error) error->clear();
  impl_->transport.Reset();
  impl_->open = false;
  impl_->close_sent = false;
  impl_->fragmenting = false;
  impl_->frag_payload.clear();

  Origin source_origin;
  if (!origin.empty() &&
      (!Origin::Parse(origin, &source_origin, true) || source_origin.Serialize() != origin)) {
    if (error) *error = "invalid serialized Origin";
    return false;
  }
  Url u;
  std::string err;
  if (!ParseUrl(url, &u, &err)) {
    if (error) *error = "invalid url: " + err;
    return false;
  }
  if (u.scheme != "ws" && u.scheme != "wss") {
    if (error) *error = "WebSocket requires ws:// or wss:// (got " + u.scheme + ")";
    return false;
  }
  const auto deadline = detail::Clock::now() + std::chrono::milliseconds(timeout_ms);
  NetError nerr = NetError::kNone;
  std::string detail_msg;
  if (!detail::ConnectTransport(u, timeout_ms, extra_ca_file, &impl_->transport, &nerr, &detail_msg,
                                std::move(policy))) {
    if (error) *error = std::string(NetErrorName(nerr)) + ": " + detail_msg;
    return false;
  }
  impl_->reader = std::make_unique<detail::SocketReader>(&impl_->transport);

  unsigned char key_bytes[16];
  if (!RandBytes(key_bytes, sizeof(key_bytes))) {
    if (error) *error = "RAND_bytes failed";
    impl_->transport.Reset();
    return false;
  }
  const std::string ws_key = Base64Encode(std::string(reinterpret_cast<char*>(key_bytes), 16));

  std::string authority = u.host;
  if (u.host.find(':') != std::string::npos) authority = "[" + u.host + "]";
  const bool default_port =
      (u.scheme == "ws" && u.port == 80) || (u.scheme == "wss" && u.port == 443);
  if (!default_port) authority += ":" + std::to_string(u.port);

  std::string req;
  req += "GET " + u.path + " HTTP/1.1\r\n";
  req += "Host: " + authority + "\r\n";
  req += "Upgrade: websocket\r\n";
  req += "Connection: Upgrade\r\n";
  req += "Sec-WebSocket-Key: " + ws_key + "\r\n";
  req += "Sec-WebSocket-Version: 13\r\n";
  req += "User-Agent: UltraNet/0.1 (+https://ultra.framework)\r\n";
  if (!u.userinfo.empty()) req += "Authorization: Basic " + Base64Encode(u.userinfo) + "\r\n";
  if (!origin.empty()) req += "Origin: " + origin + "\r\n";
  req += "\r\n";

  if (detail::WriteAll(&impl_->transport, req.data(), req.size(), deadline) != 0) {
    if (error) *error = "handshake write failed/timeout";
    impl_->transport.Reset();
    return false;
  }
  std::string head;
  NetError herr = NetError::kNone;
  std::string hdetail;
  if (!impl_->reader->ReadUntil(deadline, "\r\n\r\n", 16 * 1024, &head, &herr, &hdetail)) {
    if (error) *error = "handshake read failed: " + hdetail;
    impl_->transport.Reset();
    return false;
  }
  HeadParts parts;
  if (!ParseHandshakeHead(head, &parts, &err)) {
    if (error) *error = "handshake parse failed: " + err;
    impl_->transport.Reset();
    return false;
  }
  if (parts.status != 101) {
    if (error) *error = "handshake refused: HTTP " + std::to_string(parts.status);
    impl_->transport.Reset();
    return false;
  }
  if (ToLower(FindHeader(parts, "upgrade")) != "websocket" ||
      !HasUpgradeToken(FindHeader(parts, "connection"))) {
    if (error) *error = "invalid Upgrade/Connection response";
    impl_->transport.Reset();
    return false;
  }
  const std::string accept = FindHeader(parts, "sec-websocket-accept");
  const std::string expected = Sha1Base64(ws_key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
  if (accept.empty() || accept != expected) {
    if (error) *error = "Sec-WebSocket-Accept mismatch (protocol error)";
    impl_->transport.Reset();
    return false;
  }
  impl_->open = true;
  return true;
}

bool WebSocket::SendText(const std::string& text, std::string* error) {
  Impl::Access io(*impl_, true);
  if (!impl_->transport.policy ||
      impl_->transport.policy->Check(impl_->transport.local_peer) != NetError::kNone) {
    if (error) *error = "PermissionDenied/Cancelled";
    return false;
  }

  if (error) error->clear();
  if (!impl_->open) {
    if (error) *error = "not connected";
    return false;
  }
  if (!Utf8(text)) {
    if (error) *error = "invalid text UTF-8";
    return false;
  }
  if (text.size() > kMaxFrame) {
    if (error) *error = "message exceeds 16MB";
    return false;
  }
  std::lock_guard<std::recursive_mutex> lock(impl_->io_mu);
  const auto deadline = detail::Clock::now() + std::chrono::milliseconds(30000);
  if (impl_->SendFrame(0x1, text, deadline) != 0) {
    if (error) *error = "send failed";
    impl_->open = false;
    return false;
  }
  return true;
}

bool WebSocket::SendBinary(const std::string& bytes, std::string* error) {
  Impl::Access io(*impl_, true);
  if (!impl_->transport.policy ||
      impl_->transport.policy->Check(impl_->transport.local_peer) != NetError::kNone) {
    if (error) *error = "PermissionDenied/Cancelled";
    return false;
  }

  if (error) error->clear();
  if (!impl_->open) {
    if (error) *error = "not connected";
    return false;
  }
  if (bytes.size() > kMaxFrame) {
    if (error) *error = "message exceeds 16MB";
    return false;
  }
  std::lock_guard<std::recursive_mutex> lock(impl_->io_mu);
  const auto deadline = detail::Clock::now() + std::chrono::milliseconds(30000);
  if (impl_->SendFrame(0x2, bytes, deadline) != 0) {
    if (error) *error = "send failed";
    impl_->open = false;
    return false;
  }
  return true;
}

bool WebSocket::Recv(uint32_t timeout_ms, WsMessage* out, std::string* error) {
  Impl::Access io(*impl_, false);
  if (!impl_->transport.policy ||
      impl_->transport.policy->Check(impl_->transport.local_peer) != NetError::kNone) {
    if (error) *error = "PermissionDenied/Cancelled";
    return false;
  }

  if (error) error->clear();
  if (!impl_->open) {
    if (error) *error = "not connected";
    return false;
  }
  struct Guard {
    Impl& p;
    bool keep = false;
    ~Guard() {
      if (!keep) {
        p.open = false;
        p.transport.Reset();
      }
    }
  } guard{*impl_};
  const auto deadline = detail::Clock::now() + std::chrono::milliseconds(timeout_ms);
  NetError err = NetError::kNone;
  std::string detail_msg;

  for (;;) {
    std::string hdr;
    if (!impl_->reader->ReadExact(deadline, 2, &hdr, &err, &detail_msg)) {
      if (err == NetError::kTimeout && hdr.empty())
        guard.keep = true;  // only a frame-boundary timeout is resumable
      if (err == NetError::kIoError && detail_msg == "connection closed mid-body") {
        if (error) *error = "abnormal WebSocket EOF (no close frame)";
        return false;
      }
      if (error) *error = std::string(NetErrorName(err)) + ": " + detail_msg;
      return false;
    }
    const uint8_t b0 = static_cast<uint8_t>(hdr[0]);
    const uint8_t b1 = static_cast<uint8_t>(hdr[1]);
    const bool fin = (b0 & 0x80) != 0;
    const uint8_t opcode = b0 & 0x0F;
    const bool masked = (b1 & 0x80) != 0;  // RFC 6455: server frames MUST NOT be masked
    if (masked || (b0 & 0x70)) {
      if (error) *error = "masked/reserved server frame";
      impl_->open = false;
      return false;
    }
    uint64_t plen = b1 & 0x7F;
    if (plen == 126) {
      std::string ext;
      if (!impl_->reader->ReadExact(deadline, 2, &ext, &err, &detail_msg)) {
        if (error) *error = "truncated extended length";
        return false;
      }
      plen = (static_cast<uint64_t>(static_cast<unsigned char>(ext[0])) << 8) |
             static_cast<unsigned char>(ext[1]);
    } else if (plen == 127) {
      std::string ext;
      if (!impl_->reader->ReadExact(deadline, 8, &ext, &err, &detail_msg)) {
        if (error) *error = "truncated extended length";
        return false;
      }
      plen = 0;
      for (int i = 0; i < 8; ++i) plen = (plen << 8) | static_cast<unsigned char>(ext[i]);
    }
    if (((b1 & 127) == 126 && plen < 126) || ((b1 & 127) == 127 && plen <= 65535)) {
      if (error) *error = "nonminimal frame length";
      return false;
    }
    if (plen > kMaxFrame) {
      if (error) *error = "frame exceeds 16MB";
      return false;
    }
    unsigned char mask[4] = {};
    if (masked) {
      std::string m;
      if (!impl_->reader->ReadExact(deadline, 4, &m, &err, &detail_msg)) {
        if (error) *error = "truncated mask";
        return false;
      }
      std::memcpy(mask, m.data(), 4);
    }
    std::string payload;
    if (plen > 0) {
      if (!impl_->reader->ReadExact(deadline, static_cast<size_t>(plen), &payload, &err,
                                    &detail_msg)) {
        if (error) *error = "truncated payload";
        return false;
      }
      if (masked)
        for (size_t i = 0; i < payload.size(); ++i) payload[i] ^= mask[i & 3];
    }

    const bool is_control = (opcode & 0x8) != 0;
    if (is_control) {
      if (plen > 125) {
        if (error) *error = "oversized control frame";
        return false;
      }
      if (!fin) {
        if (error) *error = "fragmented control frame (protocol violation)";
        return false;
      }
      if (opcode == 0x9) {  // ping → pong بنفس الحمولة
        std::lock_guard<std::recursive_mutex> lock(impl_->io_mu);
        impl_->SendFrame(0xA, payload, deadline);
        continue;
      }
      if (opcode == 0xA) continue;  // pong — يُتجاهل صامتًا
      if (opcode == 0x8) {          // close
        if (payload.size() == 1) {
          if (error) *error = "invalid close payload";
          return false;
        }
        if (payload.size() >= 2) {
          auto code = (static_cast<unsigned char>(payload[0]) << 8) |
                      static_cast<unsigned char>(payload[1]);
          if (code < 1000 || code >= 5000 || code == 1004 || code == 1005 || code == 1006 ||
              (code >= 1016 && code < 3000) || !Utf8(payload.substr(2))) {
            if (error) *error = "invalid close code/reason";
            return false;
          }
        }
        if (!impl_->close_sent) {
          std::lock_guard<std::recursive_mutex> lock(impl_->io_mu);
          const auto cdl = detail::Clock::now() + std::chrono::milliseconds(2000);
          impl_->SendFrame(0x8, payload.substr(0, 125), cdl);  // إغلاق متبادل بأفضل جهد
          impl_->close_sent = true;
        }
        impl_->open = false;
        if (out) {
          out->opcode = WsOpcode::kClose;
          out->payload = std::move(payload);
        }
        guard.keep = true;
        return true;
      }
      if (error) *error = "unknown control opcode";
      return false;
    }

    // إطار بيانات: معالجة التجزئة
    if (opcode == 0x0) {  // continuation
      if (!impl_->fragmenting) {
        if (error) *error = "continuation without start (protocol violation)";
        return false;
      }
      if (payload.size() > kMaxFrame - impl_->frag_payload.size()) {
        if (error) *error = "reassembled message exceeds 16MB";
        return false;
      }
      impl_->frag_payload += payload;
      if (impl_->frag_payload.size() > kMaxFrame) {
        if (error) *error = "reassembled message exceeds 16MB";
        return false;
      }
      if (fin) {
        if (impl_->frag_opcode == 1 && !Utf8(impl_->frag_payload)) {
          if (error) *error = "invalid text UTF-8";
          return false;
        }
        if (out) {
          out->opcode = (impl_->frag_opcode == 0x1) ? WsOpcode::kText : WsOpcode::kBinary;
          out->payload = std::move(impl_->frag_payload);
        }
        impl_->frag_payload.clear();
        impl_->fragmenting = false;
        guard.keep = true;
        return true;
      }
      continue;
    }
    if (opcode == 0x1 || opcode == 0x2) {
      if (impl_->fragmenting) {
        if (error) *error = "data frame during fragmentation";
        return false;
      }
      if (fin) {
        if (opcode == 1 && !Utf8(payload)) {
          if (error) *error = "invalid text UTF-8";
          return false;
        }
        if (out) {
          out->opcode = (opcode == 0x1) ? WsOpcode::kText : WsOpcode::kBinary;
          out->payload = std::move(payload);
        }
        guard.keep = true;
        return true;
      }
      impl_->fragmenting = true;
      impl_->frag_opcode = opcode;
      impl_->frag_payload = std::move(payload);
      continue;
    }
    if (error) *error = "unknown opcode " + std::to_string(opcode);
    return false;
  }
}

void WebSocket::Close() {
  if (!impl_) return;
  Impl::Access io(*impl_, true);
  if (impl_->open && !impl_->close_sent) {
    std::lock_guard<std::recursive_mutex> lock(impl_->io_mu);
    const auto deadline = detail::Clock::now() + std::chrono::milliseconds(2000);
    const std::string code("\x03\xE8", 2);  // 1000 = normal closure (big-endian)
    impl_->SendFrame(0x8, code, deadline);
    impl_->close_sent = true;
  }
  if (impl_->transport.fd >= 0) ::shutdown(impl_->transport.fd, SHUT_RDWR);
  impl_->open = false;
}

bool WebSocket::IsOpen() const {
  if (!impl_) return false;
  Impl::Access io(*impl_, true);
  return impl_->open;
}

}  // namespace ultra::net
