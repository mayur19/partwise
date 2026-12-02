// pw-conform: random queries, engine against reference.
//
//   pw-conform [--scale 0.001] [--seed 1] [--queries 2000] [--catalog FILE] [--report reports/conformance.json]
//
// A query passes only when the engine's canonical output is byte-identical
// to the reference resolver's, including errors.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>

#include "args.h"
#include "pw/engine.h"
#include "pw/gen.h"
#include "pw/json.h"

int main(int argc, char** argv) {
  pw::tools::Args args(argc, argv);
  pw::GenConfig cfg;
  cfg.scale = args.num("scale", 0.001);
  cfg.seed = static_cast<uint64_t>(args.num("seed", 1));
  const size_t n = static_cast<size_t>(args.num("queries", 2000));
  const std::string report = args.str("report", "reports/conformance.json");

  pw::Catalog cat;
  try {
    if (args.has("catalog")) {
      cat = pw::read_catalog(args.str("catalog"));
      cfg.seed = cat.meta.seed;
      cfg.scale = cat.meta.scale;
    } else {
      cat = pw::generate(cfg);
    }
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pw-conform: %s\n", e.what());
    return 1;
  }
  const auto queries = pw::generate_queries(cfg, pw::make_layout(cfg), n, static_cast<uint64_t>(args.num("qseed", 1)));
  std::printf("catalogue: %zu parts, %zu lines, %zu supersessions; %zu queries\n", cat.parts.size(), cat.lines.size(),
              cat.supersessions.size(), queries.size());

  pw::Engine engine(pw::EngineOptions{});
  std::string load_error;
  try {
    engine.load(cat);
  } catch (const std::exception& e) {
    load_error = e.what();
  }

  pw::ReferenceResolver ref(cat);
  size_t pass = 0, ref_errors = 0;
  std::map<std::string, size_t> reasons;
  std::vector<std::string> examples;
  double ref_ms = 0, eng_ms = 0;
  for (size_t i = 0; i < queries.size(); ++i) {
    auto t0 = std::chrono::steady_clock::now();
    pw::Result want = ref.resolve(queries[i]);
    auto t1 = std::chrono::steady_clock::now();
    ref_ms += std::chrono::duration<double, std::milli>(t1 - t0).count();
    if (!want.ok()) ++ref_errors;
    std::string why;
    if (!load_error.empty()) {
      why = load_error;
    } else {
      try {
        pw::Result got = engine.resolve(queries[i]);
        eng_ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count();
        if (pw::canonical(got) == pw::canonical(want)) {
          ++pass;
          continue;
        }
        why = "output differs from reference";
      } catch (const std::exception& e) {
        why = e.what();
      }
    }
    ++reasons[why];
    if (examples.size() < 5) examples.push_back(pw::describe(queries[i]) + ": " + why);
  }

  std::printf("conformance: %zu/%zu pass\n", pass, queries.size());
  for (const auto& [why, count] : reasons) std::printf("  %6zu  %s\n", count, why.c_str());
  std::printf("reference: %.2f ms per query, %zu queries answered with an error code\n",
              queries.empty() ? 0.0 : ref_ms / queries.size(), ref_errors);

  std::filesystem::create_directories(std::filesystem::path(report).parent_path());
  std::ofstream out(report);
  out << "{\n  \"scale\": " << cfg.scale << ",\n  \"seed\": " << cfg.seed << ",\n  \"queries\": " << queries.size()
      << ",\n  \"pass\": " << pass << ",\n  \"examples\": [";
  for (size_t i = 0; i < examples.size(); ++i) out << (i ? ", " : "") << pw::json::quote(examples[i]);
  out << "]\n}\n";
  (void)eng_ms;
  return 0;
}
