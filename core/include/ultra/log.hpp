// Ultra Framework — leveled, categorized logging (thread-safe, lock-minimal)
#pragma once
#include <string>
#include <string_view>
namespace ultra {

enum class LogLevel : int { Debug = 0, Info = 1, Warn = 2, Error = 3 };

void SetLogLevel(LogLevel level);   // default: Info
LogLevel GetLogLevel();

// Real formatting (no iostreams in hot path). Safe from signal handlers is NOT
// guaranteed; handlers should only set flags.
void Log(LogLevel level, std::string_view category, const char* fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;

#define ULTRA_LOG_DEBUG(cat, ...) ::ultra::Log(::ultra::LogLevel::Debug, cat, __VA_ARGS__)
#define ULTRA_LOG_INFO(cat, ...)  ::ultra::Log(::ultra::LogLevel::Info,  cat, __VA_ARGS__)
#define ULTRA_LOG_WARN(cat, ...)  ::ultra::Log(::ultra::LogLevel::Warn,  cat, __VA_ARGS__)
#define ULTRA_LOG_ERROR(cat, ...) ::ultra::Log(::ultra::LogLevel::Error, cat, __VA_ARGS__)

}  // namespace ultra
