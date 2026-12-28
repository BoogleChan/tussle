// The port's rows in Melee's own menus (options_entry.h): Options > Port Settings, Data > Replay,
// Data > Cosmetics.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "options_entry.h"

#include <cstring>
#include <string>
#include <vector>

#include "host.h"
#include "options_label.h"
#include "ppc.h"
#include "slippi_playback.h"

namespace options_entry {
namespace {

// ---- the game (NTSC 1.02; mnmain.c, sislib.c, tobj.c, symbols.txt) ---------------------------------
constexpr uint32_t kSceneEnter = 0x8022DDA8u;      // mnMain_Scene_OnEnter: loads MnMaAll, builds the menu
constexpr uint32_t kMenuGObjThink = 0x8022AFECu;   // fn_8022AFEC: the open menu's proc (cursor, labels, description)
constexpr uint32_t kOptionsThink = 0x8022D104u;    // mn_8022D104: the Options menu's input
constexpr uint32_t kDataThink = 0x8022CE6Cu;       // mn_8022CE6C: the Data menu's input
constexpr uint32_t kIsShown = 0x80229938u;         // mn_80229938: whether an entry of a menu is shown
// Its test for the Options menu's fourth entry: `cmpwi r3,4; bne; cmpwi r4,3; bne; li r3,0; b`. The
// `li r3,0` becomes `li r3,1`.
constexpr uint32_t kHiddenAnswer = 0x802299ACu, kLiR3Zero = 0x38600000u, kLiR3One = 0x38600001u;
constexpr uint32_t kFlow = 0x804A04F0u;            // mn_804A04F0 (MenuFlow): cur_menu +0, hovered +2, buttons +8 (u64), entering_menu +0x11
constexpr uint32_t kMenuKinds = 0x803EB6B0u;       // mn_803EB6B0 (MenuKindData, 0x14 each): anim_loop +0, descriptions +8, count +0xC
constexpr uint32_t kSisTables = 0x804D1124u;       // HSD_SisLib_804D1124: each font's string table
constexpr uint32_t kSetText = 0x803A6368u;         // HSD_SisLib_803A6368(text, index): a text object shows a string
constexpr uint32_t kMemAlloc = 0x8037F1E4u;        // HSD_MemAlloc: the scene's heap
constexpr uint32_t kMtxDirty = 0x803732E8u;        // HSD_JObjSetMtxDirtySub: a joint and those under it are worked out again
constexpr uint32_t kPlaySfx = 0x80024030u;         // lbAudioAx_80024030(1): the menus' "forward" sound
constexpr uint32_t kCursorModel = 0x804A0538u;     // MenMainCursor_Top (StaticModelDesc): matanim_joint at +8

constexpr int kOptionsMenu = 4;        // MENU_KIND_SETTINGS
constexpr int kOptionsSlot = 3;        // SEL_SETTINGS_3, the hidden one
constexpr int kOptionsLabel = 22;      // its label in the plates' texture animation (frame 80 + 2*3): the empty picture
constexpr int kScreenDisplay = 2;      // the Options entry whose description lends its look to ours
constexpr int kDataMenu = 5;           // MENU_KIND_DATA: Snapshots, Archives, Sound Test, Melee Records, Special
constexpr int kDataCount = 5;          // its entries in the game
constexpr int kDataSlot = 5;           // ours, after Special: Replay, then Cosmetics
constexpr int kDataRows = 2;           // how many of ours
constexpr int kDataSpecial = 4;        // SEL_DATA_SPECIAL: its preview picture (a data folder, a timer, video frames) is ours too
constexpr uint32_t kConfirm = 0x10u, kUp = 0x01u, kDown = 0x02u;   // MenuInput_*
constexpr uint32_t kLoopSize = 12;     // AnimLoopSettings: start, end, loop frames
// HSD_Text: font_idx +0x4F, sis_buffer +0x5C. MainMenuData: menu_kind +0, hovered +1, tree[42] +4,
// description +0xAC (plates: tree[4 + n], their cursor model the plate's child). HSD_GObj: user_data +0x2C.
// HSD_JObj: next +8, child +0x10, dobj +0x18, place +0x38. HSD_DObj: next +4, mobj +8. HSD_MObj: tobj +8.
// HSD_TObj: next +8, imagedesc +0x58, imagetbl +0x68. HSD_ImageDesc: image_ptr +0, width +4,
// height +6, format +8 (2: IA4), 0x18 bytes.

const char kPortSettingsText[] = "Change the port settings for video, CRT and more.";
// The Data menu's rows of ours: the label, the description, whose preview, the in-game menu's page.
// The preview is a loop of the menu's own picture (AnimLoopSettings): Special's (a data folder, a timer, video
// frames), and one of Trophies' (figures of fighters).
struct DataRow { const char* label; const char* text; float preview[3]; const char* page; };
constexpr DataRow kRows[kDataRows] = {
    {"Replay", "Watch your replays, their statistics and clips.", {1800, 1849, 1820}, "replays"},
    {"Cosmetics", "Make your own colors for fighters and stages.", {1100, 1149, 1120}, "cosmetics"}};

ppc::Fn g_scene_enter = nullptr, g_menu_think = nullptr, g_options_think = nullptr, g_data_think = nullptr;
bool g_shown = false;          // Port Settings is in the menu (the game's test changed and runs from RAM)
bool g_data_row = false;       // Replay and Cosmetics are in the Data menu this scene
uint32_t g_data_loops = 0, g_data_texts = 0;   // the Data menu's own tables, as the game has them
uint32_t g_options_sis = 0, g_data_sis[kDataRows] = {};   // our description strings in this scene's heap (0: not made yet)
uint32_t g_data_desc[kDataRows] = {};   // the Data rows' label pictures (ImageDescs) in this scene's heap
std::vector<uint8_t> g_port_label, g_data_label[kDataRows];   // the composed labels, IA4, made once
std::string g_page;            // the in-game menu's page asked for by the last row pressed

// HSD_MemAlloc on the scene's heap, `align`ed (the extra is not given back; the scene's heap goes with it).
uint32_t guest_alloc(ppc::Context& c, uint8_t* m, uint32_t bytes, uint32_t align) {
  c.r[3] = bytes + align;
  ppc::call(c, m, kMemAlloc);
  const uint32_t at = c.r[3];
  return at ? (at + align - 1) & ~(align - 1) : 0;
}

bool copy_to_guest(uint32_t at, const std::vector<uint8_t>& bytes) {
  uint8_t* p = host::try_ptr(at, (uint32_t)bytes.size());
  if (!p) return false;
  std::memcpy(p, bytes.data(), bytes.size());
  host::mark_ram_write(at, (uint32_t)bytes.size());
  return true;
}

// Shows the hidden Options entry: the game's own test answers "shown" for it. The changed function
// runs from RAM, with Slippi's change to its end (a hook into Slippi's code table) followed there too.
bool show_entry() {
  const uint32_t now = host::rd32(kHiddenAnswer);
  if (now == kLiR3One) return true;
  if (now != kLiR3Zero) {
    host::log("options: mn_80229938 is not the one expected (%08X at %08X); Port Settings not added", now, kHiddenAnswer);
    return false;
  }
  // Slippi's hook at 802299F0 jumps to its code in the code table, which jumps back to 802299F4.
  uint32_t cave_lo = 0, cave_hi = 0;
  const uint32_t branch = host::rd32(0x802299F0u);
  if ((branch >> 26) == 18 && !(branch & 3)) {
    uint32_t li = branch & 0x03FFFFFCu;
    if (li & 0x02000000u) li |= 0xFC000000u;
    cave_lo = 0x802299F0u + li;
    for (uint32_t a = cave_lo; a < cave_lo + 0x400u; a += 4) {
      const uint32_t w = host::rd32(a);
      if ((w >> 26) != 18 || (w & 3)) continue;
      uint32_t d = w & 0x03FFFFFCu;
      if (d & 0x02000000u) d |= 0xFC000000u;
      if (a + d == 0x802299F4u) { cave_hi = a + 4; break; }
    }
    if (!cave_hi) {
      host::log("options: Slippi's code at 802299F0 (to %08X) does not come back; Port Settings not added", cave_lo);
      return false;
    }
  }
  host::wr32(kHiddenAnswer, kLiR3One);
  if (cave_hi) ppc::add_ram_code_range(cave_lo, cave_hi);
  if (!ppc::redirect_to_interpreter(kIsShown)) {
    host::wr32(kHiddenAnswer, kLiR3Zero);
    if (cave_hi) ppc::remove_ram_code_range(cave_lo, cave_hi);
    host::log("options: mn_80229938 could not run from RAM; Port Settings not added");
    return false;
  }
  // Every caller calls it (none has it built in), so the redirect reaches them all.
  host::log("options: Port Settings shown (mn_80229938 runs from RAM%s)", cave_hi ? ", with Slippi's code" : "");
  return true;
}

// The Data menu gets a sixth and a seventh entry. Its count is 5, and the arrays the menu reads by entry (preview
// loops, description strings) hold 5: they are copied into the scene's heap with ours added, and the
// menu's table points at the copies. Done before the scene builds its first menu; each scene again
// (the copies go with its heap). The cursor's wrap-round is the Data menu's own code: data_think.
void add_data_row(ppc::Context& c, uint8_t* m) {
  g_data_row = false;
  const uint32_t kind = kMenuKinds + 0x14u * kDataMenu;
  const uint32_t loops = host::rd32(kind), texts = host::rd32(kind + 8);
  const int count = host::rd8(kind + 0xC);
  if (!g_data_loops) {   // the game's own, the first time (later scenes find our copies there)
    if (count != kDataCount || !loops || !texts) {
      host::log("options: the Data menu is not the one expected (%d entries); Replay and Cosmetics not added", count);
      return;
    }
    g_data_loops = loops;
    g_data_texts = texts;
  }
  if (!host::try_ptr(g_data_loops, kLoopSize * kDataCount) || !host::try_ptr(g_data_texts, 2 * kDataCount)) return;
  std::vector<uint8_t> new_loops(host::try_ptr(g_data_loops), host::try_ptr(g_data_loops) + kLoopSize * kDataCount);
  for (const DataRow& row : kRows)
    for (float f : row.preview) {
      uint32_t v;
      std::memcpy(&v, &f, 4);
      for (int s = 24; s >= 0; s -= 8) new_loops.push_back((uint8_t)(v >> s));
    }
  std::vector<uint8_t> new_texts(host::try_ptr(g_data_texts), host::try_ptr(g_data_texts) + 2 * kDataCount);
  // Special's string, until fix_description puts ours in its place while the entry is hovered.
  for (int row = 0; row < kDataRows; ++row)
    for (int i = 0; i < 2; ++i) new_texts.push_back(new_texts[(size_t)(2 * kDataSpecial + i)]);
  const uint32_t at_loops = guest_alloc(c, m, (uint32_t)new_loops.size(), 4);
  const uint32_t at_texts = guest_alloc(c, m, (uint32_t)new_texts.size(), 4);
  if (!at_loops || !at_texts || !copy_to_guest(at_loops, new_loops) || !copy_to_guest(at_texts, new_texts)) {
    // Back to the game's five.
    host::wr32(kind, g_data_loops);
    host::wr32(kind + 8, g_data_texts);
    host::wr8(kind + 0xC, (uint8_t)kDataCount);
    return;
  }
  host::wr32(kind, at_loops);
  host::wr32(kind + 8, at_texts);
  host::wr8(kind + 0xC, (uint8_t)(kDataCount + kDataRows));
  g_data_row = true;
}

options_label::Picture read_label(uint32_t desc) {
  if (!desc || !host::try_ptr(desc, 0x18)) return {};
  const uint32_t pixels = host::rd32(desc);
  const int w = host::rd16(desc + 4), h = host::rd16(desc + 6);
  if (host::rd32(desc + 8) != 2 || w != options_label::kWidth || h != options_label::kHeight) return {};
  const uint8_t* p = host::try_ptr(pixels, (uint32_t)(((w + 7) / 8 * 8) * ((h + 3) / 4 * 4)));   // IA4: a byte a texel, whole tiles
  return p ? options_label::decode_ia4(p, w, h) : options_label::Picture{};
}

// The plates' labels: the fourth material animation joint of MenMainCursor_Top (lb_8001204C's
// cursor_parts[1]), its texture animation's image table.
uint32_t label_table(uint32_t* count) {
  std::vector<uint32_t> order, stack{host::rd32(kCursorModel + 8)};
  while (!stack.empty() && order.size() < 64) {
    const uint32_t j = stack.back();
    stack.pop_back();
    if (!j || !host::try_ptr(j, 12)) continue;
    order.push_back(j);
    stack.push_back(host::rd32(j + 4));   // next, after the children
    stack.push_back(host::rd32(j + 0));   // child
  }
  if (order.size() < 4) return 0;
  const uint32_t matanim = host::rd32(order[3] + 8);
  if (!matanim || !host::try_ptr(matanim, 16)) return 0;
  const uint32_t texanim = host::rd32(matanim + 8);
  if (!texanim || !host::try_ptr(texanim, 0x18)) return 0;
  *count = host::rd16(texanim + 0x14);
  return host::rd32(texanim + 0xC);
}

// A label made once from the game's letters (IA4 bytes); empty when it cannot be made.
const std::vector<uint8_t>& make_label(std::vector<uint8_t>& cache, const char* text, uint32_t table, uint32_t count) {
  if (!cache.empty()) return cache;
  options_label::Picture pic;
  std::string why;
  auto label = [&](int i) { return i < (int)count ? read_label(host::rd32(table + 4u * (uint32_t)i)) : options_label::Picture{}; };
  if (!options_label::compose(text, label, pic, &why)) host::log("options: the label \"%s\" could not be made (%s)", text, why.c_str());
  else cache = options_label::encode_ia4(pic);
  return cache;
}

// The labels, after the scene has loaded MnMaAll: Port Settings' empty picture becomes its label, and
// Replay and Cosmetics get pictures of their own (menu_think puts them on their plates).
void put_labels(ppc::Context& c, uint8_t* m) {
  uint32_t count = 0;
  const uint32_t table = label_table(&count);
  if (!table || count <= kOptionsLabel || !host::try_ptr(table, count * 4)) {
    host::log("options: the plates' labels were not found; the port's rows have no labels");
    return;
  }
  if (g_shown) {
    const uint32_t ours = host::rd32(table + 4u * kOptionsLabel);
    if (!ours || !host::try_ptr(ours, 0x18)) {
    } else if (host::rd16(ours + 4) != 8 || host::rd16(ours + 6) != 4 || host::rd32(ours + 8) != 2) {
      host::log("options: the entry's label is not the empty one (%ux%u); left as it is", host::rd16(ours + 4), host::rd16(ours + 6));
    } else {
      const std::vector<uint8_t>& ia4 = make_label(g_port_label, "Port Settings", table, count);
      const uint32_t at = ia4.empty() ? 0 : guest_alloc(c, m, (uint32_t)ia4.size(), 32);
      if (at && copy_to_guest(at, ia4)) {
        host::wr32(ours, at);
        host::wr16(ours + 4, (uint16_t)options_label::kWidth);
        host::wr16(ours + 6, (uint16_t)options_label::kHeight);
        host::mark_ram_write(ours, 8);
      }
    }
  }
  for (int row = 0; g_data_row && row < kDataRows; ++row) {
    const std::vector<uint8_t>& ia4 = make_label(g_data_label[row], kRows[row].label, table, count);
    const uint32_t at = ia4.empty() ? 0 : guest_alloc(c, m, (uint32_t)ia4.size(), 32);
    const uint32_t desc = at ? guest_alloc(c, m, 0x18, 4) : 0;
    if (desc && copy_to_guest(at, ia4)) {
      std::vector<uint8_t> d(0x18, 0);
      d[0] = (uint8_t)(at >> 24); d[1] = (uint8_t)(at >> 16); d[2] = (uint8_t)(at >> 8); d[3] = (uint8_t)at;
      d[4] = 0; d[5] = (uint8_t)options_label::kWidth; d[6] = 0; d[7] = (uint8_t)options_label::kHeight;
      d[11] = 2;   // IA4; no mipmaps, LOD 0
      if (copy_to_guest(desc, d)) g_data_desc[row] = desc;
    }
  }
}

// Our Data plates' labels: a plate's label texture shows a picture of the game's (the animation's frame
// for a sixth entry falls on Special's), so its TObj is pointed at our picture whenever the game
// has set it again (the menu built, the cursor on or off it). Our plates are the last ones with a
// cursor model (Sound Test may be locked, and has none then); the label is the TObj animated from the
// label table.
void put_data_label(uint32_t data, int row) {
  if (!g_data_desc[row]) return;
  uint32_t count = 0;
  const uint32_t table = label_table(&count);
  if (!table) return;
  uint32_t last[kDataRows] = {};   // the last plates' cursor models, in order
  for (int plate = 0; plate < 10; ++plate) {
    const uint32_t j = host::rd32(data + 4u + 4u * (uint32_t)(4 + plate));
    if (!j || !host::try_ptr(j, 0x20) || !host::rd32(j + 0x10)) continue;
    for (int i = 0; i + 1 < kDataRows; ++i) last[i] = last[i + 1];
    last[kDataRows - 1] = host::rd32(j + 0x10);
  }
  const uint32_t cursor = last[row];
  if (!cursor || !host::try_ptr(cursor, 0x20)) return;
  std::vector<uint32_t> order, stack{cursor};   // the cursor model's joints, depth first
  while (!stack.empty() && order.size() < 8) {
    const uint32_t j = stack.back();
    stack.pop_back();
    if (!j || !host::try_ptr(j, 0x20)) continue;
    order.push_back(j);
    if (j != cursor) stack.push_back(host::rd32(j + 0x8));   // next, after the children (not the cursor model's own)
    stack.push_back(host::rd32(j + 0x10));                     // child
  }
  if (order.size() < 4) return;
  for (uint32_t dobj = host::rd32(order[3] + 0x18), n = 0; dobj && n < 16 && host::try_ptr(dobj, 0x18); dobj = host::rd32(dobj + 4), ++n) {
    const uint32_t mobj = host::rd32(dobj + 8);
    if (!mobj || !host::try_ptr(mobj, 0x10)) continue;
    for (uint32_t tobj = host::rd32(mobj + 8), k = 0; tobj && k < 8 && host::try_ptr(tobj, 0x6C); tobj = host::rd32(tobj + 8), ++k)
      if (host::rd32(tobj + 0x68) == table && host::rd32(tobj + 0x58) != g_data_desc[row]) host::wr32(tobj + 0x58, g_data_desc[row]);
  }
}

// Data's seven plates. No menu of the game's has seven rows: its layout for seven (MenMainConTop_Top's plate joints
// at frame 7) runs the last three into each other. These are places on that layout's own curve, evenly apart on
// the screen, from its first plate to its last (the same as mnmain.c's mn_port_data_places).
constexpr float kDataPlaces[kDataCount + kDataRows][3] = {
    { 16.854f, -2.741f, -5.320f },
    { 17.463f, -0.178f, -5.318f },
    { 17.747f, 2.205f, -5.112f },
    { 17.381f, 3.946f, -4.178f },
    { 16.859f, 5.471f, -3.001f },
    { 16.095f, 6.764f, -1.560f },
    { 15.083f, 7.848f, 0.117f },
};
void put_data_places(ppc::Context& c, uint8_t* m, uint32_t data) {
  uint32_t plates[10];
  int count = 0;
  for (int i = 0; i < 10; ++i) {
    const uint32_t j = host::rd32(data + 4u + 4u * (uint32_t)(4 + i));
    if (j && host::try_ptr(j, 0x44) && host::rd32(j + 0x10)) plates[count++] = j;
  }
  if (count != kDataCount + kDataRows) return;   // Sound Test locked: six rows, the game's layout
  for (int i = 0; i < count; ++i) {
    uint32_t v[3];
    std::memcpy(v, kDataPlaces[i], sizeof v);
    if (host::rd32(plates[i] + 0x38) == v[0] && host::rd32(plates[i] + 0x3C) == v[1] && host::rd32(plates[i] + 0x40) == v[2]) continue;
    for (uint32_t k = 0; k < 3; ++k) host::wr32(plates[i] + 0x38 + 4u * k, v[k]);
    c.r[3] = plates[i];
    ppc::call(c, m, kMtxDirty);
  }
}

// Our description string, in the look of `model`'s (one of the game's one-line descriptions). 0 when
// it cannot be made.
uint32_t make_description(ppc::Context& c, uint8_t* m, uint32_t model, const char* text) {
  const uint8_t* s = host::try_ptr(model, 160);
  std::vector<uint8_t> header, tail, bytes;
  if (!s || !options_label::split_sis(s, 160, header, tail) || !options_label::encode_sis(text, header, tail, bytes)) {
    host::log("options: the model description is not the one expected; \"%s\" keeps the game's", text);
    return 0;
  }
  const uint32_t at = guest_alloc(c, m, (uint32_t)bytes.size(), 4);
  return at && copy_to_guest(at, bytes) ? at : 0;
}

// The description box shows the hovered entry's string; on our entry, ours. Our entries share their
// string index with a game entry (Port Settings: Language's; Replay and Cosmetics: Special's), so ours is set the way
// the game sets one, through the font's table, and the table is put back at once.
void fix_description(ppc::Context& c, uint8_t* m, uint32_t text, uint32_t index, uint32_t model_index, uint32_t& sis,
                     const char* words) {
  if (!text || !host::try_ptr(text, 0xA0)) return;
  const uint32_t table = host::rd32(kSisTables + 4u * host::rd8(text + 0x4F));
  if (!table || !host::try_ptr(table + 4u * index, 4) || !host::try_ptr(table + 4u * model_index, 4)) return;
  const uint32_t slot = table + 4u * index, theirs = host::rd32(slot);
  if (host::rd32(text + 0x5C) != theirs) return;   // ours already, or another string
  if (!sis) sis = make_description(c, m, host::rd32(table + 4u * model_index), words);
  if (!sis) return;
  host::wr32(slot, sis);
  c.r[3] = text;
  c.r[4] = index;
  ppc::call(c, m, kSetText);
  host::wr32(slot, theirs);
}

void scene_enter(ppc::Context& c, uint8_t* m) {
  const uint32_t lr = c.lr, arg = c.r[3];
  // Last scene's heap is gone with everything made in it.
  g_options_sis = 0;
  for (int row = 0; row < kDataRows; ++row) g_data_sis[row] = g_data_desc[row] = 0;
  add_data_row(c, m);   // before the scene builds its first menu (it may open on the Data menu)
  c.r[3] = arg;
  g_scene_enter(c, m);
  if (!g_shown) g_shown = show_entry();
  put_labels(c, m);
  c.lr = lr;
}

void menu_think(ppc::Context& c, uint8_t* m) {
  const uint32_t lr = c.lr, gobj = c.r[3];
  g_menu_think(c, m);
  if (gobj && host::try_ptr(gobj, 0x30)) {
    const uint32_t data = host::rd32(gobj + 0x2C);
    if (data && host::try_ptr(data, 0xB0)) {
      const int kind = host::rd8(data), hovered = host::rd8(data + 1);
      if (g_shown && kind == kOptionsMenu && hovered == kOptionsSlot) {
        const uint32_t texts = host::rd32(kMenuKinds + 0x14u * kOptionsMenu + 8);
        fix_description(c, m, host::rd32(data + 0xAC), host::rd16(texts + 2u * kOptionsSlot), host::rd16(texts + 2u * kScreenDisplay),
                        g_options_sis, kPortSettingsText);
      }
      if (g_data_row && kind == kDataMenu) {
        for (int row = 0; row < kDataRows; ++row) put_data_label(data, row);
        put_data_places(c, m, data);
        if (hovered >= kDataSlot && hovered < kDataSlot + kDataRows) {
          const int row = hovered - kDataSlot;
          const uint32_t texts = host::rd32(kMenuKinds + 0x14u * kDataMenu + 8);
          fix_description(c, m, host::rd32(data + 0xAC), host::rd16(texts + 2u * (uint32_t)hovered), host::rd16(texts + 2u * kDataSpecial),
                          g_data_sis[row], kRows[row].text);   // in the look of Special's (one line; some Data entries have two)
        }
      }
    }
  }
  c.lr = lr;
}

// A on a row of ours: the menu opens between two frames (main.cpp's pause hook), and the A that
// opened it does not reach the game.
void open_menu(ppc::Context& c, uint8_t* m, const char* page) {
  host::wr8(kFlow + 0x11, 0);   // entering_menu: no menu of the game's is entered
  c.r[3] = 1;
  ppc::call(c, m, kPlaySfx);
  request(page);
}

// Options: the game's own input does nothing on the fourth entry (no case for it).
void options_think(ppc::Context& c, uint8_t* m) {
  const uint32_t lr = c.lr;
  g_options_think(c, m);
  if (g_shown && host::rd8(kFlow) == kOptionsMenu && host::rd16(kFlow + 2) == kOptionsSlot && (host::rd32(kFlow + 0xC) & kConfirm))
    open_menu(c, m, "main");
  c.lr = lr;
}

// Data: its own input wraps the cursor at Special (SEL_DATA_SPECIAL, not the entry count), and has no
// case for ours. Down from Special reaches Replay, then Cosmetics, and goes round to Snapshots; Up from
// Snapshots reaches Cosmetics.
void data_think(ppc::Context& c, uint8_t* m) {
  const uint32_t lr = c.lr;
  const int before = host::rd16(kFlow + 2);
  g_data_think(c, m);
  if (g_data_row && host::rd8(kFlow) == kDataMenu) {
    const uint32_t buttons = host::rd32(kFlow + 0xC);
    constexpr int kLast = kDataSlot + kDataRows - 1;
    if (before >= kDataSlot && before <= kLast && (buttons & kConfirm)) open_menu(c, m, kRows[before - kDataSlot].page);
    else if (buttons & kConfirm) {
    } else if ((buttons & kUp) && before == 0) host::wr16(kFlow + 2, kLast);
    else if ((buttons & kDown) && !(buttons & kUp) && before == kDataSpecial) host::wr16(kFlow + 2, kDataSlot);
    else if ((buttons & kDown) && !(buttons & kUp) && before == kLast) host::wr16(kFlow + 2, 0);
  }
  c.lr = lr;
}

}  // namespace

void request(const std::string& page) {
  g_page = page;
  host::input_request_menu();
  host::log("options: the menu on its \"%s\" page", page.c_str());
}

std::string take_page() {
  std::string page;
  page.swap(g_page);
  return page;
}

void install() {
  static bool done = false;
  if (done) return;
  done = true;
  if (slippi::playback::enabled()) return;
  const struct { uint32_t at; ppc::Fn hook; ppc::Fn* previous; } hooks[4] = {
      {kSceneEnter, scene_enter, &g_scene_enter},
      {kMenuGObjThink, menu_think, &g_menu_think},
      {kOptionsThink, options_think, &g_options_think},
      {kDataThink, data_think, &g_data_think}};
  for (const auto& h : hooks) {
    *h.previous = ppc::set_hook(h.at, h.hook);
    if (!*h.previous) {
      ppc::set_hook(h.at, nullptr);
      host::log("options: hook not installed at %08X; no rows of the port's in Melee's menus", h.at);
      for (const auto& u : hooks) if (*u.previous) { ppc::set_hook(u.at, *u.previous); *u.previous = nullptr; }
      return;
    }
  }
}

}  // namespace options_entry
