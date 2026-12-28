// SPDX-License-Identifier: GPL-2.0-or-later
#include "match_sounds.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

#include "audio_sinc.h"

namespace match_sounds {
namespace {
uint32_t be32(const uint8_t* p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
uint16_t be16(const uint8_t* p) { return (uint16_t)((p[0] << 8) | p[1]); }

// lbaudio_ax.c's ssm_files, by bank.
constexpr const char* kFiles[kBanks] = {
    "main.ssm",     "pokemon.ssm",  "nr_title.ssm", "nr_select.ssm", "nr_1p.ssm",   "nr_vs.ssm",    "captain.ssm", "clink.ssm",
    "dk.ssm",       "drmario.ssm",  "falco.ssm",    "fox.ssm",       "gkoopa.ssm",  "ice.ssm",      "kirby.ssm",   "koopa.ssm",
    "link.ssm",     "luigi.ssm",    "mario.ssm",    "mars.ssm",      "mewtwo.ssm",  "ness.ssm",     "peach.ssm",   "pichu.ssm",
    "pikachu.ssm",  "purin.ssm",    "samus.ssm",    "zs.ssm",        "yoshi.ssm",   "gw.ssm",       "ganon.ssm",   "emblem.ssm",
    "mhands.ssm",   "kirbytm.ssm",  "castle.ssm",   "corneria.ssm",  "greatbay.ssm", "kongo.ssm",   "mutecity.ssm", "onett.ssm",
    "zebes.ssm",    "garden.ssm",   "klaid.ssm",    "greens.ssm",    "venom.ssm",   "bigblue.ssm",  "fourside.ssm", "pupupu.ssm",
    "pstadium.ssm", "1padv.ssm",    "ending.ssm",   "nr_name.ssm",   "1pend.ssm",   "last.ssm",     "end.ssm"};

constexpr int kRate = 32000, kTick = 160;   // the driver's clock: a step every 5 ms
constexpr int kTickMs = 32;                 // samples of one of its five milliseconds
constexpr int kScripts = 0x60, kVoices = 0x40;
constexpr double kGroup = 223.0 / 255.0;    // the sound groups' volume in a match (fn_80024654: 0.88 x 254, cut to a whole number)

// ---------------------------------------------------------------- a sound's samples (DSP ADPCM), as the DSP reads them

struct Stream {
  const uint8_t* data = nullptr;
  size_t size = 0;
  uint32_t at = 0, end = 0, loop = 0;   // in nibbles
  bool loops = false, over = true;
  int16_t coefs[16] = {};
  int ps = 0, h1 = 0, h2 = 0, loop_ps = 0, loop_h1 = 0, loop_h2 = 0;
  int last[2] = {0, 0};                 // the samples either side of the one asked for
  uint32_t frac = 0;                    // how far between them, of 65536

  int next() {
    if (over) return 0;
    if ((at & 15) == 0) {
      if ((at >> 1) >= size) { over = true; return 0; }
      ps = data[at >> 1];
      at += 2;
    }
    if ((at >> 1) >= size) { over = true; return 0; }
    const uint8_t b = data[at >> 1];
    int n = (at & 1) ? b & 15 : b >> 4;
    if (n >= 8) n -= 16;
    const int k = (ps >> 4) & 7;
    const int v = std::clamp((n << (ps & 15)) + ((0x400 + coefs[k * 2] * h1 + coefs[k * 2 + 1] * h2) >> 11), -32768, 32767);
    h2 = h1;
    h1 = v;
    if (at++ >= end) {
      if (loops) { at = loop; ps = loop_ps; h1 = loop_h1; h2 = loop_h2; }
      else over = true;
    }
    return v;
  }
  // (The DSP's linear converter; the step in 65536ths of a sample.)
  int step(uint32_t ratio) {
    frac += ratio;
    while (frac >= 0x10000) { last[0] = last[1]; last[1] = next(); frac -= 0x10000; }
    return last[0] + (int)(((int64_t)(last[1] - last[0]) * frac) >> 16);
  }
};

// ---------------------------------------------------------------- synth.c: a voice

struct Voice {
  bool on = false, stopping = false, paused = false;
  int id = 0;                  // which script started it (its index), -1 let go
  int channels = 1, track = 0, priority = 5, group = 7;
  Stream stream[2];
  double rate = 1, pitch[2] = {1, 1};   // the file's rate over 32 kHz; the script's and the caller's pitch
  double volume[2] = {1, 1};            // the script's and the caller's
  int level = 0;                        // the volume envelope, of 32767
  int pan = 128;
  double main = 1, aux_a = 0, aux_b = 0;
  // The delay between the ears (HSD_SynthSFXUpdateMix's shifts, the ucode's ITD): what each ear hears comes from the
  // last 32 samples, one sample a millisecond closer to where it is to be.
  bool itd = false;
  int shift[2] = {0, 0}, shift_to[2] = {0, 0};
  float history[2][kTickMs] = {};
};

// HSD_SynthSFXUpdateMix's table (lbl_8040806C): the far ear's delay by how far off the middle the sound is.
int ear_delay(int off) {
  static const std::array<uint8_t, 128> table = [] {
    static constexpr uint8_t first[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
                                        14, 14, 15, 15, 16, 16, 17, 17, 18, 18, 19, 19, 20, 20, 21, 21, 22, 22, 22, 23, 23, 23, 23};
    static constexpr uint8_t until[][2] = {{57, 24}, {62, 25}, {68, 26}, {75, 27}, {83, 28}, {92, 29}, {102, 30}, {128, 31}};
    std::array<uint8_t, 128> t{};
    size_t i = 0;
    for (const uint8_t v : first) t[i++] = v;
    for (const auto& u : until) while (i < u[0]) t[i++] = u[1];
    return t;
  }();
  return table[(size_t)std::clamp(off, 0, 127)];
}

void update_mix(Voice& v, bool at_once) {
  v.shift_to[0] = v.pan < 0x80 ? ear_delay(0x7F - v.pan) : 0;
  v.shift_to[1] = v.pan < 0x80 ? 0 : ear_delay(v.pan - 0x80);
  if (v.shift_to[0] || v.shift_to[1] || v.itd) {
    if (!v.itd || at_once) { v.shift[0] = at_once ? v.shift_to[0] : 0; v.shift[1] = at_once ? v.shift_to[1] : 0; }
    v.itd = true;
  }
}

// ---------------------------------------------------------------- axdriver.c: a sound's script

struct Script {
  bool on = false;
  uint32_t sound = 0;                    // the number start() gave
  int voice = -1;
  bool fresh = false, asleep = false;
  uint32_t flags = 0, at = 0;            // where in smash2.sem
  int64_t due = 0;
  int sample = 0, track = 0, group = 7, priority = 5, loops = 0;
  bool forever = false;
  int volume = 255, own_volume = 255, pan = 128, own_pan = 128, pitch = 0, own_pitch = 0;
  int send[2] = {0, 0}, send_max[2] = {255, 255};
  uint64_t order = 0;
};

// ---------------------------------------------------------------- the two effects (axfx: reverb_std.c, delay.c)

struct Line {
  std::vector<float> at;
  size_t pos = 0;
  float last = 0;
  void make(size_t n) { at.assign(n, 0.0f); pos = 0; last = 0; }
  // What went in `size` samples ago, `in` in its place.
  float turn(float in) { const float out = at[pos]; at[pos] = in; if (++pos == at.size()) pos = 0; return out; }
};
struct Reverb {   // AXFXReverbStd with lbAudioAx_8002838C's settings
  Line pre[2], comb[2][2], pass[2][2];
  float low[2] = {}, comb_k[2] = {};
  void make() {
    static constexpr int lens[4] = {0x6FD, 0x7CF, 0x1B1, 0x95};
    for (int c = 0; c < 2; ++c) {
      pre[c].make(63);   // (its 0.002 s line goes round one short)
      low[c] = 0;
      for (int i = 0; i < 2; ++i) { comb[c][i].make((size_t)lens[i]); pass[c][i].make((size_t)lens[i + 2]); }
    }
    for (int i = 0; i < 2; ++i) comb_k[i] = std::pow(10.0f, (float)(lens[i] * -3) / (32000.0f * 1.88f));
  }
  float run(int c, float in) {
    constexpr float k = 0.5f, damping = 1.0f - (0.05f + 0.8f * 0.64f);
    const float x = pre[c].turn(in);
    float out = 0;
    for (int i = 0; i < 2; ++i) { Line& l = comb[c][i]; l.last = l.turn(x + comb_k[i] * l.last); out += l.last; }
    const auto all_pass = [&](Line& l, float v) { const float b = v + k * l.last, r = l.last - k * b; l.last = l.turn(b); return r; };
    out = all_pass(pass[c][0], out) * 0.3f;
    low[c] = out = out + damping * low[c];
    return 0.6f * all_pass(pass[c][1], out);
  }
};
struct Echo {     // AXFXDelay's own settings: 260 and 310 ms, 24% fed back, 35% out
  Line line[2];
  void make() { line[0].make(51 * 160); line[1].make(61 * 160); }
  float run(int c, float in) {
    Line& l = line[c];
    const float out = l.at[l.pos];
    l.turn(in + out * (30.0f / 128.0f));
    return out * (44.0f / 128.0f);
  }
};

// ---------------------------------------------------------------- what is asked for, and what plays

struct Ask {
  enum Kind : uint8_t { Start, Stop, StopTrack, Pan, Volume, Echo, Pause, StopAll, NewFiles } kind;
  uint32_t sound = 0;
  int id = 0, volume = 0, pan = 0, track = 0, channel = 0, pitch = 0;
};
std::mutex g_mutex;                          // the asks and the files, held for a moment by either side
std::vector<Ask> g_asks;
std::shared_ptr<const Files> g_files_next;
std::atomic<uint32_t> g_next{1};
std::atomic<int> g_level{100};
std::atomic<int> g_sounding{0};
std::atomic<bool> g_busy{false};

void ask(const Ask& a) {
  std::lock_guard<std::mutex> lk(g_mutex);
  if (g_asks.size() < 4096) g_asks.push_back(a);
  g_busy.store(true, std::memory_order_release);
}

// The output thread's own.
struct Engine {
  std::shared_ptr<const Files> files;
  Script scripts[kScripts];
  Voice voices[kVoices];
  int64_t clock = 0;
  uint64_t order = 0;
  bool paused = false;
  int echo_level = 1;
  int track_voice[256];
  Reverb reverb;
  Echo echo;
  int tail = 0;                    // ticks left of the effects' own sound
  std::vector<Ask> asks;
  // The 32 kHz sound made so far that the device has not taken, and the way to its rate.
  std::vector<float> made;
  size_t taken = 0;
  double phase = 0;
  host::audio_resampling::SincTable filter;

  Engine() { std::fill(std::begin(track_voice), std::end(track_voice), -1); reverb.make(); echo.make(); }

  void let_go(int voice) {         // the driver hears that a voice is over (AXDriverKillCallback)
    Voice& v = voices[voice];
    if (v.id >= 0 && scripts[v.id].on && scripts[v.id].voice == voice) { scripts[v.id].voice = -1; scripts[v.id].on = false; }
    v.id = -1;
  }
  void key_off(int voice) {
    if (voice < 0 || !voices[voice].on || voices[voice].stopping) return;
    let_go(voice);
    voices[voice].stopping = true;
    voices[voice].priority = 1;
  }
  void script_off(Script& s) {
    if (!s.on) return;
    const int v = s.voice;
    s.on = false;
    s.voice = -1;
    if (v >= 0) { voices[v].id = -1; key_off(v); }
  }

  static double cents(int c) { return std::pow(2.0, c / 1200.0); }
  static void sends(const Script& s, Voice& v) {   // AXDriverExec: the send levels
    const double a = std::clamp(s.send_max[0] * s.send[0] / 65535.0, 0.0, 1.0), b = std::clamp(s.send_max[1] * s.send[1] / 65535.0, 0.0, 1.0);
    v.main = (1.0 - a) * std::sqrt(1.0 - b);
    v.aux_a = std::sqrt(a);
    v.aux_b = std::sqrt(b) * std::sqrt(1.0 - a);
  }

  int free_voice(int priority) {
    int worst = -1;
    for (int i = 0; i < kVoices; ++i) {
      if (!voices[i].on) return i;
      if (voices[i].priority < priority && (worst < 0 || voices[i].priority < voices[worst].priority)) worst = i;
    }
    if (worst >= 0) let_go(worst);
    return worst;
  }

  // HSD_SynthSFXPlayWithGroup: one of the banks' samples begins.
  int play(int script, const Script& s) {
    const Files::Bank* bank = nullptr;
    for (const Files::Bank& b : files->banks)
      if ((uint32_t)s.sample >= b.first && (uint32_t)s.sample < b.first + b.entries.size()) { bank = &b; break; }
    if (!bank) return -1;
    if (s.track > 0) key_off(track_voice[s.track]);
    if (s.track > 0) track_voice[s.track] = -1;
    const int n = free_voice(s.priority);
    if (n < 0) return -1;
    const uint8_t* e = &bank->data[bank->entries[(uint32_t)s.sample - bank->first]];
    Voice& v = voices[n];
    v = Voice();
    v.on = true;
    v.id = script;
    v.channels = (int)be32(e);
    v.rate = be32(e + 4) / (double)kRate;
    v.track = s.track;
    v.priority = s.priority;
    v.group = s.group;
    for (int c = 0; c < v.channels; ++c) {
      const uint8_t* p = e + 8 + 0x40 * c;
      Stream& t = v.stream[c];
      t.data = &bank->data[bank->samples];
      t.size = bank->data.size() - bank->samples;
      t.loops = be16(p) != 0;
      t.loop = be32(p + 4);
      t.end = be32(p + 8);
      t.at = be32(p + 12);
      for (int i = 0; i < 16; ++i) t.coefs[i] = (int16_t)be16(p + 16 + i * 2);
      t.ps = be16(p + 50); t.h1 = (int16_t)be16(p + 52); t.h2 = (int16_t)be16(p + 54);
      t.loop_ps = be16(p + 56); t.loop_h1 = (int16_t)be16(p + 58); t.loop_h2 = (int16_t)be16(p + 60);
      t.over = t.at > t.end;
    }
    v.pitch[0] = cents(s.pitch);
    v.pitch[1] = cents(s.own_pitch);
    v.volume[0] = s.volume / 255.0;
    v.volume[1] = s.own_volume / 255.0;
    v.pan = (s.flags & kOwnPan) ? s.own_pan : s.pan;
    v.level = target(v);
    sends(s, v);
    update_mix(v, true);
    if (s.track > 0) track_voice[s.track] = n;
    return n;
  }
  static int target(const Voice& v) { return v.stopping || v.paused ? 0 : (int)(32767.0 * v.volume[1] * v.volume[0] * kGroup); }

  enum : uint32_t { kPlay = 1, kPriority = 2, kVolume = 4, kPan = 8, kPitch = 0x20, kOwnPitch = 0x40, kSends = 0x80, kSleep = 0x100, kOff = 0x200, kOwnPan = 0x20000 };

  // AXDriverExec: what the commands before a wait changed is done. False once the script is over.
  bool exec(int index) {
    Script& s = scripts[index];
    if (s.flags & kPlay) {
      const int n = play(index, s);
      if (n < 0) { s.on = false; return false; }
      s.voice = n;
      s.flags &= ~(uint32_t)(kPlay | kPriority | kVolume | kPitch | kOwnPitch | kOwnPan);
    }
    if (s.voice >= 0) {
      Voice& v = voices[s.voice];
      if (s.flags & kPriority) v.priority = s.priority;
      if (s.flags & kVolume) v.volume[0] = s.volume / 255.0;
      if (s.flags & kPan) { v.pan = s.pan; update_mix(v, false); }
      if (s.flags & kPitch) v.pitch[0] = cents(s.pitch);
      if (s.flags & kOwnPitch) v.pitch[1] = cents(s.own_pitch);
      if (s.flags & kSends) sends(s, v);
    }
    const uint32_t was = s.flags;
    s.flags &= kOwnPan;
    if (was & kSleep) { s.asleep = true; return false; }
    if (was & kOff) { script_off(s); return false; }
    return true;
  }

  static int wait_of(uint32_t w) {   // parseWait
    const uint32_t op = w >> 24;
    if (op == 0) return (int)(w & 0xFFFFFF);
    if ((op >= 6 && op <= 11) || (op >= 16 && op <= 19)) return (int)(w >> 8 & 0xFFFF);
    if (op == 12 || op == 13) return (int)(w >> 16 & 0xFF);
    return 0;
  }
  void interpret(int index) {        // AXDriverInterp
    Script& s = scripts[index];
    const std::vector<uint8_t>& sem = files->scripts;
    for (int guard = 0; s.due == clock; ++guard) {
      if (guard > 4096 || s.at + 4 > sem.size()) { s.asleep = true; return; }
      const uint32_t w = be32(&sem[s.at]), op = w >> 24;
      const int low = (int)(w & 0xFF), more = (int8_t)(w & 0xFF);
      const int wait = wait_of(w);
      if (wait && !exec(index)) return;
      s.due += wait;
      switch (op) {
        case 1: s.flags |= kPlay; s.sample = (int)(w & 0xFFFF); break;
        case 2: s.loops = (int)(w & 0xFFFF); if (!s.loops) s.forever = true; break;
        case 3: if (s.forever || s.loops) { s.at -= (w & 0xFFFFFF) * 4; --s.loops; } break;
        case 4: s.flags |= kPriority; s.priority = low; break;
        case 5: s.flags |= kPriority; s.priority = std::clamp(s.priority + more, 5, 0x1C); break;
        case 6: s.flags |= kVolume; s.volume = low; break;
        case 7: s.flags |= kVolume; s.volume = std::clamp(s.volume + more, 0, 255); break;
        case 8: s.flags |= kPan; s.pan = low; break;
        case 9: s.flags |= kPan; s.pan = std::clamp(s.pan + more, 0, 255); break;
        case 12: s.flags |= kPitch; s.pitch = (int16_t)(w & 0xFFFF); break;
        case 13: s.flags |= kPitch; s.pitch = std::clamp(s.pitch + (int16_t)(w & 0xFFFF), -0x2A30, 0x960); break;
        case 14: s.flags |= kSleep; exec(index); return;
        case 15: s.flags |= kOff; exec(index); return;
        case 16: s.flags |= kSends; s.send[0] = low; break;
        case 17: s.flags |= kSends; s.send[0] = std::clamp(s.send[0] + more, 0, 255); break;
        case 20: s.send_max[0] = low; break;
        default: break;   // (the echo's level is the stage's alone in a match: AXDriver_804D603C)
      }
      s.at += 4;
    }
  }

  void begin(const Ask& a) {
    if (!files || a.track < 0 || a.track > 255) return;
    const uint32_t at = files->script(a.id);
    if (!at) return;
    for (Script& s : scripts) {
      if (s.on) continue;
      s = Script();
      s.on = s.fresh = true;
      s.sound = a.sound;
      s.at = at;
      s.track = a.track;
      s.group = a.channel;
      s.own_volume = std::clamp(a.volume, 0, 255);
      s.own_pan = std::clamp(a.pan, 0, 255);
      s.own_pitch = a.pitch;
      s.send[1] = a.channel == 7 || a.channel == 8 ? echo_level : 0;
      s.flags = kOwnPan;
      s.order = ++order;
      return;
    }
  }
  Script* find(uint32_t sound) {
    for (Script& s : scripts) if (s.on && s.sound == sound) return &s;
    return nullptr;
  }
  void take(const Ask& a) {
    switch (a.kind) {
      case Ask::Start: begin(a); break;
      case Ask::Stop: if (Script* s = find(a.sound)) script_off(*s); break;
      case Ask::StopTrack: for (Script& s : scripts) if (s.on && s.track == a.track) script_off(s); break;
      case Ask::Pan:
        if (Script* s = find(a.sound)) {
          if (s->voice >= 0) { voices[s->voice].pan = std::clamp(a.pan, 0, 255); update_mix(voices[s->voice], false); }
          else { s->own_pan = std::clamp(a.pan, 0, 255); s->flags |= kOwnPan; }
        }
        break;
      case Ask::Volume:
        if (Script* s = find(a.sound)) {
          if (s->voice >= 0) voices[s->voice].volume[1] = std::clamp(a.volume, 0, 255) / 255.0;
          else s->own_volume = std::clamp(a.volume, 0, 255);
        }
        break;
      case Ask::Echo: echo_level = std::clamp(a.volume, 0, 255); break;
      case Ask::Pause: paused = a.volume != 0; for (Voice& v : voices) if (v.on) v.paused = paused; break;
      case Ask::StopAll: for (Script& s : scripts) script_off(s); for (int i = 0; i < kVoices; ++i) key_off(i); break;
      case Ask::NewFiles: break;   // (render)
    }
  }

  // One step of the driver's clock: the scripts, then 5 ms of sound.
  void tick(float* out) {
    ++clock;
    if (files) {
      int due[kScripts], n = 0;    // newest first, as the driver's list
      for (int i = 0; i < kScripts; ++i) if (scripts[i].on) due[n++] = i;
      std::sort(due, due + n, [&](int a, int b) { return scripts[a].order > scripts[b].order; });
      for (int k = 0; k < n; ++k) {
        Script& s = scripts[due[k]];
        if (!s.on) continue;
        if (paused) { if (!s.fresh) ++s.due; continue; }
        if (s.fresh) { s.fresh = false; s.due = clock; }
        if (!s.asleep && s.due == clock) interpret(due[k]);
      }
    }
    float a[2][kTick] = {}, b[2][kTick] = {};
    bool sent = false;
    int sounding = 0;
    for (int i = 0; i < kVoices; ++i) {
      Voice& v = voices[i];
      if (!v.on) continue;
      ++sounding;
      const int to = target(v);
      const int delta = std::clamp((to - v.level) / kTick, -20, 20);
      if (delta == 0) v.level = to;
      if (v.stopping && v.level == 0) { v.on = false; continue; }
      if (v.paused && v.level == 0) continue;
      render_voice(v, delta, out, a, b);
      sent |= v.aux_a > 0 || v.aux_b > 0;
      if (v.stream[0].over && (v.channels == 1 || v.stream[1].over) && v.stream[0].last[0] == 0 && v.stream[0].last[1] == 0) { let_go(i); v.on = false; }
    }
    if (sent) tail = 5 * kRate / kTick;   // (the echo's and the reverb's last, inaudible by then)
    if (tail > 0) {
      --tail;
      for (int c = 0; c < 2; ++c)
        for (int i = 0; i < kTick; ++i) {
          out[i * 2 + c] += back[c][i];   // AX hands an effect's sound back a step later
          back[c][i] = reverb.run(c, a[c][i]) + echo.run(c, b[c][i]);
        }
    }
    int waiting = 0;
    for (const Script& s : scripts) waiting += s.on;
    g_sounding.store(sounding, std::memory_order_relaxed);
    idle = !sounding && !waiting && tail == 0;
  }
  bool idle = true;
  float back[2][kTick] = {};

  void render_voice(Voice& v, int delta, float* out, float a[2][kTick], float b[2][kTick]) {
    const uint32_t ratio = (uint32_t)std::clamp(65536.0 * v.rate * v.pitch[0] * v.pitch[1], 0.0, 65536.0 * 16);
    const float side[2] = {(float)std::sqrt((255 - v.pan) / 255.0), (float)std::sqrt(v.pan / 255.0)};
    const float main = (float)v.main, to_a = (float)v.aux_a, to_b = (float)v.aux_b;
    for (int ms = 0; ms < kTick / kTickMs; ++ms) {
      float in[2][kTickMs];
      int level = v.level + delta * ms * kTickMs;
      for (int i = 0; i < kTickMs; ++i, level += delta)
        for (int c = 0; c < v.channels; ++c) in[c][i] = (float)v.stream[c].step(ratio) * (float)level / 32768.0f;
      for (int c = 0; c < 2; ++c) {   // each ear: a mono sound's one stream, a stereo sound's own
        const int from = v.channels == 2 ? c : 0;
        const int late = v.itd ? kTickMs - v.shift[c] : 0;   // the ear with the larger shift hears it sooner
        for (int i = 0; i < kTickMs; ++i) {
          const int k = i - late;
          const float s = (k < 0 ? v.history[from][kTickMs + k] : in[from][k]) * side[c];
          const int o = ms * kTickMs + i;
          out[o * 2 + c] += s * main;
          a[c][o] += s * to_a;
          b[c][o] += s * to_b;
        }
        if (v.shift[c] != v.shift_to[c]) v.shift[c] += v.shift[c] < v.shift_to[c] ? 1 : -1;
      }
      std::memcpy(v.history, in, sizeof(float) * kTickMs * (size_t)v.channels);
    }
    v.level += delta * kTick;
  }

  void render(float* out, size_t frames, double gain, double output_rate, uint32_t device_rate) {
    {
      std::lock_guard<std::mutex> lk(g_mutex);
      asks.swap(g_asks);
      g_asks.clear();
      for (const Ask& a : asks)
        if (a.kind == Ask::NewFiles) {
          for (Script& s : scripts) s.on = false;
          for (Voice& v : voices) v.on = false;   // (their samples are the old files')
          files.swap(g_files_next);               // the old ones go where set_files frees them, off this thread
        }
    }
    size_t from = 0;                              // what was asked before new files is over with
    for (size_t i = 0; i < asks.size(); ++i) if (asks[i].kind == Ask::NewFiles) from = i + 1;
    for (size_t i = 0; i < from; ++i) if (asks[i].kind == Ask::Echo || asks[i].kind == Ask::Pause) take(asks[i]);
    for (size_t i = from; i < asks.size(); ++i) take(asks[i]);
    if (!asks.empty()) idle = false;
    asks.clear();
    const int half = host::audio_resampling::SINC_TAPS / 2;
    if (idle && made.empty()) {
      std::lock_guard<std::mutex> lk(g_mutex);
      if (g_asks.empty()) g_busy.store(false, std::memory_order_release);
      return;
    }
    filter.build(device_rate, kRate);
    const double step = (double)kRate / output_rate;
    if (made.empty()) { made.assign((size_t)half * 2, 0.0f); taken = (size_t)half - 1; phase = 0; }
    const size_t need = taken + (size_t)(phase + step * (double)frames) + (size_t)filter.taps + 2;
    while (made.size() / 2 < need) {
      const size_t at = made.size();
      made.resize(at + kTick * 2, 0.0f);
      if (idle) quiet += kTick; else quiet = 0;
      if (!idle) tick(&made[at]);
    }
    const int before = filter.taps / 2 - 1;
    for (size_t i = 0; i < frames; ++i) {
      if ((int)taken >= before) {
        const float* base = made.data() + (taken - (size_t)before) * 2;
        const std::array<double, 2> s = filter.stereo(phase, [&](int o) { return base + (ptrdiff_t)(o + before) * 2; });
        out[i * 2] += (float)(s[0] * gain);
        out[i * 2 + 1] += (float)(s[1] * gain);
      }
      phase += step;
      const size_t n = (size_t)phase;
      phase -= (double)n;
      taken += n;
    }
    const size_t keep = taken > (size_t)filter.taps ? taken - (size_t)filter.taps : 0;
    if (keep) { made.erase(made.begin(), made.begin() + (ptrdiff_t)keep * 2); taken -= keep; }
    if (idle && quiet > (size_t)filter.taps * 2 + need) { made.clear(); quiet = 0; }
  }
  size_t quiet = 0;
};
Engine& engine() { static Engine e; return e; }
}  // namespace

// ---------------------------------------------------------------- the disc's files

const char* bank_file(int bank) { return bank >= 0 && bank < kBanks ? kFiles[bank] : ""; }

uint32_t Files::script(int id) const {
  if (id < 0 || id >= kNoSound) return 0;
  const size_t bank = (size_t)(id / 10000), k = (size_t)(id % 10000);
  if (bank >= bank_first.size()) return 0;
  const size_t i = bank_first[bank] + k;
  if (i >= script_at.size() || (bank + 1 < bank_first.size() && i >= bank_first[bank + 1])) return 0;
  return script_at[i];
}
int length(const Files& f, int id) {
  uint32_t at = f.script(id);
  if (!at) return 0;
  double seconds = 0, pitch = 0;
  int waited = 0, sample = -1;
  for (int guard = 0; guard < 256 && at + 4 <= f.scripts.size(); ++guard, at += 4) {
    const uint32_t w = be32(&f.scripts[at]), op = w >> 24;
    if (op == 12) pitch = (int16_t)(w & 0xFFFF);
    if (op == 1) sample = (int)(w & 0xFFFF);
    const int wait = op == 14 || op == 15 ? 1 : Engine::wait_of(w);
    if (wait && sample >= 0) {   // (what it plays begins at the first wait after it)
      for (const Files::Bank& b : f.banks) {
        if ((uint32_t)sample < b.first || (uint32_t)sample >= b.first + b.entries.size()) continue;
        const uint8_t* e = &b.data[b.entries[(uint32_t)sample - b.first]];
        const double rate = std::max(1u, be32(e + 4)) * std::pow(2.0, pitch / 1200.0);
        const uint32_t from = be32(e + 8 + 12), to = be32(e + 8 + 8);
        if (to > from) seconds = std::max(seconds, waited * (double)kTick / kRate + (to - from) / 16.0 * 14.0 / rate);
        break;
      }
      sample = -1;
    }
    if (op == 3 || op == 14 || op == 15) break;   // round again, or over
    waited += wait;
  }
  return (int)std::ceil(seconds * 60.0);
}
bool Files::has(int id) const { return script(id) && !banks[id / 10000].entries.empty(); }

std::shared_ptr<const Files> load(const ReadFile& read, uint64_t wanted, bool english) {
  const std::string folder = english ? "audio/us/" : "audio/";
  auto f = std::make_shared<Files>();
  if (!read || !read((folder + "smash2.sem").c_str(), f->scripts)) return nullptr;
  // AXDriver_8038DA70: four lists, each its length and then its words; the third the banks' first scripts, the fourth
  // where each script is.
  const std::vector<uint8_t>& s = f->scripts;
  size_t at = 0;
  for (int list = 0; list < 4; ++list) {
    if (at + 4 > s.size()) return nullptr;
    const uint32_t n = be32(&s[at]);
    at += 4;
    if (n > 0x10000 || at + (size_t)n * 4 > s.size()) return nullptr;
    std::vector<uint32_t> words(n);
    for (uint32_t i = 0; i < n; ++i) words[i] = be32(&s[at + i * 4]);
    at += (size_t)n * 4;
    if (list == 2) f->bank_first = std::move(words);
    if (list == 3) f->script_at = std::move(words);
  }
  for (int b = 0; b < kBanks; ++b) {
    if (b != 0 && !(wanted >> b & 1)) continue;
    Files::Bank& bank = f->banks[b];
    std::vector<uint8_t>& d = bank.data;
    if (!read((folder + kFiles[b]).c_str(), d) || d.size() < 0x10) { d.clear(); continue; }
    const uint64_t samples = 0x10ull + be32(&d[0]);
    const uint32_t count = be32(&d[8]);
    if (samples > d.size() || count > 4096) { d.clear(); continue; }
    bank.first = be32(&d[12]);
    bank.samples = (uint32_t)samples;
    for (size_t o = 0x10; o + 8 <= samples && bank.entries.size() < count;) {
      const uint32_t channels = be32(&d[o]);
      if (channels < 1 || channels > 2 || o + 8 + 0x40ull * channels > samples) break;
      bank.entries.push_back((uint32_t)o);
      o += 8 + 0x40ull * channels;
    }
  }
  return f;
}

// ---------------------------------------------------------------- asking

void set_files(std::shared_ptr<const Files> files) {
  std::shared_ptr<const Files> old;   // freed here, after the lock
  std::lock_guard<std::mutex> lk(g_mutex);
  old.swap(g_files_next);
  g_files_next = std::move(files);
  g_asks.erase(std::remove_if(g_asks.begin(), g_asks.end(), [](const Ask& a) { return a.kind == Ask::NewFiles; }), g_asks.end());
  g_asks.push_back(Ask{Ask::NewFiles});
  g_busy.store(true, std::memory_order_release);
}
uint32_t start(int id, int volume, int pan, int track, int channel, int pitch) {
  uint32_t sound = g_next.fetch_add(1);
  if (!sound) sound = g_next.fetch_add(1);
  Ask a{Ask::Start, sound};
  a.id = id; a.volume = volume; a.pan = pan; a.track = track; a.channel = channel; a.pitch = pitch;
  ask(a);
  return sound;
}
void stop(uint32_t sound) { ask(Ask{Ask::Stop, sound}); }
void stop_track(int track) { Ask a{Ask::StopTrack}; a.track = track; ask(a); }
void set_pan(uint32_t sound, int pan) { Ask a{Ask::Pan, sound}; a.pan = pan; ask(a); }
void set_volume(uint32_t sound, int volume) { Ask a{Ask::Volume, sound}; a.volume = volume; ask(a); }
void set_echo(int level) { Ask a{Ask::Echo}; a.volume = level; ask(a); }
void set_paused(bool paused) { Ask a{Ask::Pause}; a.volume = paused; ask(a); }
void stop_all() { ask(Ask{Ask::StopAll}); }
void set_level(int percent) { g_level.store(std::clamp(percent, 0, 100)); }
bool active() { return g_busy.load(std::memory_order_acquire); }
int playing() { return g_sounding.load(std::memory_order_relaxed); }

void mix(float* out, size_t frames, double master, double output_rate, uint32_t device_rate) {
  if (!active()) return;
  output_rate = std::max(1.0, output_rate);
  if (!device_rate) device_rate = (uint32_t)std::lround(output_rate);
  engine().render(out, frames, master * g_level.load() / 100.0, output_rate, device_rate);
}
void mix(int16_t* out, size_t frames, double master, double output_rate, uint32_t device_rate) {
  if (!active()) return;
  static thread_local std::vector<float> pcm;
  pcm.assign(out, out + frames * 2);
  mix(pcm.data(), frames, master, output_rate, device_rate);
  for (size_t i = 0; i < frames * 2; ++i) out[i] = (int16_t)std::lround(std::clamp((double)pcm[i], -32768.0, 32767.0));
}

}  // namespace match_sounds
