// The skin core (runtime/cosmetics/skin.*) over the player's own disc files: every costume, every fighter's articles and
// every stage. Checks that nothing edited gives the disc's bytes back exactly, that a recoloured file changes only the
// surfaces' own bytes, that clear texels stay clear and solid ones solid, and that a saved skin comes back the same.
//   g++ -std=c++17 -O2 -static -Iruntime/cosmetics -Ithird_party tests/cosmetics/skin_test.cpp runtime/cosmetics/{skin,places}.cpp -o skin_test
//   ./skin_test <folder of the disc's files> [-v] [-shots <folder> <file> ...]
// SPDX-License-Identifier: GPL-2.0-or-later
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "skin.h"
using namespace cosmetics;

static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; std::printf("FAIL " __VA_ARGS__); std::printf("\n"); } } while (0)

static void ppm(const std::string& path, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h) {
  std::ofstream o(path, std::ios::binary);
  o << "P6\n" << w << " " << h << "\n255\n";
  for (size_t i = 0; i < rgba.size(); i += 4) for (int k = 0; k < 3; ++k) o.put((char)(rgba[i + 3] ? rgba[i + k] : 255 - 32 * (((i / 4) / w / 4 + (i / 4) % w / 4) & 1)));
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  bool verbose = false;
  std::string shots;
  std::vector<std::string> only;
  for (int i = 2; i < argc; ++i) {
    if (!std::strcmp(argv[i], "-v")) verbose = true;
    else if (!std::strcmp(argv[i], "-shots") && i + 1 < argc) shots = argv[++i];
    else only.push_back(argv[i]);
  }
  // The maths alone.
  {
    Recolour none({{{200, 0, 0}, {200, 0, 0}}});
    for (int v = 0; v < 65536; v += 7) CHECK(none.rgb565((uint16_t)v) == v, "idle changes %04x", v);
    Recolour red({{{200, 30, 30}, {30, 60, 220}}, {{240, 240, 240}, {240, 240, 240}}, {{20, 20, 20}, {20, 20, 20}}});
    const Rgb a = red({200, 30, 30}), d = red({100, 15, 15}), w = red({240, 240, 240});
    CHECK(std::abs(a.r - 30) < 6 && std::abs(a.b - 220) < 6, "the colour itself: %s", hex(a).c_str());
    CHECK(d.b > d.r * 2 && d.b < 150, "its dark shade: %s", hex(d).c_str());
    CHECK(std::abs(w.r - 240) < 4 && std::abs(w.b - 240) < 4, "white is left: %s", hex(w).c_str());
    Recolour white({{{8, 8, 8}, {250, 250, 250}}});
    const Rgb k = white({8, 8, 8});
    CHECK(k.r > 240, "black to white: %s", hex(k).c_str());
    // A white thing given a colour: its purest white is nearly that colour too (it had no room to be lighter), and a
    // black thing's deepest black is a dark shade of it, not black. A mid grey's white stays white (a gleam on it).
    const Rgb blue{33, 71, 217};
    const Rgb belly = Recolour({{{237, 242, 246}, blue}})({255, 255, 255}), pupil = Recolour({{{32, 32, 32}, blue}})({0, 0, 0}), gleam = Recolour({{{128, 128, 128}, blue}})({255, 255, 255});
    CHECK(belly.b > 200 && belly.r < 90 && belly.g < 120, "a white thing's white: %s", hex(belly).c_str());
    CHECK(pupil.b > 120 && pupil.b > pupil.r * 3, "a black thing's black: %s", hex(pupil).c_str());
    CHECK(gleam.r > 235 && gleam.g > 235, "a gleam on a mid grey: %s", hex(gleam).c_str());
  }
  size_t files = 0, parts_n = 0, surfaces = 0, kinds[5] = {}, bytes = 0, none_files = 0;
  double slowest = 0;
  std::string slow;
  for (const auto& e : std::filesystem::directory_iterator(argv[1])) {
    const std::string name = e.path().filename().string();
    if (!only.empty()) { bool want = false; for (const auto& o : only) want = want || name == o; if (!want) continue; }
    const bool stage = name.rfind("Gr", 0) == 0, fighter = name.rfind("Pl", 0) == 0;
    if ((!stage && !fighter) || (name.find(".dat") == std::string::npos && name.find(".usd") == std::string::npos)) continue;
    std::ifstream in(e.path(), std::ios::binary);
    std::vector<uint8_t> data(std::istreambuf_iterator<char>(in), {});
    DatFile f;
    if (!f.load(data)) { if (name.find("AJ") == std::string::npos) std::printf("not an archive: %s\n", name.c_str()); continue; }
    std::vector<Part> parts;
    if (stage) parts = scan_stage(f, name);
    else if (name.size() == 8) { for (int k : {name == "PlGw.dat" ? 24 : 0}) parts = scan_fighter(f, name, k, 0); }
    else if (name.size() == 10) parts = scan_costume(f, name);
    else continue;
    size_t n = 0;
    for (const Part& p : parts) n += p.surfaces.size();
    if (!n) { ++none_files; if (verbose) std::printf("%s: nothing to colour\n", name.c_str()); continue; }
    ++files; parts_n += parts.size(); surfaces += n;
    const auto t0 = std::chrono::steady_clock::now();
    // As it is.
    for (const Write& w : file_bytes(f, parts, nullptr)) CHECK(!std::memcmp(f.bytes(w.at, (uint32_t)w.bytes.size()), w.bytes.data(), w.bytes.size()), "%s: unedited bytes differ", name.c_str());
    // Every part's main colours turned round.
    Skin s;
    s.stage = stage; s.name = "Test"; s.id = "abc123"; s.subject = 1;
    std::vector<uint8_t> cover(f.size(), 0);
    for (const Part& p : parts) {
      Edit all;
      all.file = name; all.part = p.joint; all.whole = true;
      for (Rgb c : colours_of(f, p.surfaces)) all.colours.push_back({c, {c.b, c.r, (uint8_t)(255 - c.g)}});
      s.edits.push_back(all);
      for (const Surface& x : p.surfaces) {
        ++kinds[x.kind];
        std::vector<Write> w;
        surface_bytes(f, x, nullptr, w);
        CHECK(!w.empty(), "%s: surface %x writes nothing", name.c_str(), x.at);
        for (const Write& y : w) std::memset(cover.data() + y.at, 1, y.bytes.size());
        CHECK(!colours_of(f, x).empty() || x.kind == Surface::Texture, "%s: surface %x has no colours", name.c_str(), x.at);
        if (verbose) {
          std::printf("%s part %d %s flags %x kind %d at %x joint %d meshes %zu pics %zu pals %zu", name.c_str(), p.index, x.shine ? "SHINE" : "", x.flags, x.kind, x.at, x.joint, x.meshes.size(), x.pictures.size(), x.palettes.size());
          if (!x.pictures.empty()) std::printf(" %ux%u f%u", x.pictures[0].width, x.pictures[0].height, x.pictures[0].format);
          for (Rgb c : colours_of(f, x)) std::printf(" %s", hex(c).c_str());
          std::printf("\n");
        }
      }
    }
    Skin back;
    CHECK(from_json(to_json(s), back) && to_json(back) == to_json(s), "%s: saved form", name.c_str());
    std::vector<uint8_t> now = data;
    const std::vector<Write> w = file_bytes(f, parts, &back);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (ms > slowest) { slowest = ms; slow = name; }
    for (const Write& y : w) { std::memcpy(now.data() + 0x20 + y.at, y.bytes.data(), y.bytes.size()); bytes += y.bytes.size(); }
    for (size_t i = 0; i < data.size(); ++i)
      if (data[i] != now[i] && (i < 0x20 || i - 0x20 >= cover.size() || !cover[i - 0x20])) { CHECK(false, "%s: byte %zx outside", name.c_str(), i); break; }
    DatFile g;
    CHECK(g.load(now), "%s: recoloured file loads", name.c_str());
    for (const Part& p : parts)
      for (const Surface& x : p.surfaces) {
        if (x.kind != Surface::Texture) continue;
        for (const Picture& pic : x.pictures) {
          const Palette* pal = x.palettes.empty() ? nullptr : &x.palettes[0];
          const std::vector<uint8_t> a = decode(f, pic, pal), b = decode(g, pic, pal);
          size_t off = 0;
          for (size_t i = 3; i < a.size(); i += 4) off += a[i] != b[i];
          CHECK(!off, "%s: picture %x: %zu texels' alpha changed", name.c_str(), pic.at, off);
          if (!shots.empty()) { char t[64]; std::snprintf(t, sizeof t, "/%s_%06x", name.c_str(), pic.at); ppm(shots + t + "_a.ppm", a, pic.width, pic.height); ppm(shots + t + "_b.ppm", b, pic.width, pic.height); }
        }
      }
  }
  // What another player could send.
  Skin bad;
  for (const char* t : {"", "[]", "{}", "{\"format\":9,\"kind\":\"stage\",\"subject\":1,\"edits\":[]}", "{\"format\":1,\"kind\":\"fighter\",\"subject\":99,\"costume\":0,\"edits\":[]}",
                        "{\"format\":1,\"kind\":\"fighter\",\"subject\":0,\"costume\":0,\"edits\":[{\"file\":\"../Pl.dat\",\"part\":0,\"colours\":[]}]}",
                        "{\"format\":1,\"kind\":\"fighter\",\"subject\":0,\"costume\":0,\"edits\":[{\"file\":\"PlCaNr.dat\",\"part\":0,\"colours\":[\"zz\"]}]}"})
    CHECK(!from_json(t, bad), "taken: %s", t);
  {   // an added costume, and its pictures' colours
    Skin p, back;
    p.id = "abcdefghijkl"; p.name = "Added"; p.subject = 8; p.costume = 2;
    CHECK(to_json(p).find("\"format\":1") != std::string::npos, "neither: the first form, as older versions read it");
    p.slot = kSlots;
    PartColour like, own; like.like = true; like.x = 3; like.y = 4; like.colour = {1, 2, 3}; own.portrait = true; own.x = 135; own.y = 187; own.colour = {250, 0, 9};
    p.pictures = {like, own};
    CHECK(from_json(to_json(p), back) && back.slot == kSlots && back.pictures.size() == 2 && back.pictures[0].like && back.pictures[1].portrait && back.pictures[1].colour == own.colour && to_json(back) == to_json(p), "an added costume's saved form");
    p.slot = kSlots + 1; CHECK(!from_json(to_json(p), back) || back.slot <= kSlots, "a number past the last");
    p.slot = 1; p.pictures.assign(kPicturesMax + 1, own); CHECK(!from_json(to_json(p), back) || back.pictures.size() <= kPicturesMax, "too many picture colours");
  }
  {   // places
    Skin p, back;
    p.id = "abcdefghijkl"; p.name = "Places"; p.subject = 8;
    Edit e; e.file = "PlMrNr.dat"; e.part = 32; e.whole = false; e.at = 64; e.places = {{0, 12, 189, {1, 2, 3}}, {5, 1023, 0, {255, 0, 9}}};
    p.edits = {e};
    CHECK(to_json(p).find("\"format\":3") != std::string::npos, "places: the third form");
    CHECK(from_json(to_json(p), back) && back.edits.size() == 1 && back.edits[0].places.size() == 2 && back.edits[0].places[1].picture == 5 && back.edits[0].places[1].x == 1023 && back.edits[0].places[0].to == e.places[0].to && back.edits[0].changes() && to_json(back) == to_json(p), "places' saved form");
    const std::string good = to_json(p);
    for (const char* t : {"0,12>010203", "0,12,189", "0,12,189>01020", "0,,1>010203", "-1,2,3>010203", "0,1,2,3>010203", "999,1,1>010203", "0,1024,1>010203", "0,99999,1>010203", ">010203", "0,1,>010203"}) {
      std::string x = good;
      const size_t i = x.find("0,12,189>010203");
      x.replace(i, 15, t);
      CHECK(!from_json(x, back), "taken as a place: %s", t);
    }
    p.edits[0].places.assign(kPlacesMax + 1, e.places[0]);
    CHECK(!from_json(to_json(p), back), "too many places");
  }
  std::printf("%zu files (%zu with nothing), %zu parts, %zu surfaces: %zu textures, %zu materials, %zu vertex, %zu flat, %zu animated; %.1f MB; slowest %.0f ms (%s); %d failed\n",
              files, none_files, parts_n, surfaces, kinds[0], kinds[1], kinds[2], kinds[3], kinds[4], bytes / 1e6, slowest, slow.c_str(), fails);
  return fails != 0;
}
