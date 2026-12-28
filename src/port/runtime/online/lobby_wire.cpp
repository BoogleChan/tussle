// The lobby, module lobby_wire (see lobby_wire.h).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "lobby_wire.h"

namespace online::lobby::wire {
namespace {
const char kB64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
}

std::string base64(const std::string& in) {
  std::string out;
  out.reserve((in.size() + 2) / 3 * 4);
  size_t i = 0;
  for (; i + 2 < in.size(); i += 3) {
    const uint32_t v = (uint8_t)in[i] << 16 | (uint8_t)in[i + 1] << 8 | (uint8_t)in[i + 2];
    out += kB64[v >> 18]; out += kB64[v >> 12 & 63]; out += kB64[v >> 6 & 63]; out += kB64[v & 63];
  }
  if (i < in.size()) {
    const bool two = i + 1 < in.size();
    const uint32_t v = (uint8_t)in[i] << 16 | (two ? (uint8_t)in[i + 1] << 8 : 0);
    out += kB64[v >> 18]; out += kB64[v >> 12 & 63];
    out += two ? kB64[v >> 6 & 63] : '=';
    out += '=';
  }
  return out;
}

bool unbase64(const std::string& in, std::string* out) {
  if (in.size() % 4) return false;
  out->clear();
  out->reserve(in.size() / 4 * 3);
  for (size_t i = 0; i < in.size(); i += 4) {
    uint32_t v = 0;
    int pad = 0;
    for (int k = 0; k < 4; ++k) {
      const char c = in[i + k];
      int x;
      if (c >= 'A' && c <= 'Z') x = c - 'A';
      else if (c >= 'a' && c <= 'z') x = c - 'a' + 26;
      else if (c >= '0' && c <= '9') x = c - '0' + 52;
      else if (c == '+') x = 62;
      else if (c == '/') x = 63;
      else if (c == '=' && i + 4 == in.size() && k >= 2) { x = 0; ++pad; }
      else return false;
      if (pad && c != '=') return false;   // nothing after padding
      v = v << 6 | (uint32_t)x;
    }
    out->push_back((char)(v >> 16));
    if (pad < 2) out->push_back((char)(v >> 8 & 255));
    if (pad < 1) out->push_back((char)(v & 255));
  }
  return true;
}

json envelope(const char* op) { return {{"t", kType}, {"v", kVersion}, {"op", op}}; }

json request(const char* op, uint32_t req) {
  json m = envelope(op);
  m["req"] = req;
  return m;
}

std::string op_of(const json& d) {
  if (!d.is_object() || d.value("t", json()) != kType || d.value("v", json()) != kVersion) return {};
  const auto it = d.find("op");
  return it != d.end() && it->is_string() ? it->get<std::string>() : std::string();
}

std::vector<json> state_pieces(const Lobby& l) {
  const std::string all = lobby_json(l).dump();
  const int n = (int)((all.size() + kPieceBytes - 1) / kPieceBytes);
  std::vector<json> out;
  for (int i = 0; i < n; ++i) {
    json m = envelope("state");
    m["rev"] = l.rev;
    m["i"] = i;
    m["n"] = n;
    m["data"] = base64(all.substr((size_t)i * kPieceBytes, kPieceBytes));
    out.push_back(std::move(m));
  }
  return out;
}

json refused(uint32_t req, const std::string& why) {
  json m = envelope("refused");
  m["req"] = req;
  m["why"] = why.substr(0, 96);
  return m;
}

bool Assembler::add(const json& piece, Lobby* out, std::string* why) {
  auto bad = [&](const char* w) { if (why) *why = w; return false; };
  if (op_of(piece) != "state") return bad("not a state piece");
  const auto rev_it = piece.find("rev"), i_it = piece.find("i"), n_it = piece.find("n"), data_it = piece.find("data");
  if (rev_it == piece.end() || !rev_it->is_number_unsigned() || i_it == piece.end() || !i_it->is_number_integer() ||
      n_it == piece.end() || !n_it->is_number_integer() || data_it == piece.end() || !data_it->is_string())
    return bad("piece fields");
  const uint64_t rev = rev_it->get<uint64_t>();
  const int i = i_it->get<int>(), n = n_it->get<int>();
  if (n < 1 || n > kPiecesMax || i < 0 || i >= n) return bad("piece numbers");
  if (have_any_ && rev <= last_) { if (why) why->clear(); return false; }   // already have this or newer
  if (!parts_.empty() && rev < rev_) { if (why) why->clear(); return false; }   // older than the one in progress
  if (parts_.empty() || rev > rev_) { parts_.clear(); rev_ = rev; n_ = n; }
  if (n != n_) { parts_.clear(); return bad("piece count changed"); }
  std::string bytes;
  if (!unbase64(data_it->get<std::string>(), &bytes) || bytes.size() > kPieceBytes) { parts_.clear(); return bad("piece data"); }
  parts_[i] = std::move(bytes);
  if ((int)parts_.size() < n_) { if (why) why->clear(); return false; }
  std::string all;
  for (const auto& [k, v] : parts_) all += v;
  parts_.clear();
  json v = json::parse(all, nullptr, false);
  if (v.is_discarded()) return bad("state json");
  Lobby l;
  if (!lobby_from(v, &l, why)) return false;
  if (l.rev != rev) return bad("state revision");
  last_ = rev;
  have_any_ = true;
  *out = std::move(l);
  return true;
}

}  // namespace online::lobby::wire
