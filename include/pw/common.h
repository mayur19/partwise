// Shared types, errors and small helpers used across Partwise.
#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace pw {

using PartId = uint32_t;
using LineId = uint32_t;
using Day = int32_t;     // days since 2000-01-01
using Serial = uint32_t;

constexpr Day kForever = INT32_MAX;
constexpr Serial kSerialAll = UINT32_MAX;  // hi bound meaning "every serial"
constexpr Serial kMaxSerial = 1000000;     // generated serial space is 1..kMaxSerial

// Thrown by code paths that exist only as a signature so far. The task id
// points at the entry in docs/TASKS.md that will fill it in.
class NotImplemented : public std::runtime_error {
 public:
  NotImplemented(const std::string& task, const std::string& what)
      : std::runtime_error("not implemented: " + what + " (" + task + ")"), task_(task) {}
  const std::string& task() const { return task_; }

 private:
  std::string task_;
};

// A domain error with a stable code (see SPEC §7).
class Error : public std::runtime_error {
 public:
  Error(const std::string& code, const std::string& msg)
      : std::runtime_error(code + ": " + msg), code_(code) {}
  const std::string& code() const { return code_; }

 private:
  std::string code_;
};

Day parse_date(const std::string& s);  // "YYYY-MM-DD", throws Error E_DATE
std::string format_date(Day d);        // "forever" for kForever

uint64_t fnv1a(const void* data, size_t len, uint64_t h = 1469598103934665603ULL);
uint64_t mix(uint64_t a, uint64_t b);

// splitmix64: small, fast, and identical on every platform.
struct Rng {
  uint64_t s;
  explicit Rng(uint64_t seed) : s(seed) {}
  uint64_t next() {
    uint64_t z = (s += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
  }
  uint64_t below(uint64_t n) { return n == 0 ? 0 : next() % n; }
  double unit() { return static_cast<double>(next() >> 11) * (1.0 / 9007199254740992.0); }
  bool chance(double p) { return unit() < p; }
};

}  // namespace pw
