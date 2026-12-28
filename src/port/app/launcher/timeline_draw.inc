// The timeline of the replay page and of the results screen's big window, as agreed on 2026-12-23 (docs/replay-timeline-2026-12-21.md; the mockup is
// tools/melee_mockup/examples/replay-timeline-2): the simple bar (the spectate window's), each player's stocks and damage
// said with the game's own pictures, and both over the full picture. A part of launcher.cpp.
namespace {
// The disc's pictures (NTSC 1.02): where the picture and its palette (0: none) are described in the file's data, what they
// must say (width, height, format: else that picture is left out), and the part shown.
struct TimelinePic { const char* file; uint32_t image, tlut; uint16_t w, h; uint8_t format; uint16_t box[4]; };
enum TimelinePicId {
  kPicD0, kPicPercent = 10, kPicKOs, kPicKO, kPicSD, kPicGo, kPicGame, kPicHits, kPicArrow, kPicUpDown, kPicC, kPicA, kPicStick,
  kPicX, kPicB, kPicZ, kPicL, kPicR, kPicSpark, kPicShield, kPicSlash, kPicDust, kPicFist, kTimelinePics
};
constexpr TimelinePic kTimelinePic[kTimelinePics] = {
    {"IfAll.usd", 0x54, 0, 32, 36, 2, {0, 0, 32, 36}},       // the damage display's digits
    {"IfAll.usd", 0x12C4, 0, 32, 36, 2, {4, 0, 26, 36}},
    {"IfAll.usd", 0x12DC, 0, 32, 36, 2, {0, 0, 32, 36}},
    {"IfAll.usd", 0x12F4, 0, 32, 36, 2, {0, 0, 32, 36}},
    {"IfAll.usd", 0x130C, 0, 32, 36, 2, {0, 0, 32, 36}},
    {"IfAll.usd", 0x1324, 0, 32, 36, 2, {0, 0, 32, 36}},
    {"IfAll.usd", 0x133C, 0, 32, 36, 2, {0, 0, 32, 36}},
    {"IfAll.usd", 0x1354, 0, 32, 36, 2, {0, 0, 31, 36}},
    {"IfAll.usd", 0x136C, 0, 32, 36, 2, {0, 0, 32, 36}},
    {"IfAll.usd", 0x1384, 0, 32, 36, 2, {0, 0, 32, 36}},
    {"IfAll.usd", 0x2B8, 0, 32, 24, 2, {0, 0, 31, 24}},      // its %
    {"MnMaAll.usd", 0x17CD80, 0, 112, 20, 2, {24, 0, 91, 20}},   // the VS. records' KOs, and its KO
    {"MnMaAll.usd", 0x17CD80, 0, 112, 20, 2, {24, 0, 73, 20}},
    {"GmRst.usd", 0x6F48, 0, 72, 28, 0, {1, 1, 52, 26}},         // the results' SDs, its SD
    {"IfAll.usd", 0x64748, 0x75F40, 376, 188, 9, {0, 0, 376, 188}},     // Go!
    {"IfAll.usd", 0x76088, 0x88D60, 528, 144, 9, {48, 1, 482, 144}},    // Game!
    {"GmTrain.usd", 0x22B0, 0, 96, 24, 0, {0, 0, 96, 24}},       // Training mode's Consecutive Hits
    {"IfAll.usd", 0xD3654, 0, 16, 44, 2, {16, 8, 0, 33}},        // an arrow, turned to the right
    {"IfVsCam.usd", 0x254, 0x7820, 448, 52, 9, {0, 0, 20, 29}},  // Camera Mode's buttons: up and down
    {"IfVsCam.usd", 0x254, 0x7820, 448, 52, 9, {1, 34, 19, 52}},
    {"IfVsCam.usd", 0x254, 0x7820, 448, 52, 9, {106, 32, 121, 48}},
    {"IfVsCam.usd", 0x254, 0x7820, 448, 52, 9, {121, 30, 141, 50}},
    {"IfVsCam.usd", 0x254, 0x7820, 448, 52, 9, {227, 29, 246, 49}},
    {"IfVsCam.usd", 0x254, 0x7820, 448, 52, 9, {338, 33, 354, 49}},
    {"IfVsCam.usd", 0x504, 0x1B00, 72, 36, 8, {23, 1, 50, 13}},
    {"IfVsCam.usd", 0x3AC, 0, 80, 32, 2, {1, 0, 38, 14}},
    {"IfVsCam.usd", 0x3AC, 0, 80, 32, 2, {42, 0, 79, 14}},
    {"EfCoData.dat", 0x116244, 0, 128, 128, 2, {0, 0, 128, 128}},   // a hit's spark, the shield, a swing, dust
    {"EfCoData.dat", 0x134DE0, 0, 64, 64, 3, {0, 0, 64, 64}},
    {"EfCoData.dat", 0x113DA8, 0, 128, 128, 0, {0, 0, 128, 128}},
    {"EfCoData.dat", 0x114C04, 0, 64, 64, 1, {0, 0, 64, 64}},
    {"MnSlChr.usd", 0x10008, 0, 72, 96, 3, {3, 12, 72, 92}},     // the select's hand closed on a puck
};

// The move that hit, on the page: as move_name, by its own.
std::string move_said(int move) {
  std::string s = move == 1 ? "item" : move == 0 || !std::strncmp(move_name(move), "a move", 6) ? "a hit" : move_name(move);
  s[0] = (char)std::toupper((unsigned char)s[0]);
  return s;
}
// What a fighter is doing, close up: its kind (its colour and picture) and a word.
struct Said { Color color; int pic; const char* word; bool plain; };
Said said(int a) {
  const auto in = [a](int x, int y) { return a >= x && a <= y; };
  const Color gone(34, 32, 46), hit(196, 44, 122), grab(140, 80, 210), dodge(40, 164, 150), none(66, 66, 92, 140);
  const auto plain = [&](const char* w) { return Said{none, -1, w, true}; };
  if (in(0, 10)) return {gone, -1, "KO", false};
  if (in(11, 13)) return {gone, -1, "Back", false};
  if (in(322, 324)) return {gone, -1, "", false};
  if (a == 14) return plain("Stand");
  if (in(15, 19)) return plain("Walk");
  if (in(20, 23)) return plain("Run");
  if (in(24, 28)) return plain("Jump");
  if (in(29, 37)) return plain("Fall");
  if (a == 38 || in(75, 91)) return {hit, kPicSpark, "Hit", false};
  if (in(39, 41)) return plain("Crouch");
  if (in(42, 43)) return plain("Land");
  if (in(44, 69)) {
    static const char* const air[5] = {"Neutral air", "Forward air", "Back air", "Up air", "Down air"};
    return {Color(226, 88, 40), kPicSlash,
            a <= 49 ? "Jab" : a == 50 ? "Dash attack" : a <= 55 ? "Forward tilt" : a == 56 ? "Up tilt" : a == 57 ? "Down tilt" : a <= 62 ? "Forward smash" : a == 63 ? "Up smash" : a == 64 ? "Down smash" : air[a - 65], false};
  }
  if (in(70, 74)) return {Color(128, 84, 60), kPicDust, "Landing", false};
  if (a >= 341) return {Color(226, 150, 40), -1, "Special", false};
  if (in(178, 182)) return {Color(52, 130, 220), kPicShield, "Shield", false};
  if (in(183, 198)) return {hit, kPicSpark, "Down", false};
  if (in(199, 204)) return {dodge, -1, "Tech", false};
  if (in(205, 211)) return {hit, kPicSpark, "Dazed", false};
  if (in(212, 222)) {
    static const char* const thrown[4] = {"Forward throw", "Back throw", "Up throw", "Down throw"};
    return {grab, kPicFist, a == 217 ? "Pummel" : a >= 219 ? thrown[a - 219] : "Grab", false};
  }
  if (in(223, 232)) return {hit, kPicSpark, "Grabbed", false};
  if (in(233, 234)) return {dodge, -1, "Roll", false};
  if (a == 235) return {dodge, -1, "Spot dodge", false};
  if (a == 236) return {dodge, -1, "Air dodge", false};
  if (in(239, 244)) return {hit, kPicSpark, "Thrown", false};
  if (in(252, 263)) return {Color(176, 150, 50), -1, "Ledge", false};
  return plain("");
}
const Color kNight(8, 7, 20), kDim(150, 150, 180);
}  // namespace

// The pictures, uploaded once and kept (load_portraits, before the memory it hands back is marked; highlights_load).
void Menu::load_timeline_art(Canvas& c) const {
  if (timeline_art_ready_ || !env_.disc_file) return;
  timeline_art_ready_ = true;
  timeline_art_.assign(kTimelinePics, Texture());
  std::vector<bool> done(kTimelinePics, false);
  for (size_t i = 0; i < kTimelinePics; ++i) {
    if (done[i]) continue;
    std::vector<uint8_t> file;
    Archive a;
    const bool ok = env_.disc_file(kTimelinePic[i].file, file) && a.load(std::move(file));
    for (size_t k = i; k < kTimelinePics; ++k) {
      const TimelinePic& p = kTimelinePic[k];
      if (std::strcmp(p.file, kTimelinePic[i].file)) continue;
      done[k] = true;
      if (!ok) continue;
      size_t same = i;   // several parts of one picture
      while (same < k && (std::strcmp(kTimelinePic[same].file, p.file) || kTimelinePic[same].image != p.image)) ++same;
      if (same < k) { timeline_art_[k] = timeline_art_[same]; continue; }
      uint32_t data = 0, format = 0, pal = 0, pal_format = 0;
      uint16_t w = 0, h = 0, entries = 0;
      if (!a.pointer(p.image, &data) || !a.u16(p.image + 4, &w) || !a.u16(p.image + 6, &h) || !a.u32(p.image + 8, &format) || w != p.w || h != p.h || format != p.format) continue;
      const uint8_t* palette = nullptr;
      if (p.tlut && (!a.pointer(p.tlut, &pal) || !a.u32(p.tlut + 4, &pal_format) || !a.u16(p.tlut + 0x0C, &entries) || !(palette = a.bytes(pal, entries * 2u)))) continue;
      const uint32_t bytes = gx::texture_level_bytes(w, h, format);
      if (const uint8_t* texels = a.bytes(data, bytes)) timeline_art_[k] = c.upload(texels, bytes, w, h, p.format, palette, palette ? entries : 0, (uint8_t)pal_format);
    }
  }
}

// Each player's stocks one after another: from when to when, how many were left, who took it and at what damage.
void Menu::find_lives() {
  const int32_t first = replay::kFirstFrame, last = std::max(stats_.summary.last_frame, first + 1);
  for (int port = 0; port < 4; ++port) {
    lives_[port].clear();
    const replay::PlayerSummary& p = stats_.summary.players[port];
    if (!p.present) continue;
    int32_t from = first;
    int left = std::max(1, p.start_stocks);
    for (int32_t f : stats_.deaths[port]) {
      Life l;
      l.start = from; l.end = f; l.left = left; l.by = -1;
      for (const replay::Conversion& k : stats_.conversions) if (k.killed && k.defender == port && std::abs(k.end - f) < 30) l.by = k.attacker;
      for (int32_t i = std::max(first, f - 32); i <= f; ++i) l.damage = std::max(l.damage, percent_at(port, i));
      lives_[port].push_back(l);
      from = f;
      left = std::max(1, left - 1);
    }
    if (p.start_stocks <= 0 || (int)stats_.deaths[port].size() < p.start_stocks) { Life l; l.start = from; l.end = last; l.left = left; lives_[port].push_back(l); }
  }
}

float Menu::percent_at(int port, int32_t frame) const {
  const std::vector<float>& v = stats_.percent[port & 3];
  return v.empty() ? 0.0f : v[(size_t)std::clamp<int64_t>((int64_t)frame - replay::kFirstFrame, 0, (int64_t)v.size() - 1)];
}

// What the tab and the full picture share. x and y are the page's; on the full picture everything stands lower (shift).
struct Menu::TimelineArt {
  const Menu& m;
  Canvas& c;
  const replay::Summary& r = m.stats_.summary;
  const std::vector<int> v = sides(r);
  const int32_t first = replay::kFirstFrame, last = std::max(r.last_frame, first + 1), now = m.timeline_now();
  const float beat = (float)std::sin(std::fmod(m.time_ * 5.0, 2.0 * kPi));
  const int at = m.moment_now();
  const Moment* here = at >= 0 ? &m.moments_[(size_t)at] : nullptr;
  // Its room: the page's box, or the results screen's card, which is narrower.
  const float kL = m.timeline_results_ ? 71 : 28, kR = m.timeline_results_ ? 569 : 612, kT = kL + 2, kE = kR - 6;   // the words' ends
  const float kX0 = kL + 58, kX1 = kR - 6, kS0 = kL, kS1 = kR, kQ0 = kL + 44, kQ1 = kR - 46;
  static constexpr float kY0 = 338, kY1 = 404, kR0 = 365, kR1 = 377;           // the lanes and the ruler between
  static constexpr float kU0 = 345, kU1 = 369;            // the simple bar (kS0 to kS1) and its track (kQ0 to kQ1)

  // ---- pictures and letters
  float wide(int pic, float h) const { const auto& b = kTimelinePic[pic].box; return h * std::fabs((float)b[2] - (float)b[0]) / (float)(b[3] - b[1]); }
  float pic(int id, float x, float y, float h, Color tint = Color(), Blend blend = Blend::Modulate) const {
    const float w = wide(id, h);
    if ((size_t)id < m.timeline_art_.size() && m.timeline_art_[(size_t)id]) {
      const TimelinePic& p = kTimelinePic[id];
      c.image(m.timeline_art_[(size_t)id], x, y, x + w, y + h, (float)p.box[0] / p.w, (float)p.box[1] / p.h, (float)p.box[2] / p.w, (float)p.box[3] / p.h, tint, blend);
    }
    return x + w;
  }
  float say(float x, float y, float px, Color col, const std::string& s, float skew = 0.1f, bool shadow = true) const { m.text(c, x, y, px, col, s, skew, shadow); return x + m.text_width(s, px); }
  float fitting(const std::string& s, float px, float w, float least = 7) const { while (px > least && m.text_width(s, px) > w) px -= 0.5f; return px; }
  void centred(float x, float y, float px, Color col, const std::string& s, bool shadow = true) const { say(x - m.text_width(s, px) * 0.5f, y, px, col, s, 0, shadow); }
  void stock(int port, float x, float y, float s, float alpha = 1) const { const auto& p = r.players[port & 3]; m.stock_icon(c, p.character, p.color, x, y, s, alpha); }
  // The damage display's digits in its own colours (ifstatus.c: white at 0%, dark red at 300%); `count`: white, no %.
  static constexpr float kLap = 3.5f / 36;
  float digits_wide(int n, float h, bool count = false) const {
    float w = 0;
    for (char q : std::to_string(n)) w += wide(q - '0', h) - kLap * h;
    return w + (count ? kLap * h : wide(kPicPercent, h * 0.72f));
  }
  float digits(float value, float x, float y, float h, bool count = false, float align = 0) const {
    const int n = std::max(0, (int)value);
    const float k = std::min(300.0f, (float)n) / 300;
    const Color col = count ? Color() : Color((uint8_t)(255 - 175 * k), (uint8_t)(255 - 255 * k), (uint8_t)(255 - 255 * k));
    x -= digits_wide(n, h, count) * align;
    for (char q : std::to_string(n)) { pic(q - '0', x, y, h, col); x += wide(q - '0', h) - kLap * h; }
    return count ? x + kLap * h : pic(kPicPercent, x, y + h * 0.23f, h * 0.72f, col);
  }
  void ko(float x, float y, float h, int by) const {   // in the colour of who took it; SD white with a black edge, as KOs' is
    if (by >= 0) { pic(kPicKO, x, y, h, mix(kPortColor[by & 3], kWhite, 0.3f)); return; }
    for (int i = 0; i < 8; ++i) pic(kPicSD, x + std::cos(kPi * i / 4) * h * 0.07f, y + std::sin(kPi * i / 4) * h * 0.07f, h, Color(0, 0, 0));
    pic(kPicSD, x, y, h);
  }
  static float pad(int id) { return id == kPicZ || id == kPicL || id == kPicR ? 0.72f : id == kPicX ? 1.1f : id == kPicUpDown ? 1.42f : id == kPicStick ? 1.05f : 1.0f; }
  float button(int id, float x, float middle, float z = 1, float alpha = 1) const { const float h = 15 * pad(id) * z; return pic(id, x, middle - h * 0.5f, h, kWhite.alpha(alpha)); }
  float button_wide(int id, float z = 1) const { return wide(id, 15 * pad(id) * z); }
  // ---- shapes
  void plate(float x0, float y0, float x1, float y1, float rad, Color col, int seg = 3) const { if (x1 > x0) fill(c, rounded(x0, y0, x1, y1, rad, seg), col, col, y0, y1); }
  void edge(float x0, float y0, float x1, float y1, float rad, float w, Color col, int seg = 4) const {
    band(c, rounded(x0 + w * 0.5f, y0 + w * 0.5f, x1 - w * 0.5f, y1 - w * 0.5f, std::max(0.1f, rad - w * 0.5f), seg), rounded(x0 - w * 0.5f, y0 - w * 0.5f, x1 + w * 0.5f, y1 + w * 0.5f, rad + w * 0.5f, seg), col, col);
  }
  void line(const Pt* p, int n, float w, Color col) const {
    for (int i = 0; i + 1 < n; ++i) {
      const float dx = p[i + 1].x - p[i].x, dy = p[i + 1].y - p[i].y, l = std::max(0.001f, std::sqrt(dx * dx + dy * dy)), nx = -dy / l * w * 0.5f, ny = dx / l * w * 0.5f, ex = i + 2 < n ? dx / l * w * 0.2f : 0, ey = i + 2 < n ? dy / l * w * 0.2f : 0;
      const Vertex2D q[4] = {{p[i].x + nx, p[i].y + ny, 0, 0, col}, {p[i + 1].x + nx + ex, p[i + 1].y + ny + ey, 0, 0, col}, {p[i + 1].x - nx + ex, p[i + 1].y - ny + ey, 0, 0, col}, {p[i].x - nx, p[i].y - ny, 0, 0, col}};
      c.quad(q, nullptr, Blend::Solid);
    }
  }
  void finder(float a, float b, float y0, float y1, Color col, float w) const {   // Camera Mode's viewfinder corners, around what is kept
    const float n = std::min(9.0f, (b - a) / 3), rad = std::min(2.5f, n * 0.6f);
    for (int pass = 0; pass < 2; ++pass)
      for (int k = 0; k < 4; ++k) {
        const float x = k & 1 ? b : a, s = k & 1 ? -1.0f : 1.0f, y = k & 2 ? y1 : y0, t = k & 2 ? -1.0f : 1.0f;
        const Pt p[5] = {{x + s * n, y}, {x + s * rad, y}, {x + s * rad * 0.27f, y + t * rad * 0.27f}, {x, y + t * rad}, {x, y + t * n}};
        line(p, 5, pass ? w : w + 1.6f, pass ? col : Color(0, 0, 0, 190));
      }
  }
  void clip(float x0, float y0, float x1, float y1) const {   // through the page's own transform
    float ax, ay, bx, by;
    c.transform().apply(x0, y0, ax, ay);
    c.transform().apply(x1, y1, bx, by);
    c.set_clip(std::clamp(ax, 0.0f, 640.0f), std::clamp(ay, 0.0f, 480.0f), std::clamp(bx, 0.0f, 640.0f), std::clamp(by, 0.0f, 480.0f));
  }
  std::string time(int32_t f) const { return replay::clock(f - first); }

  // ---- the lanes
  const float v0 = m.view_[0], v1 = std::max(m.view_[0] + 1, m.view_[1]);
  const bool two = v.size() < 3;
  const float top_damage = [this] { float t = 120; for (const auto& p : m.stats_.players) t = std::max(t, p.peak_percent); return t; }();
  float fx(float f) const { return kX0 + (kX1 - kX0) * (f - v0) / (v1 - v0); }
  bool sees(int32_t a, int32_t b) const { return fx((float)b) >= kX0 - 40 && fx((float)a) <= kX1 + 40; }
  void place(size_t i, float& y, float& h) const { static constexpr float four[4] = {338.5f, 351.5f, 377.5f, 390.5f}; y = two ? (i ? 377.0f : 339.0f) : four[i & 3]; h = two ? 26.0f : 12.5f; }
  void head(int port, float y, float h) const {   // the match's own display at the cursor: stocks and damage
    int left = 0;
    for (const Life& l : m.lives_[port]) if (now < l.end || l.by == Life::kOn) { left = l.left; break; }
    const float d = percent_at(port);
    if (h > 20) {
      const int n = std::min(std::max(1, left), 4);
      for (int i = 0; i < n; ++i) stock(port, kL + (float)i * 12.5f, y - 0.5f, 13, left ? 1.0f : 0.3f);
      if (left > 4) say(kL + 51 - m.text_width("+", 9), y + 1, 9, kWhite, "+", 0);
      if (left) digits(d, kL + 51, y + 12, 15, false, 1);
    } else {
      stock(port, kL - 1, y, 12.5f, left ? 1.0f : 0.3f);
      if (left) { say(kL + 11.5f, y + 2, 9, kWhite, "x" + std::to_string(left), 0); digits(d, kL + 54.5f, y + (d >= 100 ? 1.4f : 0.8f), d >= 100 ? 9.6f : 11.0f, false, 1); }
    }
  }
  float percent_at(int port) const { return m.percent_at(port, now); }
  static int hits(const replay::Combo& k) { return k.hits(); }
  void lane(int port, float y, float h) const {
    const Color col = kPortColor[port & 3];
    const bool close = v1 - v0 < 700, near_ = v1 - v0 < 2400;
    const float yb = close ? (two ? y + 12.5f : y) : y + h, mh = yb - y;
    clip(kX0 - 1, y - 6, kX1 + 1, y + h + 6);
    for (const Life& l : m.lives_[port]) {   // a plate for each stock
      if (!sees(l.start, l.end)) continue;
      const float a = std::max(kX0 - 9, fx((float)l.start) + (l.start > first ? 1 : 0)), b = std::min(kX1 + 9, fx((float)l.end) - 1);
      if (b <= a) continue;
      plate(a, y + 0.4f, b, y + h - 0.4f, 3.5f, mix(col, kNight, 0.76f));
      edge(a, y + 0.4f, b, y + h - 0.4f, 3.5f, 0.8f, mix(col, kNight, 0.42f), 3);
    }
    const auto height = [&](float p) { return yb - 1.2f - (mh - 2.5f) * std::min(1.0f, p / top_damage); };
    if (mh > 4) {   // the damage, climbing; brighter while somebody is on them
      const auto hill = [&](float a, float b, Color inside, Color over) {
        a = std::max(a, kX0); b = std::min(b, kX1);
        float from = a, level = -1;
        for (float x = a; ; x += 0.5f) {
          const bool end = x >= b;
          const float t = end ? -1 : height(m.percent_at(port, (int32_t)std::floor(v0 + (v1 - v0) * (x - kX0) / (kX1 - kX0))));
          if (!end && t == level) continue;
          const float to = end ? b : x;
          if (level >= 0 && to > from) {
            c.rect(from, level, to, yb - 1, inside);
            c.rect(from, level - 0.5f, to, level + 0.5f, over);
            if (!end && std::fabs(t - level) > 1) c.rect(to - 0.4f, std::min(t, level), to + 0.4f, std::max(t, level), over);
          }
          if (end) break;
          from = x; level = t;
        }
      };
      for (const Life& l : m.lives_[port]) if (sees(l.start, l.end)) hill(fx((float)l.start) + 1.5f, fx((float)l.end) - 1.5f, mix(col, kNight, 0.38f), mix(col, kWhite, 0.2f));
      for (const replay::Combo& k : m.stats_.combos) {
        if (k.defender != port || !k.highlight() || !sees(k.start, k.end)) continue;
        const float a = fx((float)k.start), b = std::max(a + 2, fx((float)k.end) - 1.5f);
        c.rect(std::max(a, kX0), y + 1, std::min(b, kX1), yb - 1, Color(255, 255, 255, 18));
        hill(a, b, mix(col, kWhite, 0.16f), mix(col, kWhite, 0.6f));
      }
    }
    if (close) doings(port, two ? y + 13.5f : y + 1, y + h - 1, two ? 9.0f : 8.5f);
    if (mh > 4)   // a hit: the game's own spark
      for (const replay::Conversion& k : m.stats_.conversions) {
        if (k.defender != port || !sees(k.start, k.end)) continue;
        float was = -99;
        for (const replay::Move& q : k.moves) {
          const float x = fx((float)q.frame), s = two ? 15.0f : near_ ? 11.0f : 8.0f;
          if (x - was < (two ? 4 : 5)) continue;
          was = x;
          pic(kPicSpark, x - s * 0.5f, std::max(y + 3, height(m.percent_at(port, q.frame + 4))) - s * 0.5f, s, Color(), Blend::Add);
        }
      }
    const float hh = two ? 10.5f : 9.5f;
    const auto word = [&](const Life& l, float& a, float& b) { const float w = wide(l.by < 0 ? kPicSD : kPicKO, hh); a = std::min(fx((float)l.end) - w * 0.5f, kX1 - w); b = a + w; };
    if (!close) {   // on a stock: how many are left, and the damage it went at
      float after = 2;   // from the last KO's end
      const Life* before = nullptr;
      for (const Life& l : m.lives_[port]) {
        const float s = two ? 11.5f : 11.0f;
        float wa = 0, wb = 0;
        after = 2;
        if (before) { word(*before, wa, wb); after = wb - fx((float)l.start) + 1; }
        before = &l;
        if (!sees(l.start, l.end)) continue;
        const float a = fx((float)l.start) + after;
        float b = fx((float)l.end) - 3;
        if (l.by != Life::kOn) { word(l, wa, wb); b = wa; }
        const float room = b - a, dw = l.damage > 0 ? digits_wide((int)l.damage, two ? 12.5f : 10.5f) : 0;
        const int show = !two ? 1 : std::min(l.left, std::max(1, (int)std::floor((room - s) / 9) + 1));
        if (room > 9) for (int i = 0; i < show; ++i) stock(port, a + (float)i * 9, y + (two ? 1.0f : 0.7f), s);
        if (!two && room > 26) say(a + 11.5f, y + 1.6f, 8.5f, kWhite, "x" + std::to_string(l.left), 0);
        if (l.damage > 0 && l.by != Life::kOn && fx((float)l.end) <= kX1 + 1 && room > (two ? dw : dw + 28)) digits(l.damage, b, two ? y + 12.5f : y + 1, two ? 12.5f : 10.5f, false, 1);
      }
      if (near_ && two)
        for (const replay::Combo& k : m.stats_.combos)
          if (k.defender == port && k.hits() > 1 && fx((float)k.end) - fx((float)k.start) > 44) centred((fx((float)k.start) + fx((float)k.end)) * 0.5f, y + 1.5f, 9.5f, kWhite, std::to_string(k.hits()) + " hits");
    }
    for (const Life& l : m.lives_[port]) {
      if (l.by == Life::kOn || !sees(l.end, l.end)) continue;
      float a, b;
      word(l, a, b);
      if (b > kX0) ko(a, close ? y - 1 : y + (h - hh) * 0.5f, hh, l.by);
    }
    if (here && !here->clip && !m.cut_ && falls(*here) == port) {
      const float a = std::max(kX0, fx((float)here->start) - 2), b = std::min(kX1, std::max(fx((float)here->start) + 5, fx((float)here->end) + 1));
      if (b > a) edge(a, y - 0.4f, b, y + h + 0.4f, 3.5f, 1.6f, kCursor.alpha(0.7f + 0.3f * beat));
    }
    c.clear_clip();
  }
  int falls(const Moment& k) const { return k.combo >= 0 ? m.stats_.combos[(size_t)k.combo].defender : k.port; }
  void doings(int port, float y0, float y1, float px) const {   // close up: what they are doing, in words
    const replay::Frames& fr = m.preview_frames_;
    const std::vector<replay::FighterFrame>& f = fr.fighters[port & 3][0];
    if (m.preview_path_ != r.path || f.empty()) return;
    const int32_t from = std::max((int32_t)v0, fr.first), to = std::min((int32_t)v1 + 1, fr.first + (int32_t)f.size() - 1);
    for (int32_t a = from; a <= to;) {
      const replay::FighterFrame& q = f[(size_t)(a - fr.first)];
      const Said s = said(q.have ? q.action : 322);
      int32_t b = a + 1;
      for (; b <= to; ++b) {
        const replay::FighterFrame& n = f[(size_t)(b - fr.first)];
        const Said t = said(n.have ? n.action : 322);
        if (std::strcmp(t.word, s.word) || !same(t.color, s.color)) break;
      }
      float x0 = std::max(kX0, fx((float)a)), x1 = std::min(kX1, fx((float)b) - 0.6f);
      a = b;
      if (!*s.word || x1 - x0 < 0.5f) continue;
      plate(x0, y0, x1, y1, std::min(2.5f, (x1 - x0) * 0.5f), s.color, 2);
      const float full = m.text_width(s.word, px);
      float x = x0 + 2, w = x1 - x0 - 3;
      if (s.pic >= 0 && (w >= full + 11 || (w < full && w >= 9))) { pic(s.pic, x0 + 1.5f, y0 + 0.2f, y1 - y0 - 0.4f, Color(), s.pic == kPicFist ? Blend::Modulate : Blend::Add); x += 11; w -= 11; }
      if (w >= full * 0.82f) { const float p = fitting(s.word, px, w + 0.5f); say(x + std::max(0.0f, (w - full) * 0.5f), y0 + (y1 - y0 - px) * 0.5f - 0.3f, p, s.plain ? kLabel : kWhite, s.word, 0); }
    }
  }
  void ruler() const {
    const float span = v1 - v0, x = fx((float)now);
    const int32_t step = span > 40000 ? 7200 : span > 20000 ? 3600 : span > 6000 ? 1800 : span > 3000 ? 900 : span > 700 ? 300 : 60;
    float used[24][2];
    int n = 0;
    const auto keep = [&](float a, float b) { if (n < 24) { used[n][0] = a; used[n++][1] = b; } };
    clip(kX0 - 2, kR0 - 4, kX1 + 2, kR1 + 4);
    c.rect(kX0, 370.6f, kX1, 371.4f, kWhite.alpha(0.16f));
    if (!m.cut_ && fx((float)first) > kX0 - 40) { const float a = fx((float)first); keep(a, pic(kPicGo, a, kR0 - 1.5f, 15) + 2); }
    if (!m.cut_ && fx((float)last) < kX1 + 50) { const float b = fx((float)last), w = wide(kPicGame, 14); pic(kPicGame, b - w, kR0 - 1, 14); keep(b - w - 2, b); }
    if (!m.cut_)
      for (const Moment& q : m.moments_) {
        if (!q.clip || !sees(q.start, q.end)) continue;
        const float w = m.text_width("Your clip", 9), e = std::min(kX1, fx((float)q.end));
        bool room = x + 15 < e - w - 4 || x - 15 > e;
        for (int i = 0; i < n; ++i) room &= e + 2 <= used[i][0] || e - w - 8 >= used[i][1];
        if (fx((float)q.end) - fx((float)q.start) > w - 30 && room) { say(e - 4 - w, 366, 9, kValue, "Your clip", 0); keep(e - w - 8, e + 2); }
      }
    if (m.cut_) { const float a = fx((float)m.cut_at_[0]), b = fx((float)m.cut_at_[1]); keep(a - 30, a + 2); keep(b - 2, b + 30); }
    else keep(x - 16, x + 16);
    for (int32_t f = first + (int32_t)std::ceil((v0 - (float)first) / (float)step) * step; (float)f < v1; f += step) {
      const float q = fx((float)f), w = m.text_width(time(f), 9) * 0.5f;
      c.rect(q - 0.4f, kR0 + 0.5f, q + 0.4f, kR0 + 2.5f, kWhite.alpha(0.5f));
      c.rect(q - 0.4f, kR1 - 2.5f, q + 0.4f, kR1 - 0.5f, kWhite.alpha(0.5f));
      bool room = q - w > kX0 && q + w < kX1;
      for (int i = 0; i < n; ++i) room &= q + w <= used[i][0] || q - w >= used[i][1];
      if (room) centred(q, 366.2f, 9, kDim, time(f));
    }
    c.clear_clip();
  }
  // The buttons that take the cut's ends, beside them.
  void ends(float a, float b, float y, float y0, float y1, float left, float right, bool lines) const {
    const float w = button_wide(kPicL), pulse = 1.06f + 0.06f * beat;
    for (int k = 0; k < 2; ++k) {
      const float x = k ? b : a, z = (k == 1) == m.cut_end_ ? pulse : 0.85f, ww = w * z;
      const bool on = (k == 1) == m.cut_end_;
      if (on || lines) c.rect(x - 1, y0, x + 1, y1, on ? kWhite : kCursor.alpha(0.8f));
      float q = k ? x + 4 : x - 4 - ww;
      if (!k && b + 4 + w * pulse > right) q = std::min(q, right - w * pulse - ww - 2);   // R has the room at the end
      q = std::clamp(q, left, right - ww);
      button(k ? kPicR : kPicL, q, y, z, on ? 1.0f : 0.7f);
      if (on) button(k ? kPicR : kPicL, q, y, z);
    }
  }
  void marks() const {
    clip(kX0 - 2, kY0 - 3, kX1 + 2, kY1 + 3);
    if (!m.cut_)
      for (const Moment& q : m.moments_) {
        if (!q.clip || !sees(q.start, q.end)) continue;
        const bool on = &q == here;
        const float a = fx((float)q.start), b = fx((float)q.end);
        if (on) c.rect(a, kY0, b, kY1, kCursor.alpha(0.12f));
        finder(a, b, kY0 + 0.5f, kY1 - 0.5f, on ? kCursor : mix(kCursor, kNight, 0.25f), on ? 2.2f : 1.4f);
      }
    if (m.cut_) {
      const float a = std::clamp(fx((float)m.cut_at_[0]), kX0, kX1), b = std::clamp(fx((float)m.cut_at_[1]), kX0, kX1);
      c.rect(kX0 - 1, kY0 - 1, a, kY1 + 1, kNight.alpha(0.7f));
      c.rect(b, kY0 - 1, kX1 + 1, kY1 + 1, kNight.alpha(0.7f));
      finder(fx((float)m.cut_at_[0]), fx((float)m.cut_at_[1]), kY0 + 0.5f, kY1 - 0.5f, kCursor, 2.2f);
      c.clear_clip();
      ends(a, b, (kR0 + kR1) * 0.5f, kY0, kY1, kL + 12, kX1 + 4, true);
      return;
    }
    c.clear_clip();
    const float x = fx((float)now), w = m.text_width(time(now), 10) * 0.5f + 3.5f, q = std::clamp(x, kX0 + w - 4, kX1 - w + 4);
    c.rect(x - 1.6f, kY0 - 1, x + 1.6f, kY1 + 1, Color(0, 0, 0, 178));
    c.rect(x - 0.8f, kY0 - 1, x + 0.8f, kY1 + 1, kWhite);
    plate(q - w, kR0 - 0.5f, q + w, kR1 + 0.5f, 3, Color(240, 240, 248));
    centred(q, 365.8f, 10, Color(16, 14, 40), time(now), false);
  }
  void lanes() const {
    for (size_t i = 0; i < v.size() && i < 4; ++i) { float y, h; place(i, y, h); head(v[i], y, h); lane(v[i], y, h); }
    ruler();
    if (m.timeline_zoom_ > 0) {   // where in the match this is
      const auto g = [&](float f) { return kX0 + (kX1 - kX0) * (f - (float)first) / (float)(last - first); };
      plate(kX0, 405.4f, kX1, 408.4f, 1.5f, kWhite.alpha(0.14f));
      plate(g(v0), 405, std::max(g(v0) + 3, g(v1)), 408.8f, 1.8f, kLabel);
      for (int port : v) for (const Life& l : m.lives_[port]) if (l.by != Life::kOn) c.rect(g((float)l.end) - 0.7f, 404.6f, g((float)l.end) + 0.7f, 409.2f, l.by < 0 ? kWhite : kPortColor[l.by & 3]);
    }
    marks();
  }

  // ---- the simple bar: the spectate window's (lobby_spectate_draw.inc, timeline), one track for everybody
  float sx(int32_t f) const { return kQ0 + (kQ1 - kQ0) * (float)(f - first) / (float)(last - first); }
  void simple() const {
    const float y = (kU0 + kU1) * 0.5f, x = sx(now);
    plate(kS0, kU0, kS1, kU1, 6, Color(5, 5, 10, 219), 5);
    edge(kS0, kU0, kS1, kU1, 6, 1.6f, Color(158, 153, 168), 5);
    say(kS0 + 8, y - 6.2f, 12, kWhite, time(now), 0);
    if (!m.cut_) say(kS1 - 8 - m.text_width(time(last), 12), y - 6.2f, 12, kDim, time(last), 0);
    c.rect(kQ0, y - 2, kQ1, y + 2, kWhite.alpha(0.25f));
    c.rect(kQ0, y - 2, x, y + 2, kCursor);
    if (here && here->combo >= 0 && !m.cut_) { const float a = sx(here->start), b = std::max(a + 4, sx(here->end)); edge(a - 1, y - 4.5f, b + 1, y + 4.5f, 3, 1.5f, kWhite.alpha(0.7f + 0.3f * beat)); }
    const float a = sx(m.cut_at_[0]), b = std::max(a + 2, sx(m.cut_at_[1]));
    if (m.cut_) { c.rect(kQ0, y - 2, kQ1, y + 2, kNight.alpha(0.55f)); c.rect(a, y - 2, b, y + 2, kCursor); }
    for (int port : v) for (int32_t d : m.stats_.deaths[port]) stock(port, sx(d) - 8.5f, y - 8.5f, 17, d <= now ? 1.0f : 0.6f);
    for (const Moment& q : m.moments_) {
      if (!q.clip) continue;
      const float f = sx(q.end);
      if (&q == here && !m.cut_) c.rect(sx(q.start), y - 2, f, y + 2, kWhite.alpha(0.6f));
      c.rect(f - 0.7f, kU0 - 7, f + 0.7f, kU1 - 2, kCursor);
      tri(c, {f, kU0 - 7}, {f - 9, kU0 - 3}, {f, kU0 + 1}, kCursor, kCursor, kCursor);
    }
    if (m.cut_) { finder(a, std::max(b, a + 5), kU0 + 1.5f, kU1 - 1.5f, kCursor, 2.2f); ends(a, b, y, kU0 + 1, kU1 - 1, kS0 + 2, kS1 - 2, false); }
    else c.rect(x - 1.8f, kU0 + 3, x + 1.8f, kU1 - 3, kWhite);
  }
  void chain(float y) const {   // the combo's moves in their order
    if (m.cut_ || !here || here->combo < 0) return;
    const replay::Combo& k = m.stats_.combos[(size_t)here->combo];
    if (k.moves.size() < 2) return;
    std::vector<std::string> l;
    for (const replay::ComboMove& q : k.moves) l.push_back(move_said(q.move));
    float z = 13;
    size_t n = l.size();
    const auto wide_ = [&](size_t count, float more) { for (size_t i = 0; i < count; ++i) more += m.text_width(l[i], z) + 17; return more; };
    const float room = kE - kT;
    while (z > 9.5f && wide_(n, -17) > room) z -= 0.5f;
    if (wide_(n, -17) > room) while (n > 1 && wide_(n, 14) > room) --n;
    float x = kT;
    const float ty = y + (13 - z) * 0.5f;
    for (size_t i = 0; i < n; ++i) {
      x = say(x, ty, z, i + 1 == l.size() && k.killed ? kValue : kWhite, l[i], 0);
      if (i + 1 < l.size()) x = pic(kPicArrow, x + 6, y + 3, 8, kCursor) + 6;
    }
    if (n < l.size()) say(x, ty, z, kDim, "+" + std::to_string(l.size() - n), 0);
  }

  // ---- in words
  float who(int port, float x, float y, float room) const {
    stock(port, x, y - 1, 24);
    const std::string name = character_name(r.players[port & 3].character, false);
    const float px = fitting(name, 15, room);
    if (m.timeline_results_ && px < 10) return x + 24;   // too small to read there: the stock icon says who
    return say(x + 27, y + 11 - px * 0.5f, px, mix(kPortColor[port & 3], kWhite, 0.45f), name);
  }
  void card(float y) const {   // what is at the cursor
    const float end = kE, names = m.timeline_results_ ? 56 : 80;
    if (m.cut_) {
      float x = say(kT, y + 4, 15, kValue, time(m.cut_at_[0]) + " to " + time(m.cut_at_[1])) + 18;
      x = say(x, y + 4, 15, kWhite, number((double)(m.cut_at_[1] - m.cut_at_[0]) / 60.0, 1) + " seconds") + 24;
      const int b = m.cut_end_ ? kPicR : kPicL;
      say(button(b, x, y + 11.5f) + 6, y + 5, 13, kLabel, m.cut_end_ ? "Moving the end" : "Moving the start");
      return;
    }
    if (!here) {   // the whole match: everybody's KOs
      float x = kT;
      for (int port : v) {
        int n = 0;
        for (int other : v) for (const Life& l : m.lives_[other]) n += l.by == port;
        stock(port, x, y, 21);
        x = digits((float)n, pic(kPicKOs, x + 23, y + 4.5f, 13) + 1, y + 1, 20, true) + (two ? 20 : 9);
      }
      int combos = 0, clips = 0;
      for (const Moment& q : m.moments_) { clips += q.clip; combos += q.combo >= 0 && !m.stats_.combos[(size_t)q.combo].killed; }
      const auto some = [](int n, const char* s) { return std::to_string(n) + " " + s + (n == 1 ? "" : "s"); };
      const std::string s = some(combos, "combo") + "   " + some(clips, "clip");
      const float px = fitting(s, 12, end - x);
      say(end - m.text_width(s, px), y + 5.5f, px, kLabel, s, 0);
      return;
    }
    if (here->clip) {
      finder(kT + 1, kT + 27, y + 1, y + 22, kCursor, 1.8f);
      plate(kT + 10, y + 7.5f, kT + 18, y + 15.5f, 4, Color(235, 50, 50), 4);
      const float x = say(kT + 36, y + 4, 15, kValue, "Your clip") + 14;
      const std::string s = "The " + std::to_string((here->end - here->start + 30) / 60) + " seconds before you pressed";
      say(x, y + 5, fitting(s, 13, end - x), kLabel, s);
      return;
    }
    if (here->combo < 0) {
      float x = who(here->port, kT, y, names + 6) + 14;
      ko(x, y + 1, 21, -1);
      x = say(x + wide(kPicSD, 21) + 14, y + 4, 15, kValue, "Self-Destruct") + 14;
      say(x, y + 5, 13, kLabel, "at");
      digits(m.percent_at(here->port, here->end - 8), x + 24, y, 22);
      return;
    }
    const replay::Combo& k = m.stats_.combos[(size_t)here->combo];
    float x = pic(kPicArrow, who(k.attacker, kT, y, names) + 7, y + 5, 13, kCursor) + 5;
    stock(k.defender, x, y - 1, 24);
    const float z = m.timeline_results_ ? 0.86f : 1.0f, my = y + 11.5f;   // the narrower card's numbers
    x = digits(k.start_percent, x + 27, my - 10.5f * z, 21 * z) + 3;
    x = digits(k.end_percent, pic(kPicArrow, x, y + 8, 8, kLabel) + 3, my - 12 * z, 24 * z) + 13 * z;
    const int n = k.hits();
    x = digits((float)n, x, my - 12 * z, 24 * z, true) + 3;
    x = (n == 1 ? say(x + 2, y + 4, 15, kWhite, "hit") : k.combo ? pic(kPicHits, x, my - 10 * z, 20 * z) : say(x + 2, y + 4.5f, 13, kWhite, "hits, a string")) + 14;
    const float kw = k.killed ? wide(kPicKO, 22) + 6 : 0, room = end - x - kw;
    const std::string s = move_said(k.moves.back().move);
    if (const float px = fitting(s, 14, room); room > 24 && m.text_width(s, px) <= room) {
      say(x, y - 1.5f, 9, kDim, "Last hit", 0);
      x = say(x, y + 8, px, k.killed ? kValue : kWhite, s) + 6;
    }
    if (k.killed) ko(std::min(x, end - kw + 6), y + 0.5f, 22, k.attacker);
  }
  struct Hint { int a, b; const char* what; };
  std::vector<std::string> extra() const {
    static const char* const speed[6] = {"1/8", "1/4", "1/2", "1", "2", "4"};
    std::vector<std::string> l;
    if (!m.cut_ && m.timeline_speed_ != 3) l.push_back(std::string("Speed x") + speed[m.timeline_speed_]);
    if (!m.cut_ && m.timeline_zoom_ == 2) l.push_back("Frame " + std::to_string(now - first));
    return l;
  }
  void extra_line(float y) const {   // the results screen's: the game draws the buttons there
    std::string s;
    for (const std::string& q : extra()) s += (s.empty() ? "" : "   ") + q;
    if (!s.empty()) say(kE - m.text_width(s, 9.5f), y, 9.5f, kValue, s, 0);
  }
  void hints(float y, bool full) const {   // and at the right end, the speed and the frame when they matter
    std::vector<Hint> l;
    if (m.cut_) l = {{kPicL, kPicR, "Start or end"}, {kPicStick, -1, "Move it"}, {kPicC, -1, "One frame"}, {kPicA, -1, "Use it"}, {kPicB, -1, "Cancel"}};
    else l = {{kPicA, -1, m.timeline_playing_ ? "Pause" : "Play"}, {kPicUpDown, -1, "KOs and combos"}, {kPicX, -1, "Cut out"},
              {kPicZ, -1, m.timeline_zoom_ < 0 ? "More detail" : m.timeline_zoom_ == 2 ? "Simple" : "Zoom"}, {kPicC, -1, "Frame, speed"}};
    if (full && !m.cut_) l.push_back({kPicB, -1, "Back"});
    const std::vector<std::string> side = extra();
    float sw = 0, w = 0;
    for (const std::string& s : side) sw = std::max(sw, m.text_width(s, 9.5f) + 12);
    for (size_t i = 0; i < side.size(); ++i) say(606 - m.text_width(side[i], 9.5f), y + (side.size() > 1 ? -10.5f : -5.0f) + (float)i * 10.5f, 9.5f, kValue, side[i], 0);
    for (const Hint& q : l) w += button_wide(q.a, 0.9f) + 1.5f + (q.b >= 0 ? button_wide(q.b, 0.9f) + 1.5f : 0) + 2.5f + m.text_width(q.what, 11);
    float px = 11, x = 30, gap = std::min(15.0f, (576 - sw - w) / (float)(l.size() - 1));
    if (gap < 5) { px = 10; gap = 5; }
    for (const Hint& q : l) {
      x = button(q.a, x, y, 0.9f) + 1.5f;
      if (q.b >= 0) x = button(q.b, x, y, 0.9f) + 1.5f;
      x = say(x + 2.5f, y - 6, px, kLabel, q.what, 0) + gap;
    }
  }
};

// How far the match is out over everything, eased.
float Menu::timeline_big() const { return smooth(timeline_big_); }

void Menu::draw_timeline_page(Canvas& c) const {
  const TimelineArt t{*this, c};
  const Xform2D page = c.transform();
  const float e = smooth(timeline_simp_), f = timeline_big(), light = timeline_light_;
  const auto at = [&](float dy, float alpha) {
    Xform2D x = page;
    x.tx += x.c * dy; x.ty += x.d * dy; x.alpha *= std::clamp(alpha, 0.0f, 1.0f);
    c.set_transform(x);
  };
  // Over the full picture it is dim, and lights up while it is being used.
  const float over = 1 - f + f * (0.45f + 0.55f * light);
  if (f > 0) {
    c.gradient(0, 0, 640, 66, Color(0, 0, 8).alpha(0.85f * f * light), Color(0, 0, 8, 0));
    if (e < 1) c.gradient(0, 380, 640, 480, Color(0, 0, 8, 0), Color(0, 0, 8).alpha(0.7f * f * over * (1 - e)));
  }
  if (e > 0) {
    at((1 - e) * 14 + 103 * f, e * over); t.simple();
    if (f < 0.25f) { at((1 - e) * 14, e * (1 - 4 * f)); t.chain(416); }
  }
  if (e < 1) { at(-10 * e + 63 * f, (1 - e) * over); t.lanes(); }
  // The words: under it, or along the top of the full picture, over the clock, where the match shows nothing.
  if (f < 0.25f) { at(0, 1 - 4 * f); t.card(411 - 28 * e); if (timeline_results_) t.extra_line(434); else t.hints(450.5f, false); }   // (gone before the bar crosses them)
  else if (f > 0.5f) {
    if (light > 0) { at(0, (2 * f - 1) * light); t.card(9); t.hints(43, true); }
    if (!replay_message_.empty() && time_ - replay_message_time_ < 5.0) {
      at(0, 2 * f - 1);
      const float px = t.fitting(replay_message_, 14, 540), w = text_width(replay_message_, px) * 0.5f + 10;
      t.plate(320 - w, 218, 320 + w, 240, 6, Color(5, 5, 10, 219));
      t.centred(320, 229 - px * 0.52f, px, kValue, replay_message_);
    }
  }
  c.set_transform(page);
  draw_use_window(c);
}
