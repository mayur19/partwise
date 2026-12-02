// Queries, results and the resolver interface. SPEC §3–§5 define the exact
// semantics; ReferenceResolver is the executable version of that text.
#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "pw/catalog.h"

namespace pw {

struct Query {
  PartId root = 0;
  Day date = 0;
  bool has_serial = false;
  Serial serial = 0;
};

std::string describe(const Query& q);

// One row of an indented structure. Flags: 'R' root, 'P' expanded line,
// 'A' alternate that was not chosen (listed, never expanded).
struct Row {
  uint16_t level = 0;
  std::string path;  // find numbers joined by '.', empty for the root
  LineId line = 0;   // 0 for the root
  PartId child = 0;  // part named on the line
  PartId part = 0;   // part actually used after supersession
  uint32_t qty = 1;
  uint64_t ext = 1;  // extended quantity: product of qty along the path
  char flag = 'R';
};

struct Result {
  std::vector<Row> rows;
  std::string error;  // empty on success, otherwise a code from SPEC §7
  bool ok() const { return error.empty(); }
};

constexpr size_t kMaxRows = 5000000;
constexpr int kMaxDepth = 64;

std::string canonical(const Result& r);  // byte-exact comparison form (SPEC §5)
uint64_t result_hash(const Result& r);

class Resolver {
 public:
  virtual ~Resolver() = default;
  virtual Result resolve(const Query& q) = 0;
};

// Slow and deliberately plain: every query starts with a full scan of the
// catalogue. It is the oracle every faster path is compared against, so it
// must stay simple enough to check by reading.
class ReferenceResolver : public Resolver {
 public:
  explicit ReferenceResolver(const Catalog& c) : c_(c) {}
  Result resolve(const Query& q) override;

  // Exposed for tests and for the server's part view.
  bool line_applies(const Line& l, const Query& q) const;
  PartId effective_part(PartId p, const Query& q) const;  // throws Error

 private:
  const Catalog& c_;
  // Supersessions grouped by old part, rebuilt at the start of each resolve()
  // so the resolver never holds state across catalogue changes.
  std::unordered_map<PartId, std::vector<const Supersession*>> by_old_;
  bool indexed_ = false;
};

}  // namespace pw
