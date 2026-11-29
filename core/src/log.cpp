#include "ultra/log.hpp"
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <unistd.h>
#include <atomic>

namespace ultra {
namespace { std::mutex g_log_mu; std::atomic<int> g_level{1}; }  // Info

void SetLogLevel(LogLevel level) { g_level.store(static_cast<int>(level)); }
LogLevel GetLogLevel() { return static_cast<LogLevel>(g_level.load()); }

void Log(LogLevel level, std::string_view category, const char* fmt, ...) {
  if (static_cast<int>(level) < g_level.load()) return;
  static const char* kNames[] = {"DBG", "INF", "WRN", "ERR"};
  static const char* kColors[] = {"\033[90m", "\033[36m", "\033[33m", "\033[31m"};
  const bool color = isatty(fileno(stderr)) != 0;
  char msg[1024];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);
  std::lock_guard<std::mutex> lock(g_log_mu);
  const int idx = static_cast<int>(level);
  if (color) {
    std::fprintf(stderr, "%s[%s %.*s] %s\033[0m\n", kColors[idx], kNames[idx],
                 static_cast<int>(category.size()), category.data(), msg);
  } else {
    std::fprintf(stderr, "[%s %.*s] %s\n", kNames[idx],
                 static_cast<int>(category.size()), category.data(), msg);
  }
}
}  // namespace ultra
