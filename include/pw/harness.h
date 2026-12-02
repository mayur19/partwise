// Concurrency harness: writers commit while readers resolve, then a checker
// replays the commits in sequence order and asks the reference resolver what
// every read should have returned at the snapshot it reported (SPEC §6.3).
#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "pw/catalog.h"
#include "pw/engine.h"
#include "pw/resolve.h"

namespace pw {

// What the harness drives. Implementations must be safe to call from many
// threads at once.
class SnapshotStore {
 public:
  virtual ~SnapshotStore() = default;
  virtual void load(const Catalog& base) = 0;
  virtual uint64_t commit(const Commit& c) = 0;  // returns sequence number
  // Resolves against one consistent snapshot and reports which one.
  virtual std::pair<uint64_t, Result> query(const Query& q) = 0;
};

// Adapter over the real engine.
class EngineStore : public SnapshotStore {
 public:
  explicit EngineStore(EngineOptions opts) : engine_(std::move(opts)) {}
  void load(const Catalog& base) override;
  uint64_t commit(const Commit& c) override;
  std::pair<uint64_t, Result> query(const Query& q) override;

 private:
  Engine engine_;
};

// One big lock around a catalogue copy and the reference resolver. Correct by
// construction and very slow; used to test the harness and checker themselves.
class LockedReferenceStore : public SnapshotStore {
 public:
  void load(const Catalog& base) override;
  uint64_t commit(const Commit& c) override;
  std::pair<uint64_t, Result> query(const Query& q) override;

 protected:
  std::mutex mu_;
  Catalog cat_;
  uint64_t seq_ = 0;
};

struct Scenario {
  std::string name;
  double scale;
  unsigned writers;
  unsigned readers;
  size_t commits;
  size_t queries_per_reader;
  uint64_t seed;
};

const std::vector<Scenario>& scenarios();

struct WriteRecord {
  uint64_t seq;
  size_t commit_index;
};
struct ReadRecord {
  size_t query_index;
  uint64_t seq;
  uint64_t hash;
  std::string error;
};

struct RunLog {
  std::vector<WriteRecord> writes;
  std::vector<ReadRecord> reads;
};

struct CheckReport {
  bool passed = false;
  size_t reads_checked = 0;
  size_t mismatches = 0;
  std::string detail;  // first problem found, if any
};

struct ScenarioInput {
  Catalog base;
  std::vector<Commit> commits;
  std::vector<Query> queries;
};

ScenarioInput build_input(const Scenario& s);
RunLog run_scenario(SnapshotStore& store, const Scenario& s, const ScenarioInput& in);
CheckReport check_run(const ScenarioInput& in, const RunLog& log);

}  // namespace pw
