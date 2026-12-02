// The production engine: on-disk indexes, a fast resolver, snapshots and an
// update path. Only the shape exists today; every method names the task in
// docs/TASKS.md that builds it.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "pw/catalog.h"
#include "pw/resolve.h"

namespace pw {

struct EngineOptions {
  std::string data_dir;          // where indexes and the change log live
  unsigned threads = 4;          // worker threads for index builds and queries
  uint64_t cache_bytes = 4ULL << 30;
};

// A consistent read view. Holding one keeps its versions alive.
struct Snapshot {
  uint64_t seq = 0;  // number of commits visible in this view
  std::shared_ptr<void> pin;
};

class Engine : public Resolver {
 public:
  explicit Engine(EngineOptions opts);
  ~Engine() override;

  void open(const std::string& catalog_path);  // build or reuse indexes for a catalogue file
  void load(const Catalog& c);                 // same, from memory (tests, harnesses)

  Result resolve(const Query& q) override;     // latest committed state
  Snapshot snapshot();
  Result resolve_at(const Query& q, const Snapshot& s);

  // Applies a commit atomically and returns its sequence number (1, 2, ...).
  // New line and supersession ids are assigned densely in commit order.
  uint64_t commit(const Commit& c);

 private:
  EngineOptions opts_;
};

}  // namespace pw
