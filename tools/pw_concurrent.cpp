// pw-concurrent: commits and queries at the same time, checked against the
// reference at each read's snapshot.
//
//   pw-concurrent [--only C03] [--store engine|locked-reference]
//
// The locked-reference store exists to prove the harness and checker work;
// only the engine store counts towards the bar.
#include <chrono>
#include <cstdio>

#include "args.h"
#include "pw/harness.h"

int main(int argc, char** argv) {
  pw::tools::Args args(argc, argv);
  const std::string only = args.str("only");
  const std::string kind = args.str("store", "engine");
  size_t pass = 0, total = 0;
  for (const pw::Scenario& s : pw::scenarios()) {
    if (!only.empty() && s.name.rfind(only, 0) != 0) continue;
    ++total;
    auto t0 = std::chrono::steady_clock::now();
    std::string verdict;
    try {
      pw::ScenarioInput in = pw::build_input(s);
      pw::RunLog log;
      if (kind == "locked-reference") {
        pw::LockedReferenceStore store;
        log = pw::run_scenario(store, s, in);
      } else {
        pw::EngineStore store(pw::EngineOptions{});
        log = pw::run_scenario(store, s, in);
      }
      pw::CheckReport rep = pw::check_run(in, log);
      if (rep.passed) {
        ++pass;
        verdict = "PASS (" + std::to_string(rep.reads_checked) + " reads checked)";
      } else {
        verdict = "FAIL " + std::to_string(rep.mismatches) + " mismatches: " + rep.detail;
      }
    } catch (const std::exception& e) {
      verdict = std::string("FAIL ") + e.what();
    }
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("%-36s w=%-2u r=%-3u %6.1fs  %s\n", s.name.c_str(), s.writers, s.readers, secs, verdict.c_str());
  }
  std::printf("concurrency (%s): %zu/%zu scenarios pass\n", kind.c_str(), pass, total);
  return 0;
}
