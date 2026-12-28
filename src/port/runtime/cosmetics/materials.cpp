// Cosmetics, module materials (materials.h). SPDX-License-Identifier: GPL-2.0-or-later
#include "materials.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

#include "colour_groups.h"

namespace cosmetics {
namespace {
using groups::unlike;

// `costume` -1: `surface` is its number in the fighter's first costume (the others' are found in it, match()); else its
// number in that costume, which has it alone or otherwise.
struct Label { int fighter, costume, surface; const char* name; Stuff stuff; bool mixed; };
constexpr Label kLabels[] = {
#include "material_labels.inc"
    {-1, -1, -1, "Other parts", Stuff::Other, true},      // what has no name: still something to colour
};
constexpr int kOther = (int)(sizeof kLabels / sizeof kLabels[0]) - 1;
constexpr float kPaired = 0.8f;       // two costumes' pictures this alike are one thing (match)

constexpr float kLight = 0.45f;       // how much lighter and darker count, between two textures of one thing
constexpr float kVaries = 16.0f;      // further than this from the edited costume's, in some vanilla costume: it varies
constexpr int kLittle = 20;                          // a small thing on a material: a twentieth of it or less
constexpr float kThread = 30.0f, kLittleSame = 40.0f, kLittleMost = 80.0f;   // stitching of one material is one tone: its details this near in this costume; other small things as near here as any tone's units, and this near over the costumes
constexpr float kSame = 15.0f, kSameMost = 34.0f;   // one tone: this near on average over the costumes, and in the worst
constexpr float kHueSame = 26.0f, kHueNear = 11.0f, kHuePale = 0.2f, kHueMost = 45.0f, kShade = 110.0f, kGreyShade = 60.0f;   // one tone too: the same hue, only this much lighter or darker (less between greys, where a hue says nothing)
constexpr float kOneHue = 0.95f, kStrength = 2.2f;
constexpr float kSkin = 20.0f;        // a place that never changes, to the skin or fur it is like

const Palette* palette_of(const Surface& s, size_t picture) { return s.palettes.empty() ? nullptr : &s.palettes[s.palettes.size() == s.pictures.size() ? picture : 0]; }

// How alike two pictures' drawings are, whatever their colours: how their light goes up and down together (1 the same,
// 0 nothing alike), and less by what is clear in one and not the other. Two flat colours: nothing to tell by, `flat`.
float likeness(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, float flat) {
  if (a.size() != b.size() || a.empty()) return 0;
  double sx = 0, sy = 0, sxx = 0, syy = 0, sxy = 0, n = 0;
  size_t clear = 0;
  for (size_t i = 0; i < a.size(); i += 4) {
    if ((a[i + 3] >= 128) != (b[i + 3] >= 128)) ++clear;
    const double x = 0.299 * a[i] + 0.587 * a[i + 1] + 0.114 * a[i + 2], y = 0.299 * b[i] + 0.587 * b[i + 1] + 0.114 * b[i + 2];
    sx += x; sy += y; sxx += x * x; syy += y * y; sxy += x * y; n += 1;
  }
  const double unlike = (double)clear * 4 / (double)a.size();
  if (unlike > 0.125) return 0;
  const double va = sxx / n - sx / n * sx / n, vb = syy / n - sy / n * sy / n, cov = sxy / n - sx / n * sy / n;
  if (va < 4 || vb < 4) return va < 4 && vb < 4 ? flat : 0.0f;
  return (float)std::max(0.0, cov / std::sqrt(va * vb) - unlike);
}
// Two pictures show the same drawing in other colours.
bool same_drawing(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) { return likeness(a, b, 1.0f) > 0.55f; }

// Each surface of costume `a` in costume `b` of the same fighter (-1: it has none). First what sits in the same place of
// the same skeleton: the next unused one of that kind and size on that joint. Costumes with something more to wear
// (Pichu's goggles, Peach as Daisy) number their joints otherwise, so what is left is paired by its drawing: the unused
// picture of that size most like it, when it is much like it.
std::vector<int> match(const DatFile& fa, const Part& a, const DatFile& fb, const Part& b) {
  std::vector<int> to(a.surfaces.size(), -1);
  std::vector<bool> used(b.surfaces.size(), false);
  const auto alike = [](const Surface& s, const Surface& t) {
    if (t.kind != s.kind || t.pictures.size() != s.pictures.size() || t.shine != s.shine) return false;
    return s.pictures.empty() || (t.pictures[0].width == s.pictures[0].width && t.pictures[0].height == s.pictures[0].height && t.pictures[0].format == s.pictures[0].format);
  };
  for (size_t i = 0; i < a.surfaces.size(); ++i) {
    const Surface& s = a.surfaces[i];
    for (size_t j = 0; j < b.surfaces.size(); ++j) {
      const Surface& t = b.surfaces[j];
      if (used[j] || !alike(s, t) || t.joint != s.joint || t.meshes.size() != s.meshes.size()) continue;
      to[i] = (int)j; used[j] = true;
      break;
    }
  }
  std::map<size_t, std::vector<uint8_t>> theirs;         // b's pictures, read when first asked for
  for (size_t i = 0; i < a.surfaces.size(); ++i) {
    const Surface& s = a.surfaces[i];
    if (to[i] >= 0 || s.kind != Surface::Texture || s.pictures.empty()) continue;
    const std::vector<uint8_t> mine = decode(fa, s.pictures[0], palette_of(s, 0));
    float best = kPaired;
    for (size_t j = 0; j < b.surfaces.size(); ++j) {
      const Surface& t = b.surfaces[j];
      if (used[j] || !alike(s, t)) continue;
      auto it = theirs.find(j);
      if (it == theirs.end()) it = theirs.emplace(j, decode(fb, t.pictures[0], palette_of(t, 0))).first;
      const float like = likeness(mine, it->second, 0.0f);
      if (like > best) { best = like; to[i] = (int)j; }
    }
    if (to[i] >= 0) used[(size_t)to[i]] = true;
  }
  return to;
}

struct Seen {                                           // a unit, and its colour in every vanilla costume
  Material::Unit unit;
  std::vector<float> v;                                 // three a costume
  std::vector<bool> has;
  int label = -1;                                       // kLabels'
  bool main = false;                                    // its surface's largest: what the label was given for
  bool detail = false;                                  // stitches, rivets: the small things drawn on another place (PlaceMap::Spot::detail)
  int material = -1;
};

float colour_apart(const float* a, const float* b) { return unlike(a, b, kLight); }

// How far apart two units are over the costumes both are in: the average, and the worst.
void apart(const Seen& a, const Seen& b, float* mean, float* most, int* both) {
  float sum = 0;
  *most = 0; *both = 0;
  for (size_t k = 0; k < a.has.size(); ++k) {
    if (!a.has[k] || !b.has[k]) continue;
    const float d = colour_apart(&a.v[k * 3], &b.v[k * 3]);
    sum += d; *most = std::max(*most, d); ++*both;
  }
  *mean = *both ? sum / (float)*both : 1e9f;
}

// One is a lighter or darker shade of the other, in every costume both are in: the light on a thing, not another thing.
bool shade(const Seen& a, const Seen& b, float* score, bool skin) {
  float hue = 0, most = 0, light = 0;
  int both = 0;
  bool grey = true;
  for (size_t k = 0; k < a.has.size(); ++k) {
    if (!a.has[k] || !b.has[k]) continue;
    const float *x = &a.v[k * 3], *y = &b.v[k * 3];
    const float d = unlike(x, y, 0);
    hue += d; most = std::max(most, d); light += std::abs(groups::lum(x) - groups::lum(y)); ++both;
    // Two pale ones tinted opposite ways (the warm white of an eye, its grey-blue iris) are not each other's shade.
    {
      const float lx = groups::lum(x), ly = groups::lum(y);
      float dot = 0, nx = 0, ny = 0;
      for (size_t j = 0; j < 3; ++j) { dot += (x[j] - lx) * (y[j] - ly); nx += (x[j] - lx) * (x[j] - lx); ny += (y[j] - ly) * (y[j] - ly); }
      if (nx > 100 && ny > 100 && dot < 0.5f * std::sqrt(nx * ny)) return false;
    }
    const auto strong = [](const float* c) { return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}); };
    grey = grey && std::min(strong(x), strong(y)) < 28;
  }
  if (!both) return false;
  hue /= (float)both; light /= (float)both;
  // Or of one hue outright: the same direction from grey in every costume, about as strong for its light.
  bool angle = light < kShade;
  for (size_t k = 0; k < a.has.size() && angle; ++k) {
    if (!a.has[k] || !b.has[k]) continue;
    const float *x = &a.v[k * 3], *y = &b.v[k * 3], lx = groups::lum(x), ly = groups::lum(y);
    if (std::min(lx, ly) < 20) { angle = std::max(lx, ly) < 45; continue; }   // too dark to have a hue: only with what is as dark
    float dot = 0, nx = 0, ny = 0;
    for (size_t j = 0; j < 3; ++j) { dot += (x[j] - lx) * (y[j] - ly); nx += (x[j] - lx) * (x[j] - lx); ny += (y[j] - ly) * (y[j] - ly); }
    nx = std::sqrt(nx); ny = std::sqrt(ny);
    if (std::min(nx, ny) < 24) { angle = std::max(nx, ny) < 40; continue; }   // one is grey: the other must nearly be
    const float sx = nx / (lx + 40), sy = ny / (ly + 40);
    angle = dot > kOneHue * nx * ny && std::max(sx, sy) < kStrength * std::min(sx, sy);
  }
  if (angle && !skin) { *score = 0.1f * light; return true; }
  *score = hue + 0.1f * light;
  // On skin, as light and of another hue is another thing (a blush): there the hue may only pale as the light goes.
  return hue < (skin ? std::min(kHueSame, kHueNear + kHuePale * light) : kHueSame) && most < kHueMost && light < (grey ? kGreyShade : kShade);
}

bool varies(const Seen& u, int which) {
  for (size_t k = 0; k < u.has.size(); ++k) if (u.has[k] && colour_apart(&u.v[k * 3], &u.v[(size_t)which * 3]) > kVaries) return true;
  return false;
}

// One that the costumes change and one they leave may still be shades of one thing, but only when the one they leave is
// the darker: a shadow moves little. A white trim beside a coat that happens to be white in this costume is not.
bool shadow(const Seen& a, const Seen& b, int which) {
  const bool va = varies(a, which), vb = varies(b, which);
  if (va == vb) return true;
  const Seen &still = va ? b : a, &moving = va ? a : b;
  return groups::lum(&still.v[(size_t)which * 3]) < groups::lum(&moving.v[(size_t)which * 3]) - 15;
}
}  // namespace

const char* stuff_name(Stuff s) {
  static const char* const kNames[] = {"Clothes", "Armor", "Fur", "Skin", "Hair", "Eyes", "Mouth", "Metal", "Gear", "Other"};
  return kNames[(size_t)s];
}

Rgb unit_colour(const Material::Tone& t, const Material::Unit& u, Rgb to) {
  if (u.was == t.colour) return to;
  return Recolour({{t.colour, to}})(u.was);
}

Materials materials_of(int subject, int which, const std::vector<CostumeFile>& costumes) {
  Materials out;
  if (which < 0 || which >= (int)costumes.size() || !costumes[(size_t)which].file || !costumes[(size_t)which].part) return out;
  const DatFile& file = *costumes[(size_t)which].file;
  const Part& part = *costumes[(size_t)which].part;
  const size_t n = costumes.size();
  // Its surfaces in the first costume (the labels are that one's), and in each of the others.
  std::vector<std::vector<int>> in(n);
  for (size_t k = 0; k < n; ++k) if (costumes[k].file && costumes[k].part) in[k] = match(file, part, *costumes[k].file, *costumes[k].part);
  std::vector<int> label(part.surfaces.size(), -1);
  out.names.assign(part.surfaces.size(), std::string());
  for (size_t i = 0; i < part.surfaces.size(); ++i) {
    for (int l = 0; l < kOther && label[i] < 0; ++l)      // its own costume's first
      if (kLabels[l].fighter == subject && kLabels[l].costume == which && kLabels[l].surface == (int)i) label[i] = l;
    if (!in.empty() && !in[0].empty())
      for (int l = 0; l < kOther && label[i] < 0; ++l)
        if (kLabels[l].fighter == subject && kLabels[l].costume < 0 && kLabels[l].surface == in[0][i]) label[i] = l;
    const Surface& s = part.surfaces[i];
    if (label[i] >= 0) out.names[i] = kLabels[label[i]].name;
    else if (!s.shine && s.kind != Surface::Flat) label[i] = kOther;
  }

  // Every unit, with its colour in each costume.
  std::vector<Seen> seen;
  for (size_t i = 0; i < part.surfaces.size(); ++i) {
    const Surface& s = part.surfaces[i];
    if (s.shine || s.kind == Surface::Flat) continue;
    const std::shared_ptr<const PlaceMap> m = s.kind == Surface::Texture ? places_of(file, s) : nullptr;
    const size_t first = seen.size();
    if (m && !m->places.empty()) {
      std::vector<std::vector<uint8_t>> mine;           // its pictures here
      for (size_t q = 0; q < s.pictures.size(); ++q) mine.push_back(decode(file, s.pictures[q], palette_of(s, q)));
      for (size_t q = 0; q < m->places.size(); ++q) {
        Seen u;
        u.unit.surface = (int)i; u.unit.place = (int)q; u.unit.pixels = m->places[q].pixels; u.unit.was = m->places[q].colour;
        u.detail = m->places[q].detail;
        u.v.assign(n * 3, 0); u.has.assign(n, false);
        seen.push_back(std::move(u));
      }
      for (size_t k = 0; k < n; ++k) {
        if (in[k].empty() || in[k][i] < 0) continue;
        const Surface& t = costumes[k].part->surfaces[(size_t)in[k][i]];
        for (size_t q = 0; q < s.pictures.size() && q < t.pictures.size(); ++q) {
          const std::vector<uint8_t> px = k == (size_t)which ? mine[q] : decode(*costumes[k].file, t.pictures[q], palette_of(t, q));
          if (k != (size_t)which && !same_drawing(mine[q], px)) continue;
          std::vector<double> sum(m->places.size() * 3, 0);
          std::vector<int> count(m->places.size(), 0);
          const std::vector<uint8_t>& sheet = m->sheets[q].place;
          for (size_t j = 0; j < sheet.size() && j * 4 < px.size(); ++j) {
            if (sheet[j] >= m->places.size() || px[j * 4 + 3] < 128 || (s.drawn && s.drawn->size() == sheet.size() && !(*s.drawn)[j])) continue;
            for (size_t c = 0; c < 3; ++c) sum[sheet[j] * 3 + c] += px[j * 4 + c];
            ++count[sheet[j]];
          }
          for (size_t p = 0; p < m->places.size(); ++p) {
            Seen& u = seen[first + p];
            if (u.has[k] || count[p] < 2 || m->places[p].picture != (int)q) continue;   // by the picture its spot is in
            for (size_t c = 0; c < 3; ++c) u.v[k * 3 + c] = (float)(sum[p * 3 + c] / count[p]);
            u.has[k] = true;
          }
        }
      }
    } else {
      const std::vector<Rgb> mine = colours_of(file, s);
      int area = 64;
      if (!s.pictures.empty()) area = (int)(s.pictures[0].width * s.pictures[0].height);
      for (size_t q = 0; q < mine.size(); ++q) {
        Seen u;
        u.unit.surface = (int)i; u.unit.colour = (int)q; u.unit.pixels = std::max(1, area / (int)(mine.size() + q)); u.unit.was = mine[q];
        u.v.assign(n * 3, 0); u.has.assign(n, false);
        seen.push_back(std::move(u));
      }
      for (size_t k = 0; k < n; ++k) {
        if (in[k].empty() || in[k][i] < 0) continue;
        const std::vector<Rgb> theirs = k == (size_t)which ? mine : colours_of(*costumes[k].file, costumes[k].part->surfaces[(size_t)in[k][i]]);
        if (theirs.size() != mine.size() || (s.kind == Surface::Texture && k != (size_t)which && mine.size() > 1)) continue;   // their order may be another
        for (size_t q = 0; q < mine.size(); ++q) {
          Seen& u = seen[first + q];
          u.v[k * 3] = theirs[q].r; u.v[k * 3 + 1] = theirs[q].g; u.v[k * 3 + 2] = theirs[q].b;
          u.has[k] = true;
        }
      }
    }
    size_t top = first;
    for (size_t q = first; q < seen.size(); ++q) {
      seen[q].label = label[i];
      if (!seen[q].has[(size_t)which]) { seen[q].has[(size_t)which] = true; seen[q].v[(size_t)which * 3] = seen[q].unit.was.r; seen[q].v[(size_t)which * 3 + 1] = seen[q].unit.was.g; seen[q].v[(size_t)which * 3 + 2] = seen[q].unit.was.b; }
      if (seen[q].unit.pixels > seen[top].unit.pixels) top = q;
    }
    if (seen.size() > first && label[i] >= 0 && !kLabels[(size_t)label[i]].mixed) seen[top].main = true;
  }

  // The materials: one a name.
  std::map<std::string, int> by_name;
  const auto material = [&](int l) {
    const auto it = by_name.find(kLabels[(size_t)l].name);
    if (it != by_name.end()) return it->second;
    Material m;
    m.name = kLabels[(size_t)l].name; m.stuff = kLabels[(size_t)l].stuff;
    out.list.push_back(std::move(m));
    return by_name[kLabels[(size_t)l].name] = (int)out.list.size() - 1;
  };
  for (Seen& u : seen) if (u.main) u.material = material(u.label);
  // The others go where they change alike: to the main unit they are nearest in every costume. What never changes says
  // little (a white is a glove's and an eye's), so such a one goes only to skin or fur, and only from a texture of several
  // things; else it stays with its texture's name.
  for (Seen& u : seen) {
    if (u.main) continue;
    const bool mixed = u.label >= 0 && u.label != kOther && kLabels[(size_t)u.label].mixed, moves = varies(u, which);
    float best = 1e9f, own = 1e9f;
    int to = -1;
    for (const Seen& a : seen) {
      if (!a.main) continue;
      float mean, most;
      int both;
      apart(u, a, &mean, &most, &both);
      if (u.label >= 0 && a.label >= 0 && !std::strcmp(kLabels[(size_t)a.label].name, kLabels[(size_t)u.label].name)) own = std::min(own, mean);
      const Stuff stuff = kLabels[(size_t)a.label].stuff;
      bool fits;
      if (moves && varies(a, which)) fits = both >= 2 && mean < kSame && most < kSameMost;
      else if (moves || varies(a, which)) fits = false;   // one changes and the other never: not one thing
      else fits = mixed && (stuff == Stuff::Skin || stuff == Stuff::Fur) && mean < kSkin;
      if (fits && mean < best) { best = mean; to = a.material; }
    }
    if (to >= 0 && (mixed || u.label < 0 || u.label == kOther || best < own * 0.5f)) u.material = to;
    else if (u.label >= 0) u.material = material(u.label);
  }

  // Each material's tones: units of one colour in every costume.
  for (size_t m = 0; m < out.list.size(); ++m) {
    std::vector<size_t> units;
    for (size_t q = 0; q < seen.size(); ++q) if (seen[q].material == (int)m) units.push_back(q);
    std::stable_sort(units.begin(), units.end(), [&](size_t a, size_t b) { return seen[a].unit.pixels > seen[b].unit.pixels; });
    std::vector<size_t> heads;
    Material& mat = out.list[m];
    // A material's stitching is one tone: the thread of the bib and of the straps, its rivets. So little of a texture is
    // half the cloth around it in every costume, and never the same half: what the costumes make of two threads says
    // less than their being one colour here.
    int all = 0;
    for (size_t q : units) all += seen[q].unit.pixels;
    const auto little = [&](size_t q) { return seen[q].unit.pixels * kLittle < all; };
    std::vector<std::vector<size_t>> small;             // each tone's small units
    const auto one = [&](size_t q, size_t h, float* score) {
      float mean, most;
      int both;
      apart(seen[q], seen[h], &mean, &most, &both);
      *score = mean;
      return (mean < kSame && most < kSameMost && varies(seen[q], which) == varies(seen[h], which)) || (shade(seen[q], seen[h], score, mat.stuff == Stuff::Skin || mat.stuff == Stuff::Other) && shadow(seen[q], seen[h], which));
    };
    for (size_t q : units) {
      int to = -1;
      float best = 1e9f;
      for (size_t t = 0; t < heads.size(); ++t) {
        float mean, most;
        int both;
        apart(seen[q], seen[heads[t]], &mean, &most, &both);
        float score = mean;
        // A shade of it in every costume changes as it does, whatever its own change comes to.
        const bool fits = (mean < kSame && most < kSameMost && varies(seen[q], which) == varies(seen[heads[t]], which)) || (shade(seen[q], seen[heads[t]], &score, mat.stuff == Stuff::Skin || mat.stuff == Stuff::Other) && shadow(seen[q], seen[heads[t]], which));
        if ((fits || heads.size() >= kPlacesMax) && score < best) { best = score; to = (int)t; }
      }
      // What would be a tone of its own may be more of the material's stitching: of a tone a detail began, another
      // detail of about its colour here, or a small thing as near here as any tone's units and not far over the costumes,
      // or a shade of any of that tone's small things (a buckle's dark edge beside its thread).
      if (to < 0 && little(q))
        for (size_t t = 0; t < heads.size(); ++t) {
          const bool thread = seen[heads[t]].detail;
          if (!little(heads[t]) || !(thread || seen[q].detail)) continue;
          float mean, most, score;
          int both;
          apart(seen[q], seen[heads[t]], &mean, &most, &both);
          const float here = colour_apart(&seen[q].v[(size_t)which * 3], &seen[heads[t]].v[(size_t)which * 3]);
          bool fits = thread && seen[q].detail ? here < kThread : here < kSame && mean < kLittleSame && most < kLittleMost;
          score = here;
          if (!fits && thread)
            for (size_t h : small[t]) {
              float other;
              if (one(q, h, &other) && (!fits || kThread + other < score)) { fits = true; score = kThread + other; }
            }
          if (fits && score < best) { best = score; to = (int)t; }
        }
      if (to < 0) {
        Material::Tone t;
        t.colour = seen[q].unit.was;
        t.varies = varies(seen[q], which);
        for (size_t k = 0; k < n; ++k) t.found.push_back(seen[q].has[k]);
        for (size_t k = 0; k < n; ++k) t.vanilla.push_back(seen[q].has[k] ? Rgb{groups::to8(seen[q].v[k * 3]), groups::to8(seen[q].v[k * 3 + 1]), groups::to8(seen[q].v[k * 3 + 2])} : Rgb{});
        heads.push_back(q);
        small.emplace_back();
        mat.tones.push_back(std::move(t));
        to = (int)mat.tones.size() - 1;
      }
      if (little(q)) small[(size_t)to].push_back(q);
      mat.tones[(size_t)to].units.push_back(seen[q].unit);
      mat.tones[(size_t)to].pixels += seen[q].unit.pixels;
    }
    std::stable_sort(mat.tones.begin(), mat.tones.end(), [](const Material::Tone& a, const Material::Tone& b) { return a.pixels > b.pixels; });
    for (const Material::Tone& t : mat.tones) { mat.varies |= t.varies; mat.pixels += t.pixels; }
  }
  out.list.erase(std::remove_if(out.list.begin(), out.list.end(), [](const Material& m) { return m.tones.empty(); }), out.list.end());
  std::stable_sort(out.list.begin(), out.list.end(), [](const Material& a, const Material& b) {
    if ((a.stuff == Stuff::Other) != (b.stuff == Stuff::Other)) return b.stuff == Stuff::Other;   // what is left of the textures of several things: last
    if (a.varies != b.varies) return a.varies;
    if (a.stuff != b.stuff) return a.stuff < b.stuff;
    return a.pixels > b.pixels;
  });
  return out;
}

}  // namespace cosmetics
