#include "pw/fixture.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace pw {

namespace {

std::vector<std::string> split_ws(const std::string& s) {
  std::istringstream in(s);
  std::vector<std::string> out;
  std::string tok;
  while (in >> tok) out.push_back(tok);
  return out;
}

struct Parser {
  std::string name;
  int line_no = 0;

  [[noreturn]] void fail(const std::string& msg) const {
    throw Error("E_FIXTURE", name + ":" + std::to_string(line_no) + ": " + msg);
  }

  uint64_t num(const std::string& s) const {
    if (s.empty() || !std::all_of(s.begin(), s.end(), ::isdigit)) fail("expected a number, got '" + s + "'");
    return std::stoull(s);
  }

  Day date(const std::string& s, Day dash) const {
    if (s == "-") return dash;
    try {
      return parse_date(s);
    } catch (const Error& e) {
      fail(e.what());
    }
  }

  std::map<std::string, std::string> keys(const std::vector<std::string>& toks, size_t from) const {
    std::map<std::string, std::string> kv;
    for (size_t i = from; i < toks.size(); ++i) {
      auto eq = toks[i].find('=');
      if (eq == std::string::npos) fail("expected key=value, got '" + toks[i] + "'");
      kv[toks[i].substr(0, eq)] = toks[i].substr(eq + 1);
    }
    return kv;
  }
};

}  // namespace

Fixture parse_fixture(const std::string& name, const std::string& text) {
  Fixture fx;
  fx.name = name;
  Parser p{name};
  std::istringstream in(text);
  std::string raw;
  enum { Top, Expect } mode = Top;
  FixtureQuery current;

  while (std::getline(in, raw)) {
    ++p.line_no;
    std::string line = raw.substr(0, raw.find('#'));
    auto toks = split_ws(line);
    if (toks.empty()) continue;

    if (mode == Expect) {
      if (toks[0] == "end") {
        fx.queries.push_back(current);
        mode = Top;
        continue;
      }
      if (toks.size() != 8) p.fail("expected 8 columns: level path line child part qty ext flag");
      current.expected += toks[0];
      for (size_t i = 1; i < 8; ++i) current.expected += "\t" + toks[i];
      current.expected += "\n";
      continue;
    }

    const std::string& kw = toks[0];
    if (kw == "part") {
      if (toks.size() != 3) p.fail("usage: part <id> assembly|component");
      Part part;
      part.id = static_cast<PartId>(p.num(toks[1]));
      if (part.id != fx.catalog.parts.size()) p.fail("part ids must be listed densely from 0");
      if (toks[2] == "assembly") part.kind = PartKind::Assembly;
      else if (toks[2] == "component") part.kind = PartKind::Component, part.level = 15;
      else p.fail("part kind must be assembly or component");
      fx.catalog.parts.push_back(part);
    } else if (kw == "line") {
      if (toks.size() < 4) p.fail("usage: line <id> <parent> <child> key=value...");
      Line l;
      l.id = static_cast<LineId>(p.num(toks[1]));
      if (l.id != fx.catalog.lines.size() + 1) p.fail("line ids must be listed densely from 1");
      l.parent = static_cast<PartId>(p.num(toks[2]));
      l.child = static_cast<PartId>(p.num(toks[3]));
      auto kv = p.keys(toks, 4);
      for (const auto& [k, v] : kv) {
        if (k == "qty") l.qty = static_cast<uint32_t>(p.num(v));
        else if (k == "find") l.find = static_cast<uint32_t>(p.num(v));
        else if (k == "from") l.from = p.date(v, 0);
        else if (k == "to") l.to = p.date(v, kForever);
        else if (k == "serial") {
          auto dash = v.find('-');
          if (dash == std::string::npos) p.fail("serial must be lo-hi");
          l.lo = static_cast<Serial>(p.num(v.substr(0, dash)));
          l.hi = static_cast<Serial>(p.num(v.substr(dash + 1)));
        } else if (k == "alt") {
          auto slash = v.find('/');
          if (slash == std::string::npos) p.fail("alt must be group/rank");
          l.alt_group = static_cast<uint32_t>(p.num(v.substr(0, slash)));
          l.alt_rank = static_cast<uint32_t>(p.num(v.substr(slash + 1)));
        } else {
          p.fail("unknown line key '" + k + "'");
        }
      }
      if (l.find == 0) p.fail("line needs find=");
      fx.catalog.lines.push_back(l);
    } else if (kw == "super") {
      if (toks.size() < 4) p.fail("usage: super <id> <old> <new> from=<date> [serial=<n>]");
      Supersession s;
      s.id = static_cast<uint32_t>(p.num(toks[1]));
      if (s.id != fx.catalog.supersessions.size() + 1) p.fail("supersession ids must be listed densely from 1");
      s.old_part = static_cast<PartId>(p.num(toks[2]));
      s.new_part = static_cast<PartId>(p.num(toks[3]));
      for (const auto& [k, v] : p.keys(toks, 4)) {
        if (k == "from") s.from = p.date(v, 0);
        else if (k == "serial") s.serial_from = static_cast<Serial>(p.num(v));
        else p.fail("unknown super key '" + k + "'");
      }
      fx.catalog.supersessions.push_back(s);
    } else if (kw == "query") {
      current = FixtureQuery{};
      current.line_no = p.line_no;
      bool have_date = false, have_root = false;
      for (const auto& [k, v] : p.keys(toks, 1)) {
        if (k == "root") current.query.root = static_cast<PartId>(p.num(v)), have_root = true;
        else if (k == "date") current.query.date = p.date(v, 0), have_date = true;
        else if (k == "serial") current.query.has_serial = true, current.query.serial = static_cast<Serial>(p.num(v));
        else p.fail("unknown query key '" + k + "'");
      }
      if (!have_root || !have_date) p.fail("query needs root= and date=");
    } else if (kw == "expect") {
      mode = Expect;
    } else if (kw == "expect-error") {
      if (toks.size() != 2) p.fail("usage: expect-error <CODE>");
      current.expected = "ERROR " + toks[1] + "\n";
      fx.queries.push_back(current);
    } else {
      p.fail("unknown keyword '" + kw + "'");
    }
  }
  if (mode == Expect) p.fail("missing 'end'");
  try {
    fx.catalog.validate();
  } catch (const Error& e) {
    throw Error("E_FIXTURE", name + ": " + e.what());
  }
  return fx;
}

Fixture load_fixture(const std::string& path) {
  std::ifstream in(path);
  if (!in) throw Error("E_IO", "cannot open " + path);
  std::stringstream ss;
  ss << in.rdbuf();
  return parse_fixture(std::filesystem::path(path).filename().string(), ss.str());
}

std::vector<std::string> list_fixtures(const std::string& dir) {
  std::vector<std::string> out;
  for (const auto& e : std::filesystem::directory_iterator(dir)) {
    if (e.path().extension() == ".pwt") out.push_back(e.path().string());
  }
  std::sort(out.begin(), out.end());
  return out;
}

}  // namespace pw
