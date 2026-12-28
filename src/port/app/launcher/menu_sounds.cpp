// SPDX-License-Identifier: GPL-2.0-or-later
#include "menu_sounds.h"

#include <algorithm>

namespace launcher {

namespace {
uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
int16_t be16s(const uint8_t* p) { return (int16_t)((p[0] << 8) | p[1]); }

// lbAudioAx_80024030's table: 11 entries of {sound effect id, two parameters}.
constexpr uint32_t kMenuSoundTable = 0x803BC918u;
constexpr int kMenuSoundEntries = 11;
// The game's index for each of ours (back 0, select 1, move 2, error 3, Camera Mode's picture taken 6).
constexpr int kGameIndex[kMenuSoundCount] = {2, 1, 0, 3, 6};
}  // namespace

std::vector<int16_t> decode_dsp_adpcm(const uint8_t* data, size_t size, uint32_t start, uint32_t end,
                                      const int16_t coefs[16], int16_t hist1, int16_t hist2) {
  std::vector<int16_t> out;
  if (end < start || (size_t)(end / 2) >= size || end - start > (1u << 24)) return out;
  out.reserve(end - start + 1);
  int h1 = hist1, h2 = hist2;
  int scale = 1, index = 0;
  for (uint32_t addr = start; addr <= end; ++addr) {
    const uint32_t in_frame = addr & 15;
    const size_t frame = (size_t)(addr >> 4) * 8;
    if (frame + 8 > size) break;
    if (in_frame < 2) continue;                     // the frame's header byte, not samples
    const uint8_t header = data[frame];
    scale = 1 << (header & 15);
    index = (header >> 4) & 7;
    const uint8_t byte = data[frame + in_frame / 2];
    int nibble = (addr & 1) ? (byte & 15) : (byte >> 4);
    if (nibble >= 8) nibble -= 16;
    int s = ((nibble * scale) << 11) + 1024 + coefs[index * 2] * h1 + coefs[index * 2 + 1] * h2;
    s >>= 11;
    s = std::clamp(s, -32768, 32767);
    h2 = h1; h1 = s;
    out.push_back((int16_t)s);
  }
  return out;
}

bool load_menu_sounds(const std::function<bool(const char*, std::vector<uint8_t>&)>& disc_file,
                      const std::function<bool(uint32_t, void*, uint32_t)>& dol_read, SoundClip out[kMenuSoundCount]) {
  uint8_t table[kMenuSoundEntries * 12];
  if (!dol_read || !dol_read(kMenuSoundTable, table, sizeof table)) return false;
  std::vector<uint8_t> sem, ssm;
  if (!disc_file || !disc_file("smash2.sem", sem) || !disc_file("main.ssm", ssm)) return false;
  if (sem.size() < 0x10 || ssm.size() < 0x10) return false;
  // smash2.sem: bank count at 8, each bank's end id from 0x10, then one script offset per id.
  const uint32_t banks = be32(&sem[8]);
  if (!banks || banks > 256 || 0x10 + banks * 4ull > sem.size()) return false;
  const uint32_t bank0_end = be32(&sem[0x10]), ids = be32(&sem[0x10 + (banks - 1) * 4]);
  const size_t scripts = 0x10 + banks * 4ull;
  if (ids > 0x10000 || scripts + (ids + 1ull) * 4 > sem.size()) return false;
  // main.ssm: entry table size, data size, sound count; entries from 0x10, samples after them.
  const uint32_t header = be32(&ssm[0]), count = be32(&ssm[8]);
  const size_t data_at = 0x10ull + header;
  if (data_at > ssm.size() || count > 4096) return false;
  std::vector<size_t> entries;   // offset of each sound's entry
  for (size_t o = 0x10; o + 8 <= data_at && entries.size() < count;) {
    const uint32_t channels = be32(&ssm[o]);
    if (channels < 1 || channels > 2 || o + 8 + 0x40ull * channels > data_at) break;
    entries.push_back(o);
    o += 8 + 0x40ull * channels;
  }
  const uint8_t* data = ssm.data() + data_at;
  const size_t data_size = ssm.size() - data_at;
  bool all = true;
  for (int k = 0; k < kMenuSoundCount; ++k) {
    const uint32_t sfx = be32(&table[kGameIndex[k] * 12]);
    // The common bank's effects are main.ssm's; their script's 0x01 command names the sound, 0x06 its volume.
    if (sfx >= bank0_end || sfx >= ids) { all = false; continue; }
    const size_t begin = be32(&sem[scripts + sfx * 4ull]), end = be32(&sem[scripts + (sfx + 1ull) * 4]);
    if (begin >= end || end > sem.size()) { all = false; continue; }
    int sound = -1;
    float volume = 1.0f;
    for (size_t c = begin; c + 4 <= end; c += 4) {
      const uint8_t op = sem[c];
      const uint32_t arg = be32(&sem[c]) & 0xFFFFFF;
      if (op == 0x01 && sound < 0) sound = (int)arg;
      else if (op == 0x06) volume = std::clamp((float)arg / 255.0f, 0.0f, 1.0f);
      else if (op == 0x0E) break;
    }
    if (sound < 0 || (size_t)sound >= entries.size()) { all = false; continue; }
    const size_t e = entries[(size_t)sound];
    const uint32_t channels = be32(&ssm[e]), rate = be32(&ssm[e + 4]);
    if (rate < 4000 || rate > 96000) { all = false; continue; }
    std::vector<int16_t> ch[2];
    for (uint32_t c = 0; c < channels; ++c) {
      const uint8_t* p = &ssm[e + 8 + 0x40ull * c];
      int16_t coefs[16];
      for (int i = 0; i < 16; ++i) coefs[i] = be16s(p + 16 + i * 2);
      ch[c] = decode_dsp_adpcm(data, data_size, be32(p + 12), be32(p + 8), coefs, be16s(p + 52), be16s(p + 54));
    }
    if (ch[0].empty()) { all = false; continue; }
    if (channels == 1 || ch[1].size() != ch[0].size()) ch[1] = ch[0];
    SoundClip& clip = out[k];
    clip.rate = rate;
    clip.gain = volume;
    clip.stereo.resize(ch[0].size() * 2);
    for (size_t i = 0; i < ch[0].size(); ++i) { clip.stereo[i * 2] = ch[0][i]; clip.stereo[i * 2 + 1] = ch[1][i]; }
  }
  return all;
}

}  // namespace launcher
