// نقل داخلي: TCP (غير حاجب + poll) و TLS اختياري عبر OpenSSL (مكتبة النظام).
// لا تُخترَع أي خوارزمية تشفير: كل الاعتماد على libssl/libcrypto للتوقيع/التحقق/التشفير.
#pragma once

#include "ultra/net/net.hpp"

#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>

#include <chrono>
#include <string>
#include <vector>

namespace ultra::net::detail {

using Clock = std::chrono::steady_clock;

struct Transport {
  std::shared_ptr<const NetworkPolicy> policy;
  bool local_peer = false;
  int fd = -1;
  SSL_CTX* ctx = nullptr;  // مملوك هنا (null للنقل الصريح)
  SSL* ssl = nullptr;      // مملوك هنا

  ~Transport() { Reset(); }
  void Reset() {
    if (ssl) {
      SSL_free(ssl);
      ssl = nullptr;
    }
    if (ctx) {
      SSL_CTX_free(ctx);
      ctx = nullptr;
    }
    if (fd >= 0) {
      ::close(fd);
      fd = -1;
    }
  }
  Transport(const Transport&) = delete;
  Transport& operator=(const Transport&) = delete;
  Transport() = default;
};

bool IsTlsScheme(const std::string& scheme);  // https | wss

uint64_t RemainingMs(const Clock::time_point& deadline);

// اتصال كامل (DNS + TCP غير حاجب + TLS اختياري مع تحقق صارم من الشهادة).
// extra_ca_file: ملف PEM يُضاف إلى ثقة النظام (فارغ = ثقة النظام فقط).
bool ConnectTransport(const Url& url, uint32_t timeout_ms, const std::string& extra_ca_file,
                      Transport* out, NetError* err, std::string* detail,
                      std::shared_ptr<const NetworkPolicy> policy);

enum class IoStatus { kOk, kEof, kTimeout, kError };

// قراءة خام (بدون فك TLS صريح — داخلي). ترجع بايتات مقروءة (>0)، 0 عند EOF النظيف، -1 خطأ، -2 مهلة.
ssize_t ReadSome(Transport* t, void* buf, size_t n, const Clock::time_point& deadline);
// كتابة كاملة للبيانات (تتبع WANT_WRITE داخليًا). 0 نجاح، -1 خطأ، -2 مهلة.
int WriteAll(Transport* t, const void* data, size_t n, const Clock::time_point& deadline);
// قارئ ذو مخزن مؤقت: يستوعب البايتات الزائدة عن المحدّد/الطول المطلوب ويسلّمها للقراءات اللاحقة.
// بدونه تُفقد بايتات الجسم/الإطار عند وصولها مع الترويسات في قطعة واحدة (خطأ حقيقي شائع).
class SocketReader {
 public:
  explicit SocketReader(Transport* t) : t_(t) {}
  // يملأ out بكل البايتات حتى نهاية delim (شاملةً). false عند خطأ/مهلة/تجاوز الحد.
  bool ReadUntil(const Clock::time_point& deadline, const std::string& delim, size_t max_bytes,
                 std::string* out, NetError* err, std::string* detail);
  // يقرأ n بايت بالضبط (من المخزن ثم من المقبس).
  bool ReadExact(const Clock::time_point& deadline, size_t n, std::string* out, NetError* err,
                 std::string* detail);
  // يقرأ حتى EOF النظيف بحد أقصى max_bytes (للأجسام بلا Content-Length / بلا chunked).
  bool ReadToEof(const Clock::time_point& deadline, size_t max_bytes, std::string* out,
                 NetError* err, std::string* detail);
  size_t PendingBytes() const { return pending_.size(); }

 private:
  Transport* t_;
  std::string pending_;
};

}  // namespace ultra::net::detail
