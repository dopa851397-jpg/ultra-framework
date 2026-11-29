// Ultra Framework — time helpers
#pragma once
#include <chrono>
namespace ultra {
using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;
uint64_t MonotonicNs();
uint64_t MonotonicMs();
std::string NowIso8601();   // UTC, seconds precision
}  // namespace ultra
