#include <cstring>
#include <exception>

#include "test.h"

int main(int argc, char** argv) {
  const char* filter = argc > 1 ? argv[1] : nullptr;
  int ran = 0, failed_cases = 0;
  for (const auto& c : pwtest::registry()) {
    if (filter && !std::strstr(c.name, filter)) continue;
    int before = pwtest::failures();
    try {
      c.fn();
    } catch (const std::exception& e) {
      std::printf("    unexpected exception: %s\n", e.what());
      ++pwtest::failures();
    }
    bool ok = pwtest::failures() == before;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", c.name);
    ++ran;
    failed_cases += ok ? 0 : 1;
  }
  std::printf("\n%d tests, %d failed\n", ran, failed_cases);
  return failed_cases == 0 ? 0 : 1;
}
