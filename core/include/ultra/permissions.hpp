// Ultra — Security & Permissions (layer 9): سياسة صلاحيات صريحة لكل تطبيق.
// المبادئ: الرفض افتراضيًا (deny by default)؛ لا صلاحيات ضمنية؛ التفعيل صريح من التطبيق.
// الموافقة على مستوى المنصة ليست بديلًا عن موافقة المستخدم — هذه طبقة "هل يُسمح أصلًا".
// لا تفاعُل UI هنا (لا حوارات) — طبقة القرار المنطقي فقط؛ ربطها بوميض الموافقة
// مهمة طبقة Ultra Application Runtime عند بنائها لاحقًا (موثّق في docs/LAYERED-RUNTIME.md).
#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace ultra {

enum class Permission : uint8_t {
  kNetwork = 0,       // HTTP/HTTPS/DNS/WS/WSS — أي حركة شبكة تطبيقية
  kFileSystemRead,    // قراءة ملفات خارج حزمة التطبيق
  kNotifications,     // إشعارات النظام
  kClipboard,         // قراءة/كتابة الحافظة
  kCameraMic,         // كاميرا/ميكروفون
  kGeolocation,       // الموقع
  kGpu,               // مسارات GPU المباشرة (Vulkan ...)
  kLocalStorage,      // localStorage (تخزين تطبيقي محلي)
  kCookies,           // إرسال/حفظ ملفات تعريف الارتباط مع الطلبات الشبكية
  // امتداد الجولة الهندسية الحالية — مفاتيح معلنة فقط: لا توجد خدمات تنفذها بعد
  // (لا IndexedDB ولا نظام إشعارات ولا وصول مايكروفون في Ultra اليوم)؛ التصريح
  // المبكر يمكّن التطبيقات/المدير من تثبيت السياسة قبل ظهور الخدمات.
  kIndexedDb,         // IndexedDB — غير منفّذ بعد (لا خدمة)؛ الفرض عند إضافة الخدمة
  kFileSystemWrite,   // كتابة ملفات خارج حزمة التطبيق — غير منفّذ بعد
  kDownloads,         // تنزيلات يديرها التطبيق — غير منفّذ بعد
  kBackgroundTasks,   // مهام خلفية مجدولة — غير منفّذ بعد
  kWindowCreation,    // إنشاء نوافذ أصلية جديدة (window.open / multi-window) — غير منفّذ بعد
  kExternalUrlOpen,   // فتح روابط خارجية في متصفح النظام — غير منفّذ بعد
  kSystemApis,        // واجهات نظام عامة (طاقة/بلوتوث/…) — غير منفّذ بعد
  kCount
};

const char* PermissionName(Permission p);

// قيم افتراضية: كل شيء مرفوض إلا ما يختاره التطبيق صراحة.
// (لا نمنح kNetwork افتراضيًا — تطبيقات بلا شبكة لا تفتح مقابس؛ والتطبيقات التي
// تريد الشبكة تفعّلها بسطر واحد عبر Grant(kNetwork).)
class PermissionPolicy {
 public:
  PermissionPolicy();
  void Grant(Permission p);
  void Deny(Permission p);
  bool IsGranted(Permission p) const;
  // لقطة نصية للتقارير/التدقيق: "network=grant,notifications=deny,..."
  std::string Describe() const;

 private:
  std::array<bool, static_cast<size_t>(Permission::kCount)> granted_{};
};

}  // namespace ultra
