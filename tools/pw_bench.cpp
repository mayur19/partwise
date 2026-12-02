// pw-bench: measure every budget in bench/budgets.json.
//
//   pw-bench --catalog data/full.pwc [--budgets bench/budgets.json] [--measure-gen]
//
// --measure-gen also times the generator (informational, not a budget).
//
// Each budget ends up MET, MISSED, NOT ELIGIBLE (measured, but not at full
// scale) or BLOCKED (the code it needs is not written yet).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <thread>

#include "args.h"
#include "pw/engine.h"
#include "pw/gen.h"
#include "pw/json.h"

namespace {

struct Outcome {
  std::string status;
  std::string measured;
};

double percentile(std::vector<double> v, double p) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  size_t idx = static_cast<size_t>(p * static_cast<double>(v.size() - 1) + 0.5);
  return v[std::min(idx, v.size() - 1)];
}

std::string judge(const pw::json::Value& b, double value, bool eligible) {
  bool ok = b.has("max") ? value <= b["max"].num : value >= b["min"].num;
  if (!eligible) return "NOT ELIGIBLE";
  return ok ? "MET" : "MISSED";
}

}  // namespace

int main(int argc, char** argv) {
  pw::tools::Args args(argc, argv);
  pw::json::Value budgets;
  try {
    budgets = pw::json::parse_file(args.str("budgets", "bench/budgets.json"));
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pw-bench: %s\n", e.what());
    return 1;
  }
  const std::string catalog = args.str("catalog");
  pw::CatalogMeta meta;
  if (!catalog.empty()) {
    try {
      meta = pw::read_catalog(catalog).meta;
    } catch (const std::exception& e) {
      std::fprintf(stderr, "pw-bench: %s\n", e.what());
      return 1;
    }
  }
  const double full = budgets["scale"].number_or(1.0);
  const bool eligible = !catalog.empty() && meta.scale >= full;
  std::printf("catalogue: %s (scale %g)%s\n", catalog.empty() ? "none" : catalog.c_str(), meta.scale,
              eligible ? "" : "  -> results are NOT ELIGIBLE");
  std::printf("machine:   %u hardware threads (budgets assume %s)\n\n", std::thread::hardware_concurrency(),
              budgets["machine"].string_or("?").c_str());

  // Everything except G01 needs the engine. Try to open it once.
  std::string engine_blocked;
  pw::Engine engine(pw::EngineOptions{});
  try {
    if (catalog.empty()) throw std::runtime_error("no --catalog given");
    engine.open(catalog);
  } catch (const pw::NotImplemented& e) {
    engine_blocked = e.task();
  } catch (const std::exception& e) {
    engine_blocked = e.what();
  }

  size_t met = 0, total = 0;
  for (const pw::json::Value& b : budgets["budgets"].arr) {
    ++total;
    const std::string id = b["id"].string_or("?");
    const std::string limit = b.has("max") ? "<= " + std::to_string(static_cast<long long>(b["max"].num))
                                           : ">= " + std::to_string(static_cast<long long>(b["min"].num));
    Outcome o;
    if (!engine_blocked.empty()) {
      o = {"BLOCKED", engine_blocked};
    } else {
      // The measuring loops for each budget arrive with the engine (PW-905).
      o = {"BLOCKED", "PW-905"};
    }
    if (o.status == "MET") ++met;
    std::printf("%-4s %-58s %-10s %-13s %s\n", id.c_str(), b["name"].string_or("").c_str(),
                (limit + " " + b["metric"].string_or("")).c_str(), o.status.c_str(), o.measured.c_str());
  }
  std::printf("\nbudgets met: %zu/%zu\n", met, total);

  if (args.has("measure-gen")) {
    // Not a budget, just a sanity number for the data pipeline.
    pw::GenConfig cfg{meta.seed ? meta.seed : 1, meta.scale > 0 ? meta.scale : 0.01};
    std::string tmp = (std::filesystem::temp_directory_path() / "pw-bench-gen.pwc").string();
    auto t0 = std::chrono::steady_clock::now();
    pw::generate_to_file(cfg, tmp);
    double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::filesystem::remove(tmp);
    std::printf("generator: %.1f s at scale %g\n", s, cfg.scale);
  }
  (void)percentile;  // both used by the measuring loops (PW-905)
  (void)judge;
  return 0;
}
