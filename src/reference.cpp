// The reference resolver. Each step below matches one numbered step in
// SPEC §4, in the same order, so the two can be read side by side.
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <unordered_map>

#include "pw/resolve.h"

namespace pw {

std::string describe(const Query& q) {
  std::string s = part_number(q.root) + " @ " + format_date(q.date);
  if (q.has_serial) s += " serial " + std::to_string(q.serial);
  return s;
}

std::string canonical(const Result& r) {
  if (!r.ok()) return "ERROR " + r.error + "\n";
  std::string out;
  out.reserve(r.rows.size() * 48);
  char buf[160];
  for (const Row& row : r.rows) {
    std::snprintf(buf, sizeof buf, "%u\t%s\t%u\t%u\t%u\t%u\t%llu\t%c\n", row.level,
                  row.path.empty() ? "-" : row.path.c_str(), row.line, row.child, row.part, row.qty,
                  static_cast<unsigned long long>(row.ext), row.flag);
    out += buf;
  }
  return out;
}

uint64_t result_hash(const Result& r) {
  std::string s = canonical(r);
  return fnv1a(s.data(), s.size());
}

// Step 1: a line applies when the date is inside [from, to) and the serial
// rule holds. Without a serial in the query only all-serial lines apply.
bool ReferenceResolver::line_applies(const Line& l, const Query& q) const {
  if (q.date < l.from || q.date >= l.to) return false;
  if (q.has_serial) return l.lo <= q.serial && q.serial <= l.hi;
  return l.all_serials();
}

namespace {

// Step 2: among applicable lines at the same (parent, find), the winner has
// the narrowest serial range, then the latest start date, then the highest id.
bool beats(const Line& a, const Line& b) {
  uint64_t wa = static_cast<uint64_t>(a.hi) - a.lo, wb = static_cast<uint64_t>(b.hi) - b.lo;
  if (wa != wb) return wa < wb;
  if (a.from != b.from) return a.from > b.from;
  return a.id > b.id;
}

bool sup_applies(const Supersession& s, const Query& q) {
  if (q.date < s.from) return false;
  if (s.serial_from == 0) return true;
  return q.has_serial && q.serial >= s.serial_from;
}

bool sup_beats(const Supersession& a, const Supersession& b) {
  if (a.from != b.from) return a.from > b.from;
  if (a.serial_from != b.serial_from) return a.serial_from > b.serial_from;
  return a.id > b.id;
}

struct Fail {
  std::string code;
};

}  // namespace

// Step 4: follow supersessions from p until none applies.
PartId ReferenceResolver::effective_part(PartId p, const Query& q) const {
  std::set<PartId> seen{p};
  for (;;) {
    const Supersession* best = nullptr;
    if (indexed_) {
      auto it = by_old_.find(p);
      if (it != by_old_.end()) {
        for (const Supersession* s : it->second) {
          if (sup_applies(*s, q) && (!best || sup_beats(*s, *best))) best = s;
        }
      }
    } else {
      for (const Supersession& s : c_.supersessions) {
        if (s.old_part == p && sup_applies(s, q) && (!best || sup_beats(s, *best))) best = &s;
      }
    }
    if (!best) return p;
    p = best->new_part;
    if (!seen.insert(p).second) throw Error("E_SUPERSESSION_CYCLE", "supersession chain loops at " + part_number(p));
  }
}

Result ReferenceResolver::resolve(const Query& q) {
  Result res;
  if (q.root >= c_.parts.size()) {
    res.error = "E_NO_PART";
    return res;
  }
  by_old_.clear();
  for (const Supersession& s : c_.supersessions) by_old_[s.old_part].push_back(&s);
  indexed_ = true;

  // Steps 1 and 2 over the whole catalogue.
  std::map<std::pair<PartId, uint32_t>, const Line*> winners;
  for (const Line& l : c_.lines) {
    if (!line_applies(l, q)) continue;
    auto key = std::make_pair(l.parent, l.find);
    auto it = winners.find(key);
    if (it == winners.end()) {
      winners.emplace(key, &l);
    } else if (beats(l, *it->second)) {
      it->second = &l;
    }
  }

  // Step 3: children of each parent in (find, id) order; in each alternate
  // set the lowest (rank, id) is chosen and the rest are listed only.
  std::unordered_map<PartId, std::vector<const Line*>> children;
  for (const auto& [key, line] : winners) children[key.first].push_back(line);
  std::set<LineId> listed_only;
  for (auto& [parent, list] : children) {
    std::sort(list.begin(), list.end(), [](const Line* a, const Line* b) {
      return a->find != b->find ? a->find < b->find : a->id < b->id;
    });
    std::map<uint32_t, const Line*> chosen;
    for (const Line* l : list) {
      if (l->alt_group == 0) continue;
      auto it = chosen.find(l->alt_group);
      if (it == chosen.end() || l->alt_rank < it->second->alt_rank ||
          (l->alt_rank == it->second->alt_rank && l->id < it->second->id)) {
        chosen[l->alt_group] = l;
      }
    }
    for (const Line* l : list) {
      if (l->alt_group != 0 && chosen[l->alt_group] != l) listed_only.insert(l->id);
    }
  }

  // Step 5: depth-first expansion from the root.
  std::vector<PartId> ancestors;
  try {
    res.rows.push_back(Row{0, "", 0, q.root, q.root, 1, 1, 'R'});
    struct Frame {
      PartId part;
      uint64_t ext;
      std::string path;
      int level;
    };
    // Recursive lambda keeps the order obviously pre-order.
    auto expand = [&](auto&& self, const Frame& f) -> void {
      if (f.level >= kMaxDepth) throw Fail{"E_DEPTH"};
      auto it = children.find(f.part);
      if (it == children.end()) return;
      ancestors.push_back(f.part);
      for (const Line* l : it->second) {
        PartId used = effective_part(l->child, q);
        uint64_t ext = 0;
        if (__builtin_mul_overflow(f.ext, static_cast<uint64_t>(l->qty), &ext)) throw Fail{"E_QTY_OVERFLOW"};
        std::string path = f.path.empty() ? std::to_string(l->find) : f.path + "." + std::to_string(l->find);
        bool alt = listed_only.count(l->id) != 0;
        if (res.rows.size() >= kMaxRows) throw Fail{"E_TOO_LARGE"};
        res.rows.push_back(Row{static_cast<uint16_t>(f.level + 1), path, l->id, l->child, used, l->qty, ext,
                               alt ? 'A' : 'P'});
        if (alt) continue;
        if (std::find(ancestors.begin(), ancestors.end(), used) != ancestors.end()) throw Fail{"E_CYCLE"};
        self(self, Frame{used, ext, path, f.level + 1});
      }
      ancestors.pop_back();
    };
    expand(expand, Frame{q.root, 1, "", 0});
  } catch (const Fail& f) {
    res.rows.clear();
    res.error = f.code;
  } catch (const Error& e) {
    res.rows.clear();
    res.error = e.code();
  }
  indexed_ = false;
  by_old_.clear();
  return res;
}

}  // namespace pw
