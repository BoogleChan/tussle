// The Cosmetics menu (Data > Cosmetics; docs/cosmetics-2026-12-22.md): the skin's subject drawn live (a fighter with
// its animations, its articles, a stage whole or a layer at a time) and seen from any side, and the editor. Its list
// pages are the launcher's own (launcher.cpp, "cosmetics"); this is the preview window beside them, the editor's page
// and the name's keyboard. What a skin is and does to a file: runtime/cosmetics/skin.h.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fighter_model.h"
#include "materials.h"
#include "menu_paint.h"
#include "pictures.h"
#include "portrait_pose.h"
#include "places.h"
#include "skin.h"
#include "stage_model.h"

namespace launcher {

struct Buttons;

class CosmeticsUi {
public:
  explicit CosmeticsUi(FighterFiles files) : files_(std::move(files)) {}

  // ---- the preview window: what it should show (loaded once it has been asked for a moment, and drawn as it turns)
  void want(bool stage, int subject, int costume, const cosmetics::Skin* skin);
  void want_nothing() { wanted_ = false; }
  void turn(const Buttons& in, double dt, bool zoom);      // the C-stick; L and R bring it closer and back
  void draw_window(Canvas& c, const MenuPaint& p, float x0, float y0, float x1, float y1);
  bool showing() const { return shown_ != nullptr; }
  // Away from the Cosmetics pages: its models' memory back.
  void close(Canvas& c);

  // ---- the editor
  void edit(const cosmetics::Skin& skin, bool is_new);
  enum class Done { No, Saved, Dropped };                  // left it: saved, or without saving
  Done update(const Buttons& in, double dt, const std::function<void(int)>& sound);
  void draw_editor(Canvas& c, const MenuPaint& p);
  const cosmetics::Skin& skin() const { return skin_; }
  std::string message() const { return message_; }

  // ---- the name's keyboard
  void type_name(const std::string& name, const char* title = "Skin's name");   // (a song's name too: audio_pages.inc)
  bool typing() const { return typing_; }
  int update_typing(const Buttons& in, const std::function<void(int)>& sound);   // 1 done (typed()), -1 left
  const std::string& typed() const { return typed_; }
  void draw_typing(Canvas& c, const MenuPaint& p) const;

  static int costumes(int character);                      // how many, Mr. Game & Watch's four colours among them
  static std::string costume_name(int character, int costume);
  // The disc's file a fighter's costume or a stage is in, as the game's language has it, read into `out` (empty: none).
  static std::string costume_file(const FighterFiles& files, int character, int costume, std::vector<uint8_t>* out);

private:
  struct Model {                                           // a part's model on show
    HsdModel* model = nullptr;
    std::unique_ptr<HsdModel> own;                         // an article's
    uint32_t base = 0;
    const cosmetics::DatFile* file = nullptr;
    const Archive* archive = nullptr;
    int layer = 0;                                         // a stage's camera layer
    std::string name;
    std::string given;                                     // its name as loaded, for what a stage has beside its layers
    mutable std::vector<std::array<float, 6>> corners;     // each mesh's own box, from and to
  };
  // The skin's stock icon or portrait, in the editor after the parts: split into parts of its own (pictures.h).
  struct Flat {
    cosmetics::Which which = cosmetics::Which::Stock;
    cosmetics::PictureMap map;
    std::vector<cosmetics::PartLook> looks;
    std::vector<std::string> names;                        // its parts': what a labelled icon's show ("Hat"), else the colours they have on the disc
    cosmetics::Vanilla vanilla;                            // the picture in the fighter's every vanilla costume
    std::vector<cosmetics::SkinColour> tones;              // a labelled picture's: the costume's materials by the skin, once they are known
    Texture was, now, mark;                                // as on the disc, by the skin, and the part the cursor is on
    int marked = -1;
    // A portrait posed from the skin's own model (cosmetics/portrait_pose.h): it has no parts of its own to color. The
    // disc's files it is made of (the costume's, the fighter's own; Nana's two after Popo's), read once.
    bool posed = false, stale = true;
    std::vector<std::string> posed_names;
    std::vector<std::vector<uint8_t>> posed_files;
  };
  struct Box { float centre[3] = {0, 0, 0}, radius = 10; };
  struct Shown {
    bool stage = false;
    int subject = 0, costume = 0;
    Box stand;                                             // a fighter's place, standing
    FighterModel fighter;
    StageModel ground;
    std::map<std::string, cosmetics::DatFile> files;
    std::map<std::string, uint32_t> bases;
    Archive effects;                                       // the effect file the fighter shares, whose models are its to color (the Reflector's)
    std::map<std::string, Archive> more;                   // a stage's other files (Pokemon Stadium's transformations)
    std::vector<cosmetics::Part> parts;
    std::vector<Model> models;                             // one a part
    std::vector<std::vector<std::string>> names;           // the parts' surfaces', as the list shows them
    std::vector<std::vector<int>> order;                   // the list's order: the ones in sight first
    std::vector<std::vector<bool>> seen;                   // which meshes the game shows
    std::string key;                                       // the skin on it now (its JSON)
    cosmetics::Materials materials;                        // a fighter's costume as what it is made of (materials.h), once worked out
    int materials_part = -1;                               // the part they are of
  };

  void load(Canvas& c, bool stage, int subject, int costume);
  void put_on(Canvas& c, const cosmetics::Skin* skin);     // every surface, by the skin (null: the disc's own)
  void put_surface(Canvas& c, int part, const cosmetics::Surface& s, const cosmetics::Skin& skin);
  void write(Canvas& c, const std::string& file, const std::vector<cosmetics::Write>& w);
  void name_parts();
  Box box_of(int part, const std::vector<int>& meshes) const;
  Box whole_box() const;
  void draw_subject(Canvas& c, const MenuPaint& p, float x0, float y0, float x1, float y1, int part, const cosmetics::Surface* pick, bool alone);
  void draw_picture(Canvas& c, const MenuPaint& p, float x0, float y0, float x1, float y1);
  void draw_rows(Canvas& c, const MenuPaint& p, float x0, float y0, float x1, float y1);
  void draw_colours(Canvas& c, const MenuPaint& p);
  void draw_levels(Canvas& c, const MenuPaint& p, cosmetics::Rgb v);   // red, green and blue's bars
  void load_flats(Canvas& c);
  void refresh_flats(Canvas& c);
  void pose_portrait(Canvas& c, Flat& f);                 // a posed portrait drawn again from the skin as it is
  std::vector<cosmetics::PartLook> flat_looks(const Flat& f) const;   // by the materials where the picture has them (a labelled icon or portrait)
  void draw_flat(Canvas& c, const MenuPaint& p, float x0, float y0, float x1, float y1);
  void draw_flat_colours(Canvas& c, const MenuPaint& p);
  void update_flat(const Buttons& in, const std::function<void(int)>& sound);
  void set_flat(const cosmetics::PartColour* to);          // the part's under the cursor; null: matched again
  int flat_choice() const;                                 // the skin's colour that part goes with, by its place in flat_order_
  // The editor's rows and what they stand for.
  const cosmetics::Part* part() const { return shown_ && part_ >= 0 && part_ < (int)shown_->parts.size() ? &shown_->parts[(size_t)part_] : nullptr; }
  Flat* flat() { return shown_ && part_ >= (int)shown_->parts.size() && part_ - (int)shown_->parts.size() < (int)flats_.size() ? &flats_[(size_t)part_ - shown_->parts.size()] : nullptr; }
  const Flat* flat() const { return const_cast<CosmeticsUi*>(this)->flat(); }
  bool one_part() const { return shown_ && shown_->parts.size() + flats_.size() == 1; }
  const cosmetics::Surface* surface() const;               // under the cursor; null on "All of it"
  const cosmetics::Surface* surface_row(int row) const;
  int rows() const;
  const std::vector<cosmetics::Change>& found(int part, const cosmetics::Surface* s);   // its colours as the disc has them, by what the skin does now
  cosmetics::Edit* edit_of(int part, const cosmetics::Surface* s, bool make);
  std::vector<cosmetics::Change> colours_now(int part, const cosmetics::Surface* s);
  // A texture's colours are its places' (places.h), each a colour of its own; null: this row's are by colour.
  const cosmetics::PlaceMap* places(int part, const cosmetics::Surface* s);
  std::vector<cosmetics::Change> shades_now(int part, const cosmetics::Surface* s);   // the places' colours, else colours_now
  bool set_place(const cosmetics::Surface* s, int index, cosmetics::Rgb to, bool back = false);   // back: to what it has without a color of its own
  bool set_plain(const cosmetics::Surface* s, int index, cosmetics::Rgb to);
  // A fighter's costume has its materials before its textures in the list (materials.h): a row of them, and its colors.
  void start_materials();                                  // worked out on a thread of their own: every texture is split for them
  void take_materials();
  int mats() const { return shown_ && level_ > 0 && part_ == shown_->materials_part ? (int)shown_->materials.list.size() : 0; }
  const cosmetics::Material* material_row(int row) const { return row >= 1 && row <= mats() ? &shown_->materials.list[(size_t)row - 1] : nullptr; }
  const cosmetics::Material* material() const { return level_ == 0 ? nullptr : material_row(row_); }
  std::vector<cosmetics::Change> tones_now(const cosmetics::Material& m);
  std::vector<cosmetics::Change> row_colours();            // the row's under the cursor: a material's tones, else shades_now
  bool set_tone(const cosmetics::Material& m, int index, cosmetics::Rgb to, bool back = false);
  const cosmetics::Surface* picked();                      // what the view lights up: the surface, or all a material is on
  bool fits() const;                                       // the skin's file, within what one may be
  void blink(Canvas& c);                                   // the place the cursor is on, on the model
  void changed() { dirty_ = true; touched_ = true; flats_old_ = 2; }
  bool set_colour(int index, cosmetics::Rgb to);
  bool reset_row();
  bool can_animate() const;

  FighterFiles files_;
  std::unique_ptr<Shown> shown_;
  Canvas::Mark mark_;
  bool marked_ = false;
  // What the window should show, and since when.
  bool wanted_ = false, want_stage_ = false;
  int want_subject_ = -1, want_costume_ = 0;
  double want_since_ = 0;
  cosmetics::Skin want_skin_;
  bool want_has_skin_ = false;
  std::string want_key_;
  // A skin made on a file from SSBM Nucleus (Skin::source): the costume's file is that one, not the disc's. The files
  // the pages read come through here, so the window, the editor and the posed portrait all show the downloaded model.
  FighterFiles disc_files_;                        // the disc's own, once files_ reads through source_
  std::string source_, source_stem_, loaded_source_;   // the file's SHA-256; "plfxgr"; what the model on show was loaded with
  void set_source(const cosmetics::Skin* skin);
  // The view: turned and tilted by the player, closer or further, on its way to where it wants to be.
  float yaw_ = 0.35f, pitch_ = 0.12f, zoom_ = 1.0f, idle_ = 10.0f;
  Box view_;
  bool view_set_ = false;
  int view_part_ = -1;                 // the part it is on (-1 the whole subject), and since when
  double view_since_ = -10;
  double time_ = 0, last_time_ = 0;
  // The editor.
  cosmetics::Skin skin_, before_;
  bool new_ = false, touched_ = false, dirty_ = false, ask_ = false, ask_yes_ = true;
  int level_ = 0;                      // 0 the parts, 1 a part's pictures and colours, 2 one's colours, 3 red, green, blue
  int part_ = 0, row_ = 0, scroll_ = 0, part_scroll_ = 0, colour_ = 0, channel_ = 0;
  bool alone_ = false;                 // the part by itself, else the whole subject
  int anim_ = 1;
  double anim_since_ = 0;
  int run_ = 0;                        // how long left or right has been held on a value
  double run_time_ = -1;
  std::string message_;
  double message_time_ = -10;
  std::map<std::pair<int, uint32_t>, std::vector<cosmetics::Rgb>> found_;   // a row's colours (part, surface; 0xFFFFFFFF all of it)
  mutable std::vector<cosmetics::Change> scratch_;
  std::map<std::pair<int, uint32_t>, std::shared_ptr<const cosmetics::PlaceMap>> places_;
  Texture place_mark_;                 // the place the cursor is on, over the flat picture
  std::array<int, 4> place_marked_{{-1, -1, -1, -1}};      // the part, surface, picture and place it is of
  std::array<int, 3> blinking_{{-1, -1, -1}};              // the part, surface and place that blink on the model
  std::vector<cosmetics::Write> blink_[2];
  int blink_now_ = 0;
  double blink_since_ = 0;
  struct MaterialsJob { std::vector<cosmetics::DatFile> files; std::vector<std::string> names; int subject = 0, costume = 0; };
  std::future<cosmetics::Materials> materials_job_;
  int materials_for_[2] = {-1, -1};   // the subject and costume the job is for
  bool materials_tried_ = false;
  cosmetics::Surface picked_;
  std::vector<Flat> flats_;
  bool flats_tried_ = false;
  int flats_old_ = 0;                  // 1 the pictures' own colours changed, 2 the skin's too
  std::vector<cosmetics::SkinColour> flat_colours_;        // the skin's
  std::vector<int> flat_order_;                            // the order they are offered in: the ones the skin changes first
  // The keyboard.
  bool typing_ = false;
  std::string typed_, typing_title_ = "Skin's name";
  int key_row_ = 0, key_col_ = 0;
};

}  // namespace launcher
