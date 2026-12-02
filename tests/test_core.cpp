#include <filesystem>

#include "pw/catalog.h"
#include "pw/gen.h"
#include "pw/json.h"
#include "test.h"

namespace {

std::string tmp_path(const char* name) { return (std::filesystem::temp_directory_path() / name).string(); }

uint64_t catalog_hash(const pw::Catalog& c) {
  std::string tmp = tmp_path("pw-hash.pwc");
  pw::write_catalog(tmp, c);
  std::FILE* f = std::fopen(tmp.c_str(), "rb");
  uint64_t h = 1469598103934665603ULL;
  char buf[65536];
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) h = pw::fnv1a(buf, n, h);
  std::fclose(f);
  std::filesystem::remove(tmp);
  return h;
}

}  // namespace

TEST(dates_round_trip) {
  CHECK_EQ(pw::parse_date("2000-01-01"), 0);
  CHECK_EQ(pw::parse_date("2000-03-01"), 60);  // 2000 is a leap year
  CHECK_EQ(pw::parse_date("2024-02-29"), 8825);
  for (pw::Day d = 0; d < 20000; d += 37) CHECK_EQ(pw::parse_date(pw::format_date(d)), d);
  CHECK_EQ(pw::format_date(pw::kForever), std::string("forever"));
  CHECK_THROWS(pw::parse_date("2023-02-29"), "E_DATE");
  CHECK_THROWS(pw::parse_date("1999-12-31"), "E_DATE");
  CHECK_THROWS(pw::parse_date("2020-1-1"), "E_DATE");
}

TEST(part_numbers) {
  CHECK_EQ(pw::part_number(42), std::string("P0000042"));
  CHECK_EQ(pw::part_number(4999999), std::string("P4999999"));
}

TEST(layout_has_fifteen_levels) {
  for (double scale : {0.0002, 0.001, 0.01, 1.0}) {
    pw::Layout lay = pw::make_layout(pw::GenConfig{1, scale});
    CHECK_EQ(lay.assemblies + lay.components, lay.parts);
    uint32_t sum = 0;
    for (int L = 0; L < pw::kLevels; ++L) {
      CHECK(lay.level_count[L] >= 1);
      sum += lay.level_count[L];
    }
    CHECK_EQ(sum, lay.assemblies);
    CHECK_EQ(lay.level_of(lay.level_start[3]), 3u);
  }
  pw::Layout full = pw::make_layout(pw::GenConfig{1, 1.0});
  CHECK_EQ(full.parts, 5000000u);
  CHECK_EQ(full.assemblies, 250000u);
}

TEST(generator_is_deterministic) {
  pw::GenConfig cfg{7, 0.0005};
  pw::Catalog a = pw::generate(cfg), b = pw::generate(cfg);
  CHECK_EQ(catalog_hash(a), catalog_hash(b));
  pw::Catalog c = pw::generate(pw::GenConfig{8, 0.0005});
  CHECK(catalog_hash(a) != catalog_hash(c));
  a.validate();
}

TEST(generator_assembly_is_order_independent) {
  pw::GenConfig cfg{3, 0.001};
  pw::Layout lay = pw::make_layout(cfg);
  pw::Catalog full = pw::generate(cfg);
  // Regenerating one assembly alone gives the same lines as the full run.
  const pw::PartId a = lay.level_start[5] + 1;
  std::vector<pw::Line> alone;
  pw::generate_assembly_lines(cfg, lay, a, alone);
  std::vector<pw::Line> from_full;
  for (const pw::Line& l : full.lines) {
    if (l.parent == a) from_full.push_back(l);
  }
  CHECK_EQ(alone.size(), from_full.size());
  for (size_t i = 0; i < alone.size() && i < from_full.size(); ++i) {
    CHECK_EQ(alone[i].child, from_full[i].child);
    CHECK_EQ(alone[i].from, from_full[i].from);
    CHECK_EQ(alone[i].lo, from_full[i].lo);
  }
}

TEST(generator_shape_matches_spec) {
  pw::Catalog c = pw::generate(pw::GenConfig{1, 0.002});
  size_t serial = 0, alt = 0, forever = 0;
  for (const pw::Line& l : c.lines) {
    serial += !l.all_serials();
    alt += l.alt_rank > 1;
    forever += l.to == pw::kForever;
    CHECK(c.parts[l.child].level > c.parts[l.parent].level);  // strictly deeper: no cycles
  }
  double per_assembly = static_cast<double>(c.lines.size()) / pw::make_layout(pw::GenConfig{1, 0.002}).assemblies;
  CHECK(per_assembly > 150 && per_assembly < 250);  // about 200 lines per assembly, 50M at full scale
  CHECK(serial > c.lines.size() / 20);
  CHECK(alt > 0);
  CHECK(forever > 0);
  CHECK(!c.supersessions.empty());
}

TEST(file_round_trip_and_corruption) {
  pw::Catalog c = pw::generate(pw::GenConfig{2, 0.0005});
  std::string path = tmp_path("pw-roundtrip.pwc");
  pw::write_catalog(path, c);
  pw::Catalog back = pw::read_catalog(path);
  CHECK_EQ(back.parts.size(), c.parts.size());
  CHECK_EQ(back.lines.size(), c.lines.size());
  CHECK_EQ(back.supersessions.size(), c.supersessions.size());
  CHECK_EQ(back.meta.seed, 2u);
  CHECK_EQ(catalog_hash(back), catalog_hash(c));

  // Flip one byte in the middle of the lines section.
  std::FILE* f = std::fopen(path.c_str(), "r+b");
  std::fseek(f, 64 + 8 * static_cast<long>(c.parts.size()) + 100, SEEK_SET);
  int ch = std::fgetc(f);
  std::fseek(f, -1, SEEK_CUR);
  std::fputc(ch ^ 0x40, f);
  std::fclose(f);
  CHECK_THROWS(pw::read_catalog(path), "E_CORRUPT");
  std::filesystem::remove(path);
}

TEST(streamed_file_matches_in_memory) {
  pw::GenConfig cfg{5, 0.0005};
  std::string path = tmp_path("pw-stream.pwc");
  pw::GenStats st = pw::generate_to_file(cfg, path);
  pw::Catalog mem = pw::generate(cfg);
  CHECK_EQ(st.lines, mem.lines.size());
  CHECK_EQ(catalog_hash(pw::read_catalog(path)), catalog_hash(mem));
  std::filesystem::remove(path);
}

TEST(commits_apply_atomically) {
  pw::Catalog c = pw::generate(pw::GenConfig{4, 0.0002});
  const size_t before = c.lines.size();
  auto commits = pw::generate_commits(c, 50, 9);
  for (const auto& cm : commits) pw::apply_commit(c, cm);
  c.validate();
  CHECK(c.lines.size() > before);

  pw::Commit bad;
  pw::Op ok;
  ok.kind = pw::OpKind::SetQty;
  ok.target = 1;
  ok.qty = 99;
  pw::Op broken;
  broken.kind = pw::OpKind::EndLine;
  broken.target = 1;
  broken.day = c.lines[0].from;  // not after the start: invalid
  bad.ops = {ok, broken};
  const uint32_t qty = c.lines[0].qty;
  CHECK_THROWS(pw::apply_commit(c, bad), "E_COMMIT");
  CHECK_EQ(c.lines[0].qty, qty);  // first op was not applied either
}

TEST(json_reader) {
  auto v = pw::json::parse(R"({"a": [1, 2.5, -3e2], "b": {"c": "x\"y"}, "d": true, "e": null})");
  CHECK_EQ(v["a"].arr.size(), 3u);
  CHECK_EQ(v["a"].arr[2].num, -300.0);
  CHECK_EQ(v["b"]["c"].str, std::string("x\"y"));
  CHECK(v["d"].b);
  CHECK(v["missing"].type == pw::json::Value::Type::Null);
  CHECK_THROWS(pw::json::parse("{\"a\": }"), "E_JSON");
}

TEST(budgets_file_parses) {
  auto b = pw::json::parse_file(std::string(PW_SOURCE_DIR) + "/bench/budgets.json");
  CHECK_EQ(b["budgets"].arr.size(), 12u);
  for (const auto& x : b["budgets"].arr) CHECK(x.has("max") || x.has("min"));
}
