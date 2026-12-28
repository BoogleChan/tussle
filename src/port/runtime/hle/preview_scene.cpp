// Preview scenes (preview_scene.h). Addresses are NTSC 1.02's, named as in the melee decomp:
//   state_machine (gm_1A3F.c) at 0x80479D30: routing {curr_mode, pending_mode, prev_mode, curr_state_id,
//     prev_state_id, next_state_id} at +0, the same backed up at +6, pending_mode_change at +0xC and
//     get_override at +0x10. runGameMode asks get_override at every state change; a mode it names runs
//     one state of that mode (its first) and the interrupted routing is put back afterwards.
//   gm_80479D58.unk_C at 0x80479D64: the scene loop (gm_801A4D34) ends when it is not 0 (gm_801A4B60).
//   gm_804D6720: the GameSceneInfo of the scene running (gm_801A4B88).
//   onEnterDebugVs (gmvsmode.c) at 0x801B13B8: GM_DEBUG_VS's match state; it fills gmVsMelee_StartData
//     (0x80480530: rules, stkind at +0xE; players from +0x60, 0x24 apart, character at +0).
// SPDX-License-Identifier: GPL-2.0-or-later
#include "preview_scene.h"

#include <cstdint>
#include <cstring>

#include "host.h"
#include "ppc.h"

namespace preview {
namespace {

constexpr uint32_t kStateMachine = 0x80479D30u;
constexpr uint32_t kPendingMode = kStateMachine + 1u, kBackupPendingMode = kStateMachine + 7u;
constexpr uint32_t kPendingModeChange = kStateMachine + 0xCu, kGetOverride = kStateMachine + 0x10u;
constexpr uint32_t kSceneExit = 0x80479D64u;
constexpr uint32_t kSceneInfo = 0x804D6720u;
constexpr uint32_t kMatchFrame = 0x8046B6C4u;
constexpr uint32_t kDebugVsEnter = 0x801B13B8u;
constexpr uint32_t kStartData = 0x80480530u;
// No code lives here: a dispatch entry in the launcher's part of guest memory (ppc.h), so the game's
// get_override pointer can name a host function.
constexpr uint32_t kOverride = 0x82FF0000u;
constexpr uint8_t kGmMenu = 0x01, kGmDebugVs = 0x0E, kGmCount = 0x2E;

struct Scene { const char* name; uint16_t stage; uint8_t fighters[2]; };
// Stages by the game's internal kind (StKind), fighters by character kind (CharacterKind).
constexpr Scene kScenes[] = {
    {"fod", 0x02 /* Fountain of Dreams */, {0x02 /* Fox */, 0x09 /* Marth */}},
};

ppc::Fn g_debug_vs_enter = nullptr;
std::string g_scene;               // asked for; empty when none
std::string g_waiting;             // asked for while the game was still booting
bool g_entered = false;            // the preview match's state started since the last request
uint32_t g_info = 0;               // its GameSceneInfo
uint32_t g_entered_frame = 0;      // the match frame counter when it did
uint32_t g_entered_retrace = 0;    // and the retrace
uint32_t g_previous_override = 0;  // get_override before ours
bool g_installed = false;          // ours is in get_override
bool g_ending = false;             // end(): leaving the preview match for the main menu

const Scene* find(const std::string& name) {
  for (const Scene& s : kScenes) if (name == s.name) return &s;
  return nullptr;
}

// get_override: the preview mode while a scene is wanted; otherwise whatever the game had there.
void override_fn(ppc::Context& c, uint8_t* m) {
  if (!g_scene.empty()) { c.r[3] = kGmDebugVs; return; }
  if (g_previous_override) { ppc::call(c, m, g_previous_override); return; }
  c.r[3] = kGmCount;
}

void debug_vs_enter(ppc::Context& c, uint8_t* m) {
  const uint32_t state = c.r[3];
  g_debug_vs_enter(c, m);
  const Scene* s = find(g_scene);
  if (!s) return;
  host::wr16(kStartData + 0xEu, s->stage);
  for (uint32_t i = 0; i < 2; ++i) {
    host::wr8(kStartData + 0x60u + 0x24u * i, s->fighters[i]);
    host::wr8(kStartData + 0x60u + 0x24u * i + 3u, 0);   // first costume
  }
  g_entered = true;
  g_info = state + 0xCu;   // GameModeState::info
  g_entered_frame = host::rd32(kMatchFrame);
  g_entered_retrace = host::retrace_count();
  host::log("preview: %s", s->name);
}

bool in_preview_match() { return g_entered && g_info && host::rd32(kSceneInfo) == g_info; }

}  // namespace

void install() {
  static bool done = false;
  if (done) return;
  done = true;
  ppc::set_hook(kOverride, override_fn);
  g_debug_vs_enter = ppc::set_hook(kDebugVsEnter, debug_vs_enter);
  if (!g_debug_vs_enter) {
    ppc::set_hook(kDebugVsEnter, nullptr);
    host::log("preview: the debug match hook is not installed; no preview scenes");
  }
}

namespace {
// The game's boot (the memory card checks, the progressive scan question) is left to finish: a
// preview waits for the title screen or anything after it.
bool safe_to_interrupt() {
  const uint8_t mode = host::rd8(kStateMachine);
  return mode != 0x27 /* progressive scan */ && mode != 0x28 /* boot */ && mode != 0x29 /* memory card */ &&
         mode != 0x2D /* online */;
}

void start(const std::string& scene) {
  g_scene = scene;
  g_ending = false;
  g_entered = false;   // the next start of the preview match is this one
  if (!g_installed) {
    g_previous_override = host::rd32(kGetOverride);
    host::wr32(kGetOverride, kOverride);
    g_installed = true;
  }
  host::wr32(kSceneExit, 1);
}

}  // namespace

void request(const std::string& asked) {
  // "fod|lagless": the scene, then what the launcher tells its versions apart by.
  const std::string scene = asked.substr(0, asked.find('|'));
  if (!g_debug_vs_enter || scene.empty() || !find(scene)) return;
  g_waiting = scene;
  tick();
}

void end() {
  g_waiting.clear();
  if (!g_installed) return;
  g_scene.clear();
  host::wr32(kGetOverride, g_previous_override);
  g_installed = false;
  // The main menu next: in the routing the override puts back, and asked for now.
  host::wr8(kPendingMode, kGmMenu);
  host::wr8(kBackupPendingMode, kGmMenu);
  host::wr8(kPendingModeChange, 1);
  host::wr32(kSceneExit, 1);
  g_ending = true;
}

void tick() {
  if (!g_waiting.empty() && safe_to_interrupt()) {
    start(g_waiting);
    g_waiting.clear();
    return;
  }
  if (g_ending) {
    // Until the preview match has really ended (its scene info is no longer the current one).
    if (in_preview_match()) host::wr32(kSceneExit, 1);
    else g_ending = false;
    return;
  }
  // A scene that started its loop after the request cleared the flag again: ask once more, until the
  // preview match has started.
  if (!g_scene.empty() && !g_entered) host::wr32(kSceneExit, 1);
}

bool active() { return !g_scene.empty() || !g_waiting.empty() || g_ending; }

bool picture_ready() {
  if (g_ending) return false;
  if (g_scene.empty()) return true;
  // The match's frames counting (loading is over) and a third of a second in: the screen faded in.
  return in_preview_match() && host::rd32(kMatchFrame) != g_entered_frame && host::retrace_count() - g_entered_retrace >= 20u;
}

bool game_in_fight() {
  const uint32_t info = host::rd32(kSceneInfo);
  if (!info || !host::try_ptr(info, 1) || in_preview_match()) return false;
  const uint8_t kind = host::rd8(info);   // GameSceneInfo::scene_kind: GS_VS 2, GS_SUDDEN_DEATH 3, GS_TRAINING 4
  return kind >= 2 && kind <= 4;
}

}  // namespace preview
