// Hand-worked cases: a small catalogue written as text, queries, and the
// rows each query must produce. Format in SPEC §9.
#pragma once

#include <string>
#include <vector>

#include "pw/catalog.h"
#include "pw/resolve.h"

namespace pw {

struct FixtureQuery {
  Query query;
  std::string expected;  // canonical form (SPEC §5)
  int line_no = 0;
};

struct Fixture {
  std::string name;
  Catalog catalog;
  std::vector<FixtureQuery> queries;
};

Fixture parse_fixture(const std::string& name, const std::string& text);  // throws Error E_FIXTURE
Fixture load_fixture(const std::string& path);
std::vector<std::string> list_fixtures(const std::string& dir);  // sorted *.pwt paths

}  // namespace pw
