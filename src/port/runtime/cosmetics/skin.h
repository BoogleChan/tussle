// Cosmetics, module skin: a player's own skin for a costume or a stage, as colours only (docs/cosmetics-2026-12-22.md).
//
// A skin never carries anything of the game's. It says "this colour becomes that one", per picture or for a whole
// part, over one of the disc's own files. Applying it writes new bytes over the file's own, in place: the texels of its
// pictures, its palettes, its material and vertex colours. Nothing else of the file changes (no joint, no size, no
// pointer), so the costume's skeleton, and with it its hurtboxes and ECB, stays the vanilla costume's.
//
// Everything here is plain computation on a file's bytes (no canvas, no game, no disc): the menu, both engines, the
// lobby and the offline test (tests/cosmetics) use it.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace cosmetics {

struct Rgb {
  uint8_t r = 0, g = 0, b = 0;
  bool operator==(const Rgb& o) const { return r == o.r && g == o.g && b == o.b; }
  bool operator!=(const Rgb& o) const { return !(*this == o); }
};

// An HSD archive's bytes as they are on the disc. Every read is checked against its size.
class DatFile {
public:
  bool load(std::vector<uint8_t> bytes);
  bool root(const std::string& name, uint32_t* at) const;
  bool pointer(uint32_t at, uint32_t* out) const;   // the word at `at` is a relocated pointer
  uint32_t u32(uint32_t at) const { return at + 4 <= size_ && at < size_ ? (uint32_t)d(at)[0] << 24 | (uint32_t)d(at)[1] << 16 | (uint32_t)d(at)[2] << 8 | d(at)[3] : 0; }
  uint16_t u16(uint32_t at) const { return at + 2 <= size_ && at < size_ ? (uint16_t)(d(at)[0] << 8 | d(at)[1]) : 0; }
  const uint8_t* bytes(uint32_t at, uint32_t n) const { return n <= size_ && at <= size_ - n ? d(at) : nullptr; }
  uint32_t size() const { return size_; }           // of its data (what the offsets are into)
  const std::vector<std::pair<std::string, uint32_t>>& roots() const { return roots_; }
  const std::vector<uint32_t>& pointers() const { return relocations_; }   // where its data holds one, in order

private:
  const uint8_t* d(uint32_t at) const { return file_.data() + 0x20 + at; }
  std::vector<uint8_t> file_;
  uint32_t size_ = 0;
  std::vector<uint32_t> relocations_;
  std::vector<std::pair<std::string, uint32_t>> roots_;
};

struct Picture { uint32_t at = 0, width = 0, height = 0, format = 0, bytes = 0; };
struct Palette { uint32_t at = 0, format = 0, entries = 0; };

// One thing that takes colours: what the editor lists and an edit names (by `at`, its place in the file).
struct Surface {
  enum Kind : uint8_t {
    Texture,    // pictures with colours of their own, or indices into palettes (all the ones it is animated through)
    Material,   // an HSD_Material's ambient and diffuse colours: a mesh without a coloured texture
    Vertex,     // a mesh's vertex colours, the same
    Flat,       // one RGBA colour (Mr. Game & Watch's, his outline's)
    Keys,       // a colour an animation moves through (a sky that darkens, a stage's lights): its keys, in the tracks' own bytes
  };
  Kind kind = Texture;
  uint32_t at = 0;                    // the first palette's place (indexed pictures), else the first picture's, the material's...
  std::vector<Picture> pictures;      // Texture: every one it shows. Material, Vertex: the grey picture it colours, if any
  std::vector<Palette> palettes;
  uint32_t component = 0, stride = 0, count = 0;   // Vertex: GX_VA_CLR0's format, how far apart, how many
  std::vector<uint32_t> keys[3];      // Keys: where each track's keys are: red's, green's and blue's
  uint8_t key_form[3] = {0, 0, 0};    // and how each track writes a value (HSD_FObjDesc's frac_value)
  std::vector<uint32_t> key_time[3];  // and the frame each key is at (a track has its own keys: the three need not be as many)
  std::vector<uint32_t> spots;        // Vertex: where each colour is, when the mesh's draws hold them themselves (a laser's) and no list does
  std::vector<int> meshes;            // the model's meshes that show it (HsdModel's order)
  int joint = 0;                      // the joint its meshes follow the most (the skinned ones by their weights)
  uint32_t flags = 0;                 // Texture: its first use's HSD_TObj flags (what it lights: 0x10 diffuse, 0x20 specular)
  bool by_colour = false;             // Texture: it can't be recoloured by places (places.h): another surface has its pictures too
  bool shine = false;                 // a grey picture that only lights the mesh (its gloss): not part of a whole edit
  // Texture: which texels of its first picture its meshes show (1), from their texture coordinates; null: all of them, or
  // not known. What no mesh shows is nothing drawn: no place of its own (places.h).
  std::shared_ptr<const std::vector<uint8_t>> drawn;
  // Colours of its meshes' HSD_Materials that tint what the surface shows (each three bytes, by its place in the file): the
  // highlight's (specular, lit with RENDER_SPECULAR: a purple coat's is a dark purple), and under a picture a strong
  // ambient or diffuse (Sheik's hair is lit warm). They go where the surface's colour goes.
  std::vector<uint32_t> tints;
};

// A part of a skin's subject: a costume, an article, one of a stage's layers. The editor lists parts, then surfaces.
struct Part {
  enum Kind : uint8_t { Costume, Headgear, Article, Layer };
  Kind kind = Costume;
  std::string file;                   // which of the subject's files
  uint32_t joint = 0;                 // the model's root joint in it
  int index = 0;                      // the article's place in the fighter's list, or the stage's map group
  std::vector<Surface> surfaces;
};

// The parts of each kind of file. `joint` offsets are what the launcher's HsdModel::load_at takes.
std::vector<Part> scan_costume(const DatFile& f, const std::string& file);   // and Jigglypuff's headgear, a model of its own there
// A fighter's own data (Pl<xx>.dat): its articles; and Mr. Game & Watch's colours for `costume` (kind 24), as Costume.
std::vector<Part> scan_fighter(const DatFile& f, const std::string& file, int internal_kind, int costume);
// A stage's layers by its map's groups (index: the group; -1 Fountain of Dreams' stars), then what its code reaches for
// beside them: a model no group has (index kStageModel and down, one each), and the pictures no model wears, which the
// code puts on by name or through an animation's list (index kStagePictures; no joint: nothing to draw them on).
constexpr int kStageModel = -100, kStagePictures = -2, kStageFog = -3, kStageLights = -4, kStageFighterLights = -5;   // (the last: "map_plit", the lights on the fighters, and on a stage's groups that have no lights of their own)   // (the fog: its color, one a group that has one; the lights on the stage: each one's color, and its keys where its
                                                                                 // color changes; neither has a joint)
std::vector<Part> scan_stage(const DatFile& f, const std::string& file);
// The effects that are a fighter's own to colour: models of an effect file (Ef<xx>Data.dat) that fighters share, so each
// skin keeps its colours for them and a match gives each wearer a copy of the file (match.h's effect_copy). Fox's and
// Falco's Reflector: held, its start, a reflect. Null: the fighter has none.
const char* effect_file(int subject);
// Their parts, as Article with `index` 100 and up (the editor's names for them). Empty for a file with none.
std::vector<Part> scan_effects(const DatFile& f, const std::string& file);
// The other files of a stage, each with a name for it (Pokemon Stadium's transformations).
struct StageFile { const char* file; const char* name; };
std::vector<StageFile> stage_more_files(const std::string& file);

// A change of colours: source to target, for every colour the editor found (unchanged ones too: they keep their own
// share of the picture, so an old skin looks the same whatever later versions find).
struct Change { Rgb from, to; };
// A place of a texture with a colour of its own (places.h), named by a pixel in it.
struct Place {
  int picture = 0, x = 0, y = 0;      // which of the surface's pictures, and where in it
  Rgb to;
};
struct Edit {
  std::string file;
  uint32_t part = 0;                  // the part's joint
  bool whole = false;                 // every surface of the part that has no edit of its own
  uint32_t at = 0;                    // else the surface's
  std::vector<Change> colours;        // none: as its part's whole edit has it
  std::vector<Place> places;          // over those
  bool changes() const { if (!places.empty()) return true; for (const Change& c : colours) if (c.from != c.to) return true; return false; }
};

// A colour for a part of the skin's stock icon or portrait (pictures.h), when the player has given it one.
struct PartColour {
  bool portrait = false;              // else the stock icon's
  int x = 0, y = 0;                   // a pixel of the part
  bool like = false;                  // it goes with one of the costume's colours: `colour` is that one, as on the disc
  Rgb colour;                         // else this colour
};

constexpr int kSlots = 16;            // costumes a player can add to a fighter

struct Skin {
  std::string id;                     // random, for naming it (active skins, the lobby)
  std::string name;
  bool stage = false;
  int subject = 0;                    // the external character id (26 Nana), or Slippi's stage id
  int costume = 0;                    // the vanilla costume it is made on
  int slot = 0;                       // 0: worn in that costume's place. 1 to kSlots: a costume of its own, after the vanilla ones
  // Made on a costume file from SSBM Nucleus (downloads.h) rather than on the disc's own: that file's SHA-256, and the
  // site's ids of it and of its mod, by which another player's game fetches the same file. A costume with a slot of its
  // own (`costume` is then the disc's costume the file was made on, and the edits are that file's), or a stage's skin
  // (the look of the stage's parts is the file's: file_check.h's stage).
  struct Source { std::string sha256; int64_t id = 0, mod = 0; };
  Source source;
  std::vector<Edit> edits;
  std::vector<PartColour> pictures;
  const Edit* find(const std::string& file, uint32_t part, bool whole, uint32_t at) const;
  Edit* find(const std::string& file, uint32_t part, bool whole, uint32_t at);
  bool changes(const std::string& file) const;   // it recolours something in that file
};

// The disc's name for a costume's file ("PlFxNr.dat"; subject: a Skin's, a fighter's), empty when there is none; how many a
// fighter has; whose a file is ("PlFxNr.dat", "PlFx.dat": 2), -1 nobody's.
std::string costume_file(int subject, int costume);
int costumes_of(int subject);
int subject_of(const std::string& file);
// What gives a costume another one's skeleton: every joint that is placed, turned or sized differently, as in `from` (two
// costumes play the same then). False when the two haven't the same joints (no vanilla fighter's have not).
struct Write;
bool skeleton_of(const DatFile& from, const DatFile& to, std::vector<Write>& out);

constexpr int kColours = 6;
// The main colours of a surface, or of several together: up to kColours, the one that covers the most first.
std::vector<Rgb> colours_of(const DatFile& f, const Surface& s);
std::vector<Rgb> colours_of(const DatFile& f, const std::vector<Surface>& s);

// One colour through a change of colours: each source takes its share of `p` by how near it is, and p's shade of that
// source becomes the same shade of its target. With nothing changed every colour is itself.
class Recolour {
public:
  explicit Recolour(const std::vector<Change>& colours);
  bool idle() const { return idle_; }
  Rgb operator()(Rgb p) const;
  uint16_t rgb565(uint16_t v);                     // the same, remembered for each value

private:
  struct Source { float from[3], to[3], lum; bool same; };
  std::vector<Source> sources_;
  bool idle_ = true;
  std::vector<uint32_t> seen_;
};

void recolour_block(uint8_t* b, Recolour& rc);     // eight bytes of CMPR: its two ends recoloured, its indices kept

// New bytes for part of a file's data.
struct Write { uint32_t at = 0; std::vector<uint8_t> bytes; };
// One surface's bytes with a change of colours (none, or an idle one: as they are on the disc).
void surface_bytes(const DatFile& f, const Surface& s, const std::vector<Change>* colours, std::vector<Write>& out, const std::vector<Place>* places = nullptr);
// A stage's plain colours follow its pictures: a mesh coloured by its own colours or its material's (Pokemon Stadium's
// platforms, green as its field's grass picture is) that the skin doesn't change itself takes the change the skin makes
// to a picture of the same part, where one of that picture's colours is of its hue; lighter or darker as it was. Empty:
// nothing to follow. (Fighters' parts don't: their materials say what goes with what.)
std::vector<Change> followed(const DatFile& f, const Skin& skin, const Part& part, const Surface& s);
// The edit a surface goes by: its own, else its part's whole one, else none.
const std::vector<Change>* edit_for(const Skin& skin, const Part& part, const Surface& s);
const std::vector<Place>* places_for(const Skin& skin, const Part& part, const Surface& s);   // null: none
// Every colour of the file, by the skin (null: the disc's own back). A surface two parts share goes by the first with
// an edit for it.
std::vector<Write> file_bytes(const DatFile& f, const std::vector<Part>& parts, const Skin* skin);

uint32_t picture_bytes(uint32_t width, uint32_t height, uint32_t format);   // one level's
// A picture's texels as RGBA, for looking at one (the test, a picture file).
std::vector<uint8_t> decode(const DatFile& f, const Picture& p, const Palette* pal);

// ---- saved form (JSON; format 3 when it has places, 2 with a slot of its own or picture colours, else 1). from_json checks everything: what comes from another player is only colours.
constexpr int kFormat = 4;   // 4: made on a downloaded file (Skin::source)
constexpr size_t kNameMax = 20, kEditsMax = 512, kPicturesMax = 64, kPlacesMax = 16, kSkinBytesMax = 64 * 1024;
std::string to_json(const Skin& s, bool pretty = false);
bool from_json(const std::string& text, Skin& out);
std::string hex(Rgb c);

}  // namespace cosmetics
