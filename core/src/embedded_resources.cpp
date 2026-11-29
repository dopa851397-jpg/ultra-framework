// ultra — سجل الموارد المضمّنة (بدون تغليف: فارغ دائمًا).
#include "ultra/embedded_resources.hpp"
#include <cstring>

namespace ultra {
namespace {
const EmbeddedResourceEntry* g_entries = nullptr;
size_t g_count = 0;
const uint8_t* g_blob = nullptr;
size_t g_blob_size = 0;
}  // namespace

void RegisterEmbeddedResources(const EmbeddedResourceEntry* entries, size_t entries_count,
                               const uint8_t* blob, size_t blob_size) {
  // تُستدعى مرة واحدة من بانيّ ساكن في التغليف؛ تجاهل التسجيل الثاني دفاعيًا.
  if (g_entries || !entries || !blob || entries_count == 0) return;
  g_entries = entries;
  g_count = entries_count;
  g_blob = blob;
  g_blob_size = blob_size;
}

size_t EmbeddedResourceCount() {
  return (g_blob && g_entries) ? g_count : 0;
}

bool FindEmbeddedResource(const char* name, EmbeddedResourceView* out) {
  if (out) { out->name = nullptr; out->data = nullptr; out->size = 0; }
  if (!name || !out) return false;
  if (!g_blob || !g_entries) return false;
  for (size_t i = 0; i < g_count; ++i) {
    const EmbeddedResourceEntry& e = g_entries[i];
    if (!e.name || std::strcmp(e.name, name) != 0) continue;
    if (e.offset + e.size > g_blob_size) return false;  // جدول تالف — ارفض بأمان
    out->name = e.name;
    out->data = g_blob + e.offset;
    out->size = static_cast<size_t>(e.size);
    return true;
  }
  return false;
}

bool EmbeddedResourceBytes(const char* name, const uint8_t** out_data, size_t* out_size) {
  EmbeddedResourceView v;
  if (!FindEmbeddedResource(name, &v)) return false;
  if (out_data) *out_data = v.data;
  if (out_size) *out_size = v.size;
  return true;
}

std::vector<std::string> EmbeddedResourceNames() {
  std::vector<std::string> names;
  if (!g_blob || !g_entries) return names;
  names.reserve(g_count);
  for (size_t i = 0; i < g_count; ++i) {
    if (g_entries[i].name) names.emplace_back(g_entries[i].name);
  }
  return names;
}

}  // namespace ultra
