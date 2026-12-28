// The launcher's drawing: 2D quads written as GX commands into the same command processor the game
// feeds (gx_core), so Vulkan and Direct3D 11 draw the launcher with exactly the code that draws the
// game. Textures stay in the game's own formats and live in guest memory above the console's 24 MB,
// which the game never uses, so the launcher can draw while the game runs. Coordinates are the game's
// 640x480 picture, (0,0) at the top left.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace launcher {

struct Color {
  uint8_t r = 255, g = 255, b = 255, a = 255;
  constexpr Color() = default;
  constexpr Color(uint8_t r_, uint8_t g_, uint8_t b_, uint8_t a_ = 255) : r(r_), g(g_), b(b_), a(a_) {}
  constexpr Color alpha(float k) const { return Color(r, g, b, (uint8_t)(a * (k < 0 ? 0 : k > 1 ? 1 : k) + 0.5f)); }
};
Color mix(Color a, Color b, float t);

// GX texture formats (the TX_SETIMAGE0 format field).
enum TexFormat : uint8_t { I4 = 0, I8 = 1, IA4 = 2, IA8 = 3, RGB565 = 4, RGB5A3 = 5, RGBA8 = 6, CI4 = 8, CI8 = 9, CI14X2 = 10, CMPR = 14 };

struct Texture {
  uint32_t addr = 0;            // physical guest address of the texels (32-byte aligned)
  uint16_t width = 0, height = 0;
  uint8_t format = 0;
  uint32_t tlut_addr = 0;       // palette in guest memory (CI formats), 0 when none
  uint16_t tlut_entries = 0;
  uint8_t tlut_format = 0;      // 0 IA8, 1 RGB565, 2 RGB5A3
  bool wrap = false;            // repeat instead of clamp
  explicit operator bool() const { return addr != 0; }
};

// How a texture combines with the vertex colour.
enum class Blend : uint8_t {
  Solid,      // no texture: the vertex colour
  Modulate,   // texture colour and alpha times the vertex colour
  Mask,       // the vertex colour, alpha = texture alpha times vertex alpha (text, intensity masks)
  Add,        // as Modulate, added to the picture (source alpha, one): glows and light, as the game's menus add them
  Glow,       // the vertex colour alone, added to the picture (source alpha, one)
  MaskAdd,    // as Mask, added to the picture (source alpha, one): soft light from an intensity picture
  Gray,       // the texture's brightness (its green) times the vertex colour
  GrayAdd,    // the same, added to the picture
  Subtract,   // the same, taken from the picture (down to black)
};

// A 2D transform for everything drawn after it (x' = a x + c y + tx, y' = b x + d y + ty) and an alpha
// that multiplies every vertex's: moving, scaling and turning a whole group (a page's rows sliding
// away, a page growing out of a window). 3D is not affected.
struct Xform2D {
  float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0, alpha = 1;
  // Scaled by sx, sy and turned by `radians` about (px, py), then moved there to (x, y).
  static Xform2D place(float px, float py, float x, float y, float sx, float sy, float radians = 0.0f);
  void apply(float x, float y, float& ox, float& oy) const { ox = a * x + c * y + tx; oy = b * x + d * y + ty; }
};

struct Vertex2D { float x, y, u, v; Color c; };

class Canvas {
public:
  // Takes guest memory for the launcher (the game's RAM is not allocated before boot) and gives it
  // back when destroyed, so the game boots from the same clean memory as without the launcher.
  // While the game runs it uses the top of the game's memory, which the game does not reach (ppc.h).
  // One canvas at a time.
  Canvas();
  // A canvas apart from the game and from the other canvas: `bytes` of memory of its own for what is uploaded (addresses
  // count from its start), and its commands kept (take_commands) instead of sent to the renderer. What is drawn on it is
  // made into a picture by a GX of the caller's (soft_gx.h); it can be used on any thread, while the game runs.
  explicit Canvas(size_t bytes);
  ~Canvas();
  const uint8_t* own_memory() const { return own_.empty() ? nullptr : own_.data(); }
  std::vector<uint8_t> take_commands() { std::vector<uint8_t> out; out.swap(kept_); return out; }
  Canvas(const Canvas&) = delete;
  Canvas& operator=(const Canvas&) = delete;

  // Copies texels (and a palette) into guest memory. The data is in the GX format given.
  Texture upload(const uint8_t* texels, size_t bytes, int width, int height, uint8_t format,
                 const uint8_t* palette = nullptr, int palette_entries = 0, uint8_t palette_format = 0);

  void begin_frame();
  void rect(float x0, float y0, float x1, float y1, Color c) { gradient(x0, y0, x1, y1, c, c); }
  void gradient(float x0, float y0, float x1, float y1, Color top, Color bottom);
  void hgradient(float x0, float y0, float x1, float y1, Color left, Color right);
  // Any four corners (clockwise from the top left): slanted bars, skewed text.
  void quad(const Vertex2D v[4], const Texture* texture, Blend blend);
  void image(const Texture& t, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
             Color tint = Color(), Blend blend = Blend::Modulate);
  // Ends the frame: copies the picture to the display (the renderer presents it) and clears for the next.
  void end_frame(Color clear);
  // Ends a drawing into someone else's frame (the game's, before its own display copy): the commands go out,
  // with no display copy.
  void end_overlay();
  // Sets the whole picture's depth to the far plane, the colour left as it is: 3D drawn after starts
  // afresh (the launcher's background is 3D, the fighters and the match are drawn over it later).
  void clear_depth();
  // Keep what follows (2D and 3D) inside this rectangle of the picture, until clear_clip.
  void set_clip(float x0, float y0, float x1, float y1);
  void clear_clip() { set_clip(0, 0, 640, 480); }
  // The rectangle, as the scissor's first and last pixels.
  int clip_x0() const { return clip_[0]; }
  int clip_y0() const { return clip_[1]; }
  int clip_x1() const { return clip_[2]; }
  int clip_y1() const { return clip_[3]; }
  // The transform for what follows (Xform2D() puts it back).
  void set_transform(const Xform2D& x) { xform_ = x; }
  const Xform2D& transform() const { return xform_; }

  // 3D drawing (hsd_model.h): between begin_3d and end_3d the caller writes GX state and commands
  // itself; end_3d puts the 2D state back. upload_raw copies bytes into guest memory (32-byte
  // aligned) and returns their physical address, 0 when out of room.
  void begin_3d();
  void end_3d();
  uint32_t upload_raw(const uint8_t* bytes, size_t size);
  // New bytes for memory upload or upload_raw handed out before (a texture redrawn in place).
  void rewrite(uint32_t at, const uint8_t* bytes, size_t size);
  // A copy of part of the picture drawn so far into a texture (GXCopyTex, RGB565): `x`, `y`, `w`,
  // `h` on the 640x480 picture (even), into `into`'s memory (as large as w x h at least).
  // `clear`: the part copied is cleared after (black, depth to the far plane), as GXCopyTex does
  // with its clear flag, so the picture can be drawn on there again.
  // An RGBA8 `into` keeps the picture's colours whole (to put that part back later).
  void copy_picture(int x, int y, int w, int h, const Texture& into, bool clear = false);
  // Guest memory taken from here on can be handed back (models loaded for one page): memory_mark()
  // before, memory_release(mark) after; what was uploaded since must not be drawn again.
  struct Mark { uint32_t low = 0, high = 0, palette = 0; };
  Mark memory_mark() const { return {next_, high_next_, palette_next_}; }
  void memory_release(const Mark& mark);
  // Where the palette at `at` can be loaded from: BP's palette register reaches only the first 64 MB (its bits above are
  // junk the game leaves, so gx_core drops them), so one above that is copied below it, once.
  uint32_t palette_address(uint32_t at, uint32_t entries);
  void bp(uint32_t reg, uint32_t value);
  void cp(uint8_t reg, uint32_t value);
  void xf(uint16_t address, const uint32_t* values, int count);
  void xf1(uint16_t address, uint32_t value) { xf(address, &value, 1); }
  void xff(uint16_t address, const float* values, int count);
  void raw(const uint8_t* bytes, size_t size);   // FIFO bytes as they are (a display list call...)

  uint32_t memory_used() const { return next_ - first_ + (high_next_ - high_first_); }
  // The upper part of both areas, before anything is uploaded: beside another canvas, which has the rest (the event
  // menu's clips and a lobby's notice).
  void memory_upper() {
    first_ = next_ = kFirst + ((kLimit - kFirst) / 2 & ~31u);
    high_first_ = high_next_ = kHighFirst + ((kHighLimit - kHighFirst) / 4 * 3 & ~31u);
    palette_next_ = kPaletteFirst + ((kPaletteLimit - kPaletteFirst) / 2 & ~31u);
  }

  // The game's picture while the launcher is drawn over the running game: gx::set_display_capture
  // sends each of the game's display copies here instead of to the screen, and this samples it.
  static Texture game_picture();

  // The launcher's guest memory (guest physical). The Recomp's is 16 MB past the console's 24 MB in its own RAM. On Native
  // the pictures have 32 MB of their own past the first 64 MB, and only palettes stay in what the game image leaves of
  // those (source_host.cpp commits both and calls set_picture_region before the in-game menu can open).
  static inline uint32_t kFirst = 0x02000000u;         // textures from here
  static inline uint32_t kLimit = 0x02E00000u;
  static inline uint32_t kGamePicture = 0x02E00000u;   // 640x480 RGBA8 at most (1.2 MB): the game's display copies
  static inline uint32_t kHiddenPicture = 0x02F40000u; // display copies never sampled (launcher_host.cpp)
  static inline uint32_t kXfb = 0x02F80000u;           // where the launcher's display copy says it goes (nothing is written)
  // Models, effects and whole files (upload_raw): 64 MB more, so custom skins and stages fit. Textures and vertex arrays
  // are reached anywhere in the first 512 MB; only palettes need palette_address. Right after the Recomp's other
  // memory (ppc::LAUNCHER_RAM_END); on Native after the first 64 MB (0x84000000, set_high_region). Empty (Native, when
  // Windows had put something there): everything goes in the first area, as before 2026-12-21.
  static inline uint32_t kHighFirst = 0x03000000u;
  static inline uint32_t kHighLimit = 0x07000000u;
  static constexpr uint32_t kPaletteReach = 0x04000000u;
  static void set_high_region(uint32_t base, uint32_t end) { kHighFirst = base; kHighLimit = end; }
  // Where pictures' palettes go, and the copies of models' above kPaletteReach. Empty (the Recomp, and Native without its
  // pictures' own memory): among the pictures, which are below it then.
  static inline uint32_t kPaletteFirst = 0, kPaletteLimit = 0;
  // From base to end: the fixed areas at the top (the last one is only an address), textures in the rest, 14 MB
  // at most. A region of 16 MB less 384 KB still has the whole 14 MB.
  static constexpr uint32_t kXfbRoom = 0x20000u, kFixedRoom = 0x140000u + 0x40000u + kXfbRoom;
  static void set_region(uint32_t base, uint32_t end) {
    kXfb = end - kXfbRoom; kHiddenPicture = kXfb - 0x40000u; kGamePicture = kHiddenPicture - 0x140000u;
    kFirst = base; kLimit = kGamePicture - base > 0xE00000u ? base + 0xE00000u : kGamePicture;
    kPaletteFirst = kPaletteLimit = 0;
  }
  // The pictures anywhere in the first 512 MB, all of base to end less the fixed areas; palettes in their own range,
  // below kPaletteReach.
  static void set_picture_region(uint32_t base, uint32_t end, uint32_t palette_base, uint32_t palette_end) {
    set_region(base, end);
    kLimit = kGamePicture;
    kPaletteFirst = palette_base; kPaletteLimit = palette_end;
  }

private:
  void set_2d_state();
  void flush();
  void set_state(const Texture* texture, Blend blend);
  void put32(uint32_t v);
  void put16(uint16_t v);
  void putf(float f);

  // The memory uploads go to and its bounds: the launcher's part of the game's, or this canvas's own.
  uint8_t* mem() const;
  uint32_t low_first() const { return own_.empty() ? kFirst : kOwnFirst; }
  uint32_t low_limit() const { return own_.empty() ? kLimit : (uint32_t)own_.size(); }
  uint32_t high_first() const { return own_.empty() ? kHighFirst : 0; }
  uint32_t high_limit() const { return own_.empty() ? kHighLimit : 0; }
  bool palettes_apart() const { return own_.empty() && kPaletteLimit > kPaletteFirst; }
  void wrote(uint32_t at, uint32_t bytes);
  void send();
  static constexpr uint32_t kOwnFirst = 0x1000;   // (0 is "no address")
  std::vector<uint8_t> own_, kept_;
  uint8_t* saved_ram_ = nullptr;
  bool borrowed_ = false;               // the game's memory (the game is running): not ours to free
  uint32_t next_ = kFirst, high_next_ = kHighFirst, first_ = kFirst, high_first_ = kHighFirst, palette_next_ = kPaletteFirst;
  struct Palette { uint32_t low = 0, bytes = 0; };
  std::unordered_map<uint32_t, Palette> palettes_;   // palettes above kPaletteReach: their copies below it
  bool palettes_full_ = false;
  std::mutex memory_;   // a window's models load on a thread of their own (Menu::live_step)
  std::vector<uint8_t> fifo_;
  std::vector<Vertex2D> pending_;
  // State of the pending batch and what the command processor last received.
  Texture batch_texture_{};
  Blend batch_blend_ = Blend::Solid;
  bool state_valid_ = false;
  bool state_sent_ = false;
  Texture sent_texture_{};
  Blend sent_blend_ = Blend::Solid;
  Xform2D xform_;
  float z_ = -0.5f;
  int clip_[4] = {0, 0, 639, 479};
  bool no_color_ = false;   // clear_depth: the batch writes depth only   // the depth the 2D quads are sent at (clear_depth: next to the far plane)
};

}  // namespace launcher
