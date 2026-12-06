// ultra::net — Ultra Networking Runtime: DNS حقيقي (getaddrinfo)، TCP/TLS حقيقي عبر OpenSSL
// (مكتبة النظام، لا خوارزميات تشفير خاصة)، HTTP/1.1، WebSocket (RFC 6455).
// الضمانات المُعلنة بصراحة:
//   * التحقق من شهادة TLS مُفعّل افتراضيًا (CA store النظام + SNI + مطابقة اسم المضيف).
//   * HTTP/1.1 فقط؛ لا HTTP/2، لا HTTP/3، لا keep-alive (نعرض Connection: close).
//   * Redirects: ≤ 5، 301/302/303 → GET (بما فيها إعادة التوجيه لأي جسم)، 307/308 تحافظ على الدالة
//   والجسم.
//   * المهلات: واحدة للاتصال/TLS/القراءة؛ getaddrinfo حاجب ولا يضمن مهلة قصوى.
//   * حد أقصى للجسم 64 MB (يُرفض صراحة أكبر)، حد أقصى للترويسات 64 KB.
//   * بلا كوكيز، بلا HTTP proxy تلقائي (لا يقرأ http_proxy) — سلوك مقصود ومعلن.
//   * الكتابة على مقبس مغلق تعيد kIoError (EPIPE) — لا SIGPIPE داخل ULtra net؛ تطبيقات Ultra
//     حجب SIGPIPE محلي لخيط النقل، بلا تغيير معالج الإشارة العام للتطبيق.
// هذا ليس بديلًا عن مراجعة أمنية لبروتوكولات TLS — إنه عميل صادق يوثّق حدوده.
#pragma once

#include <cstdint>
#include <functional>
#include "ultra/permissions.hpp"
#include <memory>
#include <string>
#include <vector>

namespace ultra::net {

// رموز الأخطاء — كل فشل حقيقي يُبلَّغ؛ لا توجد نجاحات وهمية.
enum class NetError {
  kNone = 0,
  kInvalidUrl,       // تعذر تحليل الرابط (مخطط غير مدعوم أو مكوّن فاسد)
  kDnsError,         // getaddrinfo فشل (nxdomain / لا شبكة / …)
  kConnectError,     // TCP connect refused/مسار غير قابل للوصول
  kTlsError,         // مصافحة TLS فشلت (protocol/cipher/cert chain غير مكتمل)
  kCertVerifyError,  // الشهادة لم تجتز التحقق (توقيع/سلسلة/انتهاء/اسم مضيف)
  kTimeout,          // تجاوزت المهلة الشاملة
  kHttpError,        // بروتوكول HTTP فاسد (حالة بلا بادئة HTTP/، chunked فاسد، …)
  kTooLarge,         // جسم/ترويسات تجاوزت الحد
  kIoError,          // قراءة/كتابة فاشلة
  kRedirectLoop,     // أكثر من 5 إعادات توجيه
  kPermissionDenied,
  kCancelled,
  kCors,  // مرفوض بسياسة CORS (preflight فاشل أو ACAO/ACAC غير مطابق) — يُولَّد من طبقة التطبيق
};
const char* NetErrorName(NetError e);

// Deny by default; copied PermissionPolicy handles retain live revocation state.
// Freeze this configuration before sharing; mutate grants through PermissionPolicy, not
// required/cancelled.
struct NetworkPolicy {
  ultra::PermissionPolicy permissions;
  std::vector<ultra::Permission> required;  // optional per-request additional live capabilities
  std::function<bool()> cancelled;          // thread-safe, must not call socket/JS APIs
  NetError Check(bool local_peer = false) const;
};
// Conservative public-address classification, including IPv4-mapped IPv6.
// Invalid/unrecognized addresses are local/restricted, never assumed public.
bool IsLocalAddress(const std::string& numeric_address);

struct Url {
  std::string scheme;      // http | https | ws | wss (أحرف صغيرة)
  std::string host;        // دون أقواس لـ IPv6 (يُخزَّن بصيغته داخل الأقواس في الأصل)
  uint16_t port = 0;       // بعد التطبيق الافتراضي (80/443/…)
  std::string path = "/";  // path?query — المسار مع الاستعلام
  std::string fragment;    // لا يُرسل للخادم أبدًا (يُجرد)
  std::string userinfo;    // "user:pass" إن وُجدت (تُرسَل كـ Authorization Basic فقط عند الطلب)
  std::string raw;
};
// تحليل URL مطلق — false + رسالة صراحة عند الفشل. يرفض: مخططات غير مدعومة، مضيف فارغ،
// منفذ خارج النطاق، رابط بلا host للأنواع الخاصة.
bool ParseUrl(const std::string& input, Url* out, std::string* error);

// DNS — نتيجة حقيقية عبر محلل النظام. ترجع العناوين كنصوص (IPv4/IPv6).
struct DnsResult {
  bool ok = false;
  std::vector<std::string> addresses;
  std::string error;
};
DnsResult ResolveHost(const std::string& hostname,
                      std::shared_ptr<const NetworkPolicy> policy = {});

enum class HttpMethod { kGet, kHead, kPost, kPut, kPatch, kDelete, kOptions };
const char* HttpMethodName(HttpMethod m);
bool ParseHttpMethod(const std::string& s, HttpMethod* out);  // حساس للحجم كالمعتاد (كما تُخزَّن)

struct HttpResponse {
  bool transport_ok = false;  // وصل رد HTTP كامل (حتى مع status ≥ 400 — هذا ليس خطأ نقل)
  NetError error = NetError::kNone;
  std::string error_detail;
  uint16_t status = 0;  // 0 إن لم يصل أي رد
  std::string status_text;
  std::vector<std::pair<std::string, std::string>> headers;  // الأسماء بحروف صغيرة
  std::string body;                                          // بايتات خام (قد تحمل \0)
  std::string final_url;                                     // بعد إعادات التوجيه
  uint32_t redirects = 0;
};

struct HttpRequest {
  std::shared_ptr<const NetworkPolicy> policy;  // null denies, never a privileged bypass
  bool follow_redirects = true;
  HttpMethod method = HttpMethod::kGet;
  std::string url;  // مطلق؛ ws/wss مرفوضة هنا
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;             // بايتات خام
  uint32_t timeout_ms = 30000;  // مهلة شاملة
  uint32_t max_redirects = 5;
  // للتحقق في بيئة الاختبار: ملف CA إضافي يُضاف إلى ثقة النظام (PEM). فارغ = ثقة النظام فقط.
  std::string extra_ca_file;
};

// عميل HTTP — ينفّذ الاتصال/TLS/المصافحة/إعادة التوجيه داخليًا.
HttpResponse ExecuteRequest(const HttpRequest& req);
bool ValidHeader(const std::string& name, const std::string& value);
bool ParseResponseHead(const std::string& bytes, HttpResponse* out, std::string* error);
bool ResolveRedirect(const Url& base, const std::string& location, Url* out, std::string* error);
bool PrepareRedirect(HttpRequest* request, const Url& base, const Url& next, uint16_t status,
                     std::string* error);

// WebSocket (RFC 6455) — العميل فقط. ws:// صريح، wss:// عبر TLS حقيقي.
enum class WsError {
  kNone = 0,
  kConnectFailed,
  kHandshakeFailed,  // رد غير 101 أو Sec-WebSocket-Accept غير مطابق
  kProtocolError,
  kTimeout,
  kClosed,
  kIoError,
};
const char* WsErrorName(WsError e);

enum class WsOpcode { kText = 0x1, kBinary = 0x2, kClose = 0x8, kPing = 0x9, kPong = 0xA };

struct WsMessage {
  WsOpcode opcode = WsOpcode::kText;
  std::string payload;  // بايتات خام
};

class WebSocket {
 public:
  WebSocket();
  ~WebSocket();
  WebSocket(const WebSocket&) = delete;
  WebSocket& operator=(const WebSocket&) = delete;

  // الاتصال + المصافحة (متزامن). false + error صريح عند الفشل.
  // extra_ca_file: ملف PEM يُضاف لثقة النظام في wss:// (فارغ = ثقة النظام فقط).
  bool Connect(const std::string& url, uint32_t timeout_ms, std::string* error,
               const std::string& extra_ca_file = "",
               std::shared_ptr<const NetworkPolicy> policy = {}, const std::string& origin = "");
  bool SendText(const std::string& text, std::string* error);
  bool SendBinary(const std::string& bytes, std::string* error);
  // استقبال رسالة بيانات (يتخطى ping/pong داخليًا مع رد pong تلقائي).
  // false + error؛ close frame → opcode=kClose و kClosed في error؟ لا: يعيد true مع opcode=kClose.
  bool Recv(uint32_t timeout_ms, WsMessage* out, std::string* error);
  // إغلاق منظَّم: يرسل close frame ويغلق المقبس.
  void Close();
  bool IsOpen() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ultra::net
