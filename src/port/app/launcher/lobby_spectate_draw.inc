// The spectate window's drawing (lobby_spectate.h; the agreed mockup: tools/melee_mockup/examples/spectate-window). A part of
// lobby_screen.cpp: the lobby goes on behind it, and its letters, rows, portraits and lines are the lobby's own.
namespace {
using spectate::ease;
constexpr float kBlueR = 90 / 255.0f, kBlueG = 170 / 255.0f;
Col blue(float a) { return Col(kBlueR, kBlueG, 1, std::clamp(a, 0.0f, 1.0f)); }

// READY's band over a port (mncharsel.c mu_ready_draw, measured there from READY TO FIGHT), a door 201 wide: the light in
// I (red or black), its alpha in A.
constexpr int kBandW = 400, kBandH = 124;
std::vector<uint8_t> ready_band() {
  std::vector<uint8_t> out((size_t)kBandW * kBandH * 2);
  const auto put = [&](int x, int y, uint8_t i, uint8_t a) {   // IA8: tiles of 4x4, alpha first
    const size_t at = ((size_t)(y / 4) * (kBandW / 4) + (size_t)(x / 4)) * 32 + (size_t)((y % 4) * 4 + x % 4) * 2;
    out[at] = a;
    out[at + 1] = i;
  };
  for (int j = 0; j < kBandH; ++j)
    for (int i = 0; i < kBandW; ++i) {
      const float X = (((float)i + 0.5f) * 201 / kBandW - 4) / 96.5f - 1, Y = (((float)j + 0.5f) * 62 / kBandH - 2) * 192 / 54, u = std::fabs(X);
      if (u >= 1) continue;
      const float t = 1 + 31 * u * u * u, b = 127 + 15 * u * u * u;
      const auto red = [&](float v) { return std::clamp(159 + (v - b) * 2.6f, 159.0f, 252.0f); };
      float a = 0;
      bool dark = false;
      if (Y < t - 5.3f) continue;
      if (Y < t) a = 249 * (1 - (t - Y) / 5.3f);
      else if (Y < t + 14) a = 249 - 126 * (Y - t) / 14;
      else if (Y < b) { a = 174; dark = true; }
      else if (Y < b + 13) a = red(Y);
      else {
        const float T = b + 13, r = std::clamp((Y - T) / (188 - T), 0.0f, 1.0f), half = 0.597f + (0.485f - 0.597f) * r;
        a = red(Y) * std::clamp(1 - (u - half) / 0.0155f, 0.0f, 1.0f) * (Y > 188 ? std::max(0.0f, 1 - (Y - 188) / 5.3f) : 1);
        if (u >= 0.597f) a = std::max(a, red(Y) * std::max(0.0f, 1 - (Y - T) / 5.3f));
      }
      const float f = std::min(1.0f, (1 - u) / 0.16f);
      put(i, j, dark ? 0 : 255, (uint8_t)std::clamp(a * f * f * (3 - 2 * f), 0.0f, 255.0f));
    }
  return out;
}

}  // namespace

struct SpectatePainter : LobbyPainter {
  using Show = spectate::Show;
  const Show& s;
  const spectate::Room& r;
  const Menu::SpectateArt& art;
  SpectatePainter(const Menu& menu, Canvas& canvas, const Show& show, const spectate::Room& room) : LobbyPainter(menu, canvas), s(show), r(room), art(menu.spectate_) {}

  // ---- light
  void up_down(float x0, float y0, float x1, float y1, const Col& a, const Col& b, bool add) const {   // a at the top, b at the bottom
    const Vertex2D v[4] = {{x0, y0, 0, 0, a.c()}, {x1, y0, 0, 0, a.c()}, {x1, y1, 0, 0, b.c()}, {x0, y1, 0, 0, b.c()}};
    c.quad(v, nullptr, add ? Blend::Glow : Blend::Solid);
  }
  void line(float x0, float y0, float x1, float y1, float w, const Col& col) const {
    const float dx = x1 - x0, dy = y1 - y0, l = std::max(0.001f, std::sqrt(dx * dx + dy * dy)), nx = -dy / l * w / 2, ny = dx / l * w / 2;
    const Vertex2D v[4] = {{x0 + nx, y0 + ny, 0, 0, col.c()}, {x1 + nx, y1 + ny, 0, 0, col.c()}, {x1 - nx, y1 - ny, 0, 0, col.c()}, {x0 - nx, y0 - ny, 0, 0, col.c()}};
    c.quad(v, nullptr, Blend::Solid);
  }
  void arc(float cx, float cy, float rad, float w, float from, float to, const Col& col) const {
    const int n = std::max(2, (int)((to - from) / 0.07f));
    for (int i = 0; i < n; ++i) {
      const float p = from + (to - from) * (float)i / (float)n, q = from + (to - from) * (float)(i + 1) / (float)n;
      const float a0 = rad - w / 2, a1 = rad + w / 2, cp = std::cos(p), sp = std::sin(p), cq = std::cos(q), sq = std::sin(q);
      const Vertex2D v[4] = {{cx + cp * a1, cy + sp * a1, 0, 0, col.c()}, {cx + cq * a1, cy + sq * a1, 0, 0, col.c()},
                             {cx + cq * a0, cy + sq * a0, 0, 0, col.c()}, {cx + cp * a0, cy + sp * a0, 0, 0, col.c()}};
      c.quad(v, nullptr, Blend::Solid);
    }
  }
  // The bar that scans down, its light behind it.
  void scan_bar(float y, float a, float tail) const {
    if (a <= 0) return;
    const Col none(70 / 255.0f, 150 / 255.0f, 1, 0), hot(235 / 255.0f, 248 / 255.0f, 1, a);
    up_down(0, y - tail, 640, y, Col(40 / 255.0f, 110 / 255.0f, 1, 0), Col(70 / 255.0f, 150 / 255.0f, 1, 0.42f * a), false);
    up_down(0, y - 7, 640, y - 1.1f, none, blue(0.6f * a), false);
    up_down(0, y - 1.1f, 640, y, blue(0.6f * a), hot, false);
    up_down(0, y, 640, y + 1.1f, hot, blue(0.6f * a), false);
    up_down(0, y + 1.1f, 640, y + 7, blue(0.6f * a), none, false);
  }
  // The scanner: t frames since the line parted, k (0-1) how far its dial has closed, `a` how much of it is seen.
  void scanner(float t, float k_, float a) const {
    if (a <= 0) return;
    constexpr float cx = 320, cy = 240, P = 6.2831853f;
    const float up = ease(t / 16);
    for (int i = 1; i < 20; ++i) {
      const Col g = blue((i % 5 == 0 ? 0.2f : 0.075f) * a);
      k.rect(c, (float)i * 32 - 0.6f, 0, (float)i * 32 + 0.6f, 480, g);
      if (i < 15) k.rect(c, 0, (float)i * 32 - 0.6f, 640, (float)i * 32 + 0.6f, g);
    }
    for (int side = 0; side < 2; ++side)   // the lobby's own running letters
      for (int i = 0; i < (int)(26 * up); ++i) {
        const float y = 30 + (float)i * 16.4f, x = side ? 640 - 34 - 112.0f : 34.0f;
        const float b = 0.13f + 0.34f * std::max(0.0f, std::sin(t * 0.13f - (float)i * 0.55f + (float)side));
        const Texture& w = art.letters[(i + side * 2) % 4];
        if (w) c.image(w, x, y, x + 112, y + 14, 0, 0, 1, 1, Col(130 / 255.0f, 200 / 255.0f, 1, a * b).c(), Blend::Mask);
      }
    const float d = a * (1 - k_), z = (1.25f - 0.25f * up) * (1 - 0.45f * spectate::out(k_));
    if (d > 0) {
      arc(cx, cy, 150 * z, 1.2f, 0, P, blue(0.4f * d));
      arc(cx, cy, 96 * z, 1.2f, 0, P, blue(0.3f * d));
      for (int i = 0; i < 3; ++i) arc(cx, cy, 136 * z, 9, t * 0.035f + (float)i * P / 3, t * 0.035f + (float)i * P / 3 + P * 0.2f * up + 0.001f, blue(0.55f * d));
      for (int i = 0; i < 2; ++i) arc(cx, cy, 110 * z, 4, -t * 0.06f + (float)i * P / 2, -t * 0.06f + (float)i * P / 2 + P * 0.32f * up + 0.001f, blue(0.75f * d));
      for (int i = 0; i < 72; ++i) {
        const float h = (float)i * P / 72, l = i % 6 ? 5.0f : 11.0f, co = std::cos(h), si = std::sin(h);
        line(cx + co * 156 * z, cy + si * 156 * z, cx + co * (156 + l) * z, cy + si * (156 + l) * z, 1.3f, blue(0.55f * d));
      }
      static const int kArm[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
      for (const auto& m_ : kArm) {
        const float x = cx + (float)m_[0] * 60 * z, y = cy + (float)m_[1] * 60 * z, hw = m_[0] ? 22.0f : 1.0f, hh = m_[1] ? 22.0f : 1.0f;
        k.rect(c, x - hw, y - hh, x + hw, y + hh, blue(0.8f * d));
      }
    }
    const float o = 20 + (1 - up) * 60;
    const Col edge(150 / 255.0f, 210 / 255.0f, 1, 0.9f * a);
    for (int i = 0; i < 4; ++i) {
      const float x = i & 1 ? 640 - o : o, y = i & 2 ? 480 - o : o, sx = i & 1 ? -1.0f : 1.0f, sy = i & 2 ? -1.0f : 1.0f;
      k.rect(c, std::min(x, x + 38 * sx), y - 1.25f, std::max(x, x + 38 * sx), y + 1.25f, edge);
      k.rect(c, x - 1.25f, std::min(y, y + 38 * sy), x + 1.25f, std::max(y, y + 38 * sy), edge);
    }
  }
  // The match as a blue scan: its brightness in blue, its edges bright, down to y.
  void hologram(float y) const {
    y = std::clamp(y, 0.0f, 480.0f);
    if (y <= 0) return;
    const float v = y / 480;
    k.rect(c, 0, 0, 640, y, Col(2 / 255.0f, 10 / 255.0f, 28 / 255.0f));
    const Color tint(95, 175, 255);
    c.image(art.picture, 0, 0, 640, y, 0, 0, 1, v, mix(Color(0, 0, 0), tint, 0.3f), Blend::GrayAdd);
    for (int i = 0; i < 4; ++i) c.image(art.edges, 0, 0, 640, y, 0, 0, 1, v, tint, Blend::GrayAdd);
  }
  void match_picture(float y = 480) const {
    if (y <= 0) return;
    y = std::min(y, 480.0f);
    k.rect(c, 0, 0, 640, y, Col(0, 0, 0));
    if (art.seen) c.image(art.picture, 0, 0, 640, y, 0, 0, 1, y / 480);
  }

  // The window's screen (x0, y0)-(x1, y1): switching on, the scan, the match, switching off. Its 640x480 are drawn small.
  void tube(float x0, float y0, float x1, float y1) const {
    const float W = x1 - x0, H = y1 - y0, cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    const int t = s.tune(), lock = s.lock(), off = s.off();
    const float clip[4] = {(float)c.clip_x0(), (float)c.clip_y0(), (float)c.clip_x1() + 1, (float)c.clip_y1() + 1};   // (shorter while it opens)
    k.rect(c, x0, y0, x1, y1, Col(2 / 255.0f, 4 / 255.0f, 12 / 255.0f));
    float w = 1, h = 1, hot = 0;
    if (off) {
      if (off > 16) return;
      const float a = spectate::out((float)off / 9);
      h = std::max(0.006f, 1 - a);
      w = 1 - ease((float)(off - 8) / 8) * 0.995f;
      hot = 0.2f + 0.8f * a;
    } else if (t < spectate::kLine) {
      const float a = ease((float)(t - 2) / 5);
      if (a > 0) {
        k.blob(c, k.made.glow, cx, cy, 26, Col(0.35f, 0.62f, 1, a), true);
        k.blob(c, k.made.glow, cx, cy, 9, Col(0.92f, 0.97f, 1, a), true);
      }
      return;
    } else if (t < spectate::kPart) { w = 0.02f + 0.98f * spectate::out((float)(t - spectate::kLine) / 8); h = 0.006f; hot = 1; }
    else if (t < spectate::kScan) { const float u_ = (float)(t - spectate::kPart) / 12; h = 0.006f + 0.994f * ease(u_); hot = 0.75f * (1 - ease(u_ * 1.6f)); }
    const float hw = W * w / 2, hh = H * h / 2;
    c.set_clip(std::max(clip[0], cx - hw), std::max(clip[1], cy - hh), std::min(clip[2], cx + hw), std::min(clip[3], cy + hh));
    c.set_transform(Xform2D::place(320, 240, cx, cy, W * w / 640, H * h / 480));
    if (off || lock >= spectate::kLock) match_picture();
    else {
      const float T = (float)(t - spectate::kPart), a1 = 510 * ease((float)lock / 20), a2 = 510 * ease((float)(lock - 16) / 24);
      k.rect(c, 0, 0, 640, 480, Col(2 / 255.0f, 8 / 255.0f, 23 / 255.0f));
      scanner(T, ease((float)lock / 12), 1);
      if (lock > 0) {
        hologram(a1);
        scanner(T, 1, 0.55f * (1 - ease((float)(lock - 12) / 16)) * std::min(1.0f, a1 / 480));
        match_picture(a2);
        scan_bar(a1, 1, 60);
        if (a2 > 0) scan_bar(a2, 1, 46);
      } else if (T >= 8) {
        const float b = std::fmod(T - 8, 46.0f);
        scan_bar(b * 14 - 20, ease(b / 5), 110);
      }
      const float l = 0.3f * (1 - ease((float)(lock - 22) / 20));
      if (l > 0) for (int y = 0; y < 480; y += 3) k.rect(c, 0, (float)y, 640, (float)y + 1.1f, Col(0, 4 / 255.0f, 20 / 255.0f, l));
    }
    c.set_transform(Xform2D());
    c.set_clip(clip[0], clip[1], clip[2], clip[3]);
    if (hot > 0) {
      const float y = std::max(1.2f, hh), g = std::min(1.0f, hot);
      const Col none(40 / 255.0f, 100 / 255.0f, 1, 0), light(170 / 255.0f, 220 / 255.0f, 1, 0.95f * g);
      up_down(cx - hw, cy - y - 10, cx + hw, cy - y, none, light, true);
      up_down(cx - hw, cy - y, cx + hw, cy + y, light, light, true);
      up_down(cx - hw, cy + y, cx + hw, cy + y + 10, light, none, true);
    }
  }

  // ---- the border: the lobby's own big frame, as wide on all four sides: its grey body, its light rounded line round the
  // outside and round the screen (whose corners it rounds)
  void border(float x0, float y0, float x1, float y1) const {
    constexpr float R = 10, B = spectate::kB, q = 5;
    const Col body(45 / 255.0f, 40 / 255.0f, 49 / 255.0f), lines(0.62f, 0.6f, 0.66f);
    for (int i = 0; i < (int)R * 2; ++i) {
      const float y = (float)i / 2, up = R - y - 0.25f, d = R - std::sqrt(std::max(0.0f, R * R - up * up));
      k.rect(c, x0 + d, y0 + y, x1 - d, y0 + y + 0.5f, body);
      k.rect(c, x0 + d, y1 - y - 0.5f, x1 - d, y1 - y, body);
    }
    k.rect(c, x0, y0 + R, x0 + B, y1 - R, body);
    k.rect(c, x1 - B, y0 + R, x1, y1 - R, body);
    k.rect(c, x0 + B, y0 + R, x1 - B, y0 + B, body);
    k.rect(c, x0 + B, y1 - B, x1 - B, y1 - R, body);
    if (y1 - y0 > 2 * B + 10)
      for (int i = 0; i < (int)q * 2; ++i) {
        const float y = (float)i / 2, up = q - y - 0.25f, d = q - std::sqrt(std::max(0.0f, q * q - up * up));
        for (const float at : {y0 + B + y, y1 - B - y - 0.5f}) {
          k.rect(c, x0 + B, at, x0 + B + d, at + 0.5f, body);
          k.rect(c, x1 - B - d, at, x1 - B, at + 0.5f, body);
        }
      }
    const Texture t = k.picture(2, 6, 0);
    k.frame(c, t, x0 - 0.6f, y0 - 0.6f, x1 + 0.6f, y1 + 0.6f, 12, 1, lines);
    if (y1 - y0 > 2 * B + 10) k.frame(c, t, x0 + B - 2.4f, y0 + B - 2.4f, x1 - B + 2.4f, y1 - B + 2.4f, std::min(9.0f, (y1 - y0 - 2 * B) / 2), 1, lines);
  }

  // ---- the hints under it, in the lobby's own teal bars
  Hints hint_list(const std::string& train) const {
    static const char* const kSeat[] = {"Join line", "Play again", "Sit out", ""};
    const std::pair<std::string, std::string> z{train, "Train"}, q{"Y", r.in_line ? "Leave line" : kSeat[r.seat]};
    if (r.seat == spectate::Room::Fixed && !s.playing()) return {z, {"B", "Close"}};
    if (r.seat == spectate::Room::Fixed && !s.bar_open()) return {{"X", "Timeline"}, z, {"B", "Close"}};
    if (!s.playing()) return {q, z, {"B", "Close"}};
    if (s.bar_open()) return {{"Left Right", "Move"}, {"A", s.paused() ? "Play" : "Pause"}, {"D-pad down", "Clip"}, {"B", s.behind() || s.paused() ? "Live" : "Back"}};
    return {{"X", "Timeline"}, q, z, {"B", "Close"}};
  }
  void hints(const Hints& h, float in, bool over_game = false) const {   // over_game: they fade, with no band behind them
    const float n = (float)h.size(), W = 544 - 5 * (n - 1), e = over_game ? 0 : 1 - ease(in), a = over_game ? in : 1;
    float sum = 0;
    std::vector<float> need;
    for (const auto& q : h) { need.push_back(wide(q.first, 0.4f) + wide(q.second, 0.4f) + 30); sum += need.back(); }
    const float kk = std::min(1.0f, W / sum), spare = kk < 1 ? 0 : std::min((W - sum) / n, 60.0f);
    float x0 = 48 + (W - sum * kk - spare * n) / 2;
    if (!over_game) k.rect(c, 44, 431, 596, 459, Col(0.01f, 0.01f, 0.03f, 0.9f * ease(in)));
    const Texture t = k.picture(4, 6, 1);
    for (size_t i = 0; i < h.size(); ++i) {
      const float w = need[i] * kk + spare, x = x0 + ((float)i < n / 2 ? -1.0f : 1.0f) * e * 600, sx = 0.4f * kk;
      x0 += w + 5;
      k.rect(c, x + 3, 437, x + w - 3, 455, Col(0.02f, 0.05f, 0.08f, 0.92f * a));
      k.frame(c, t, x, 436, x + w, 456, 8, 0.875f, Col(0.2f, 0.7f, 0.9f, a));
      const float a_ = wide(h[i].first, sx), b = wide(h[i].second, sx), at = x + (w - a_ - 15 - b) / 2;
      const Col white(1, 1, 1, a);
      text(h[i].first, at, 446.45f, sx, 0.5f, Tx().col(white));
      k.rect(c, at + a_ + 4.5f, 445.1f, at + a_ + 10.5f, 446.9f, white);
      text(h[i].second, at + a_ + 15, 446.45f, sx, 0.5f, Tx().col(white));
    }
  }

  // ---- the wait: the rules in one line, everyone's pick, what is going on, the line
  Col port_col(const spectate::Room::Port& p) const { return port_col(p, r.teams); }
  Col port_col(const spectate::Room::Port& p, bool teams) const {
    if (teams) return kPort[kTeamPort[std::clamp(p.team, 0, 2)]];
    return p.color >= 0 ? col_of(p.color) : kPort[std::clamp(p.port, 0, 5)];
  }
  // The select's own Ready bar: in from both sides over 10 frames, then PRESS START's flash (f: frames since).
  void ready(float x, float yc, float w, int f, float a_, float cl, float cr) const {
    const float ks = w / 201;
    const auto swing = [&](const Texture& t, float u1, float from, float ox, float X0, float Y0, float X1, float Y1, const Col& col, Blend blend) {
      if (!t) return;
      const float turn = f >= 10 ? 0 : from * (1 - (float)f / 10) * 3.14159265f / 180, co = std::cos(turn), si = std::sin(turn);
      if (co <= 0) return;
      const int n = f >= 10 ? 1 : 24;
      const auto at = [&](float e, float* q) {
        const float dx = X0 + (X1 - X0) * e - ox;
        *q = 300 / (300 - (-dx * si + 104 * co - 104));
        return 100 + (ox + dx * co + 104 * si - 100) * *q;
      };
      for (int i = 0; i < n; ++i) {
        float p = 1, q = 1;
        const float e0 = (float)i / (float)n, e1 = (float)(i + 1) / (float)n, A = at(e0, &p), Z = at(e1, &q);
        const Vertex2D v[4] = {{x + A * ks, yc + (Y0 - 113) * p * ks, u1 * e0, 0, col.c()}, {x + Z * ks, yc + (Y0 - 113) * q * ks, u1 * e1, 0, col.c()},
                               {x + Z * ks, yc + (Y1 - 113) * q * ks, u1 * e1, 1, col.c()}, {x + A * ks, yc + (Y1 - 113) * p * ks, u1 * e0, 1, col.c()}};
        c.quad(v, &t, blend);
      }
    };
    c.set_clip(cl, yc - 60, cr, yc + 60);
    swing(art.band, 1, -242, 100.5f, 0, 84, 201, 146, Col(1, 0, 0, a_), Blend::Modulate);
    const float g = f <= 10 ? 10.0f : 10 + (float)((f - 10) % 90);
    static const float K[5][2] = {{10, 0}, {33, 0.297f}, {55, 0}, {78, 0.297f}, {100, 0}};
    float v = 0;
    for (int i = 0; i < 4; ++i) if (g <= K[i + 1][0]) { v = K[i][1] + (K[i + 1][1] - K[i][1]) * (g - K[i][0]) / (K[i + 1][0] - K[i][0]); break; }
    swing(art.ready, 165.0f / 392, 237, 103, 33, 91.5f, 182.7f, 121.5f, Col(1, 177 / 255.0f, 50 / 255.0f, a_ * (1 - v)), Blend::Mask);
    c.clear_clip();
  }
  // The watched match's end: a lobby room's own result (room_box), the same frames, on this window's cards. Its sides come
  // together before the clash. PY0-PY1: the room the cards have.
  void finish(float X0, float X1, float PY0, float PY1, float seen) const {
    const spectate::Room::Finish& w = r.finish;
    const int n = std::min((int)w.ports.size(), 4), left = std::clamp(w.left, 0, n), most = std::max(1, std::max(left, n - left));
    if (n == 0) return;
    const float t = (float)(s.victory() - spectate::kMeet), al = seen * s.victory_seen() * ease((float)s.victory() / 8), cx = (X0 + X1) / 2;
    const float word = most > 2 ? 130.0f : most > 1 ? 150.0f : 196.0f, gap = 6;
    const float cw = std::min((PY1 - PY0 - 24) * 136 / 188 + 8, ((X1 - X0 - word) / 2 - gap * (float)(most - 1)) / (float)most), h = (cw - 8) * 188 / 136;
    const float y = PY0 + (PY1 - PY0 - 24 - h - 8) / 2, mid = y + (h + 8) / 2;
    const float touch = cw / 2 + 1, D = (X1 - X0) / 2 - (cw + gap) * (float)(most - 1) - cw / 2;   // the inner cards' middles
    const float d = t < 0 ? touch + cw * 0.3f * (t / 14) * (t / 14) : t < 8 ? touch : D + (touch - D) * std::pow(1 - std::min(1.0f, (t - 8) / 20), 3.0f);
    const float shake = t >= 0 && t < 8 ? ((int)t & 1 ? 1.0f : -1.0f) * 4 * (1 - t / 9) : 0;
    for (int i = 0; i < n; ++i) {
      const spectate::Room::Port& p = w.ports[(size_t)i];
      const bool won = i < (int)w.won.size() && w.won[(size_t)i];
      const float sd = i < left ? -1.0f : 1.0f, xm = cx + sd * (d + (cw + gap) * (float)(i < left ? left - 1 - i : i - left) + shake), x = xm - cw / 2;
      const float dark = won ? 0 : smooth(20, 30, t), q = 1 - 0.6f * dark;
      const Col col = port_col(p, w.teams);
      k.rect(c, x + 1, y + 1, x + cw - 1, y + h + 7, Col(col.r * 0.42f * q, col.g * 0.42f * q, col.b * 0.42f * q, 0.92f * al));
      if (p.character >= 0) {
        emblem(p.character, xm, y + h / 2 + 4, h * 0.82f, Col(0, 0, 0, 0.4f * al));
        c.set_clip(x + 3, y + 3, x + cw - 3, y + h + 5);
        if (won) win_emblem(p.character, xm, y + h / 2 + 4, cw * 1.02f, h * 0.8f, t, al);
        const Texture face = art.finish == w.n && art.fin_own[i] ? art.fin[i] : m.css_portrait(c, p.character, art.finish == w.n ? art.fin_costume[i] : p.costume);
        k.image(c, face, x + 4, y + 4, x + cw - 4, y + h + 4, Col(1 - 0.62f * dark, 1 - 0.62f * dark, 1 - 0.6f * dark, al));
        c.clear_clip();
      }
      k.line_box(c, x, y, x + cw, y + h + 8, Col(std::min(1.0f, col.r + 0.12f) * q, std::min(1.0f, col.g + 0.12f) * q, std::min(1.0f, col.b + 0.12f) * q, al), 5);
      if (!won && t >= 20) out_sign(xm, y + h * 0.72f, (int)t, al, cw * 0.0095f, x + 3, y + 3, x + cw - 3, y + h + 5);
      text(p.name, x, y + h + 22, 0.54f, 0.58f, Tx().box(cw).mid().fit().col(Col((col.r * 0.6f + 0.4f) * q, (col.g * 0.6f + 0.4f) * q, (col.b * 0.6f + 0.4f) * q, al)));
    }
    if (t >= 0 && t < 12) k.clank(c, (int)t >> 1, cx, mid, (3 + t * 0.1333f) * 4.3f * cw / 42, -t * 0.1309f, 0.62f * al);
    victory(cx, mid, word * 0.98f / 285, t, al);
  }
  // Ironman's lines (the agreed mockup: tools/melee_mockup/examples/spectate-modes): a row a player, their fighter now, and
  // the line from the left: played, the one whose turn it is in the box, the rest. A long line shows the part it has come to.
  void iron_lines(float X0, float X1, float PY0, float PY1, float al, float now) const {
    const int n = std::min((int)r.ports.size(), 6);
    const float H = (PY1 - PY0) / (float)std::max(1, n), rh = std::min(H - 6, 96.0f), cw = std::min(72.0f, (rh - 8) * 136 / 188 + 8), h = (cw - 8) * 188 / 136;
    const bool side = H < 70;   // three rows or more: the name and the count left of the icons
    for (int i = 0; i < n; ++i) {
      const float u_ = spectate::out((now - 10 - (float)i * 4) / 14), a_ = al * u_;
      if (now <= 10 + (float)i * 4) continue;
      const spectate::Room::Port& p = r.ports[(size_t)i];
      const int at_port = std::clamp(p.port, 0, 5);
      const spectate::Room::Iron::Row& w = r.iron.row[at_port];
      const Menu::SpectateArt::Pick& k_ = art.pick[at_port];
      const Col col = port_col(p);
      const float y = PY0 + H * (float)i + (H - rh) / 2 + (1 - u_) * 14, dark = w.out ? 1.0f : 0.0f, q = 1 - 0.6f * dark, py = y + (rh - h - 8) / 2;
      const int size = (int)w.line.size(), now_c = p.character >= 0 ? p.character : w.in && w.at < size ? w.line[(size_t)w.at] : size > 0 ? w.line.back() : -1;
      k.rect(c, X0 + 1, py + 1, X0 + cw - 1, py + h + 7, Col(col.r * 0.42f * q, col.g * 0.42f * q, col.b * 0.42f * q, 0.92f * a_));
      if (now_c >= 0) {
        emblem(now_c, X0 + cw / 2, py + h / 2 + 4, h * 0.82f, Col(0, 0, 0, 0.4f * a_));
        const bool pick = now_c == p.character;
        k.image(c, pick && k_.own ? art.own[at_port] : m.css_portrait(c, now_c, pick ? k_.costume : 0), X0 + 4, py + 4, X0 + cw - 4, py + h + 4,
                Col(1 - 0.62f * dark, 1 - 0.62f * dark, 1 - 0.6f * dark, a_));
      }
      k.line_box(c, X0, py, X0 + cw, py + h + 8, Col(std::min(1.0f, col.r + 0.12f) * q, std::min(1.0f, col.g + 0.12f) * q, std::min(1.0f, col.b + 0.12f) * q, a_), 5);
      const float tx = X0 + cw + 12, ix = side ? tx + 92 : tx, dim = w.out ? 0.5f : 1.0f;
      text(p.name, tx, side ? y + rh / 2 - 9 : y + 15, 0.54f, 0.58f, Tx().box(side ? 84.0f : 150.0f).fit().col(Col((col.r * 0.6f + 0.4f) * dim, (col.g * 0.6f + 0.4f) * dim, (col.b * 0.6f + 0.4f) * dim, a_)));
      const std::string at = !w.in ? "Next run" : w.quit ? "Gave up" : w.out ? "Out" : std::to_string(std::min(w.at + 1, w.count)) + " of " + std::to_string(w.count);
      const Tx o = Tx().box(side ? 84.0f : 116.0f).fit().col(Col(0.8f, 0.8f, 0.84f, a_ * (w.out ? 0.7f : 1.0f)));
      if (side) text(at, tx, y + rh / 2 + 11, 0.42f, 0.46f, o); else text(at, X1 - 120, y + 15, 0.46f, 0.5f, Tx(o).right());
      if (!w.in || w.count < 1) continue;
      const int most = std::min(w.count, 10), from = std::clamp(w.at - 3, 0, w.count - most), rest = w.count - from - most;
      const float room = X1 - ix - 6, s_ = std::min(30.0f, room / (float)std::max(most, 5) - 6), st = most > 1 ? std::min((room - s_) / (float)(most - 1), 48.0f) : 0, yc = y + rh * (side ? 0.5f : 0.66f);
      for (int j = 0; j < most; ++j) {
        const int f = from + j;
        const float x = ix + (float)j * st;
        if (rest > 0 && j == most - 1) { text("+" + std::to_string(rest + 1), x - 6, yc, 0.44f, 0.48f, Tx().box(s_ + 12).mid().fit().col(Col(0.8f, 0.8f, 0.84f, a_))); break; }
        const bool turn = f == w.at && !w.out, gone = f < w.at || w.out;
        if (turn) {
          const float z = 0.3f * (0.55f + 0.45f * std::sin(now / 14));
          k.rect(c, x - 4, yc - s_ / 2 - 4, x + s_ + 4, yc + s_ / 2 + 4, Col(col.r * 0.42f, col.g * 0.42f, col.b * 0.42f, 0.92f * a_));
          k.line_box(c, x - 5, yc - s_ / 2 - 5, x + s_ + 5, yc + s_ / 2 + 5, Col(std::min(1.0f, col.r + 0.12f + z), std::min(1.0f, col.g + 0.12f + z), std::min(1.0f, col.b + 0.12f + z), a_), 4);
        }
        const int is = turn && p.character >= 0 ? p.character : f < size ? w.line[(size_t)f] : -1;
        if (is < 0) { text("?", x - 2, yc, 0.62f * std::min(1.0f, s_ / 24), 0.68f * std::min(1.0f, s_ / 24), Tx().box(s_ + 4).mid().col(Col(0.62f, 0.62f, 0.66f, a_ * dim))); continue; }
        const float v = gone ? 0.3f : 1.0f;
        k.image(c, stock_picture(is, turn && is == p.character ? p.costume : 0), x, yc - s_ / 2, x + s_, yc + s_ / 2, Col(v, v, gone ? 0.32f : 1.0f, a_));
      }
    }
  }
  // Stadium's contest: the event, whose turn it is, and the standings on the lobby's own rows.
  void contest(float X0, float X1, float PY0, float PY1, float al, float now) const {
    const spectate::Room::Contest& e = r.contest;
    const float u0 = spectate::out((now - 6) / 14) * al, W = X1 - X0;
    if (now > 6) {
      text(spectate::contest_title(e), X0, PY0 + 14, 0.86f, 0.92f, Tx().box(W).mid().fit().col(Col(1, 1, 1, u0)));
      if (e.round > 0 && e.state < 7) text(e.round > e.rounds ? "Deciding event" : "Event " + std::to_string(e.round) + " of " + std::to_string(e.rounds), X0, PY0 + 40, 0.48f, 0.52f, Tx().box(W).mid().col(Col(0.8f, 0.8f, 0.84f, u0)));
    }
    const int n = (int)e.rows.size();
    const float top = PY0 + 56, room = PY1 - top, H = std::min(50.0f, room / (float)std::max(1, n));
    for (int i = 0; i < n; ++i) {
      if (now <= 12 + (float)i * 4) continue;
      const spectate::Room::Contest::Row& w = e.rows[(size_t)i];
      const float u_ = spectate::out((now - 12 - (float)i * 4) / 14), a_ = al * u_, y = top + (room - H * (float)n) / 2 + H * ((float)i + 0.5f), x = X0 + (1 - u_) * 560;
      const bool on = e.state == 4 && w.who.port == e.who, plays = on || e.state == 5;
      const Col col = port_col(w.who, false);
      plate(x, y, W, 1.05f, on);
      if (e.round > 0) text(std::to_string(w.rank), x + 12, y, 0.7f, 0.76f, Tx().box(26).mid().col(Col(1, 1, 1, a_)));
      stock(w.who.character, w.who.costume, x + 50, y, 28, a_);
      text(w.who.name, x + 88, y, 0.6f, 0.64f, Tx().box(120).fit().col(Col(col.r * 0.6f + 0.4f, col.g * 0.6f + 0.4f, col.b * 0.6f + 0.4f, a_)));
      if (!w.score.empty()) text(w.score, x + 212, y, 0.54f, 0.58f, Tx().box(150).mid().fit().col(Col(1, 1, 1, a_)));
      else if (plays) text("Playing now", x + 212, y, 0.54f, 0.58f, Tx().box(150).mid().fit().col(Col(1, 0.8f, 0.3f, a_ * (0.6f + 0.4f * std::sin(now / 14)))));
      if (e.round > 0) text(std::to_string(w.points) + (w.points == 1 ? " point" : " points"), x + W - 150, y, 0.6f, 0.64f, Tx().box(116).right().fit().col(Col(1, 1, 1, a_)));
    }
  }
  void waiting(float x0, float y0, float x1, float y1, float seen) const {
    constexpr float B = spectate::kB;
    const float X0 = x0 + B + 8, X1 = x1 - B - 8, now = (float)s.waited();
    const bool won = s.victory() > 0;             // the match's end first, in the same window
    const float all = won ? (float)s.victory() : now + (float)s.before();
    const auto V = [&](float from, float len) { return ease((all - from) / len); };
    const float al = seen * V(0, 8);
    const Col pale(0.8f, 0.8f, 0.84f, al);
    const float turn = won ? s.victory_seen() : s.before() > 0 ? ease(now / 10) : 1.0f;   // one title, and what is at its right, into the next
    const bool cup = !won && r.contest.on, iron = !won && !cup && r.iron.on;
    if (!won) text(cup ? "STADIUM CONTEST" : "WAITING FOR MATCH", X0, y0 + 31, 0.68f, 0.72f, Tx().box(X1 - X0).mid().col(Col(1, 1, 1, al * turn)));
    else if (const float u_ = turn * ease((float)(s.victory() - spectate::kMeet - 14) / 10); u_ > 0)
      text(r.won, X0 + 140, y0 + 31, 0.68f, 0.72f, Tx().box(X1 - X0 - 280).mid().fit().col(Col(1, 0.8f, 0.3f, al * u_)));
    text(r.name, X0, y0 + 31, 0.46f, 0.5f, Tx().box(140).fit().col(pale));
    const int game = won ? r.finish.game : r.game;
    const std::string right = cup ? "" : !won && !r.won.empty() ? r.won : r.set > 0 && game > 0 ? "Game " + std::to_string(game) : "";
    if (!right.empty()) text(right, X1 - 140, y0 + 31, 0.46f, 0.5f, Tx().box(140).right().fit().col((!won && !r.won.empty() ? Col(1, 0.8f, 0.3f, al) : pale).fade(turn)));
    if (const float u_ = spectate::out((all - 2) / 14); all > 2) {   // the room's main rules, on the lobby's own room row
      const float x = X0 - (1 - u_) * 560 - (1 - seen) * 600, w = X1 - X0, y = y0 + 64;
      c.set_clip(x0 + B, y0 + B, x1 - B, y1 - B);
      plate(x, y, w, 0.95f, false, 104, w - 44);
      caps(r.special > 0 ? special_name(r.special) : r.teams ? "Teams" : "Melee", x + 20, y, 0.56f, 0.6f, Tx().box(80).fit());
      std::vector<std::string> l;
      if (cup) {
        if (r.contest.rounds > 0) l.push_back(std::to_string(r.contest.rounds) + (r.contest.rounds == 1 ? " event" : " events"));
        l.push_back(r.contest.tries > 1 ? "Best of " + std::to_string(r.contest.tries) + " tries" : "1 try");
        l.push_back(r.contest.vote ? "Vote" : "Random");
      } else if (iron) {
        l.push_back(r.iron.loser ? "Loser advances" : "Winner advances");
        l.push_back(std::to_string(r.iron.count) + (r.iron.count == 1 ? " fighter" : " fighters"));
      }
      if (cup) {}
      else if (r.goals > 0) l.push_back(std::to_string(r.goals) + (r.goals == 1 ? " goal" : " goals"));
      else if (r.hold > 0) l.push_back(std::to_string(r.hold) + (r.hold == 1 ? " second" : " seconds"));
      else if (r.mode == 1) l.push_back("Stock " + std::to_string(r.stocks)); else l.push_back(kModeName[std::clamp(r.mode, 0, 3)]);
      if (r.minutes > 0 && !cup) l.push_back(clock(r.minutes));
      if (r.set > 0 && !cup && !iron) l.push_back(kSetName[std::clamp(r.set, 0, 5)]);
      if (!cup && !iron) l.push_back(kStageSelName[std::clamp(r.stage_select, 0, 5)]);
      float sum = 0;
      const float room = w - 44 - 104 - 24;
      for (const std::string& q : l) sum += wide(q, 0.5f);
      const float sx = 0.5f * std::min(1.0f, (room - 10 * (float)l.size()) / sum);
      sum *= sx / 0.5f;
      const float gap = (room - sum) / (float)l.size();
      float q = x + 116 + gap / 2;
      for (const std::string& v_ : l) { caps(v_, q, y, sx, 0.56f); q += wide(v_, sx) + gap; }
      c.clear_clip();
    }
    if (won) finish(X0, X1, y0 + 92, y1 - B - 86, al);
    c.set_clip(x0 + B, y0 + B, x1 - B, y1 - B);
    if (cup) contest(X0 - (1 - seen) * 600, X1 - (1 - seen) * 600, y0 + 88, y1 - B - 80, al, now);
    else if (iron) iron_lines(X0, X1, y0 + 86, y1 - B - 80, al, now);
    c.clear_clip();
    const int n = won || cup || iron ? 0 : std::min((int)r.ports.size(), 6);
    if (n > 0) {
      const float gap = n > 2 ? 9.0f : 34.0f, PY0 = y0 + 92, PY1 = y1 - B - 86;
      const float cw = std::min((PY1 - PY0 - 24) * 136 / 188 + 8, (X1 - X0 - gap * (float)(n - 1)) / (float)n), h = (cw - 8) * 188 / 136;
      const float left = (X0 + X1 - cw * (float)n - gap * (float)(n - 1)) / 2, py = PY0 + (PY1 - PY0 - 24 - h - 8) / 2;
      for (int i = 0; i < n; ++i) {
        const float u_ = spectate::out((now - 10 - (float)i * 4) / 14);
        if (now <= 10 + (float)i * 4) continue;
        const spectate::Room::Port& p = r.ports[(size_t)i];
        const Menu::SpectateArt::Pick& k_ = art.pick[std::clamp(p.port, 0, 5)];
        const float x = left + (float)i * (cw + gap), y = py + (1 - u_) * 14;
        const Col col = port_col(p);
        k.rect(c, x + 1, y + 1, x + cw - 1, y + h + 7, Col(col.r * 0.42f, col.g * 0.42f, col.b * 0.42f, 0.92f * al * u_));
        if (p.character >= 0) {
          const float d = (float)k_.picked, e = spectate::out(d / 10), dx = (1 - e) * 30;
          emblem(p.character, x + cw / 2, y + h / 2 + 4, h * 0.82f, Col(0, 0, 0, 0.4f * al * u_));
          c.set_clip(x + 3, y + 3, x + cw - 3, y + h + 5);
          k.image(c, k_.own ? art.own[std::clamp(p.port, 0, 5)] : m.css_portrait(c, p.character, k_.costume), x + 4 + dx, y + 4, x + cw - 4 + dx, y + h + 4, Col(1, 1, 1, al * u_ * e));
          c.clear_clip();
          if (d < 14) k.rect(c, x + 3, y + 3, x + cw - 3, y + h + 5, Col(1, 1, 1, 0.55f * (1 - d / 14) * al * u_));
        } else {
          const float z = 0.5f + 0.5f * std::sin(now / 14 + (float)i);
          text("?", x, y + h / 2 - 4, 1.5f * cw / 132, 1.6f * cw / 132, Tx().box(cw).mid().col(Col(col.r, col.g, col.b, (0.35f + 0.45f * z) * al * u_)));
        }
        k.line_box(c, x, y, x + cw, y + h + 8, Col(std::min(1.0f, col.r + 0.12f), std::min(1.0f, col.g + 0.12f), std::min(1.0f, col.b + 0.12f), al * u_), 5);
        if (p.ready) ready(x + 2, y + h * 0.7f, cw - 4, k_.ready, al, x, x + cw);
        text(p.name, x, y + h + 22, 0.54f, 0.58f, Tx().box(cw).mid().fit().col(Col(col.r * 0.6f + 0.4f, col.g * 0.6f + 0.4f, col.b * 0.6f + 0.4f, al * u_)));
      }
    }
    const float by = y1 - B - 72, u_ = V(20, 12) * al;
    k.rect(c, X0, by, X1, by + 30, Col(0.05f, 0.05f, 0.1f, 0.85f * u_));
    k.rect(c, X0, by, X1, by + 1.2f, Col(0.6f, 0.6f, 0.64f, 0.7f * u_));
    k.rect(c, X0, by + 28.8f, X1, by + 30, Col(0.6f, 0.6f, 0.64f, 0.7f * u_));
    const std::string st = r.note.empty() ? spectate::status(r) : r.note;
    const float sx = 0.58f * std::min(1.0f, (X1 - X0 - 20) / wide(st + "...", 0.58f));
    text(r.note.empty() ? st + std::string(1 + (size_t)((int)all / 22 % 3), '.') : st, (X0 + X1 - wide(st + "...", sx)) / 2, by + 15, sx, 0.6f, Tx().col(Col(1, 1, 1, u_)));
    const Col note(0.8f, 0.8f, 0.84f, u_);
    float end = X1;
    if (r.watching > 0) {
      const std::string w = std::to_string(r.watching) + " watching";
      text(w, X1 - 130, by + 49, 0.44f, 0.48f, Tx().box(130).right().col(Col(0.68f, 0.68f, 0.7f, u_)));
      end -= wide(w, 0.44f) + 16;
    }
    text(r.line.empty() ? "Nobody in line" : "In line", X0, by + 49, 0.44f, 0.48f, Tx().col(note));
    float qx = X0 + 66;
    for (size_t i = 0; i < r.line.size() && u_ > 0; ++i) {
      const spectate::Room::Waiting& p = r.line[i];
      const std::string more = "+" + std::to_string(r.line.size() - i);
      const float w = 24 + wide(p.name, 0.44f), after = i + 1 < r.line.size() ? 18 + wide(more, 0.44f) : 0;
      if (qx + w + after > end) { text(more, qx, by + 49, 0.44f, 0.48f, Tx().col(note)); break; }
      if (p.character >= 0) stock(p.character, p.costume, qx, by + 49, 20, u_);
      else logo(qx + 10, by + 49, 20, Col(1, 1, 1, 0.7f * u_));
      const Col col = p.me ? kGoldC : kW;
      text(p.name, qx + 24, by + 49, 0.44f, 0.48f, Tx().col(Col(col.r, col.g, col.b, u_)));
      qx += w + 18;
    }
  }

  // ---- the same small, in solo practice's window (window_draw): everyone's pick, who is ready, and one line. al: how much
  // of it is seen, words: of its words.
  void cards(float x0, float y0, float x1, float y1, float al, float words, int t) const {
    const float ks = (x1 - x0) / 152, W = x1 - x0 - 8 * ks, h0 = 69 * ks, q = 0.5f * ks;
    const int n = std::min((int)r.ports.size(), 6);
    const float gap = (n > 2 ? 3.0f : 12.0f) * ks, cw = std::min(h0 * 136 / 188 + 4 * ks, (W - gap * (float)(n - 1)) / (float)std::max(1, n)), h = (cw - 4 * ks) * 188 / 136;
    const float left = ((x0 + x1) - cw * (float)n - gap * (float)(n - 1)) / 2, y = y0 + 4 * ks + (h0 - h) / 2;
    for (int i = 0; i < n; ++i) {
      const spectate::Room::Port& p = r.ports[(size_t)i];
      const Menu::SpectateArt::Pick& k_ = art.pick[std::clamp(p.port, 0, 5)];
      const float x = left + (float)i * (cw + gap), L = 3 * q;
      const Col col = port_col(p);
      k.rect(c, x + q, y + q, x + cw - q, y + h + 7 * q, Col(col.r * 0.42f, col.g * 0.42f, col.b * 0.42f, 0.92f * al));
      if (p.character >= 0) {
        const float d = (float)k_.picked, e = spectate::out(d / 10), dx = (1 - e) * 30 * q;
        emblem(p.character, x + cw / 2, y + h / 2 + 4 * q, h * 0.82f, Col(0, 0, 0, 0.4f * al));
        c.set_clip(x + L, y + L, x + cw - L, y + h + 5 * q);
        k.image(c, k_.own ? art.own[std::clamp(p.port, 0, 5)] : m.css_portrait(c, p.character, k_.costume), x + 4 * q + dx, y + 4 * q, x + cw - 4 * q + dx, y + h + 4 * q, Col(1, 1, 1, al * e));
        c.clear_clip();
        if (d < 14) k.rect(c, x + L, y + L, x + cw - L, y + h + 5 * q, Col(1, 1, 1, 0.55f * (1 - d / 14) * al));
      } else text("?", x, y + h / 2 - 4 * q, 1.5f * cw / 132, 1.6f * cw / 132, Tx().box(cw).mid().col(Col(col.r, col.g, col.b, 0.7f * al)));
      k.line_box(c, x, y, x + cw, y + h + 8 * q, Col(std::min(1.0f, col.r + 0.12f), std::min(1.0f, col.g + 0.12f), std::min(1.0f, col.b + 0.12f), al), 5 * q);
      if (p.ready) ready(x + 2 * q, y + h * 0.7f, cw - 4 * q, k_.ready, al, x, x + cw);
      text(p.name, x - gap / 2, y0 + 85 * ks, 0.36f * ks, 0.42f * ks, Tx().box(cw + gap).mid().fit().col(Col(col.r * 0.6f + 0.4f, col.g * 0.6f + 0.4f, col.b * 0.6f + 0.4f, words)));
    }
    const float by = y1 - 19 * ks;
    k.rect(c, x0, by, x1, y1, Col(0.05f, 0.05f, 0.1f, 0.85f * al));
    k.rect(c, x0, by, x1, by + 0.7f * ks, Col(0.6f, 0.6f, 0.64f, 0.7f * al));
    text(spectate::line(r, t), x0 + 4 * ks, by + 10 * ks, 0.4f * ks, 0.46f * ks, Tx().box(W).mid().fit().col(Col(1, 1, 1, words)));
  }

  // ---- over the match
  void box(float x0, float y0, float x1, float y1) const {
    k.rect(c, x0 + 1, y0 + 1, x1 - 1, y1 - 1, Col(5 / 255.0f, 5 / 255.0f, 10 / 255.0f, 0.86f));
    k.frame(c, k.picture(2, 6, 0), x0, y0, x1, y1, std::min(8.0f, (y1 - y0) / 2), 1, Col(0.62f, 0.6f, 0.66f));
  }
  void timeline(const std::vector<spectate::Death>& deaths) const {
    using namespace spectate;
    const float u_ = s.bar();
    if (u_ <= 0) return;
    const Col gold(1, 0.8f, 0.2f);
    const float dy = (1 - u_) * 34, y = (kBarY0 + kBarY1) / 2;
    c.set_clip(kX0 + kB, kY0 + kB, kX1 - kB, kY1 - kB);
    Xform2D shift;
    shift.ty = dy;
    c.set_transform(shift);
    box(kBarX0, kBarY0, kBarX1, kBarY1);
    text(spectate::clock(s.now()), 76, y, 0.36f, 0.4f);
    const float at = s.x_of(s.now());
    k.rect(c, kTrackX0, y - 1.7f, kTrackX1, y + 1.7f, Col(1, 1, 1, 0.25f));
    k.rect(c, kTrackX0, y - 1.7f, at, y + 1.7f, gold);
    for (const Death& d : deaths)
      if (d.frame <= s.live()) stock(d.character, d.costume, s.x_of(d.frame) - 7, y, 14, d.frame <= s.now() ? 1.0f : 0.6f);
    for (const int32_t f : s.clips()) {
      const float x = s.x_of(f);
      k.rect(c, x - 0.6f, kBarY0 + 2, x + 0.6f, kBarY1 - 2, gold);
      const Vertex2D flag[4] = {{x, kBarY0 + 2, 0, 0, gold.c()}, {x, kBarY0 + 9, 0, 0, gold.c()}, {x - 7, kBarY0 + 5.5f, 0, 0, gold.c()}, {x - 7, kBarY0 + 5.5f, 0, 0, gold.c()}};
      c.quad(flag, nullptr, Blend::Solid);
    }
    k.rect(c, at - 1.6f, kBarY0 + 3, at + 1.6f, kBarY1 - 3, kW);
    const std::string say = s.behind() ? spectate::clock(kFirst + s.live() - s.now()) + " behind" : s.paused() ? "Paused" : "Live";
    text(say, 476, y, 0.36f, 0.4f, Tx().box(88).right().fit().col(s.behind() ? kW : Col(1, 0.84f, 0.35f)));
    if (s.hover() != INT32_MIN) {
      const float mx = s.x_of(s.hover());
      if (const Texture* t = m.spectate_small(s.hover())) {
        const float x = std::clamp(mx - 54, kBarX0, kBarX1 - 108);
        box(x, kBarY0 - 92, x + 108, kBarY0 - 4);
        c.image(*t, x + 4, kBarY0 - 88, x + 104, kBarY0 - 13, 0, 0, 1, 1);
        k.rect(c, x + 4, kBarY0 - 24, x + 104, kBarY0 - 13, Col(0, 0, 0, 0.55f));
        text(spectate::clock(s.hover()), x, kBarY0 - 18.5f, 0.32f, 0.36f, Tx().box(108).mid());
      } else {   // (from before they came: not seen here)
        const float x = std::clamp(mx - 24, kBarX0, kBarX1 - 48);
        box(x, kBarY0 - 22, x + 48, kBarY0 - 4);
        text(spectate::clock(s.hover()), x, kBarY0 - 13, 0.34f, 0.38f, Tx().box(48).mid());
      }
    }
    c.set_transform(Xform2D());
    c.clear_clip();
  }
  // The clip buttons' notice as the game has it (gx_osd.cpp, show_notice).
  void saved() const {
    const float o = std::clamp(std::min((float)(110 - s.saved()) / 10, (float)s.saved() / 10), 0.0f, 1.0f), z = ease(o);
    if (z <= 0) return;
    const float cx = 532, cy = 409 - 33 * s.bar();
    const auto edges = [&](float x0, float y0, float x1, float y1, float l, const Col& col) {
      k.rect(c, x0, y0, x1, y0 + l, col); k.rect(c, x0, y1 - l, x1, y1, col);
      k.rect(c, x0, y0 + l, x0 + l, y1 - l, col); k.rect(c, x1 - l, y0 + l, x1, y1 - l, col);
    };
    c.set_transform(Xform2D::place(0, 0, cx, cy, z, z));
    k.rect(c, -36, -6.4f, 36, 6.6f, Col(5 / 255.0f, 5 / 255.0f, 10 / 255.0f, 0.86f));
    edges(-40, -10, 40, 10, 1.4f, Col(0.62f, 0.62f, 0.64f, 0.75f));
    edges(-37, -7.4f, 37, 7.6f, 1, Col(0.52f, 0.52f, 0.54f, 0.75f));
    if (!s.clips().empty()) text("Saved " + spectate::clock(s.clips().back()), -35, 0.2f, 0.32f, 0.36f, Tx().box(70).mid().fit());
    c.set_transform(Xform2D());
  }

  void draw(const std::vector<spectate::Death>& deaths, const std::string& train) const {
    if (!art.over_select) LobbyPainter::draw();   // the lobby goes on behind
    else {                                        // the room's select, as the game draws it (as it was, while the match is played)
      k.rect(c, -1, -1, 641, 481, Col(0, 0, 0));
      if (art.behind_in) c.image(art.behind, 0, 0, 640, 480, 0, 0, 1, 1);
    }
    if (!s.on()) return;
    constexpr float B = spectate::kB, x0 = spectate::kX0, y0 = spectate::kY0, x1 = spectate::kX1;
    const float y1 = y0 + 2 * B + (spectate::kY1 - y0 - 2 * B) * s.height();
    k.rect(c, -1, -1, 641, 481, Col(0, 0, 0.02f, 0.72f * ease(s.opened())));
    k.rect(c, x0 + B - 1, y0 + B - 1, x1 - B + 1, y1 - B + 1, Col(0.012f, 0.014f, 0.035f, 0.985f));
    if (s.playing() && s.dark() == 0 && y1 - y0 > 2 * B + 4) {
      c.set_clip(x0 + B, y0 + B, x1 - B, y1 - B);
      if (s.state() != Show::Opening || s.tune() > 3) tube(x0 + B, y0 + B, x1 - B, s.state() == Show::Shutting ? y1 - B : spectate::kY1 - B);
      c.clear_clip();
    }
    border(x0, y0, x1, y1);
    if (s.playing() && s.dark() > 0) waiting(x0, y0, x1, y1, 1 - ease((float)s.dark() / 7));
    else if (s.waits()) waiting(x0, y0, x1, y1, 1);
    hints(hint_list(train), s.opened());
    if (s.shows() && s.state() == Show::On) {
      timeline(deaths);
      if (s.saved() > 0) saved();
      else if (s.bar() <= 0 && s.behind()) text(spectate::clock(spectate::kFirst + s.live() - s.now()) + " behind", 440, 403, 0.36f, 0.4f, Tx().box(130).right().col(Col(1, 1, 1, 0.75f)));
    }
  }
};

void Menu::room_art(Canvas& c) {
  SpectateArt& a = spectate_;
  load_css_portraits(c);
  load_stock_icons(c);
  if (env_.room_portrait) {
    const std::vector<uint8_t> none((size_t)136 * 188 * 2);
    for (Texture& t : a.own) t = c.upload(none.data(), none.size(), 136, 188, RGB5A3);
  }
  const std::vector<uint8_t> band = ready_band();
  a.band = c.upload(band.data(), band.size(), kBandW, kBandH, IA8);
  // READY's letters: READY TO FIGHT's own picture (its banner's, 392x12, I4), the first 165 columns.
  if (css_archive_) {
    const Archive& f = *css_archive_;
    for (uint32_t at = 0; at + 0x18 <= f.size() && !a.ready; at += 4) {
      uint32_t data = 0, format = 99;
      uint16_t w = 0, h = 0;
      if (!f.u16(at + 4, &w) || w != 392 || !f.u16(at + 6, &h) || h != 12 || !f.u32(at + 8, &format) || format != I4 || !f.pointer(at, &data)) continue;
      const uint32_t bytes = gx::texture_level_bytes(w, h, format);
      if (const uint8_t* p = f.bytes(data, bytes)) a.ready = c.upload(p, bytes, w, h, I4);
    }
  }
}

bool Menu::room_load(Canvas& c) {
  spectate_ = SpectateArt();
  spectate_.over_select = true;   // (no lobby page goes on behind it)
  room_art(c);
  const std::vector<uint8_t> none(640 * 480 * 2);
  window_whole_ = c.upload(none.data(), none.size(), 640, 480, RGB565);
  return spectate_.band && window_whole_;
}

// The room between its matches in the practice window's picture (x0, y0)-(x1, y1): the cards, and big the spectate
// window's own wait; the match's picture under them goes as they come (docs/solo-practice-2026-12-21.md).
void Menu::room_draw(Canvas& c, const practice::Window& w, const spectate::Room& r, float x0, float y0, float x1, float y1) const {
  using namespace spectate;
  const float s = 1 - practice::Window::soft((float)w.match / practice::Window::kFade), z = (float)w.zoom / practice::Window::kZoom;
  const float seen = w.seen() * (1 - z), g = std::clamp((z - 0.6f) / 0.4f, 0.0f, 1.0f);
  const Show show = Show::still(1000 + w.t);
  const SpectatePainter p(*this, c, show, r);
  tour_.rect(c, x0, y0, x1, y1, Col(0.012f, 0.014f, 0.035f, (0.85f + 0.135f * z - 0.5f * seen) * s));
  if (g < 0.5f) p.cards(x0, y0, x1, y1, s * (1 - 2 * g) * (1 - 0.5f * seen), s * (1 - 2 * g), w.t);
  else if (g > 0.5f) p.waiting(kX0, kY0, kX1, kY1, s * (2 * g - 1));
}
void Menu::room_hints(Canvas& c, const practice::Window& w, const spectate::Room& r) const {
  const spectate::Show show = spectate::Show::still(0);
  SpectatePainter::Hints h;
  if (spectate::can_ready(r)) h.push_back({"L+R+A", "Ready"});
  else if (r.phase == 0 && spectate::is_ready(r)) h.push_back({"L+R+B", "Not ready"});
  h.push_back({"L+R+Y", "Smaller"});
  SpectatePainter(*this, c, show, r).hints(h, (float)(w.zoom - 6) / 4 * (1 - (float)w.match / practice::Window::kFade), true);
}

bool Menu::spectate_load(Canvas& c, bool over_select) {
  if (!notice_load(c)) return false;
  SpectateArt& a = spectate_;
  a = SpectateArt();
  a.over_select = over_select;
  room_art(c);
  if (lobby_left_ && !over_select) {   // the lobby's page as they left it
    *lobby_ = *lobby_left_;
    lobby_->entering = false;
    lobby_->note.clear();
  }
  lobby_->screen = LobbyUi::InLobby;
  const auto room = [&](int w, int h, uint8_t format, size_t pixel) {
    const std::vector<uint8_t> none((size_t)w * (size_t)h * pixel);
    return c.upload(none.data(), none.size(), w, h, format);
  };
  a.picture = room(640, 480, RGBA8, 4);
  if (over_select) a.behind = room(640, 480, RGBA8, 4);
  a.edges = room(640, 480, RGB565, 2);
  a.aside = room(640, 480, RGB565, 2);
  a.small_shot = room(320, 240, RGB565, 2);
  for (Texture& t : a.shot) t = room(100, 76, RGB565, 2);
  if (env_.room_portrait) {
    for (Texture& t : a.fin) t = room(136, 188, RGB5A3, 2);
  }
  for (int i = 0; i < 4; ++i) a.letters[i] = tour_.picture(1, 5, 1, i);
  return a.picture && (a.behind || !over_select) && a.edges && a.aside && a.small_shot && a.band;
}

void Menu::spectate_forget() {
  spectate_.seen = false;
  spectate_.shots = 0;
  spectate_.every = 240;
}

// One 60th: the lobby behind, and how long each port has had its character and been ready.
void Menu::spectate_tick(Canvas& c, const spectate::Room& r) {
  if (!lobby_) return;
  if (env_.lobby.view) lobby_->view = env_.lobby.view();
  lobby_->time += 1.0 / 60;
  if (!spectate_.over_select) tick_lobby(*lobby_);
  if (r.finish.n != spectate_.finish) {   // the victory's portraits, in what its players wore
    spectate_.finish = r.finish.n;
    for (size_t i = 0; i < 4 && i < r.finish.ports.size(); ++i) {
      const spectate::Room::Port& p = r.finish.ports[i];
      std::vector<uint8_t> texels;
      uint64_t key = 0;
      spectate_.fin_costume[i] = p.costume;
      spectate_.fin_own[i] = env_.room_portrait && spectate_.fin[i] && env_.room_portrait(true, p.port, p.character, spectate_.fin_costume[i], key, texels) == 2;
      if (spectate_.fin_own[i]) c.rewrite(spectate_.fin[i].addr, texels.data(), std::min<size_t>(texels.size(), 136 * 188 * 2));
    }
  }
  bool there[6] = {};
  for (const spectate::Room::Port& p : r.ports) {
    if (p.port < 0 || p.port > 5) continue;
    SpectateArt::Pick& k = spectate_.pick[p.port];
    there[p.port] = true;
    const int is = p.character < 0 ? -1 : p.character * 256 + p.costume;
    k.picked = is == k.is ? std::min(k.picked + 1, 10000) : 0;
    // Their own portrait, looked for again twice a second: a skin may still be on its way.
    if (k.picked % 30 == 0) {
      std::vector<uint8_t> texels;
      Texture& t = spectate_.own[p.port];
      k.costume = p.costume;
      const int got = env_.room_portrait && t && p.character >= 0 ? env_.room_portrait(false, p.port, p.character, k.costume, k.key, texels) : 0;
      if (got == 2) c.rewrite(t.addr, texels.data(), std::min<size_t>(texels.size(), 136 * 188 * 2));
      k.own = got > 0;
      if (!got) k.key = 0;
    }
    k.is = is;
    k.ready = p.ready ? std::min(k.ready + 1, 1000000) : 0;
  }
  for (int i = 0; i < 6; ++i) if (!there[i]) spectate_.pick[i] = SpectateArt::Pick();
}

const Texture* Menu::spectate_small(int32_t frame) const {
  int best = -1;
  for (int i = 0; i < spectate_.shots; ++i)
    if (best < 0 || std::abs(spectate_.at[i] - frame) < std::abs(spectate_.at[best] - frame)) best = i;
  return best >= 0 && std::abs(spectate_.at[best] - frame) <= spectate_.every ? &spectate_.shot[best] : nullptr;
}

// The game's finished picture kept: what the window shows. Now and then a small one of it too, for the timeline. The picture
// is left black behind it.
void Menu::spectate_see(Canvas& c, int32_t frame) {
  SpectateArt& a = spectate_;
  if (!a.picture) return;
  c.copy_picture(0, 0, 640, 480, a.picture, true);
  a.seen = true;
  bool near = false;
  for (int i = 0; i < a.shots; ++i) near |= std::abs(a.at[i] - frame) < a.every;
  if (near) return;
  if (a.shots == SpectateArt::kShots) {   // full: every other one goes, and they come half as often
    int n = 0;
    for (int i = 0; i < a.shots; ++i) if (i % 2 == 0) { std::swap(a.shot[n], a.shot[i]); a.at[n++] = a.at[i]; }
    a.shots = n;
    a.every *= 2;
  }
  c.image(a.picture, 0, 0, 320, 240, 0, 0, 1, 1);   // halved twice, so that nothing is skipped
  c.copy_picture(0, 0, 320, 240, a.small_shot, true);
  c.image(a.small_shot, 0, 0, 100, 76, 0, 0, 1, 1);
  c.copy_picture(0, 0, 100, 76, a.shot[a.shots], true);
  a.at[a.shots++] = frame;
}

// The room's select, just drawn by the game: what is behind the window. The picture is left black.
void Menu::spectate_behind(Canvas& c) {
  if (!spectate_.behind) return;
  c.copy_picture(0, 0, 640, 480, spectate_.behind, true);
  spectate_.behind_in = true;
}

void Menu::spectate_draw(Canvas& c, const spectate::Show& s, const spectate::Room& r, const std::vector<spectate::Death>& deaths, const std::string& train) const {
  if (!lobby_ || !tour_.ready()) return;
  const SpectateArt& a = spectate_;
  if (s.playing() && s.lock() > 0 && s.lock() < spectate::kLock && a.seen) {   // the picture's edges: it less itself a little aside, both ways
    c.image(a.picture, 0, 0, 640, 480, 0, 0, 1, 1, Color(), Blend::Gray);
    c.image(a.picture, 2, 1.5f, 642, 481.5f, 0, 0, 1, 1, Color(), Blend::Subtract);
    c.copy_picture(0, 0, 640, 480, a.aside, true);
    c.image(a.picture, 2, 1.5f, 642, 481.5f, 0, 0, 1, 1, Color(), Blend::Gray);
    c.image(a.picture, 0, 0, 640, 480, 0, 0, 1, 1, Color(), Blend::Subtract);
    c.image(a.aside, 0, 0, 640, 480, 0, 0, 1, 1, Color(), Blend::GrayAdd);
    c.copy_picture(0, 0, 640, 480, a.edges, true);
  }
  SpectatePainter(*this, c, s, r).draw(deaths, train);
}

void Menu::spectate_black(Canvas& c, float a) const {
  if (a > 0) c.rect(-1, -1, 641, 481, Color(0, 0, 0).alpha(a));
}
