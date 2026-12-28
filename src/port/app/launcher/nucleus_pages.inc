// Cosmetics > SSBM Nucleus (docs/nucleus-downloads-2026-12-27.md), part of launcher.cpp: costumes, stage skins and
// effects from ssbmnucleus.net, browsed and downloaded in the menu. One page of the launcher's with screens of its own
// (a stack, as the agreed mockup has them: mockups/cosmetics-nucleus/, whose coordinates are this menu's). The site is
// asked on a thread of its own (runtime/cosmetics/nucleus_net.h): every call here answers at once.
// SPDX-License-Identifier: GPL-2.0-or-later

namespace {
namespace nuc = cosmetics::nucleus;
namespace nnet = cosmetics::nucleus::net;

// The fighters in the select screen's order (skin.h's ids; the Ice Climbers as one: the site lists Popo's and Nana's together).
constexpr int kNucFighters[26] = {22, 8, 7, 5, 12, 17, 1, 0, 25, 20, 2, 11, 14, 4, 16, 18, 19, 6, 21, 24, 13, 15, 10, 3, 9, 23};
std::string nuc_fighter(int subject) { return subject == 14 ? "Ice Climbers" : nuc::fighter_name(subject); }
// The versus stages' names by Slippi's id, as the stage select has them.
const char* nuc_stage(int stage) {
  static constexpr struct { int id; const char* name; } k[] = {{31, "Battlefield"}, {32, "Final Destination"}, {28, "Dream Land"}, {8, "Yoshi's Story"}, {2, "Fountain of Dreams"},
      {3, "Pokemon Stadium"}, {4, "Princess Peach's Castle"}, {5, "Kongo Jungle"}, {13, "Great Bay"}, {16, "Yoshi's Island"}, {7, "Corneria"}, {6, "Brinstar"}, {9, "Onett"},
      {10, "Mute City"}, {11, "Rainbow Cruise"}, {12, "Jungle Japes"}, {14, "Temple"}, {17, "Green Greens"}, {22, "Venom"}, {15, "Brinstar Depths"}, {18, "Fourside"},
      {24, "Big Blue"}, {23, "Poke Floats"}, {19, "Mushroom Kingdom"}, {20, "Mushroom Kingdom II"}, {25, "Icicle Mountain"}, {27, "Flat Zone"}, {29, "Yoshi's Island (N64)"}, {30, "Kongo Jungle (N64)"}};
  for (const auto& s : k) if (s.id == stage) return s.name;
  return "Other stages";
}
std::string nuc_number(int n) {
  std::string s = std::to_string(n);
  for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ",");
  return s;
}
std::string nuc_size(int64_t bytes) {
  char t[24];
  if (bytes < 1024 * 1024) std::snprintf(t, sizeof t, "%d KB", (int)((bytes + 512) / 1024));
  else std::snprintf(t, sizeof t, "%.1f MB", (double)bytes / (1024.0 * 1024.0));
  return t;
}
constexpr int kNucHome = 0, kNucFightersOf = 1, kNucStages = 2, kNucCards = 3, kNucCard = 4, kNucMine = 5;
constexpr int kNucSlotW = 136, kNucSlotH = 188;
const char* const kNucLetters[4] = {"ABCDEFGHIJ", "KLMNOPQRST", "UVWXYZ0123", "456789 <"};   // ' ' a space, '<' erase
}  // namespace

// ---------------------------------------------------------------- what the screens show
nuc::Ask Menu::nucleus_ask(const NucleusView& v) const {
  nuc::Ask a;
  a.kind = (nuc::Kind)v.kind;
  if (v.pack) { a.mod = v.pack; return a; }
  if (a.kind != nuc::Kind::StageSkin) { a.subject = v.subject; a.words = nuc_words_; a.newest = nuc_newest_; }
  return a;
}
// The cards a grid shows. Stage skins are read whole and sorted here: the site's cards have no stage to ask by.
std::vector<nuc::Card> Menu::nucleus_cards(const NucleusView& v, int* state, int* total, std::string* error) const {
  const bool stages = (nuc::Kind)v.kind == nuc::Kind::StageSkin && !v.pack;
  const nnet::Cards known = nnet::cards(nucleus_ask(v), stages ? 100000 : (size_t)v.sel + 36);
  if (state) *state = (int)known.state;
  if (error) *error = known.error;
  if (!stages) { if (total) *total = known.total; return known.cards; }
  std::vector<nuc::Card> out;
  auto low = [](std::string s) { for (char& ch : s) if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32); return s; };
  const std::string words = low(nuc_words_);
  for (const nuc::Card& k : known.cards)
    if (nuc::stage_of(k.stage_file) == v.stage && (words.empty() || low(k.title + " " + k.creator).find(words) != std::string::npos)) out.push_back(k);
  if (nuc_newest_) std::stable_sort(out.begin(), out.end(), [](const nuc::Card& a, const nuc::Card& b) { return a.mod > b.mod; });
  if (total) *total = (int)out.size();
  if (state && known.state == nnet::State::Ready && known.more) *state = (int)(out.empty() ? nnet::State::Waiting : nnet::State::Ready);
  return out;
}
// The stages that have skins, most first: {stage, how many}.
std::vector<std::pair<int, int>> Menu::nucleus_stages(int* state, int* read, int* total) const {
  NucleusView all;
  all.kind = (int)nuc::Kind::StageSkin;
  const nnet::Cards known = nnet::cards(nucleus_ask(all), 100000);
  if (state) *state = (int)known.state;
  if (read) *read = (int)known.cards.size();
  if (total) *total = known.total;
  std::map<int, int> n;
  for (const nuc::Card& k : known.cards) ++n[nuc::stage_of(k.stage_file)];
  std::vector<std::pair<int, int>> out(n.begin(), n.end());
  std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
  return out;
}
std::vector<int> Menu::nucleus_fighters(int kind) const {
  std::vector<int> out;
  const nnet::Counts n = nnet::counts((nuc::Kind)kind);
  for (int f : kNucFighters) {
    const auto it = n.by_subject.find(f);
    if ((nuc::Kind)kind == nuc::Kind::Costume || n.state != nnet::State::Ready || (it != n.by_subject.end() && it->second > 0)) out.push_back(f);
  }
  return out;
}

// ---------------------------------------------------------------- pictures
// A picture of the site's in one of the page's own textures (the same few, drawn over as the player moves): null until
// its bytes are here and read. One is read a frame, so a page of twelve fills in over a moment and nothing stalls.
const Menu::NucleusPicture* Menu::nucleus_picture(Canvas& c, const std::string& url) const {
  if (url.empty()) return nullptr;
  if (nuc_pictures_.empty()) {   // the page's textures, taken when it opens and given back when it is left
    nuc_mark_ = c.memory_mark();
    const std::vector<uint8_t> blank((size_t)kNucSlotW * kNucSlotH * 2, 0);
    nuc_pictures_.resize(16);
    for (NucleusPicture& p : nuc_pictures_) p.texture = c.upload(blank.data(), blank.size(), kNucSlotW, kNucSlotH, (uint8_t)cosmetics::kDirectFormat);
  }
  NucleusPicture* oldest = &nuc_pictures_[0];
  for (NucleusPicture& p : nuc_pictures_) {
    if (p.url == url) { p.used = time_; return p.width ? &p : nullptr; }
    if (p.used < oldest->used) oldest = &p;
  }
  if (nuc_decoded_ == frame_count_nuc_) return nullptr;        // one a frame
  const auto bytes = nnet::picture(url);
  if (!bytes) return nullptr;
  nuc_decoded_ = frame_count_nuc_;
  NucleusPicture& p = *oldest;
  p.url = url; p.used = time_; p.width = p.height = 0;
  cosmetics::PngPicture png;
  if (!cosmetics::read_picture(bytes->data(), bytes->size(), png) || png.width < 1 || png.height < 1) return nullptr;   // a broken one: no picture
  // Into the texture, whole, as large as fits: the nearest pixel (a portrait is the texture's size already). A wide
  // picture (a stage's) lies on its side in the tall texture, so it keeps more of its pixels; `turned` says so.
  const bool turned = png.width > png.height;
  if (turned) {
    cosmetics::PngPicture t;
    t.width = png.height; t.height = png.width;
    t.rgba.resize(png.rgba.size());
    for (int y = 0; y < png.height; ++y)
      for (int x = 0; x < png.width; ++x) std::memcpy(&t.rgba[((size_t)x * (size_t)t.width + (size_t)y) * 4], &png.rgba[((size_t)y * (size_t)png.width + (size_t)x) * 4], 4);
    png = std::move(t);
  }
  const float scale = std::min({1.0f, (float)kNucSlotW / (float)png.width, (float)kNucSlotH / (float)png.height});
  cosmetics::Bitmap b;
  b.width = kNucSlotW; b.height = kNucSlotH;
  b.rgba.assign((size_t)kNucSlotW * kNucSlotH * 4, 0);
  const int w = std::max(1, (int)((float)png.width * scale)), h = std::max(1, (int)((float)png.height * scale));
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const int sx = std::min(png.width - 1, (int)(((float)x + 0.5f) / scale)), sy = std::min(png.height - 1, (int)(((float)y + 0.5f) / scale));
      std::memcpy(&b.rgba[((size_t)y * kNucSlotW + (size_t)x) * 4], &png.rgba[((size_t)sy * (size_t)png.width + (size_t)sx) * 4], 4);
    }
  const std::vector<uint8_t> texels = cosmetics::direct_texels(b);
  c.rewrite(p.texture.addr, texels.data(), texels.size());
  p.width = w; p.height = h; p.turned = turned;
  return &p;
}
void Menu::nucleus_close(Canvas& c) const {
  if (nuc_pictures_.empty()) return;
  nuc_pictures_.clear();
  c.memory_release(nuc_mark_);
}
// A card's picture in a box, whole and centred, on a checked ground; "Got" on what is downloaded; the cursor's edge.
void Menu::draw_nucleus_tile(Canvas& c, const nuc::Card& k, float x, float y, float w, float h, bool on) const {
  for (int j = 0; j * 8 < (int)h; ++j)
    for (int i = 0; i * 8 < (int)w; ++i)
      c.rect(x + (float)i * 8, y + (float)j * 8, std::min(x + w, x + (float)i * 8 + 8), std::min(y + h, y + (float)j * 8 + 8), (i + j) % 2 ? Color(38, 38, 56) : Color(26, 26, 40));
  const std::string& url = !k.portrait.empty() ? k.portrait : !k.thumb.empty() ? k.thumb : k.preview;   // a costume's portrait (PNG), else the small picture (WebP)
  if (const NucleusPicture* p = nucleus_picture(c, url)) {
    const float pw = (float)(p->turned ? p->height : p->width), ph = (float)(p->turned ? p->width : p->height);   // as it is seen
    const float s = std::min(w / pw, h / ph), dw = pw * s, dh = ph * s, x0 = x + (w - dw) * 0.5f, y0 = y + (h - dh) * 0.5f;
    const float u1 = (float)p->width / kNucSlotW, v1 = (float)p->height / kNucSlotH;
    if (!p->turned) c.image(p->texture, x0, y0, x0 + dw, y0 + dh, 0, 0, u1, v1);
    else {   // the texture's columns are the picture's rows
      Vertex2D q[4] = {};
      const float px[4] = {x0, x0 + dw, x0 + dw, x0}, py[4] = {y0, y0, y0 + dh, y0 + dh}, tu[4] = {0, 0, u1, u1}, tv[4] = {0, v1, v1, 0};
      for (int i = 0; i < 4; ++i) { q[i].x = px[i]; q[i].y = py[i]; q[i].u = tu[i]; q[i].v = tv[i]; q[i].c = Color(); }
      c.quad(q, &p->texture, Blend::Modulate);
    }
  } else {
    const std::string s = url.empty() ? "No picture" : "...";
    text(c, x + (w - text_width(s, 10.0f)) * 0.5f, y + h * 0.5f - 6, 10.0f, Color(120, 122, 150), s, 0.0f, false);
  }
  if (cosmetics::downloads::have(k.sha256)) {
    c.rect(x + w - 30, y + 3, x + w - 3, y + 16, Color(30, 110, 60));
    text(c, x + w - 16.5f - text_width("Got", 9.0f) * 0.5f, y + 5, 9.0f, Color(255, 255, 255), "Got", 0.0f, false);
  }
  if (on) {
    const Color gold(255, 226, 122);
    c.rect(x - 3, y - 3, x + w + 3, y - 1, gold); c.rect(x - 3, y + h + 1, x + w + 3, y + h + 3, gold);
    c.rect(x - 3, y - 3, x - 1, y + h + 3, gold); c.rect(x + w + 1, y - 3, x + w + 3, y + h + 3, gold);
  }
}

// ---------------------------------------------------------------- input
void Menu::open_nucleus() {
  nuc_stack_.clear();
  nuc_stack_.push_back(NucleusView());
  nuc_words_.clear();
  nuc_search_ = false;
  enter(nuc_page_);
}
void Menu::nucleus_note(const std::string& s) { nuc_note_ = s; nuc_note_at_ = time_; }

void Menu::update_nucleus(const Buttons& in) {
  const auto sound = [this](int s) { if (env_.sound) env_.sound(s); };
  if (nuc_stack_.empty()) nuc_stack_.push_back(NucleusView());
  ++frame_count_nuc_;
  NucleusView& v = nuc_stack_.back();
  const auto move = [&](int& sel, int n, int by) { if (n > 0) { sel = ((sel + by) % n + n) % n; flash_ = 0.5f; sound(kSoundMove); } };
  // ---- the search window takes every press
  if (nuc_search_) {
    for (char ch : in.typed) {   // a keyboard types into it
      if (ch == '\b') { if (!nuc_typed_.empty()) nuc_typed_.pop_back(); }
      else if (ch == '\n') { nuc_words_ = nuc_typed_; nuc_search_ = false; v.sel = 0; return; }
      else if (ch >= ' ' && ch < 127 && nuc_typed_.size() < 24) nuc_typed_ += ch;
    }
    const auto done = [&] { while (!nuc_typed_.empty() && nuc_typed_.back() == ' ') nuc_typed_.pop_back(); nuc_words_ = nuc_typed_; nuc_search_ = false; v.sel = 0; sound(kSoundSelect); };
    const bool on_search = nuc_key_row_ == 3 && nuc_key_col_ >= 8;
    if (in.up) { nuc_key_row_ = (nuc_key_row_ + 3) % 4; sound(kSoundMove); }
    if (in.down) { nuc_key_row_ = (nuc_key_row_ + 1) % 4; sound(kSoundMove); }
    if (in.left) { nuc_key_col_ = on_search ? 7 : (nuc_key_col_ + 9) % 10; sound(kSoundMove); }
    if (in.right) { nuc_key_col_ = on_search ? 0 : (nuc_key_col_ + 1) % 10; sound(kSoundMove); }
    if (in.start) { done(); return; }
    if (in.a) {
      if (nuc_key_row_ == 3 && nuc_key_col_ >= 8) { done(); return; }
      const char ch = kNucLetters[nuc_key_row_][nuc_key_col_];
      if (ch == '<') { if (!nuc_typed_.empty()) nuc_typed_.pop_back(); }
      else if (nuc_typed_.size() < 24) nuc_typed_ += (char)(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch);
      flash_ = 0.5f; sound(kSoundSelect);
    }
    if (in.b) { if (!nuc_typed_.empty()) nuc_typed_.pop_back(); else nuc_search_ = false; sound(kSoundBack); }
    return;
  }
  if (in.b) {
    sound(kSoundBack);
    if (nuc_stack_.size() > 1) { if (v.id == kNucCards && !v.pack) nuc_words_.clear(); nuc_stack_.pop_back(); }
    else enter(cos_page_);
    return;
  }
  const auto push = [&](NucleusView n) { nuc_stack_.push_back(std::move(n)); flash_ = 0.5f; sound(kSoundSelect); };
  switch (v.id) {
    case kNucHome: {
      if (in.up) move(v.sel, 4, -1);
      if (in.down) move(v.sel, 4, 1);
      if (in.a) { NucleusView n; n.id = v.sel == 0 ? kNucFightersOf : v.sel == 1 ? kNucStages : v.sel == 2 ? kNucFightersOf : kNucMine; n.kind = v.sel == 2 ? (int)nuc::Kind::Effects : v.sel == 1 ? (int)nuc::Kind::StageSkin : 0; push(n); }
      break;
    }
    case kNucFightersOf: {
      const std::vector<int> f = nucleus_fighters(v.kind);
      const int n = (int)f.size();
      if (in.up) move(v.sel, n, -1);
      if (in.down) move(v.sel, n, 1);
      if (in.l && n) { v.sel = std::max(0, v.sel - 9); sound(kSoundMove); }
      if (in.r && n) { v.sel = std::min(n - 1, v.sel + 9); sound(kSoundMove); }
      if (in.a && n) { NucleusView c; c.id = kNucCards; c.kind = v.kind; c.subject = f[(size_t)std::min(v.sel, n - 1)]; c.name = nuc_fighter(c.subject); push(c); }
      break;
    }
    case kNucStages: {
      int state = 0;
      const auto s = nucleus_stages(&state, nullptr, nullptr);
      const int n = (int)s.size();
      if (!n) { if (in.a && state == (int)nnet::State::Failed) { NucleusView all; all.kind = (int)nuc::Kind::StageSkin; nnet::again(nucleus_ask(all)); } break; }
      if (in.up) move(v.sel, n, -1);
      if (in.down) move(v.sel, n, 1);
      if (in.a) { NucleusView c; c.id = kNucCards; c.kind = v.kind; c.stage = s[(size_t)std::min(v.sel, n - 1)].first; c.name = nuc_stage(c.stage); push(c); }
      break;
    }
    case kNucCards: {
      int state = 0;
      const std::vector<nuc::Card> k = nucleus_cards(v, &state, nullptr, nullptr);
      const int n = (int)k.size(), cols = (nuc::Kind)v.kind == nuc::Kind::Costume ? 6 : 3, page = cols * 2;
      if (in.y && !v.pack) { nuc_search_ = true; nuc_typed_ = nuc_words_; nuc_key_row_ = nuc_key_col_ = 0; sound(kSoundSelect); break; }
      if (!n) { if (in.a && state == (int)nnet::State::Failed) nnet::again(nucleus_ask(v)); break; }
      const int was = v.sel;
      if (in.left) v.sel = std::max(0, v.sel - 1);
      if (in.right) v.sel = std::min(n - 1, v.sel + 1);
      if (in.up && v.sel >= cols) v.sel -= cols;
      if (in.down) v.sel = std::min(n - 1, v.sel + cols);
      if (in.l) v.sel = std::max(0, v.sel - page);
      if (in.r) v.sel = std::min(n - 1, v.sel + page);
      if (v.sel != was) { flash_ = 0.5f; sound(kSoundMove); }
      if (in.x && !v.pack) { nuc_newest_ = !nuc_newest_; v.sel = 0; nucleus_note(nuc_newest_ ? "Newest first" : "Most downloaded first"); sound(kSoundSelect); }
      if (in.a) { NucleusView c; c.id = kNucCard; c.kind = v.kind; c.card = k[(size_t)std::min(v.sel, n - 1)]; c.in_pack = v.pack != 0; push(c); }
      break;
    }
    case kNucCard: {
      const nnet::Download d = nnet::download_of(v.card.sha256);
      if (d.state == nnet::State::Waiting) break;                // nothing to press while it comes
      if (d.state == nnet::State::Ready && !v.told) { v.told = true; v.looked = false; v.sel = 0; nucleus_note(d.result.worn ? "Downloaded and checked" : d.result.wearable || (nuc::Kind)v.kind == nuc::Kind::Effects ? "Downloaded" : "Downloaded, but it can't be worn"); sound(d.result.worn ? kSoundSelect : kSoundError); }
      const std::vector<std::pair<std::string, int>> acts = nucleus_actions(v);
      const int n = (int)acts.size();
      if (in.up) move(v.sel, n, -1);
      if (in.down) move(v.sel, n, 1);
      if (in.a && n) {
        const int act = acts[(size_t)std::min(v.sel, n - 1)].second;
        flash_ = 0.5f;
        if (act == 0) { if (v.card.ready()) { v.told = false; nnet::forget(v.card.sha256); nnet::download(v.card); sound(kSoundSelect); } else { nucleus_note("The site has not finished reading this file yet."); sound(kSoundError); } }
        else if (act == 1) {   // its colors: the fighter's skins, where it is one now
          sound(kSoundSelect);
          cos_stage_ = false; cos_subject_ = v.card.subject;
          pages_[cos_skins_page_]->parent = cos_fighters_page_;
          build_cosmetics_page(*pages_[cos_skins_page_], cos_skins_page_);
          enter(cos_skins_page_);
        } else if (act == 2) {   // off this PC, and the costume made on it
          if (v.card.subject >= 0) for (const cosmetics::Skin& s : cosmetics::store::list(false, v.card.subject)) if (s.source.sha256 == v.card.sha256) cosmetics::store::remove(s.id);
          if (const int st = nuc::stage_of(v.card.stage_file); st >= 0) for (const cosmetics::Skin& s : cosmetics::store::list(true, st)) if (s.source.sha256 == v.card.sha256) cosmetics::store::remove(s.id);
          cosmetics::downloads::remove(v.card.sha256);
          nnet::forget(v.card.sha256);
          v.looked = false; v.sel = 0;
          nucleus_note("Removed from this PC"); sound(kSoundBack);
        } else if (act == 3) { NucleusView c; c.id = kNucCards; c.kind = v.kind; c.pack = (int)v.card.mod; c.name = v.card.title; push(c); }
      }
      break;
    }
    case kNucMine: {
      const std::vector<cosmetics::downloads::Entry> mine = cosmetics::downloads::list();
      const int n = (int)mine.size();
      if (!n) break;
      if (in.up) move(v.sel, n, -1);
      if (in.down) move(v.sel, n, 1);
      const cosmetics::downloads::Entry& e = mine[(size_t)std::min(v.sel, n - 1)];
      if (in.a) {   // its page, from what was kept of its card
        NucleusView c; c.id = kNucCard; c.kind = (int)e.kind; c.in_pack = true;
        c.card.id = e.id; c.card.mod = e.mod; c.card.kind = e.kind; c.card.title = e.title; c.card.creator = e.creator; c.card.file = e.file; c.card.page = e.page;
        c.card.subject = e.subject; c.card.costume = e.costume; c.card.size = e.size; c.card.sha256 = e.sha256; c.card.character = e.subject >= 0 ? nuc_fighter(e.subject) : std::string();
        if (e.stage >= 0) if (const char* f = nuc::stage_file_of(e.stage)) c.card.stage_file = f;
        push(c);
      }
      if (in.x) {
        if (e.subject >= 0) for (const cosmetics::Skin& s : cosmetics::store::list(false, e.subject)) if (s.source.sha256 == e.sha256) cosmetics::store::remove(s.id);
        if (e.stage >= 0) for (const cosmetics::Skin& s : cosmetics::store::list(true, e.stage)) if (s.source.sha256 == e.sha256) cosmetics::store::remove(s.id);
        cosmetics::downloads::remove(e.sha256);
        nnet::forget(e.sha256);
        nucleus_note("Removed from this PC"); sound(kSoundBack);
      }
      break;
    }
  }
}
// What a card's page offers: {label, 0 download, 1 edit its colors, 2 remove, 3 its pack}.
std::vector<std::pair<std::string, int>> Menu::nucleus_actions(const NucleusView& v) const {
  std::vector<std::pair<std::string, int>> a;
  if (!cosmetics::downloads::have(v.card.sha256)) a.push_back({"Download", 0});
  else {
    bool worn = false;
    if (v.card.subject >= 0) for (const cosmetics::Skin& s : cosmetics::store::list(false, v.card.subject)) worn = worn || s.source.sha256 == v.card.sha256;
    if (worn) a.push_back({"Edit its colors", 1});
    a.push_back({"Remove", 2});
  }
  if (!v.in_pack && v.card.pack > 1) a.push_back({"The pack it is from (" + std::to_string(v.card.pack) + ")", 3});
  return a;
}

// ---------------------------------------------------------------- drawing
void Menu::draw_nucleus(Canvas& c) const {
  if (nuc_stack_.empty()) return;
  const NucleusView& v = nuc_stack_.back();
  const Color edge = scaled(light_now_, 0.93f), teal(69, 225, 225), soft(170, 172, 196), dim(120, 122, 150), ink(50, 32, 0), good(130, 230, 150), bad(255, 130, 120);
  const Color fill(10, 9, 20, 235);
  const auto cut = [&](std::string s, float px, float w) {
    if (text_width(s, px) <= w) return s;
    while (s.size() > 1 && text_width(s + "...", px) > w) s.pop_back();
    return s + "...";
  };
  const auto centre = [&](float x, float y, float px, Color col, const std::string& s, bool shadow = true) { text(c, x - text_width(s, px) * 0.5f, y, px, col, s, 0.0f, shadow); };
  const auto right = [&](float x, float y, float px, Color col, const std::string& s) { text(c, x - text_width(s, px), y, px, col, s, 0.0f); };
  const auto head = [&](const std::string& title, const std::string& crumb) {
    striped_tab(c, std::max(kListX + 136.0f, kListX + 18 + text_width(cut(title, 26.0f, 560), 26.0f)), 30, kPreviewX + kPreviewW, 56, edge);
    text(c, kListX + 4, 8, 13.0f, kLabel.alpha(0.75f), cut(crumb, 13.0f, 560), 0.15f);
    text(c, kListX + 4, 28, 26.0f, Color(224, 224, 238), cut(title, 26.0f, 560), 0.2f);
  };
  // Text in lines no wider than `w`, at most `most` of them.
  const auto wrap = [&](const std::string& s, float x, float y, float px, float w, Color col, int most) {
    std::string line, word;
    const auto put = [&](const std::string& l) { if (most-- > 0) { text(c, x, y, px, col, cut(l, px, w), 0.0f); y += px * 1.3f; } };
    for (size_t i = 0; i <= s.size(); ++i) {
      const char ch = i < s.size() ? s[i] : ' ';
      if (ch != ' ' && ch != '\n') { word += ch; continue; }
      if (!word.empty()) {
        const std::string t = line.empty() ? word : line + " " + word;
        if (text_width(t, px) > w && !line.empty()) { put(line); line = word; } else line = t;
        word.clear();
      }
      if (ch == '\n') { put(line); line.clear(); }
    }
    if (!line.empty()) put(line);
  };
  const auto hints = [&](const std::string& s) { text(c, 38, 438, 13.0f, soft, s, 0.0f); };
  const auto box = [&] { frame_box(c, 18, 344, 622, 470, 12.0f, 3.0f, kBox, Color(6, 4, 20, 199), 0.0f); };
  struct Row { std::string label, value; };
  // A list with the gold cursor, nine rows in view.
  const auto rows = [&](const std::vector<Row>& r, int sel, float x0, float x1) {
    frame_box(c, x0, 62, x1, 326, 12.0f, 3.0f, edge, fill);
    const int n = (int)r.size(), top = std::clamp(sel - 4, 0, std::max(0, n - 9));
    for (int i = top; i < std::min(n, top + 9); ++i) {
      const float y = 76 + (float)(i - top) * 27;
      const bool on = i == sel;
      if (on) paint::gold_plate(c, x0 + 6, x1 - 6, y - 2, 25, (float)time_, flash_);
      text(c, x0 + 26, y, 20.0f, on ? ink : kLabel, cut(r[(size_t)i].label, 20.0f, x1 - x0 - (r[(size_t)i].value.empty() ? 64 : 110)), 0.1f, !on);
      if (!r[(size_t)i].value.empty()) text(c, x1 - (on ? 34 : 16) - text_width(r[(size_t)i].value, 16.0f), y + 2, 16.0f, on ? ink : kValue, r[(size_t)i].value, 0.0f, !on);
    }
    if (top > 0) centre((x0 + x1) * 0.5f, 63, 12.0f, kValue, "^");
    if (top + 9 < n) centre((x0 + x1) * 0.5f, 314, 12.0f, kValue, "v");
  };
  const auto waiting = [&](int state, const std::string& error, float x, float y) {
    if (state == (int)nnet::State::Failed) {
      centre(x, y, 16.0f, bad, error.empty() ? "Can't reach SSBM Nucleus." : cut(error, 16.0f, 280));
      centre(x, y + 22, 12.0f, soft, "What you downloaded still works. A to try again.");
    } else centre(x, y, 16.0f, soft, std::string("Reading the list") + std::string((size_t)(1 + ((int)(time_ * 4) % 3)), '.'));
  };

  switch (v.id) {
    case kNucHome: {
      head("SSBM Nucleus", "Data > Cosmetics >");
      const nnet::Counts costumes = nnet::counts(nuc::Kind::Costume), effects = nnet::counts(nuc::Kind::Effects);
      int stage_total = 0, stage_state = 0;
      nucleus_stages(&stage_state, nullptr, &stage_total);
      const auto count = [&](const nnet::Counts& n) { return n.state == nnet::State::Ready ? nuc_number(n.total) : n.state == nnet::State::Failed ? std::string() : std::string("..."); };
      rows({{"Costumes", count(costumes)}, {"Stage skins", stage_total ? nuc_number(stage_total) : stage_state == (int)nnet::State::Failed ? "" : "..."}, {"Effects", count(effects)},
            {"Downloaded", std::to_string(cosmetics::downloads::list().size())}}, v.sel, 28, 330);
      frame_box(c, 342, 62, 616, 326, 12.0f, 3.0f, teal, Color(14, 22, 30, 235));
      centre(479, 84, 18.0f, Color(150, 230, 230), "ssbmnucleus.net");
      wrap("Costumes, stage skins and effects made by players, downloaded here and checked before the game opens them.", 362, 118, 13.0f, 236, kLabel, 6);
      wrap("Checked on this PC, every time: the file is the one the site lists, the game can open it, and it changes nothing a match depends on.", 362, 214, 12.0f, 236, soft, 6);
      if (costumes.state == nnet::State::Failed) centre(479, 296, 12.0f, bad, "Can't reach SSBM Nucleus.");
      box();
      static const char* const kSays[4] = {
          "Costumes other players made, by fighter. A costume you download becomes an added costume of that fighter: the game's own costumes stay as they are.",
          "New looks for the game's own stages. One you download becomes that stage's look. The floor, walls and everything else a match depends on stay the disc's.",
          "Lasers, swords' trails, fire, the Reflector with another look. They can be downloaded and kept; wearing one comes in a later version.",
          "What you got from SSBM Nucleus, kept on this PC. Nothing is downloaded twice."};
      wrap(kSays[std::clamp(v.sel, 0, 3)], 38, 358, 16.0f, 566, Color(255, 255, 255), 4);
      hints("A  Select     B  Back");
      break;
    }
    case kNucFightersOf: {
      const bool fx = (nuc::Kind)v.kind == nuc::Kind::Effects;
      head(fx ? "Effects" : "Costumes", "Data > Cosmetics > SSBM Nucleus >");
      const std::vector<int> f = nucleus_fighters(v.kind);
      const nnet::Counts n = nnet::counts((nuc::Kind)v.kind);
      std::vector<Row> r;
      for (int who : f) { const auto it = n.by_subject.find(who); r.push_back({nuc_fighter(who), n.state == nnet::State::Ready ? std::to_string(it == n.by_subject.end() ? 0 : it->second) : "..."}); }
      const int sel = std::clamp(v.sel, 0, std::max(0, (int)f.size() - 1));
      rows(r, sel, 28, 300);
      frame_box(c, 312, 62, 616, 326, 12.0f, 3.0f, teal, Color(14, 22, 30, 235));
      centre(464, 74, 13.0f, Color(150, 230, 230), "Most downloaded");
      if (!f.empty()) {
        NucleusView top; top.kind = v.kind; top.subject = f[(size_t)sel];
        nuc::Ask a = nucleus_ask(top); a.words.clear(); a.newest = false;
        const nnet::Cards known = nnet::cards(a, 3);
        if (known.cards.empty()) waiting((int)known.state, known.error, 464, 170);
        for (size_t i = 0; i < std::min<size_t>(3, known.cards.size()); ++i) {
          const float x = 330 + (float)i * 92;
          draw_nucleus_tile(c, known.cards[i], x, 96, 84, 116, false);
          centre(x + 42, 216, 10.0f, soft, cut(known.cards[i].title, 10.0f, 88));
        }
      }
      box();
      if (!f.empty()) {
        const int who = f[(size_t)sel];
        const std::string name = nuc_fighter(who);
        if (fx) wrap(name + "'s effects on SSBM Nucleus. They can be downloaded and kept on this PC; wearing one comes in a later version.", 38, 358, 16.0f, 566, Color(255, 255, 255), 4);
        else wrap(name + "'s costumes on SSBM Nucleus. One you download becomes costume " + std::to_string(cosmetics::costumes_of(who) + std::max(1, cosmetics::store::free_slot(who))) + " of " + nuc::fighter_name(who) + "'s, after the game's own " + std::to_string(cosmetics::costumes_of(who)) + ".", 38, 358, 16.0f, 566, Color(255, 255, 255), 4);
      }
      hints("A  Open     L R  Further     B  Back");
      break;
    }
    case kNucStages: {
      head("Stage skins", "Data > Cosmetics > SSBM Nucleus >");
      int state = 0, read = 0, total = 0;
      const auto s = nucleus_stages(&state, &read, &total);
      std::vector<Row> r;
      for (const auto& e : s) r.push_back({nuc_stage(e.first), std::to_string(e.second)});
      const int sel = std::clamp(v.sel, 0, std::max(0, (int)s.size() - 1));
      if (r.empty()) { frame_box(c, 28, 62, 300, 326, 12.0f, 3.0f, edge, fill); waiting(state, "", 164, 180); } else rows(r, sel, 28, 300);
      frame_box(c, 312, 62, 616, 326, 12.0f, 3.0f, teal, Color(14, 22, 30, 235));
      if (!s.empty()) {
        NucleusView top; top.kind = v.kind; top.stage = s[(size_t)sel].first;
        const std::vector<nuc::Card> k = nucleus_cards(top, nullptr, nullptr, nullptr);
        centre(464, 74, 13.0f, Color(150, 230, 230), "Most downloaded");
        if (!k.empty()) { draw_nucleus_tile(c, k[0], 330, 96, 268, 150, false); centre(464, 254, 14.0f, Color(255, 255, 255), cut(k[0].title, 14.0f, 270)); centre(464, 274, 12.0f, kValue, cut("Made by " + k[0].creator, 12.0f, 270)); }
      }
      if (total && read < total) centre(464, 300, 11.0f, soft, "Reading the list: " + std::to_string(read) + " of " + std::to_string(total));
      box();
      wrap(s.empty() ? "Stage skins for the game's own stages." : std::string(nuc_stage(s[(size_t)sel].first)) + ": " + std::to_string(s[(size_t)sel].second) + " stage skins. One you download becomes the stage's look for you; the stage itself stays the disc's.", 38, 358, 16.0f, 566, Color(255, 255, 255), 4);
      hints("A  Open     B  Back");
      break;
    }
    case kNucCards: {
      const bool cos = (nuc::Kind)v.kind == nuc::Kind::Costume;
      head(v.name, std::string("SSBM Nucleus > ") + (cos ? "Costumes" : (nuc::Kind)v.kind == nuc::Kind::Effects ? "Effects" : "Stage skins") + " >" + (v.pack ? " a pack >" : ""));
      frame_box(c, 18, 62, 622, 330, 12.0f, 3.0f, edge, fill);
      int state = 0, total = 0;
      std::string error;
      const std::vector<nuc::Card> k = nucleus_cards(v, &state, &total, &error);
      const int n = (int)k.size(), cols = cos ? 6 : 3, per = cols * 2, sel = std::clamp(v.sel, 0, std::max(0, n - 1)), page = sel / per;
      const float cw = cos ? 98.0f : 196.0f, w = cos ? 71.0f : 171.0f, h = cos ? 98.0f : 96.0f;
      if (!n) {
        if (state == (int)nnet::State::Ready) centre(320, 180, 16.0f, soft, nuc_words_.empty() ? "Nothing here yet." : "Nothing matches \"" + nuc_words_ + "\".");
        else waiting(state, error, 320, 180);
      }
      for (int i = page * per; i < std::min(n, page * per + per); ++i) {
        const int j = i - page * per;
        const float x = 28 + (float)(j % cols) * cw + (cw - w) * 0.5f, y = 72 + (float)(j / cols) * 118;
        draw_nucleus_tile(c, k[(size_t)i], x, y, w, h, i == sel);
        centre(x + w * 0.5f, y + h + 4, 10.0f, i == sel ? kValue : soft, cut(k[(size_t)i].title, 10.0f, cw - 6));
      }
      text(c, 32, 307, 11.0f, kValue, "L", 0.0f);
      centre(320, 307, 11.0f, soft, std::to_string(page + 1) + " / " + std::to_string(std::max(1, (std::max(total, n) + per - 1) / per)));
      text(c, 600, 307, 11.0f, kValue, "R", 0.0f);
      box();
      if (n) {
        const nuc::Card& card = k[(size_t)sel];
        text(c, 38, 356, 19.0f, Color(255, 255, 255), cut(card.title, 19.0f, 400), 0.1f);
        text(c, 38, 380, 14.0f, kValue, cut("Made by " + (card.creator.empty() ? std::string("?") : card.creator), 14.0f, 300), 0.0f);
        text(c, 38, 400, 12.0f, soft, cut(card.file + (card.color.empty() ? "" : "   " + card.color), 12.0f, 300), 0.0f);
        right(604, 358, 12.0f, soft, nuc_number(card.downloads) + " downloads");
        right(604, 376, 12.0f, Color(150, 230, 230), nuc_newest_ ? "Newest first" : "Most downloaded first");
        if (!nuc_words_.empty()) right(604, 394, 12.0f, kValue, cut("Search: " + nuc_words_, 12.0f, 220));
        if (card.shared_portrait) right(604, 412, 10.0f, dim, "One of several in its pack: the picture may be another's.");
      }
      hints(v.pack ? "A  Open     L R  Page     B  Back" : std::string("A  Open     X  ") + (nuc_newest_ ? "Most downloaded" : "Newest") + "     Y  Search     L R  Page     B  Back");
      break;
    }
    case kNucCard: {
      const nuc::Card& card = v.card;
      const bool cos = card.kind == nuc::Kind::Costume;
      const std::string where = card.kind == nuc::Kind::StageSkin ? std::string(nuc_stage(nuc::stage_of(card.stage_file))) : card.subject >= 0 ? nuc_fighter(card.subject) : card.character;
      head(card.title, "SSBM Nucleus > " + where + " >");
      frame_box(c, 28, 62, 232, 326, 12.0f, 3.0f, teal, Color(14, 22, 30, 235));
      if (cos) { draw_nucleus_tile(c, card, 62, 76, 136, 188, false); centre(130, 302, 11.0f, soft, card.color); }
      else { draw_nucleus_tile(c, card, 40, 96, 180, 136, false); centre(130, 244, 13.0f, kLabel, cut(where, 13.0f, 180)); }
      frame_box(c, 244, 62, 616, 326, 12.0f, 3.0f, edge, fill);
      text(c, 262, 76, 18.0f, kValue, cut("Made by " + (card.creator.empty() ? std::string("?") : card.creator), 18.0f, 336), 0.0f);
      text(c, 262, 100, 11.0f, soft, cut(!card.author.empty() && card.author != card.creator ? "first shared on " + card.author : "on SSBM Nucleus", 11.0f, 336), 0.0f);
      text(c, 262, 120, 12.0f, kLabel, cut(card.file, 12.0f, 210), 0.0f);
      right(598, 120, 12.0f, kLabel, nuc_size(card.size));
      if (card.downloads) text(c, 262, 138, 12.0f, soft, nuc_number(card.downloads) + " downloads", 0.0f);
      c.rect(258, 153, 602, 154, Color(60, 56, 90));
      const nnet::Download d = nnet::download_of(card.sha256);
      const Color tones[4] = {Color(255, 255, 255), good, kValue, bad};
      std::vector<nuc::Line> lines;
      if (d.state == nnet::State::Waiting) {
        text(c, 262, 166, 14.0f, Color(255, 255, 255), std::string("Downloading ") + nuc_size(card.size) + std::string((size_t)(1 + ((int)(time_ * 4) % 3)), '.'), 0.0f);
        c.rect(262, 194, 598, 204, Color(40, 42, 70));
        const float at = (float)std::fmod(time_ * 0.6, 1.0);   // how far along is not known: a mark that runs across
        c.rect(262 + 300 * at, 194, 262 + 300 * at + 36, 204, kValue);
      } else if (d.state == nnet::State::Failed) lines = {{nuc::Line::Bad, d.error}, {nuc::Line::Plain, "Nothing was changed."}};
      else if (d.state == nnet::State::Ready) lines = d.result.lines;
      else if (cosmetics::downloads::have(card.sha256)) {
        if (!v.looked) { v.seen = nuc::look(card, env_.disc_file).lines; v.looked = true; }
        lines = v.seen;
      } else wrap(cos ? "Downloading adds it as a costume of its own, after the game's. It is checked first: a file the game can't open, or one made for another skeleton, is not worn."
                      : card.kind == nuc::Kind::StageSkin ? "Downloading makes it this stage's look. It is checked first: only the look of the parts that match the disc's stage is taken, and the stage itself stays the disc's."
                      : "Downloading keeps it on this PC. Wearing an effect comes in a later version.", 262, 160, 12.0f, 336, soft, 5);
      for (size_t i = 0; i < std::min<size_t>(5, lines.size()); ++i) text(c, 262, 159 + (float)i * 14, 12.0f, tones[(int)lines[i].tone], cut(lines[i].text, 12.0f, 336), 0.0f);
      if (d.state != nnet::State::Waiting) {
        const std::vector<std::pair<std::string, int>> acts = nucleus_actions(v);
        const int n = (int)acts.size(), sel = std::clamp(v.sel, 0, std::max(0, n - 1));
        for (int i = 0; i < n; ++i) {
          const float y = 326 - 14 - (float)n * 27 + (float)i * 27;
          const bool on = i == sel;
          if (on) paint::gold_plate(c, 252, 608, y - 2, 25, (float)time_, flash_);
          text(c, 274, y, 19.0f, on ? ink : kLabel, cut(acts[(size_t)i].first, 19.0f, 300), 0.1f, !on);
        }
      }
      box();
      wrap(card.page.empty() ? std::string("From SSBM Nucleus.") : "Its page: " + card.page, 38, 358, 12.0f, 566, kLabel, 2);
      right(604, 424, 9.0f, soft, std::string("On the site: ") + (card.slippi_safe == 1 ? "marked Slippi safe" : card.slippi_safe == 0 ? "marked not Slippi safe" : "no Slippi mark") + ". The check here decides.");
      hints("A  Select     B  Back");
      break;
    }
    case kNucMine: {
      head("Downloaded", "Data > Cosmetics > SSBM Nucleus >");
      const std::vector<cosmetics::downloads::Entry> mine = cosmetics::downloads::list();
      std::vector<Row> r;
      for (const auto& e : mine) r.push_back({e.title.empty() ? e.file : e.title, e.kind == nuc::Kind::StageSkin ? nuc_stage(e.stage) : e.subject >= 0 ? nuc_fighter(e.subject) : std::string()});
      const int sel = std::clamp(v.sel, 0, std::max(0, (int)mine.size() - 1));
      if (r.empty()) { frame_box(c, 28, 62, 360, 326, 12.0f, 3.0f, edge, fill); centre(194, 180, 15.0f, soft, "Nothing downloaded yet."); } else rows(r, sel, 28, 360);
      frame_box(c, 372, 62, 616, 326, 12.0f, 3.0f, teal, Color(14, 22, 30, 235));
      if (!mine.empty()) {
        const auto& e = mine[(size_t)sel];
        centre(494, 150, 13.0f, kValue, cut("Made by " + (e.creator.empty() ? std::string("?") : e.creator), 13.0f, 220));
        centre(494, 172, 11.0f, soft, cut(e.file, 11.0f, 220));
        centre(494, 190, 11.0f, soft, nuc_size(e.size));
      }
      box();
      wrap(mine.empty() ? "What you download from SSBM Nucleus is listed here." : "Kept on this PC. A opens its page, with what the check found.", 38, 358, 16.0f, 566, Color(255, 255, 255), 4);
      hints(mine.empty() ? "B  Back" : "A  Open     X  Remove     B  Back");
      break;
    }
  }
  // ---- the search window, over the grid
  if (nuc_search_) {
    c.rect(0, 0, 640, 480, Color(0, 0, 10, 153));
    frame_box(c, 120, 120, 520, 372, 12.0f, 3.0f, Color(83, 106, 237), fill);
    text(c, 140, 134, 16.0f, kLabel, "Search titles and creators", 0.1f);
    c.rect(140, 160, 500, 188, Color(4, 4, 12));
    text(c, 150, 165, 18.0f, Color(255, 255, 255), cut(nuc_typed_ + ((int)(time_ * 2) % 2 ? "_" : ""), 18.0f, 340), 0.0f);
    for (int r = 0; r < 4; ++r)
      for (int i = 0; kNucLetters[r][i]; ++i) {
        const float x = 152 + (float)i * 34, y = 202 + (float)r * 34;
        const bool on = nuc_key_row_ == r && nuc_key_col_ == i;
        if (on) c.rect(x - 4, y - 3, x + 26, y + 27, Color(253, 223, 115));
        const char ch = kNucLetters[r][i];
        centre(x + 11, y + 2, ch == '<' ? 16.0f : 19.0f, on ? ink : kLabel, std::string(1, ch == ' ' ? '_' : ch), !on);
      }
    const bool on = nuc_key_row_ == 3 && nuc_key_col_ >= 8;
    if (on) c.rect(418, 301, 496, 331, Color(253, 223, 115));
    centre(457, 308, 16.0f, on ? ink : kValue, "Search", !on);
    centre(320, 346, 10.0f, soft, "A  Letter     B  Erase     START  Search     (or type)");
  }
  if (time_ - nuc_note_at_ < 2.5 && !nuc_note_.empty()) {
    frame_box(c, 150, 18, 490, 50, 8.0f, 1.5f, kValue, Color(10, 9, 20, 235), 0.0f);
    centre(320, 27, 14.0f, Color(255, 255, 255), cut(nuc_note_, 14.0f, 320));
  }
}
