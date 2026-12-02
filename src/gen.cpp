#include "pw/gen.h"

#include <algorithm>
#include <cmath>

namespace pw {

namespace {

constexpr Day kHorizonStart = 3650;  // positions first appear within ten years of 2000
constexpr uint64_t kSupSalt = 0x5a17e55105ULL;

uint32_t clamp_u32(double v) { return static_cast<uint32_t>(std::max(0.0, std::floor(v))); }

}  // namespace

uint32_t Layout::level_of(PartId a) const {
  for (int L = kLevels - 1; L >= 0; --L) {
    if (level_count[L] > 0 && a >= level_start[L]) return static_cast<uint32_t>(L);
  }
  return 0;
}

Layout make_layout(const GenConfig& cfg) {
  Layout lay;
  lay.parts = std::max<uint32_t>(400, static_cast<uint32_t>(std::llround(5000000.0 * cfg.scale)));
  lay.assemblies = std::max<uint32_t>(40, lay.parts / 20);
  lay.components = lay.parts - lay.assemblies;

  // Few products at level 0, more assemblies at each deeper level.
  uint32_t top = std::max<uint32_t>(2, lay.assemblies / 1000);
  lay.level_count[0] = top;
  double weights = 0;
  for (int L = 1; L < kLevels; ++L) weights += std::pow(1.25, L);
  uint32_t rest = lay.assemblies - top, used = 0;
  for (int L = 1; L < kLevels; ++L) {
    uint32_t n = std::max<uint32_t>(1, clamp_u32(rest * std::pow(1.25, L) / weights));
    lay.level_count[L] = n;
    used += n;
  }
  // Put rounding leftovers (or overshoot) on the deepest level.
  int64_t diff = static_cast<int64_t>(rest) - used;
  lay.level_count[kLevels - 1] = static_cast<uint32_t>(std::max<int64_t>(1, lay.level_count[kLevels - 1] + diff));
  uint32_t start = 0;
  for (int L = 0; L < kLevels; ++L) {
    lay.level_start[L] = start;
    start += lay.level_count[L];
  }
  lay.assemblies = start;
  lay.components = lay.parts - lay.assemblies;
  return lay;
}

namespace {

PartId pick_component(Rng& r, const Layout& lay) {
  // Cubed uniform skews towards low ids: a few fasteners appear everywhere.
  double u = r.unit();
  return lay.assemblies + static_cast<PartId>(u * u * u * lay.components);
}

PartId pick_assembly(Rng& r, const Layout& lay, uint32_t level) {
  uint32_t L = level;
  if (L + 1 < kLevels && r.chance(0.1) && lay.level_count[L + 1] > 0) ++L;  // occasionally skip a level
  return lay.level_start[L] + static_cast<PartId>(r.below(lay.level_count[L]));
}

uint32_t sub_positions(Rng& r, uint32_t level) {
  if (level + 1 >= kLevels) return 0;
  switch (level) {
    case 0: return 8;
    case 1: return 6;
    case 2: return 4;
    default: return r.chance(0.2) ? 2 : 1;
  }
}

}  // namespace

void generate_assembly_lines(const GenConfig& cfg, const Layout& lay, PartId a, std::vector<Line>& out) {
  Rng r(mix(cfg.seed, a));
  const uint32_t level = lay.level_of(a);
  const uint32_t positions = 20 + static_cast<uint32_t>(r.below(61));
  const uint32_t nsub = std::min(positions, sub_positions(r, level));

  std::vector<bool> is_sub(positions, false);
  for (uint32_t k = 0; k < nsub;) {
    uint32_t i = static_cast<uint32_t>(r.below(positions));
    if (!is_sub[i]) {
      is_sub[i] = true;
      ++k;
    }
  }

  for (uint32_t i = 0; i < positions; ++i) {
    const uint32_t find = 10 * (i + 1);
    const bool sub = is_sub[i];
    const bool has_alternates = !sub && r.chance(0.05);
    const uint32_t group = has_alternates ? i + 1 : 0;
    PartId child = sub ? pick_assembly(r, lay, level + 1) : pick_component(r, lay);
    const uint32_t versions = 1 + static_cast<uint32_t>(r.below(6));
    Day start = static_cast<Day>(r.below(kHorizonStart));

    for (uint32_t k = 0; k < versions; ++k) {
      const Day len = 200 + static_cast<Day>(r.below(1301));
      Day to = start + len;
      const bool last = k + 1 == versions;
      if (last && r.chance(0.7)) to = kForever;
      if (k > 0 && r.chance(0.3)) child = sub ? pick_assembly(r, lay, level + 1) : pick_component(r, lay);
      const uint32_t qty = sub ? 1 : 1 + static_cast<uint32_t>(r.below(r.chance(0.8) ? 4 : 20));

      Line l;
      l.parent = a;
      l.child = child;
      l.qty = qty;
      l.find = find;
      l.from = start;
      l.to = to;
      l.alt_group = group;
      l.alt_rank = group ? 1 : 0;
      out.push_back(l);

      // Serial break: an overriding version for a band of serials that starts
      // somewhere inside this date version.
      if (r.chance(0.15)) {
        Line s = l;
        s.lo = 1 + static_cast<Serial>(r.below(kMaxSerial));
        s.hi = std::min<Serial>(kMaxSerial, s.lo + 1 + static_cast<Serial>(r.below(200000)));
        s.from = start + static_cast<Day>(r.below(static_cast<uint64_t>(len / 2 + 1)));
        if (to != kForever && r.chance(0.5)) s.to = to;
        else if (to == kForever && r.chance(0.5)) s.to = s.from + 300 + static_cast<Day>(r.below(2000));
        if (!sub) s.child = r.chance(0.6) ? pick_component(r, lay) : child;
        s.qty = sub ? 1 : 1 + static_cast<uint32_t>(r.below(6));
        out.push_back(s);
      }

      if (to == kForever) break;
      if (r.chance(0.10)) start = to - (1 + static_cast<Day>(r.below(60)));  // overlap: precedence decides
      else if (r.chance(0.03)) start = to + 1 + static_cast<Day>(r.below(90));  // gap: position is empty
      else start = to;
    }

    if (has_alternates) {
      const uint32_t extra = 1 + static_cast<uint32_t>(r.below(2));
      for (uint32_t j = 1; j <= extra; ++j) {
        Line alt;
        alt.parent = a;
        alt.child = pick_component(r, lay);
        alt.qty = 1 + static_cast<uint32_t>(r.below(4));
        alt.find = find + j;
        alt.from = static_cast<Day>(r.below(6000));
        alt.to = r.chance(0.5) ? kForever : alt.from + 500 + static_cast<Day>(r.below(4000));
        alt.alt_group = group;
        alt.alt_rank = j + 1;
        out.push_back(alt);
      }
    }
  }
}

void generate_supersessions(const GenConfig& cfg, const Layout& lay, PartId c, std::vector<Supersession>& out) {
  Rng r(mix(cfg.seed ^ kSupSalt, c));
  if (!r.chance(0.02)) return;
  const PartId end = lay.parts;
  if (c + 1 >= end) return;
  auto newer = [&]() { return c + 1 + static_cast<PartId>(r.below(std::min<uint64_t>(1000, end - c - 1))); };
  Supersession s;
  s.old_part = c;
  s.new_part = newer();
  s.from = static_cast<Day>(r.below(9000));
  s.serial_from = r.chance(0.2) ? 1 + static_cast<Serial>(r.below(kMaxSerial)) : 0;
  out.push_back(s);
  if (r.chance(0.25)) {
    Supersession t = s;
    t.new_part = newer();
    t.from = s.from + 1 + static_cast<Day>(r.below(2000));
    t.serial_from = 0;
    out.push_back(t);
  }
}

namespace {

std::vector<Part> make_parts(const Layout& lay, uint64_t seed) {
  std::vector<Part> parts(lay.parts);
  for (uint32_t i = 0; i < lay.parts; ++i) {
    parts[i].id = i;
    if (i < lay.assemblies) {
      parts[i].kind = PartKind::Assembly;
      parts[i].level = static_cast<uint8_t>(lay.level_of(i));
    } else {
      parts[i].kind = PartKind::Component;
      parts[i].level = kLevels;
    }
    parts[i].rev = static_cast<uint16_t>(mix(seed, i) % 26);
  }
  return parts;
}

}  // namespace

Catalog generate(const GenConfig& cfg) {
  const Layout lay = make_layout(cfg);
  Catalog c;
  c.meta = CatalogMeta{cfg.seed, cfg.scale};
  c.parts = make_parts(lay, cfg.seed);
  for (PartId a = 0; a < lay.assemblies; ++a) generate_assembly_lines(cfg, lay, a, c.lines);
  for (size_t i = 0; i < c.lines.size(); ++i) c.lines[i].id = static_cast<LineId>(i + 1);
  for (PartId p = lay.assemblies; p < lay.parts; ++p) generate_supersessions(cfg, lay, p, c.supersessions);
  for (size_t i = 0; i < c.supersessions.size(); ++i) c.supersessions[i].id = static_cast<uint32_t>(i + 1);
  return c;
}

GenStats generate_to_file(const GenConfig& cfg, const std::string& path,
                          const std::function<void(uint64_t, uint64_t)>& progress) {
  const Layout lay = make_layout(cfg);
  CatalogWriter w(path, CatalogMeta{cfg.seed, cfg.scale});
  GenStats st;
  for (const Part& p : make_parts(lay, cfg.seed)) w.add_part(p);
  st.parts = lay.parts;

  std::vector<Line> buf;
  LineId next = 1;
  for (PartId a = 0; a < lay.assemblies; ++a) {
    buf.clear();
    generate_assembly_lines(cfg, lay, a, buf);
    uint32_t prev_find = 0;
    Day prev_to = 0;
    for (Line& l : buf) {
      l.id = next++;
      if (!l.all_serials()) ++st.serial_lines;
      if (l.alt_rank > 1) ++st.alternate_lines;
      if (l.find == prev_find && l.all_serials() && l.from < prev_to) ++st.overlapping_versions;
      if (l.all_serials()) {
        prev_find = l.find;
        prev_to = l.to;
      }
      w.add_line(l);
    }
    if (progress && (a % 4096 == 0 || a + 1 == lay.assemblies)) progress(a + 1, lay.assemblies);
  }
  st.lines = next - 1;

  std::vector<Supersession> sups;
  uint32_t sid = 1;
  for (PartId p = lay.assemblies; p < lay.parts; ++p) {
    sups.clear();
    generate_supersessions(cfg, lay, p, sups);
    for (Supersession& s : sups) {
      s.id = sid++;
      w.add_supersession(s);
    }
  }
  st.supersessions = sid - 1;
  w.finish();
  return st;
}

std::vector<Query> generate_queries(const GenConfig& cfg, const Layout& lay, size_t n, uint64_t qseed) {
  Rng r(mix(cfg.seed, 0x9e57ULL + qseed));
  std::vector<Query> out;
  out.reserve(n);
  for (size_t i = 0; i < n; ++i) {
    Query q;
    double u = r.unit();
    if (u < 0.4) {
      q.root = lay.level_start[0] + static_cast<PartId>(r.below(lay.level_count[0]));
    } else if (u < 0.8) {
      uint32_t L = 1 + static_cast<uint32_t>(r.below(3));
      q.root = lay.level_start[L] + static_cast<PartId>(r.below(lay.level_count[L]));
    } else {
      q.root = static_cast<PartId>(r.below(lay.assemblies));
    }
    q.date = static_cast<Day>(r.below(12000));
    q.has_serial = r.chance(0.5);
    q.serial = q.has_serial ? 1 + static_cast<Serial>(r.below(kMaxSerial)) : 0;
    out.push_back(q);
  }
  return out;
}

std::vector<Commit> generate_commits(const Catalog& base, size_t n, uint64_t seed) {
  Rng r(mix(seed, 0xc0bb17ULL));
  std::vector<PartId> assemblies, components;
  for (const Part& p : base.parts) {
    if (p.kind == PartKind::Assembly) {
      if (p.level + 1 < kLevels) assemblies.push_back(p.id);
    } else {
      components.push_back(p.id);
    }
  }
  std::vector<Commit> out;
  out.reserve(n);
  const uint64_t base_lines = base.lines.size();
  for (size_t i = 0; i < n; ++i) {
    Commit c;
    const size_t ops = 1 + static_cast<size_t>(r.below(5));
    for (size_t k = 0; k < ops; ++k) {
      Op op;
      double u = r.unit();
      if (u < 0.4 || base_lines == 0) {
        op.kind = OpKind::AddLine;
        op.line.parent = assemblies[r.below(assemblies.size())];
        op.line.child = components[r.below(components.size())];
        op.line.qty = 1 + static_cast<uint32_t>(r.below(8));
        op.line.find = 100000 + static_cast<uint32_t>(i * 10 + k);
        op.line.from = static_cast<Day>(r.below(12000));
        op.line.to = r.chance(0.5) ? kForever : op.line.from + 1 + static_cast<Day>(r.below(3000));
        if (r.chance(0.2)) {
          op.line.lo = 1 + static_cast<Serial>(r.below(kMaxSerial));
          op.line.hi = std::min<Serial>(kMaxSerial, op.line.lo + static_cast<Serial>(r.below(100000)));
        }
      } else if (u < 0.7) {
        op.kind = OpKind::EndLine;
        op.target = 1 + static_cast<LineId>(r.below(base_lines));
        op.day = base.lines[op.target - 1].from + 1 + static_cast<Day>(r.below(4000));
      } else if (u < 0.9) {
        op.kind = OpKind::SetQty;
        op.target = 1 + static_cast<LineId>(r.below(base_lines));
        op.qty = 1 + static_cast<uint32_t>(r.below(12));
      } else {
        op.kind = OpKind::AddSupersession;
        // Old part must have a lower id than the new one: generated chains
        // can then never loop, whatever order the commits land in.
        PartId a = components[r.below(components.size())], b = components[r.below(components.size())];
        if (a == b) b = a + 1 < base.parts.size() ? a + 1 : a - 1;
        op.sup.old_part = std::min(a, b);
        op.sup.new_part = std::max(a, b);
        op.sup.from = static_cast<Day>(r.below(12000));
        op.sup.serial_from = r.chance(0.2) ? 1 + static_cast<Serial>(r.below(kMaxSerial)) : 0;
      }
      c.ops.push_back(op);
    }
    out.push_back(std::move(c));
  }
  return out;
}

}  // namespace pw
