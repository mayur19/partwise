// pw-gen: write a generated catalogue to disk.
//
//   pw-gen --scale 1 --seed 1 --out data/full.pwc
#include <chrono>
#include <cstdio>

#include "args.h"
#include "pw/gen.h"

int main(int argc, char** argv) {
  pw::tools::Args args(argc, argv);
  if (args.has("help") || !args.has("out")) {
    std::puts("usage: pw-gen --out FILE [--scale 0.001] [--seed 1] [--layout]");
    return args.has("help") ? 0 : 2;
  }
  pw::GenConfig cfg;
  cfg.scale = args.num("scale", 0.001);
  cfg.seed = static_cast<uint64_t>(args.num("seed", 1));
  const pw::Layout lay = pw::make_layout(cfg);
  std::printf("layout: %u parts, %u assemblies, %u components\n", lay.parts, lay.assemblies, lay.components);
  if (args.has("layout")) {
    for (int L = 0; L < pw::kLevels; ++L) std::printf("  level %2d: %u assemblies\n", L, lay.level_count[L]);
  }

  auto t0 = std::chrono::steady_clock::now();
  try {
    pw::GenStats st = pw::generate_to_file(cfg, args.str("out"), [](uint64_t done, uint64_t total) {
      std::fprintf(stderr, "\r  assemblies %llu / %llu", static_cast<unsigned long long>(done),
                   static_cast<unsigned long long>(total));
    });
    double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::fprintf(stderr, "\n");
    std::printf("wrote %s: %llu parts, %llu lines (%llu serial, %llu alternates, %llu overlapping), %llu supersessions in %.1f s\n",
                args.str("out").c_str(), static_cast<unsigned long long>(st.parts),
                static_cast<unsigned long long>(st.lines), static_cast<unsigned long long>(st.serial_lines),
                static_cast<unsigned long long>(st.alternate_lines),
                static_cast<unsigned long long>(st.overlapping_versions),
                static_cast<unsigned long long>(st.supersessions), secs);
  } catch (const std::exception& e) {
    std::fprintf(stderr, "pw-gen: %s\n", e.what());
    return 1;
  }
  return 0;
}
