// Slippi game file links (see slippi_gamefile_links.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "slippi_gamefile_links.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>

namespace slippi::gamefile {
namespace {

using Hash = std::array<uint8_t, 20>;

// ---------------------------------------------------------------- SHA-1
class Sha1 {
 public:
  void update(const uint8_t* p, size_t n) {
    bits_ += (uint64_t)n * 8;
    while (n) {
      const size_t take = std::min(n, (size_t)64 - fill_);
      std::memcpy(block_ + fill_, p, take);
      fill_ += take; p += take; n -= take;
      if (fill_ == 64) { compress(); fill_ = 0; }
    }
  }
  void update(const std::string& s) { update((const uint8_t*)s.data(), s.size()); }
  Hash finish() {
    const uint64_t bits = bits_;
    const uint8_t one = 0x80, zero = 0;
    update(&one, 1);
    while (fill_ != 56) update(&zero, 1);
    uint8_t len[8];
    for (int i = 0; i < 8; ++i) len[i] = (uint8_t)(bits >> (56 - 8 * i));
    update(len, 8);
    Hash out;
    for (int i = 0; i < 20; ++i) out[i] = (uint8_t)(h_[i / 4] >> (24 - (i % 4) * 8));
    return out;
  }
 private:
  static uint32_t rol(uint32_t v, unsigned n) { return (v << n) | (v >> (32 - n)); }
  void compress() {
    uint32_t w[80];
    for (int i = 0; i < 16; ++i) w[i] = ((uint32_t)block_[4 * i] << 24) | ((uint32_t)block_[4 * i + 1] << 16) | ((uint32_t)block_[4 * i + 2] << 8) | block_[4 * i + 3];
    for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4];
    for (int i = 0; i < 80; ++i) {
      uint32_t f, k;
      if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
      else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
      else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
      else { f = b ^ c ^ d; k = 0xCA62C1D6; }
      const uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d; d = c; c = rol(b, 30); b = a; a = t;
    }
    h_[0] += a; h_[1] += b; h_[2] += c; h_[3] += d; h_[4] += e;
  }
  uint32_t h_[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
  uint8_t block_[64] = {};
  size_t fill_ = 0;
  uint64_t bits_ = 0;
};

std::string hex(const Hash& h, size_t digits = 40) {
  static const char* d = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < 20 && s.size() < digits; ++i) { s += d[h[i] >> 4]; s += d[h[i] & 15]; }
  s.resize(std::min(digits, s.size()));
  return s;
}

// ---------------------------------------------------------------- archives (archive.rs)
constexpr uint32_t HEADER_SIZE = 0x20;
constexpr uint32_t CHAIN_END = 0xFFFFFFFF;
constexpr uint32_t ALIGN = 32;   // archives load 32-byte aligned, so data offset % 32 is the memory alignment

struct Fail : std::runtime_error { using std::runtime_error::runtime_error; };

uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
void put32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
void push32(std::vector<uint8_t>& out, uint32_t v) { for (int i = 3; i >= 0; --i) out.push_back((uint8_t)(v >> (8 * i))); }

struct Pointer { uint32_t field; size_t target; };
// The bytes between two pointer targets. Pointer and chain fields are zero in data; the serializer
// fills them in.
struct Extent {
  std::vector<uint8_t> data;
  uint32_t phase = 0;    // data offset % 32 it must be placed at
  std::vector<Pointer> pointers;
  uint32_t origin = 0;   // data offset in the file it was parsed from
};
struct Root { std::string name; size_t extent; };
struct ExternRef { std::string name; std::vector<std::pair<size_t, uint32_t>> locations; };   // (extent, field), chain order
struct StringTable { std::vector<uint8_t> bytes; std::vector<uint32_t> root_offsets, ref_offsets; };

std::string read_cstr(const std::vector<uint8_t>& t, uint32_t at) {
  if (at > t.size()) throw Fail("string table offset out of range");
  size_t end = at;
  while (end < t.size() && t[end]) ++end;
  return std::string((const char*)t.data() + at, end - at);
}

struct Archive {
  uint8_t version[4] = {};
  uint8_t header_tail[8] = {};
  std::vector<Extent> extents;
  std::vector<Root> roots;
  std::vector<ExternRef> refs;
  std::optional<StringTable> strings;

  static Archive parse(const std::vector<uint8_t>& bytes) {
    if (bytes.size() < HEADER_SIZE) throw Fail("truncated header");
    const uint8_t* b = bytes.data();
    const uint32_t file_size = be32(b), data_size = be32(b + 4);
    const size_t reloc_count = be32(b + 8), root_count = be32(b + 12), ref_count = be32(b + 16);
    Archive a;
    std::memcpy(a.version, b + 0x14, 4);
    std::memcpy(a.header_tail, b + 0x18, 8);
    if (file_size != bytes.size()) throw Fail("header size does not match the file");
    const size_t data_start = HEADER_SIZE, data_end = data_start + (size_t)data_size;
    const size_t reloc_off = data_end, roots_off = reloc_off + reloc_count * 4, refs_off = roots_off + root_count * 8,
                 strings_off = refs_off + ref_count * 8;
    if (strings_off > bytes.size() || data_end > bytes.size()) throw Fail("truncated tables");
    const uint8_t* data = b + data_start;
    const std::vector<uint8_t> strings(bytes.begin() + strings_off, bytes.end());

    std::vector<std::pair<uint32_t, uint32_t>> fields;
    std::set<uint32_t> boundaries = {0, data_size};
    for (size_t i = 0; i < reloc_count; ++i) {
      const uint32_t field = be32(b + reloc_off + i * 4);
      if ((uint64_t)field + 4 > data_size) throw Fail("relocation outside the data");
      const uint32_t target = be32(data + field);
      if (target > data_size) throw Fail("pointer outside the data");
      boundaries.insert(target);
      fields.push_back({field, target});
    }
    StringTable st;
    st.bytes = strings;
    std::vector<std::string> root_names;
    std::vector<uint32_t> root_targets;
    for (size_t i = 0; i < root_count; ++i) {
      const uint32_t target = be32(b + roots_off + i * 8), str = be32(b + roots_off + i * 8 + 4);
      std::string name = read_cstr(strings, str);
      if (target > data_size) throw Fail("root outside the data: " + name);
      boundaries.insert(target);
      st.root_offsets.push_back(str);
      root_names.push_back(std::move(name));
      root_targets.push_back(target);
    }
    std::vector<std::string> ref_names;
    std::vector<std::vector<uint32_t>> ref_chains;
    for (size_t i = 0; i < ref_count; ++i) {
      uint32_t at = be32(b + refs_off + i * 8);
      const uint32_t str = be32(b + refs_off + i * 8 + 4);
      std::string name = read_cstr(strings, str);
      std::vector<uint32_t> chain;
      for (;;) {
        if ((uint64_t)at + 4 > data_size || chain.size() > data_size / 4) throw Fail("bad reference chain: " + name);
        chain.push_back(at);
        const uint32_t next = be32(data + at);
        if (next == CHAIN_END) break;
        at = next;
      }
      st.ref_offsets.push_back(str);
      ref_names.push_back(std::move(name));
      ref_chains.push_back(std::move(chain));
    }
    // A pointer or root may target the very end of the data: an empty struct, kept as an empty extent.
    bool end_targeted = std::any_of(fields.begin(), fields.end(), [&](auto& f) { return f.second == data_size; }) ||
                        std::find(root_targets.begin(), root_targets.end(), data_size) != root_targets.end();
    std::vector<uint32_t> starts;
    for (uint32_t s : boundaries) if (s < data_size || (end_targeted && s == data_size)) starts.push_back(s);
    std::map<uint32_t, size_t> index_of;
    for (size_t i = 0; i < starts.size(); ++i) {
      const uint32_t start = starts[i], end = i + 1 < starts.size() ? starts[i + 1] : data_size;
      index_of[start] = i;
      Extent e;
      e.data.assign(data + start, data + end);
      e.phase = start % ALIGN;
      e.origin = start;
      a.extents.push_back(std::move(e));
    }
    auto locate = [&](uint32_t field) -> std::pair<size_t, uint32_t> {
      auto it = index_of.upper_bound(field);
      if (it == index_of.begin()) throw Fail("field before the data");
      --it;
      const uint32_t within = field - it->first;
      if ((size_t)within + 4 > a.extents[it->second].data.size()) throw Fail("field straddles a struct boundary");
      return {it->second, within};
    };
    for (auto& [field, target] : fields) {
      auto [idx, within] = locate(field);
      auto t = index_of.find(target);
      if (t == index_of.end()) throw Fail("pointer to no struct");
      std::memset(a.extents[idx].data.data() + within, 0, 4);
      a.extents[idx].pointers.push_back({within, t->second});
    }
    for (size_t i = 0; i < root_count; ++i) a.roots.push_back({root_names[i], index_of.at(root_targets[i])});
    for (size_t i = 0; i < ref_count; ++i) {
      ExternRef r;
      r.name = ref_names[i];
      for (uint32_t at : ref_chains[i]) {
        auto [idx, within] = locate(at);
        std::memset(a.extents[idx].data.data() + within, 0, 4);
        r.locations.push_back({idx, within});
      }
      a.refs.push_back(std::move(r));
    }
    a.strings = std::move(st);
    return a;
  }

  const StringTable* reusable_strings() const {
    if (!strings || strings->root_offsets.size() != roots.size() || strings->ref_offsets.size() != refs.size()) return nullptr;
    try {
      for (size_t i = 0; i < roots.size(); ++i) if (read_cstr(strings->bytes, strings->root_offsets[i]) != roots[i].name) return nullptr;
      for (size_t i = 0; i < refs.size(); ++i) if (read_cstr(strings->bytes, strings->ref_offsets[i]) != refs[i].name) return nullptr;
    } catch (const Fail&) { return nullptr; }
    return &*strings;
  }

  std::vector<uint8_t> serialize() const {
    std::vector<uint32_t> offsets;
    uint32_t cursor = 0;
    for (const auto& e : extents) {
      cursor += (e.phase + ALIGN - cursor % ALIGN) % ALIGN;
      offsets.push_back(cursor);
      cursor += (uint32_t)e.data.size();
    }
    const uint32_t data_size = cursor;
    std::vector<uint8_t> data(data_size, 0);
    std::vector<uint32_t> relocs;
    for (size_t i = 0; i < extents.size(); ++i) {
      const auto& e = extents[i];
      if (!e.data.empty()) std::memcpy(data.data() + offsets[i], e.data.data(), e.data.size());
      for (const auto& p : e.pointers) {
        const uint32_t at = offsets[i] + p.field;
        put32(data.data() + at, offsets[p.target]);
        relocs.push_back(at);
      }
    }
    std::sort(relocs.begin(), relocs.end());
    std::vector<uint32_t> heads;
    for (const auto& r : refs) {
      if (r.locations.empty()) throw Fail("reference with no location: " + r.name);
      for (size_t n = 0; n < r.locations.size(); ++n) {
        const uint32_t value = n + 1 < r.locations.size() ? offsets[r.locations[n + 1].first] + r.locations[n + 1].second : CHAIN_END;
        put32(data.data() + offsets[r.locations[n].first] + r.locations[n].second, value);
      }
      heads.push_back(offsets[r.locations[0].first] + r.locations[0].second);
    }
    StringTable built;
    const StringTable* table = reusable_strings();
    if (!table) {
      for (const auto& r : roots) { built.root_offsets.push_back((uint32_t)built.bytes.size()); built.bytes.insert(built.bytes.end(), r.name.begin(), r.name.end()); built.bytes.push_back(0); }
      for (const auto& r : refs) { built.ref_offsets.push_back((uint32_t)built.bytes.size()); built.bytes.insert(built.bytes.end(), r.name.begin(), r.name.end()); built.bytes.push_back(0); }
      table = &built;
    }
    const size_t file_size = HEADER_SIZE + data.size() + relocs.size() * 4 + (roots.size() + refs.size()) * 8 + table->bytes.size();
    std::vector<uint8_t> out;
    out.reserve(file_size);
    push32(out, (uint32_t)file_size);
    push32(out, data_size);
    push32(out, (uint32_t)relocs.size());
    push32(out, (uint32_t)roots.size());
    push32(out, (uint32_t)refs.size());
    out.insert(out.end(), version, version + 4);
    out.insert(out.end(), header_tail, header_tail + 8);
    out.insert(out.end(), data.begin(), data.end());
    for (uint32_t r : relocs) push32(out, r);
    for (size_t i = 0; i < roots.size(); ++i) { push32(out, offsets[roots[i].extent]); push32(out, table->root_offsets[i]); }
    for (size_t i = 0; i < refs.size(); ++i) { push32(out, heads[i]); push32(out, table->ref_offsets[i]); }
    out.insert(out.end(), table->bytes.begin(), table->bytes.end());
    return out;
  }

  std::optional<size_t> extent_at_origin(uint32_t data_offset) const {
    for (size_t i = 0; i < extents.size(); ++i) if (extents[i].origin == data_offset) return i;
    return std::nullopt;
  }

  // Extents reachable from start in breadth-first order, not following the root's cut fields.
  std::vector<size_t> reachable(size_t start, const std::vector<uint32_t>& cut) const {
    std::vector<bool> seen(extents.size(), false);
    std::vector<size_t> order;
    std::deque<size_t> queue = {start};
    seen[start] = true;
    while (!queue.empty()) {
      const size_t idx = queue.front();
      queue.pop_front();
      order.push_back(idx);
      for (const auto& p : extents[idx].pointers) {
        if ((idx == start && std::find(cut.begin(), cut.end(), p.field) != cut.end()) || seen[p.target]) continue;
        seen[p.target] = true;
        queue.push_back(p.target);
      }
    }
    return order;
  }
};

// ---------------------------------------------------------------- structural hashes (hash.rs)
// Two structs compare equal when they and everything they point to have the same bytes, wherever
// they sit. Pointer fields are zero in the data and trailing zero padding is ignored.
Hash combine(const std::vector<uint8_t>& data, const std::vector<std::pair<uint32_t, Hash>>& children) {
  size_t end = data.size();
  while (end > 0 && data[end - 1] == 0) --end;
  Sha1 sha;
  sha.update(data.data(), end);
  for (const auto& [field, child] : children) {
    uint8_t f[4]; put32(f, field);
    sha.update(f, 4);
    sha.update(child.data(), 20);
  }
  return sha.finish();
}

Hash cycle_hash() { Sha1 s; s.update(std::string("cycle")); return s.finish(); }

// Memoized subtree hashes. Iterative, in the recursive version's exact order: a struct reached again
// while its own hash is being computed hashes as "cycle". cut_root/cut drop the given pointer fields of
// one struct, as hashing an archive copy without those pointers would.
class Hasher {
 public:
  Hasher(const Archive& a, size_t cut_root = SIZE_MAX, std::vector<uint32_t> cut = {})
      : a_(a), memo_(a.extents.size()), busy_(a.extents.size(), false), cut_root_(cut_root), cut_(std::move(cut)) {}
  Hash extent(size_t root) {
    if (memo_[root]) return *memo_[root];
    struct Frame { size_t idx; std::vector<Pointer> ptrs; size_t next = 0; std::vector<std::pair<uint32_t, Hash>> children; };
    std::vector<Frame> stack;
    auto open = [&](size_t idx) {
      Frame f{idx, a_.extents[idx].pointers};
      if (idx == cut_root_)
        f.ptrs.erase(std::remove_if(f.ptrs.begin(), f.ptrs.end(), [&](const Pointer& p) { return std::find(cut_.begin(), cut_.end(), p.field) != cut_.end(); }), f.ptrs.end());
      std::stable_sort(f.ptrs.begin(), f.ptrs.end(), [](const Pointer& x, const Pointer& y) { return x.field < y.field; });
      busy_[idx] = true;
      stack.push_back(std::move(f));
    };
    open(root);
    Hash result{};
    while (!stack.empty()) {
      Frame& f = stack.back();
      if (f.next < f.ptrs.size()) {
        const Pointer p = f.ptrs[f.next++];
        if (memo_[p.target]) f.children.push_back({p.field, *memo_[p.target]});
        else if (busy_[p.target]) f.children.push_back({p.field, cycle_hash()});
        else {
          // The parent resumes at this pointer once the child's hash is known
          f.next--;
          open(p.target);
        }
        continue;
      }
      const Hash h = combine(a_.extents[f.idx].data, f.children);
      busy_[f.idx] = false;
      memo_[f.idx] = h;
      stack.pop_back();
      if (stack.empty()) { result = h; break; }
      Frame& parent = stack.back();
      const Pointer p = parent.ptrs[parent.next++];
      parent.children.push_back({p.field, h});
    }
    return result;
  }
 private:
  const Archive& a_;
  std::vector<std::optional<Hash>> memo_;
  std::vector<bool> busy_;
  size_t cut_root_;
  std::vector<uint32_t> cut_;
};

std::string asset_sha(const Archive& a, size_t extent, const std::vector<uint32_t>& cut) {
  Hasher h(a, cut.empty() ? SIZE_MAX : extent, cut);
  return hex(h.extent(extent), 8);
}

// ---------------------------------------------------------------- links (link.rs)
const char* LINK_PREFIX = "slp:";

uint32_t parse_hex(const std::string& text) {
  std::string digits = text;
  if (digits.size() > 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) digits = digits.substr(2);
  if (digits.empty() || digits.size() > 8) throw Fail("bad number " + text);
  uint32_t v = 0;
  for (char c : digits) {
    int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    if (d < 0) throw Fail("bad number " + text);
    v = v * 16 + (uint32_t)d;
  }
  return v;
}

std::vector<std::string> split(const std::string& s, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  for (;;) {
    const size_t at = s.find(sep, start);
    out.push_back(s.substr(start, at == std::string::npos ? std::string::npos : at - start));
    if (at == std::string::npos) return out;
    start = at + 1;
  }
}

struct Locator {
  std::string file;
  bool is_path = false;
  uint32_t offset = 0;        // an absolute file offset anchor
  std::string root;           // or a root symbol and the pointer fields followed from it
  std::vector<uint32_t> hops;
  std::optional<uint32_t> at;
  std::vector<uint32_t> cut;
  std::optional<std::string> sha;
  bool strict = false;

  static Locator parse(const std::string& symbol) {
    if (symbol.rfind(LINK_PREFIX, 0) != 0) throw Fail(symbol + ": missing slp: prefix");
    const auto parts = split(symbol.substr(4), ':');
    Locator l;
    if (parts.empty() || parts[0].empty()) throw Fail(symbol + ": missing file name");
    l.file = parts[0];
    if (parts.size() < 2) throw Fail(symbol + ": missing anchor");
    const std::string& anchor = parts[1];
    if (const size_t slash = anchor.find('/'); slash != std::string::npos) {
      l.is_path = true;
      l.root = anchor.substr(0, slash);
      if (l.root.empty()) throw Fail(symbol + ": missing root symbol");
      for (const auto& hop : split(anchor.substr(slash + 1), '/')) {
        if (hop.empty()) continue;
        size_t count = 1;
        std::string field = hop;
        if (const size_t star = hop.find('*'); star != std::string::npos) {
          field = hop.substr(0, star);
          const std::string n = hop.substr(star + 1);
          if (n.empty() || n.find_first_not_of("0123456789") != std::string::npos || n.size() > 6) throw Fail(symbol + ": bad repeat count");
          count = (size_t)std::stoul(n);
        }
        const uint32_t f = parse_hex(field);
        l.hops.insert(l.hops.end(), count, f);
      }
    } else {
      l.offset = parse_hex(anchor);
      if (l.offset < HEADER_SIZE) throw Fail(symbol + ": offset is inside the header");
    }
    for (size_t i = 2; i < parts.size(); ++i) {
      const std::string& part = parts[i];
      const size_t eq = part.find('=');
      const std::string key = part.substr(0, eq), value = eq == std::string::npos ? "" : part.substr(eq + 1);
      if (eq == std::string::npos) throw Fail(symbol + ": unknown option " + part);
      if (key == "at") { l.at = parse_hex(value); if (*l.at < HEADER_SIZE) throw Fail(symbol + ": at offset is inside the header"); }
      else if (key == "cut") { for (const auto& c : split(value, ',')) l.cut.push_back(parse_hex(c)); }
      else if (key == "sha" && value.size() == 8 && value.find_first_not_of("0123456789abcdefABCDEF") == std::string::npos) {
        std::string lower = value;
        for (char& c : lower) if (c >= 'A' && c <= 'F') c = (char)(c - 'A' + 'a');
        l.sha = lower;
      } else if (key == "strict" && value == "1") l.strict = true;
      else throw Fail(symbol + ": unknown option " + part);
    }
    return l;
  }
};

// The struct an anchor names, or the reason it names none.
std::optional<size_t> at_anchor(const Archive& a, const Locator& l, std::string* why) {
  if (!l.is_path) {
    if (auto e = a.extent_at_origin(l.offset - HEADER_SIZE)) return e;
    *why = "no struct starts at file offset " + std::to_string(l.offset);
    return std::nullopt;
  }
  auto root = std::find_if(a.roots.begin(), a.roots.end(), [&](const Root& r) { return r.name == l.root; });
  if (root == a.roots.end()) { *why = "no root symbol " + l.root; return std::nullopt; }
  size_t cur = root->extent;
  for (size_t n = 0; n < l.hops.size(); ++n) {
    const auto& ptrs = a.extents[cur].pointers;
    auto p = std::find_if(ptrs.begin(), ptrs.end(), [&](const Pointer& x) { return x.field == l.hops[n]; });
    if (p == ptrs.end()) { *why = "hop " + std::to_string(n) + " is not a pointer"; return std::nullopt; }
    cur = p->target;
  }
  return cur;
}

// The other region's copy of a disc file: menus ship as a Japanese .dat and an American .usd with the
// same structure, and a mod usually rebuilds only the one it targets.
std::optional<std::string> regional_twin(const std::string& file) {
  const size_t dot = file.rfind('.');
  if (dot == std::string::npos) return std::nullopt;
  const std::string ext = file.substr(dot + 1), stem = file.substr(0, dot);
  if (ext == "usd") return stem + ".dat";
  if (ext == "dat") return stem + ".usd";
  return std::nullopt;
}

struct Source {
  Archive archive;
  std::optional<std::vector<Hash>> hashes;   // every struct's hash, the first time a search needs them

  // The recorded asset by its hash: at the fallback offset, else anywhere.
  std::optional<size_t> find_by_hash(const Locator& l) {
    if (!l.sha) return std::nullopt;
    if (l.at)
      if (auto e = archive.extent_at_origin(*l.at - HEADER_SIZE); e && asset_sha(archive, *e, l.cut) == *l.sha) return e;
    if (!hashes) {
      Hasher h(archive);
      hashes.emplace();
      for (size_t i = 0; i < archive.extents.size(); ++i) hashes->push_back(h.extent(i));
    }
    for (size_t i = 0; i < archive.extents.size(); ++i) {
      // Memoized across the file a hash can differ from a fresh one for an asset that loops back into
      // itself, so these only pick candidates.
      Hash candidate = (*hashes)[i];
      if (!l.cut.empty()) {
        std::vector<std::pair<uint32_t, Hash>> children;
        for (const auto& p : archive.extents[i].pointers)
          if (std::find(l.cut.begin(), l.cut.end(), p.field) == l.cut.end()) children.push_back({p.field, (*hashes)[p.target]});
        std::stable_sort(children.begin(), children.end(), [](auto& x, auto& y) { return x.first < y.first; });
        candidate = combine(archive.extents[i].data, children);
      }
      if (hex(candidate, 8) == *l.sha && asset_sha(archive, i, l.cut) == *l.sha) return i;
    }
    return std::nullopt;
  }
};

struct Sources {
  const ReadDisc& read;
  std::map<std::string, std::unique_ptr<Source>> files;
  std::map<std::string, std::string> errors;
  std::vector<std::string> order;

  Source* get(const std::string& file, std::string* why) {
    if (auto it = files.find(file); it != files.end()) return it->second.get();
    if (auto it = errors.find(file); it != errors.end()) { *why = it->second; return nullptr; }
    std::vector<uint8_t> bytes;
    if (!read(file, bytes)) { errors[file] = *why = "not found on the disc"; return nullptr; }
    try {
      auto s = std::make_unique<Source>();
      s->archive = Archive::parse(bytes);
      order.push_back(file);
      return (files[file] = std::move(s)).get();
    } catch (const Fail& e) {
      errors[file] = *why = e.what();
      return nullptr;
    }
  }
};

struct Found { std::string file; size_t extent; };

// The struct a locator names: by its anchor in the named file, which follows a mod that replaced the
// asset in place; else by its hash in that file, then in the other region's copy; else the other
// region's asset at the same path.
Found find_asset(Sources& sources, const Locator& l, const std::string& symbol, std::vector<std::string>& warnings) {
  std::string problem, unreadable;
  std::vector<std::string> searched;
  if (Source* src = sources.get(l.file, &unreadable)) {
    unreadable.clear();
    std::string why;
    if (auto e = at_anchor(src->archive, l, &why)) {
      if (l.sha) {
        const std::string actual = asset_sha(src->archive, *e, l.cut);
        if (actual != *l.sha) {
          if (l.strict) throw Fail(symbol + ": the asset on the disc differs from the recorded one");
          warnings.push_back(symbol + ": the asset on the disc differs from the recorded one (" + *l.sha + " vs " + actual + "); using the disc's");
        }
      }
      return {l.file, *e};
    }
    if (auto e = src->find_by_hash(l)) {
      warnings.push_back(symbol + ": " + why + "; found the recorded asset elsewhere in " + l.file);
      return {l.file, *e};
    }
    if (l.sha) searched.push_back(l.file);
    else if (l.at)
      if (auto e = src->archive.extent_at_origin(*l.at - HEADER_SIZE)) {
        warnings.push_back(symbol + ": " + why + "; used the fallback offset");
        return {l.file, *e};
      }
    problem = why;
  } else {
    problem = l.file + " could not be read (" + unreadable + ")";
  }
  if (auto twin = regional_twin(l.file)) {
    std::string ignored;
    if (Source* src = sources.get(*twin, &ignored)) {
      std::optional<size_t> slot;
      if (l.is_path) { std::string w; slot = at_anchor(src->archive, l, &w); }
      const bool slot_is_recorded = slot && l.sha && asset_sha(src->archive, *slot, l.cut) == *l.sha;
      std::optional<size_t> recorded = slot_is_recorded ? slot : src->find_by_hash(l);
      if (recorded) {
        warnings.push_back(symbol + ": " + problem + "; found the recorded asset in " + *twin);
        return {*twin, *recorded};
      }
      if (slot && !l.strict) {
        warnings.push_back(symbol + ": " + problem + "; used the same asset of " + *twin + ", which differs from the recorded one");
        return {*twin, *slot};
      }
      if (l.sha) searched.push_back(*twin);
    }
  }
  if (!unreadable.empty()) throw Fail(l.file + ": " + unreadable);
  std::string message = symbol + ": " + problem;
  if (!searched.empty()) {
    message += "; the recorded asset is not in ";
    for (size_t i = 0; i < searched.size(); ++i) message += (i ? " or " : "") + searched[i];
  }
  throw Fail(message);
}

}  // namespace

Result resolve_links(std::vector<uint8_t>& data, const ReadDisc& read) {
  Result result;
  // Cheap exit for archives without an external reference table.
  if (data.size() < HEADER_SIZE || be32(data.data() + 0x10) == 0) return result;
  Archive in;
  try { in = Archive::parse(data); } catch (const Fail&) { return result; }   // not an archive: served as is
  for (const auto& r : in.refs) if (r.name.rfind(LINK_PREFIX, 0) == 0) ++result.links;
  if (result.links == 0) return result;
  try {
    Archive out = in;
    out.refs.clear();
    Sources sources{read, {}, {}, {}};
    for (const auto& r : in.refs) {
      if (r.name.rfind(LINK_PREFIX, 0) != 0) { out.refs.push_back(r); continue; }
      const Locator l = Locator::parse(r.name);
      const Found found = find_asset(sources, l, r.name, result.warnings);
      std::string ignored;
      const Archive& src = sources.get(found.file, &ignored)->archive;
      const size_t root = found.extent;
      std::vector<size_t> ordered = src.reachable(root, l.cut);
      std::stable_sort(ordered.begin(), ordered.end(), [&](size_t x, size_t y) { return src.extents[x].origin < src.extents[y].origin; });
      std::map<size_t, size_t> new_index;
      for (size_t i : ordered) {
        new_index[i] = out.extents.size();
        Extent e;
        e.data = src.extents[i].data;
        e.phase = src.extents[i].phase;
        e.origin = src.extents[i].origin;
        out.extents.push_back(std::move(e));
      }
      for (size_t i : ordered) {
        std::vector<Pointer> ptrs;
        for (const auto& p : src.extents[i].pointers) {
          if (i == root && std::find(l.cut.begin(), l.cut.end(), p.field) != l.cut.end()) continue;
          if (auto t = new_index.find(p.target); t != new_index.end()) ptrs.push_back({p.field, t->second});
        }
        out.extents[new_index[i]].pointers = std::move(ptrs);
      }
      const size_t target = new_index[root];
      for (const auto& [extent, field] : r.locations) out.extents[extent].pointers.push_back({field, target});
    }
    out.strings.reset();
    data = out.serialize();
    result.sources = sources.order;
    result.status = Status::Resolved;
  } catch (const std::exception& e) {
    result.status = Status::Failed;
    result.error = e.what();
  }
  return result;
}

bool roundtrip(const std::vector<uint8_t>& in, std::vector<uint8_t>& out, std::string* error) {
  try { out = Archive::parse(in).serialize(); return true; }
  catch (const std::exception& e) { if (error) *error = e.what(); return false; }
}

}  // namespace slippi::gamefile
