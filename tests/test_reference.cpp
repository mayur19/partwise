#include "pw/engine.h"
#include "pw/fixture.h"
#include "pw/gen.h"
#include "test.h"

namespace {

pw::Fixture small() {
  return pw::parse_fixture("inline", R"(
part 0 assembly
part 1 component
part 2 component
line 1 0 1 qty=2 find=10 from=2020-01-01 to=2021-01-01
line 2 0 2 qty=1 find=10 from=2020-06-01 to=-
)");
}

}  // namespace

TEST(all_fixtures_pass_on_reference) {
  size_t queries = 0;
  for (const std::string& path : pw::list_fixtures(std::string(PW_SOURCE_DIR) + "/tests/fixtures")) {
    pw::Fixture fx = pw::load_fixture(path);
    pw::ReferenceResolver ref(fx.catalog);
    for (const auto& fq : fx.queries) {
      ++queries;
      std::string got = pw::canonical(ref.resolve(fq.query));
      if (got != fq.expected) std::printf("    %s:%d\n--- want\n%s--- got\n%s", fx.name.c_str(), fq.line_no, fq.expected.c_str(), got.c_str());
      CHECK(got == fq.expected);
    }
  }
  CHECK(queries >= 40);
}

TEST(date_bounds_are_half_open) {
  pw::Fixture fx = small();
  pw::ReferenceResolver ref(fx.catalog);
  pw::Query q;
  q.date = pw::parse_date("2020-01-01");
  CHECK(ref.line_applies(fx.catalog.lines[0], q));
  q.date = pw::parse_date("2021-01-01");
  CHECK(!ref.line_applies(fx.catalog.lines[0], q));
  q.date = pw::parse_date("2020-12-31");
  CHECK(ref.line_applies(fx.catalog.lines[0], q));
}

TEST(serial_lines_need_a_serial_query) {
  pw::Line l;
  l.lo = 10;
  l.hi = 20;
  pw::Catalog c;
  pw::ReferenceResolver ref(c);
  pw::Query q;
  CHECK(!ref.line_applies(l, q));
  q.has_serial = true;
  q.serial = 15;
  CHECK(ref.line_applies(l, q));
  q.serial = 21;
  CHECK(!ref.line_applies(l, q));
}

TEST(unknown_root_is_an_error) {
  pw::Fixture fx = small();
  pw::ReferenceResolver ref(fx.catalog);
  pw::Query q;
  q.root = 99;
  CHECK_EQ(ref.resolve(q).error, std::string("E_NO_PART"));
}

TEST(reference_is_stable_on_generated_catalogue) {
  pw::GenConfig cfg{1, 0.0005};
  pw::Catalog c = pw::generate(cfg);
  auto qs = pw::generate_queries(cfg, pw::make_layout(cfg), 50, 1);
  pw::ReferenceResolver a(c), b(c);
  size_t nonempty = 0;
  for (const auto& q : qs) {
    pw::Result r1 = a.resolve(q), r2 = b.resolve(q);
    CHECK_EQ(pw::result_hash(r1), pw::result_hash(r2));
    CHECK(r1.ok());
    nonempty += r1.rows.size() > 1;
    // Extended quantity is the product along the path.
    for (size_t i = 1; i < r1.rows.size(); ++i) CHECK(r1.rows[i].ext >= r1.rows[i].qty);
  }
  CHECK(nonempty > 25);
}

TEST(engine_is_not_built_yet) {
  pw::Engine e(pw::EngineOptions{});
  bool threw = false;
  try {
    e.load(pw::Catalog{});
  } catch (const pw::NotImplemented& ni) {
    threw = ni.task() == "PW-202";
  }
  CHECK(threw);
}
