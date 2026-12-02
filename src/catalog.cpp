#include "pw/catalog.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace pw {

std::string part_number(PartId id) {
  char buf[16];
  std::snprintf(buf, sizeof buf, "P%07u", id);
  return buf;
}

namespace {

[[noreturn]] void bad(const std::string& code, const std::string& msg) { throw Error(code, msg); }

bool part_exists(const Catalog& c, PartId p) { return p < c.parts.size(); }

void check_line_shape(const Catalog& c, const Line& l, const std::string& code) {
  const std::string where = "line " + std::to_string(l.id);
  if (!part_exists(c, l.parent)) bad(code, where + ": parent does not exist");
  if (!part_exists(c, l.child)) bad(code, where + ": child does not exist");
  if (c.parts[l.parent].kind != PartKind::Assembly) bad(code, where + ": parent is not an assembly");
  if (l.parent == l.child) bad(code, where + ": part used in itself");
  if (l.qty == 0) bad(code, where + ": quantity must be at least 1");
  if (l.from >= l.to) bad(code, where + ": empty date range");
  if (l.lo > l.hi) bad(code, where + ": empty serial range");
  if (l.alt_group == 0 && l.alt_rank != 0) bad(code, where + ": rank without alternate group");
}

}  // namespace

void Catalog::validate() const {
  for (size_t i = 0; i < parts.size(); ++i) {
    if (parts[i].id != i) bad("E_CATALOG", "part ids must be dense from 0");
    if (parts[i].kind != PartKind::Component && parts[i].kind != PartKind::Assembly) {
      bad("E_CATALOG", "bad part kind for " + part_number(parts[i].id));
    }
  }
  for (size_t i = 0; i < lines.size(); ++i) {
    if (lines[i].id != i + 1) bad("E_CATALOG", "line ids must be dense from 1");
    check_line_shape(*this, lines[i], "E_CATALOG");
  }
  for (size_t i = 0; i < supersessions.size(); ++i) {
    const Supersession& s = supersessions[i];
    if (s.id != i + 1) bad("E_CATALOG", "supersession ids must be dense from 1");
    if (!part_exists(*this, s.old_part) || !part_exists(*this, s.new_part)) {
      bad("E_CATALOG", "supersession " + std::to_string(s.id) + " names a missing part");
    }
    if (s.old_part == s.new_part) bad("E_CATALOG", "supersession " + std::to_string(s.id) + " replaces a part with itself");
  }
}

void apply_commit(Catalog& c, const Commit& commit) {
  // Validate everything first so a bad op leaves the catalogue untouched.
  size_t pending_lines = 0;
  std::vector<Day> pending_from;  // from-dates of lines added by this commit
  for (const Op& op : commit.ops) {
    switch (op.kind) {
      case OpKind::AddLine: {
        Line l = op.line;
        l.id = static_cast<LineId>(c.lines.size() + pending_lines + 1);
        check_line_shape(c, l, "E_COMMIT");
        pending_from.push_back(l.from);
        ++pending_lines;
        break;
      }
      case OpKind::EndLine:
      case OpKind::SetQty: {
        if (op.target == 0 || op.target > c.lines.size() + pending_lines) {
          bad("E_COMMIT", "no line " + std::to_string(op.target));
        }
        if (op.kind == OpKind::SetQty && op.qty == 0) bad("E_COMMIT", "quantity must be at least 1");
        if (op.kind == OpKind::EndLine) {
          Day from = op.target <= c.lines.size() ? c.lines[op.target - 1].from
                                                  : pending_from[op.target - c.lines.size() - 1];
          if (op.day <= from) bad("E_COMMIT", "end date must be after the start date");
        }
        break;
      }
      case OpKind::AddSupersession: {
        const Supersession& s = op.sup;
        if (!part_exists(c, s.old_part) || !part_exists(c, s.new_part) || s.old_part == s.new_part) {
          bad("E_COMMIT", "bad supersession");
        }
        break;
      }
    }
  }
  for (const Op& op : commit.ops) {
    switch (op.kind) {
      case OpKind::AddLine: {
        Line l = op.line;
        l.id = static_cast<LineId>(c.lines.size() + 1);
        c.lines.push_back(l);
        break;
      }
      case OpKind::EndLine: c.lines[op.target - 1].to = op.day; break;
      case OpKind::SetQty: c.lines[op.target - 1].qty = op.qty; break;
      case OpKind::AddSupersession: {
        Supersession s = op.sup;
        s.id = static_cast<uint32_t>(c.supersessions.size() + 1);
        c.supersessions.push_back(s);
        break;
      }
    }
  }
}

// ---------------------------------------------------------------- file format

namespace {

constexpr char kMagic[8] = {'P', 'W', 'C', 'A', 'T', '0', '0', '1'};
constexpr char kEnd[8] = {'P', 'W', 'E', 'N', 'D', '0', '0', '1'};
constexpr size_t kHeaderSize = 64;
constexpr size_t kPartSize = 8, kLineSize = 44, kSupSize = 20;

void put32(unsigned char* p, uint32_t v) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<unsigned char>(v >> (8 * i));
}
void put64(unsigned char* p, uint64_t v) {
  for (int i = 0; i < 8; ++i) p[i] = static_cast<unsigned char>(v >> (8 * i));
}
uint32_t get32(const unsigned char* p) {
  uint32_t v = 0;
  for (int i = 3; i >= 0; --i) v = (v << 8) | p[i];
  return v;
}
uint64_t get64(const unsigned char* p) {
  uint64_t v = 0;
  for (int i = 7; i >= 0; --i) v = (v << 8) | p[i];
  return v;
}

void encode(const Part& p, unsigned char* b) {
  put32(b, p.id);
  b[4] = p.level;
  b[5] = static_cast<unsigned char>(p.kind);
  b[6] = static_cast<unsigned char>(p.rev);
  b[7] = static_cast<unsigned char>(p.rev >> 8);
}
Part decode_part(const unsigned char* b) {
  Part p;
  p.id = get32(b);
  p.level = b[4];
  p.kind = static_cast<PartKind>(b[5]);
  p.rev = static_cast<uint16_t>(b[6] | (b[7] << 8));
  return p;
}
void encode(const Line& l, unsigned char* b) {
  const uint32_t f[11] = {l.id,  l.parent, l.child, l.qty, l.find, static_cast<uint32_t>(l.from),
                          static_cast<uint32_t>(l.to), l.lo, l.hi, l.alt_group, l.alt_rank};
  for (int i = 0; i < 11; ++i) put32(b + 4 * i, f[i]);
}
Line decode_line(const unsigned char* b) {
  Line l;
  l.id = get32(b);
  l.parent = get32(b + 4);
  l.child = get32(b + 8);
  l.qty = get32(b + 12);
  l.find = get32(b + 16);
  l.from = static_cast<Day>(get32(b + 20));
  l.to = static_cast<Day>(get32(b + 24));
  l.lo = get32(b + 28);
  l.hi = get32(b + 32);
  l.alt_group = get32(b + 36);
  l.alt_rank = get32(b + 40);
  return l;
}
void encode(const Supersession& s, unsigned char* b) {
  put32(b, s.id);
  put32(b + 4, s.old_part);
  put32(b + 8, s.new_part);
  put32(b + 12, static_cast<uint32_t>(s.from));
  put32(b + 16, s.serial_from);
}
Supersession decode_sup(const unsigned char* b) {
  Supersession s;
  s.id = get32(b);
  s.old_part = get32(b + 4);
  s.new_part = get32(b + 8);
  s.from = static_cast<Day>(get32(b + 12));
  s.serial_from = get32(b + 16);
  return s;
}

}  // namespace

struct CatalogWriter::Impl {
  std::FILE* f = nullptr;
  std::string path;
  CatalogMeta meta;
  std::vector<char> buf = std::vector<char>(1 << 20);
};

CatalogWriter::CatalogWriter(const std::string& path, const CatalogMeta& meta) : impl_(new Impl) {
  impl_->path = path;
  impl_->meta = meta;
  impl_->f = std::fopen(path.c_str(), "wb");
  if (!impl_->f) {
    delete impl_;
    throw Error("E_IO", "cannot create " + path);
  }
  std::setvbuf(impl_->f, impl_->buf.data(), _IOFBF, impl_->buf.size());
  unsigned char header[kHeaderSize] = {};
  std::fwrite(header, 1, kHeaderSize, impl_->f);  // patched in finish()
  for (auto& s : sums_) s = 1469598103934665603ULL;
}

CatalogWriter::~CatalogWriter() {
  if (impl_) {
    if (impl_->f) std::fclose(impl_->f);
    delete impl_;
  }
}

void CatalogWriter::enter(int section) {
  if (section < section_) throw Error("E_IO", "catalogue sections written out of order");
  section_ = section;
}

void CatalogWriter::add_part(const Part& p) {
  enter(0);
  unsigned char b[kPartSize];
  encode(p, b);
  sums_[0] = fnv1a(b, sizeof b, sums_[0]);
  std::fwrite(b, 1, sizeof b, impl_->f);
  ++counts_[0];
}

void CatalogWriter::add_line(const Line& l) {
  enter(1);
  unsigned char b[kLineSize];
  encode(l, b);
  sums_[1] = fnv1a(b, sizeof b, sums_[1]);
  std::fwrite(b, 1, sizeof b, impl_->f);
  ++counts_[1];
}

void CatalogWriter::add_supersession(const Supersession& s) {
  enter(2);
  unsigned char b[kSupSize];
  encode(s, b);
  sums_[2] = fnv1a(b, sizeof b, sums_[2]);
  std::fwrite(b, 1, sizeof b, impl_->f);
  ++counts_[2];
}

void CatalogWriter::finish() {
  unsigned char footer[32];
  for (int i = 0; i < 3; ++i) put64(footer + 8 * i, sums_[i]);
  std::memcpy(footer + 24, kEnd, 8);
  std::fwrite(footer, 1, sizeof footer, impl_->f);

  unsigned char header[kHeaderSize] = {};
  std::memcpy(header, kMagic, 8);
  put32(header + 8, 1);
  put64(header + 16, impl_->meta.seed);
  uint64_t scale_bits;
  std::memcpy(&scale_bits, &impl_->meta.scale, 8);
  put64(header + 24, scale_bits);
  put64(header + 32, counts_[0]);
  put64(header + 40, counts_[1]);
  put64(header + 48, counts_[2]);
  std::fseek(impl_->f, 0, SEEK_SET);
  std::fwrite(header, 1, kHeaderSize, impl_->f);
  bool ok = std::fflush(impl_->f) == 0;
  ok = std::fclose(impl_->f) == 0 && ok;
  impl_->f = nullptr;
  if (!ok) throw Error("E_IO", "write failed for " + impl_->path);
}

void write_catalog(const std::string& path, const Catalog& c) {
  CatalogWriter w(path, c.meta);
  for (const Part& p : c.parts) w.add_part(p);
  for (const Line& l : c.lines) w.add_line(l);
  for (const Supersession& s : c.supersessions) w.add_supersession(s);
  w.finish();
}

namespace {

template <typename T, typename Decode>
void read_section(std::FILE* f, uint64_t n, size_t rec, std::vector<T>& out, uint64_t& sum, Decode dec) {
  out.reserve(n);
  std::vector<unsigned char> buf(rec * 65536);
  uint64_t left = n;
  while (left > 0) {
    uint64_t take = left < 65536 ? left : 65536;
    if (std::fread(buf.data(), rec, take, f) != take) throw Error("E_CORRUPT", "catalogue is truncated");
    sum = fnv1a(buf.data(), rec * take, sum);
    for (uint64_t i = 0; i < take; ++i) out.push_back(dec(buf.data() + rec * i));
    left -= take;
  }
}

}  // namespace

Catalog read_catalog(const std::string& path) {
  std::FILE* f = std::fopen(path.c_str(), "rb");
  if (!f) throw Error("E_IO", "cannot open " + path);
  struct Closer {
    std::FILE* f;
    ~Closer() { std::fclose(f); }
  } closer{f};

  unsigned char header[kHeaderSize];
  if (std::fread(header, 1, kHeaderSize, f) != kHeaderSize || std::memcmp(header, kMagic, 8) != 0) {
    throw Error("E_CORRUPT", path + " is not a Partwise catalogue");
  }
  if (get32(header + 8) != 1) throw Error("E_CORRUPT", "unsupported catalogue version");
  Catalog c;
  c.meta.seed = get64(header + 16);
  uint64_t scale_bits = get64(header + 24);
  std::memcpy(&c.meta.scale, &scale_bits, 8);
  const uint64_t n[3] = {get64(header + 32), get64(header + 40), get64(header + 48)};
  uint64_t sums[3];
  for (auto& s : sums) s = 1469598103934665603ULL;
  read_section(f, n[0], kPartSize, c.parts, sums[0], decode_part);
  read_section(f, n[1], kLineSize, c.lines, sums[1], decode_line);
  read_section(f, n[2], kSupSize, c.supersessions, sums[2], decode_sup);
  unsigned char footer[32];
  if (std::fread(footer, 1, sizeof footer, f) != sizeof footer || std::memcmp(footer + 24, kEnd, 8) != 0) {
    throw Error("E_CORRUPT", "catalogue footer missing");
  }
  for (int i = 0; i < 3; ++i) {
    if (get64(footer + 8 * i) != sums[i]) throw Error("E_CORRUPT", "checksum mismatch in section " + std::to_string(i));
  }
  return c;
}

}  // namespace pw
