#include <atomic>

#include "pw/harness.h"
#include "test.h"

namespace {

// Claims every read saw the base catalogue, whatever it actually read.
class StaleStore : public pw::LockedReferenceStore {
 public:
  std::pair<uint64_t, pw::Result> query(const pw::Query& q) override {
    std::lock_guard<std::mutex> g(mu_);
    pw::ReferenceResolver ref(cat_);
    return {0, ref.resolve(q)};
  }
};

// Hands out the same sequence number twice.
class DuplicateSeqStore : public pw::LockedReferenceStore {
 public:
  uint64_t commit(const pw::Commit& c) override {
    uint64_t s = LockedReferenceStore::commit(c);
    return s == 3 ? 2 : s;
  }
};

pw::Scenario tiny() { return pw::Scenario{"tiny", 0.0002, 2, 3, 30, 10, 42}; }

}  // namespace

TEST(locked_reference_store_passes) {
  pw::Scenario s = tiny();
  pw::ScenarioInput in = pw::build_input(s);
  pw::LockedReferenceStore store;
  pw::RunLog log = pw::run_scenario(store, s, in);
  CHECK_EQ(log.writes.size(), s.commits);
  CHECK_EQ(log.reads.size(), static_cast<size_t>(s.readers * s.queries_per_reader));
  pw::CheckReport rep = pw::check_run(in, log);
  if (!rep.passed) std::printf("    %s\n", rep.detail.c_str());
  CHECK(rep.passed);
  CHECK_EQ(rep.reads_checked, log.reads.size());
}

TEST(checker_catches_stale_snapshot_labels) {
  pw::Scenario s = tiny();
  s.writers = 1;
  s.readers = 1;
  pw::ScenarioInput in = pw::build_input(s);
  // Run reads only after all commits so the stale label is always wrong.
  StaleStore store;
  store.load(in.base);
  pw::RunLog log;
  for (size_t i = 0; i < in.commits.size(); ++i) log.writes.push_back({store.commit(in.commits[i]), i});
  for (size_t i = 0; i < 10; ++i) {
    auto [seq, res] = store.query(in.queries[i]);
    log.reads.push_back({i, seq, pw::result_hash(res), res.error});
  }
  pw::CheckReport rep = pw::check_run(in, log);
  CHECK(!rep.passed);
}

TEST(checker_catches_duplicate_sequence_numbers) {
  pw::Scenario s = tiny();
  pw::ScenarioInput in = pw::build_input(s);
  DuplicateSeqStore store;
  pw::RunLog log = pw::run_scenario(store, s, in);
  CHECK(!pw::check_run(in, log).passed);
}

TEST(scenario_table_is_complete) {
  CHECK_EQ(pw::scenarios().size(), 16u);
  for (const auto& s : pw::scenarios()) CHECK(s.writers >= 1 && s.readers >= 1);
}

TEST(engine_store_reports_missing_engine) {
  pw::EngineStore store(pw::EngineOptions{});
  bool threw = false;
  try {
    store.load(pw::Catalog{});
  } catch (const pw::NotImplemented&) {
    threw = true;
  }
  CHECK(threw);
}
