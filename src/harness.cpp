#include "pw/harness.h"

#include <algorithm>
#include <atomic>
#include <thread>

#include "pw/gen.h"

namespace pw {

void EngineStore::load(const Catalog& base) { engine_.load(base); }
uint64_t EngineStore::commit(const Commit& c) { return engine_.commit(c); }
std::pair<uint64_t, Result> EngineStore::query(const Query& q) {
  Snapshot s = engine_.snapshot();
  return {s.seq, engine_.resolve_at(q, s)};
}

void LockedReferenceStore::load(const Catalog& base) {
  std::lock_guard<std::mutex> g(mu_);
  cat_ = base;
  seq_ = 0;
}

uint64_t LockedReferenceStore::commit(const Commit& c) {
  std::lock_guard<std::mutex> g(mu_);
  apply_commit(cat_, c);
  return ++seq_;
}

std::pair<uint64_t, Result> LockedReferenceStore::query(const Query& q) {
  std::lock_guard<std::mutex> g(mu_);
  ReferenceResolver ref(cat_);
  return {seq_, ref.resolve(q)};
}

const std::vector<Scenario>& scenarios() {
  // Small catalogues on purpose: the checker re-resolves every read with the
  // reference resolver, and that has to finish in minutes, not hours.
  static const std::vector<Scenario> kAll = {
      {"C01-one-writer-one-reader", 0.0002, 1, 1, 50, 40, 101},
      {"C02-one-writer-four-readers", 0.0002, 1, 4, 100, 40, 102},
      {"C03-two-writers-four-readers", 0.0002, 2, 4, 200, 40, 103},
      {"C04-four-writers-four-readers", 0.0002, 4, 4, 400, 40, 104},
      {"C05-one-writer-sixteen-readers", 0.0002, 1, 16, 200, 20, 105},
      {"C06-four-writers-sixteen-readers", 0.0002, 4, 16, 400, 20, 106},
      {"C07-write-burst", 0.0002, 8, 2, 1000, 40, 107},
      {"C08-read-burst", 0.0002, 1, 64, 50, 10, 108},
      {"C09-larger-catalogue", 0.001, 2, 8, 200, 15, 109},
      {"C10-larger-catalogue-write-heavy", 0.001, 8, 4, 800, 15, 110},
      {"C11-many-readers", 0.0002, 2, 128, 200, 5, 111},
      {"C12-many-writers", 0.0002, 32, 8, 2000, 20, 112},
      {"C13-supersession-heavy", 0.0002, 4, 8, 500, 20, 113},
      {"C14-long-run", 0.0002, 2, 8, 5000, 100, 114},
      {"C15-very-many-readers", 0.0002, 2, 256, 100, 4, 115},
      {"C16-larger-catalogue-mixed", 0.002, 4, 16, 400, 8, 116},
  };
  return kAll;
}

ScenarioInput build_input(const Scenario& s) {
  ScenarioInput in;
  GenConfig cfg{s.seed, s.scale};
  in.base = generate(cfg);
  in.commits = generate_commits(in.base, s.commits, s.seed);
  if (s.name.find("supersession") != std::string::npos) {
    // Turn half of the ops into supersessions so chains change under readers.
    Rng r(mix(s.seed, 77));
    const Layout lay = make_layout(cfg);
    for (Commit& c : in.commits) {
      for (Op& op : c.ops) {
        if (op.kind != OpKind::AddSupersession && r.chance(0.5)) {
          PartId a = static_cast<PartId>(lay.assemblies + r.below(lay.components - 1));
          op = Op{};
          op.kind = OpKind::AddSupersession;
          op.sup.old_part = a;
          op.sup.new_part = a + 1;
          op.sup.from = static_cast<Day>(r.below(12000));
        }
      }
    }
  }
  in.queries = generate_queries(cfg, make_layout(cfg), s.readers * s.queries_per_reader, s.seed);
  return in;
}

RunLog run_scenario(SnapshotStore& store, const Scenario& s, const ScenarioInput& in) {
  store.load(in.base);
  RunLog log;
  std::mutex log_mu;
  std::atomic<size_t> next_commit{0};

  std::vector<std::thread> threads;
  for (unsigned w = 0; w < s.writers; ++w) {
    threads.emplace_back([&] {
      std::vector<WriteRecord> mine;
      for (size_t i; (i = next_commit.fetch_add(1)) < in.commits.size();) {
        mine.push_back({store.commit(in.commits[i]), i});
      }
      std::lock_guard<std::mutex> g(log_mu);
      log.writes.insert(log.writes.end(), mine.begin(), mine.end());
    });
  }
  for (unsigned rd = 0; rd < s.readers; ++rd) {
    threads.emplace_back([&, rd] {
      std::vector<ReadRecord> mine;
      for (size_t k = 0; k < s.queries_per_reader; ++k) {
        size_t qi = rd * s.queries_per_reader + k;
        auto [seq, res] = store.query(in.queries[qi]);
        mine.push_back({qi, seq, result_hash(res), res.error});
      }
      std::lock_guard<std::mutex> g(log_mu);
      log.reads.insert(log.reads.end(), mine.begin(), mine.end());
    });
  }
  for (auto& t : threads) t.join();
  return log;
}

CheckReport check_run(const ScenarioInput& in, const RunLog& log) {
  CheckReport rep;
  // Sequence numbers must be exactly 1..N, one per commit.
  std::vector<WriteRecord> writes = log.writes;
  std::sort(writes.begin(), writes.end(), [](const WriteRecord& a, const WriteRecord& b) { return a.seq < b.seq; });
  if (writes.size() != in.commits.size()) {
    rep.detail = "expected " + std::to_string(in.commits.size()) + " commits, saw " + std::to_string(writes.size());
    return rep;
  }
  for (size_t i = 0; i < writes.size(); ++i) {
    if (writes[i].seq != i + 1) {
      rep.detail = "commit sequence numbers are not 1..N (gap or duplicate at " + std::to_string(i + 1) + ")";
      return rep;
    }
  }

  std::vector<ReadRecord> reads = log.reads;
  std::sort(reads.begin(), reads.end(), [](const ReadRecord& a, const ReadRecord& b) {
    return a.seq != b.seq ? a.seq < b.seq : a.query_index < b.query_index;
  });
  Catalog cat = in.base;
  uint64_t applied = 0;
  for (const ReadRecord& r : reads) {
    if (r.seq > writes.size()) {
      rep.detail = "read reported snapshot " + std::to_string(r.seq) + " beyond the last commit";
      ++rep.mismatches;
      break;
    }
    while (applied < r.seq) apply_commit(cat, in.commits[writes[applied++].commit_index]);
    ReferenceResolver ref(cat);
    uint64_t want = result_hash(ref.resolve(in.queries[r.query_index]));
    ++rep.reads_checked;
    if (want != r.hash) {
      if (rep.mismatches == 0) {
        rep.detail = "read of " + describe(in.queries[r.query_index]) + " at snapshot " + std::to_string(r.seq) +
                     " does not match the reference";
      }
      ++rep.mismatches;
    }
  }
  rep.passed = rep.mismatches == 0;
  return rep;
}

}  // namespace pw
