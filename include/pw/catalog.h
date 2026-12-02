// The catalogue: parts, structure lines and supersessions, plus the commit
// format used to change it. SPEC §2 and §6 define every field.
#pragma once

#include <string>
#include <vector>

#include "pw/common.h"

namespace pw {

enum class PartKind : uint8_t { Component = 0, Assembly = 1 };

struct Part {
  PartId id = 0;
  uint8_t level = 0;  // nominal level for assemblies, 15 for components
  PartKind kind = PartKind::Component;
  uint16_t rev = 0;
};

std::string part_number(PartId id);  // "P0001234"

struct Line {
  LineId id = 0;  // dense, starting at 1
  PartId parent = 0;
  PartId child = 0;
  uint32_t qty = 1;
  uint32_t find = 0;  // find number: the position under the parent
  Day from = 0;       // inclusive
  Day to = kForever;  // exclusive
  Serial lo = 0;      // inclusive serial range; [0, kSerialAll] means every serial
  Serial hi = kSerialAll;
  uint32_t alt_group = 0;  // 0 = not part of an alternate set
  uint32_t alt_rank = 0;   // lower rank is preferred

  bool all_serials() const { return lo == 0 && hi == kSerialAll; }
};

struct Supersession {
  uint32_t id = 0;  // dense, starting at 1
  PartId old_part = 0;
  PartId new_part = 0;
  Day from = 0;
  Serial serial_from = 0;  // 0 = applies to every serial
};

struct CatalogMeta {
  uint64_t seed = 0;
  double scale = 0;  // 0 for hand-written catalogues
};

struct Catalog {
  CatalogMeta meta;
  std::vector<Part> parts;
  std::vector<Line> lines;
  std::vector<Supersession> supersessions;

  void validate() const;  // throws Error E_CATALOG
};

// ---- changes (SPEC §6) ----

enum class OpKind : uint8_t { AddLine, EndLine, SetQty, AddSupersession };

struct Op {
  OpKind kind = OpKind::AddLine;
  Line line;          // AddLine (id is assigned on apply)
  Supersession sup;   // AddSupersession (id is assigned on apply)
  LineId target = 0;  // EndLine, SetQty
  Day day = 0;        // EndLine: new exclusive end date
  uint32_t qty = 0;   // SetQty
};

struct Commit {
  std::vector<Op> ops;
};

// Applies every op of a commit or none of them. Throws Error E_COMMIT.
void apply_commit(Catalog& c, const Commit& commit);

// ---- files (SPEC §8) ----

class CatalogWriter {
 public:
  CatalogWriter(const std::string& path, const CatalogMeta& meta);
  ~CatalogWriter();
  CatalogWriter(const CatalogWriter&) = delete;
  CatalogWriter& operator=(const CatalogWriter&) = delete;

  // Sections must be written in order: parts, then lines, then supersessions.
  void add_part(const Part& p);
  void add_line(const Line& l);
  void add_supersession(const Supersession& s);
  void finish();

  uint64_t lines_written() const { return counts_[1]; }

 private:
  void enter(int section);
  struct Impl;
  Impl* impl_;
  int section_ = 0;
  uint64_t counts_[3] = {0, 0, 0};
  uint64_t sums_[3];
};

void write_catalog(const std::string& path, const Catalog& c);
Catalog read_catalog(const std::string& path);  // throws Error E_CORRUPT / E_IO

}  // namespace pw
