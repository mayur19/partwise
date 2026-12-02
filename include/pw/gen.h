// Seeded catalogue, query and commit generators (SPEC §10).
//
// Scale 1.0 is the full benchmark size: 5,000,000 parts, about 50,000,000
// structure lines, 15 levels, serial effectivity across 1,000,000 serials.
// Everything is a pure function of (seed, scale), so two runs on any machine
// produce byte-identical catalogue files.
#pragma once

#include <array>
#include <functional>
#include <string>
#include <vector>

#include "pw/catalog.h"
#include "pw/resolve.h"

namespace pw {

constexpr int kLevels = 15;  // assembly levels 0..14; components sit below

struct GenConfig {
  uint64_t seed = 1;
  double scale = 0.001;
};

struct Layout {
  uint32_t parts = 0;
  uint32_t assemblies = 0;  // ids [0, assemblies)
  uint32_t components = 0;  // ids [assemblies, parts)
  std::array<uint32_t, kLevels> level_start{};
  std::array<uint32_t, kLevels> level_count{};

  uint32_t level_of(PartId a) const;
};

Layout make_layout(const GenConfig& cfg);

// Lines for one assembly. Ids are left at 0; the caller numbers them. The
// content depends only on (seed, scale, assembly), never on generation order.
void generate_assembly_lines(const GenConfig& cfg, const Layout& lay, PartId a, std::vector<Line>& out);
void generate_supersessions(const GenConfig& cfg, const Layout& lay, PartId c, std::vector<Supersession>& out);

Catalog generate(const GenConfig& cfg);

struct GenStats {
  uint64_t parts = 0, lines = 0, supersessions = 0;
  uint64_t serial_lines = 0, alternate_lines = 0, overlapping_versions = 0;
};
// Streams straight to disk so full scale never has to fit in memory twice.
GenStats generate_to_file(const GenConfig& cfg, const std::string& path,
                          const std::function<void(uint64_t done, uint64_t total)>& progress = {});

std::vector<Query> generate_queries(const GenConfig& cfg, const Layout& lay, size_t n, uint64_t qseed);

// Commits for the concurrency harness. EndLine and SetQty only target lines
// of the base catalogue, so every commit is valid in any commit order.
std::vector<Commit> generate_commits(const Catalog& base, size_t n, uint64_t seed);

}  // namespace pw
