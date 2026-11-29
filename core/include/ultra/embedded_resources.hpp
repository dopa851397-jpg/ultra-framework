// ultra_embedded_blob — واجهة الموارد المضمّنة (يُولّدها Native Packaging System).
//
// العقد: عند بناء Single Executable/Adaptive Package يولّد uboot الملف
// `ultra_embedded_resources_blob.cpp` يعرّف الرموز الأربعة التالية (تعريفات قوية
// تتعارض deliberate مع weak defaults في ultra_core — لا حاجة لـ #ifdef):
//   g_ultra_embedded_entries       : مؤشر إلى مصفوفة Entries (offset/size داخل blob)
//   g_ultra_embedded_entries_count : عدد المداخل
//   g_ultra_embedded_blob          : مؤشر إلى بايتات الـ blob
//   g_ultra_embedded_blob_size     : حجم الـ blob
// في البناء العادي (بدون حزمة) تبقى القيم الصفرية/nullptr → لا موارد، لا تضليل.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ultra {

struct EmbeddedResourceEntry {
  const char* name;  // مسار نسبي posix مثل "app.js" أو "icu/icudtl.dat"
  uint64_t offset;   // بايتات من بداية blob
  uint64_t size;     // حجم البايتات
};

// آلية التسجيل: المولّد (wrapper) يستدعي RegisterEmbeddedResources من بانيّ ساكن —
// لا weak symbols ولا تخمين interposition (كان -fvisibility=hidden في ultra_core
// يجعل تعريفات weak قابلة للطيّ إلى القيمة الصفرية أثناء الترجمة). بدون تغليف:
// لا أحد يسجل شيئًا → EmbeddedResourceCount()==0 ويُعاد false — كما كان.
void RegisterEmbeddedResources(const EmbeddedResourceEntry* entries, size_t entries_count,
                               const uint8_t* blob, size_t blob_size);

struct EmbeddedResourceView {
  const char* name = nullptr;
  const uint8_t* data = nullptr;  // داخل g_ultra_embedded_blob — صالح لعمر العملية
  size_t size = 0;
};

// عدد الموارد المضمّنة (0 إذا كانت الحزمة بدون blob).
size_t EmbeddedResourceCount();
// يرجع false إذا لم يوجد الاسم أو لا توجد حزمة مضمّنة.
bool EmbeddedResourceBytes(const char* name, const uint8_t** out_data, size_t* out_size);
bool FindEmbeddedResource(const char* name, EmbeddedResourceView* out);
// كل الأسماء (للاكتشاف/التصحيح). فارغة إن لم تُحزَّم الموارد.
std::vector<std::string> EmbeddedResourceNames();

}  // namespace ultra
