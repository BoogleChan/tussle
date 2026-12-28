// Melee's saved name tags as the lobby's profiles know them (docs/lobby-ports-2026-12-23.md): the save's text bytes
// (Shift JIS, four letters of two bytes), and the same as the launcher's font writes them. The game gives the list
// (MuHostApi::lobby_profile) and saves the ones made in the profile maker.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace launcher::name_tag {

inline constexpr int kLetters = 4;

// Full-width Shift JIS of an ASCII character, as the game stores a tag's; 0: Name Entry has none.
inline uint16_t code_of(char c) {
  if (c >= '0' && c <= '9') return (uint16_t)(0x824F + (c - '0'));
  if (c >= 'A' && c <= 'Z') return (uint16_t)(0x8260 + (c - 'A'));
  if (c >= 'a' && c <= 'z') return (uint16_t)(0x8281 + (c - 'a'));
  switch (c) {
    case ' ': return 0x8140; case ',': return 0x8143; case '.': return 0x8144; case ':': return 0x8146;
    case '?': return 0x8148; case '!': return 0x8149; case '/': return 0x815E; case '~': return 0x8160;
    case '\'': return 0x8166; case '"': return 0x8168; case '(': return 0x8169; case ')': return 0x816A;
    case '+': return 0x817B; case '-': return 0x817C; case '=': return 0x8181; case '<': return 0x8183;
    case '>': return 0x8184; case '$': return 0x8190; case '%': return 0x8193; case '#': return 0x8194;
    case '&': return 0x8195; case '*': return 0x8196; case '@': return 0x8197;
    default: return 0;
  }
}
// The save's bytes as text; a letter the font hasn't (kana) as '*'.
inline std::string text(const std::string& bytes) {
  std::string out;
  for (size_t i = 0; i < bytes.size();) {
    const uint8_t a = (uint8_t)bytes[i];
    if (a < 0x80) { out += (char)a; ++i; continue; }
    if (i + 1 >= bytes.size()) break;
    const uint16_t w = (uint16_t)(a << 8 | (uint8_t)bytes[i + 1]);
    char c = '*';
    for (int k = 32; k < 127; ++k) if (code_of((char)k) == w) { c = (char)k; break; }
    out += c;
    i += 2;
  }
  return out;
}
// A typed tag as the save has it: the first four letters it can write, without spaces at the end; empty: nothing left.
inline std::string bytes(const std::string& typed) {
  std::string s = typed.substr(0, (size_t)kLetters), out;
  while (!s.empty() && s.back() == ' ') s.pop_back();
  for (char c : s) if (const uint16_t w = code_of(c)) { out += (char)(w >> 8); out += (char)(w & 0xFF); }
  return s.find_first_not_of(' ') == std::string::npos ? std::string() : out;
}

}  // namespace launcher::name_tag
