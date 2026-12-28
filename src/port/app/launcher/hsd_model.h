// Melee's 3D models (HSD joint trees: fighters, stages) drawn by the launcher itself, straight from the
// disc's files: the archive's data goes into guest memory once, and each mesh is drawn with its own
// display list and vertex arrays through the same GX command processor the game feeds, with the joint,
// envelope (skinning) and view matrices worked out here as the game's HSD library does (pobj.c,
// jobj.c). Poses come from outside (animation, hsd_anim.h); a model alone is in its bind pose.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <functional>
#include <vector>

#include "canvas.h"
#include "menu_art.h"

namespace launcher {

struct Mtx34 {
  float m[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
  static Mtx34 srt(const float scale[3], const float rot[3], const float pos[3]);   // HSD_MtxSRT
  Mtx34 operator*(const Mtx34& o) const;
  Mtx34 inverse() const;
  void apply(const float in[3], float out[3]) const;
};

// A light of a scene (HSD_LightDesc): ambient, infinite (from `pos` towards `interest`), point or spot.
struct Light3D {
  int type = 0;                           // 0 ambient, 1 infinite, 2 point, 3 spot
  uint8_t color[4] = {255, 255, 255, 255};
  float pos[3] = {}, interest[3] = {};
  bool diffuse = true, specular = false;  // LOBJ_DIFFUSE, LOBJ_SPECULAR
  bool shadow = false;                    // 0x400: the one the fighters' shadows are cast from
  // A point or spot light's falloff as GX takes it: by the angle (a0-a2) and by the distance (k0-k2).
  float angle[3] = {1, 0, 0}, distance[3] = {1, 0, 0};
};
// A point or spot light's falloff from its HSD_LightDesc (LObjLoad, setup_point_lightobj, setup_spot_lightobj).
void read_light_falloff(const Archive& archive, uint32_t desc, Light3D& light);
// The lights of a scene's data (a SceneDesc root such as "ScItrNormal_scene_data": models, cameras,
// lights, fogs): every light of every light set.
bool load_scene_lights(const Archive& archive, const char* scene_root, std::vector<Light3D>& out);
// The same from a NULL-terminated array of LightList pointers (a stage's map gobj has one at +0x18).
bool load_light_lists(const Archive& archive, uint32_t lists, std::vector<Light3D>& out);

// The same, one HSD_LightDesc and those after it, added to `out`.
void load_light_desc(const Archive& archive, uint32_t desc, std::vector<Light3D>& out);

// A scene's fog (HSD_FogDesc): GX fog type (2 perspective linear...), where it starts and ends
// (view distance), its colour.
struct Fog3D {
  int type = 0;
  float start = 0, end = 0;
  uint8_t color[3] = {0, 0, 0};
};

// A fighter's shadow (lbShadow_8000F38C, HSD_Shadow): its picture (the fighter seen from the light,
// a grey silhouette on white) and the matrix from world space to that picture's coordinates (s, t,
// q: the light's orthographic projection, HSD's makeMatrix). The materials that take shadows
// (RENDER_SHADOW) are multiplied by it after everything else (TObjSetupTevModulateShadow).
struct Shadow3D {
  Texture image;
  Mtx34 project;
  float from[3] = {0, 0, 0};              // where the fighter stands (a stage's rule may ask)
};

// Where 3D lands on the 640x480 picture and how it is seen.
struct View3D {
  float x = 0, y = 0, w = 640, h = 480;   // the viewport (and scissor) on the picture
  Mtx34 view;                             // world -> camera (camera looks down -z)
  float fov_y = 30.0f;                    // degrees
  float aspect = 4.0f / 3.0f;             // of the picture the viewport shows
  float near_z = 1.0f, far_z = 10000.0f;
  // Only part of the camera's view, filling the viewport: the frustum's edges at unit distance
  // (tangents of the angles), instead of fov_y and aspect.
  bool windowed = false;
  float left = -1, right = 1, bottom = -1, top = 1;
  // An orthographic camera instead (HSD_CObj projection 3): these edges in view-space units.
  bool ortho = false;
  // The scene's lights (world space); none: one white light from the upper left and a grey ambient.
  const std::vector<Light3D>* lights = nullptr;
  const Fog3D* fog = nullptr;             // none: no fog
  const std::vector<Shadow3D>* shadows = nullptr;   // cast on the materials that take them
  // Which of a model's meshes to draw (HSD_JObjDispAll's passes, in the order the game takes them): the
  // solid ones, the see-through ones that write depth too, and the see-through ones that don't.
  enum : uint8_t { kSolid = 1, kCutOut = 2, kClear = 4, kEveryPass = 7 };
  uint8_t passes = kEveryPass;
  // A point's or line's width (BP 0x22, in sixths of a pixel) in a viewport smaller than the game's whole picture:
  // they are sized in pixels, not in the world. Never thinned below a pixel, where it would flicker.
  int pixel_width(int sixths) const {
    const int scaled = (int)((float)sixths * h / 480.0f + 0.5f), least = sixths < 6 ? sixths : 6;
    return scaled < least ? least : scaled > 255 ? 255 : scaled;
  }
  // Look from `eye` at `at` (y up), as HSD_CObj does with an eye and an interest.
  static Mtx34 look_at(const float eye[3], const float at[3], float roll = 0.0f);
};


// The frame's 3D state for `v` (between Canvas::begin_3d and end_3d): projection, viewport,
// scissor and fog, as HsdModel::draw sets them.
void setup_view_3d(Canvas& c, const View3D& v);
// The fog registers for `fog` (none: fog off) with near and far planes `n` and `f`.
void set_fog_3d(Canvas& c, const Fog3D* fog, float n, float f);

// A fighter's colour animation as the model shows it (ftmaterial.c's ftMaterial_800BF6BC and
// _800BF534, ftCo_8009F5AC's light): a colour mixed over everything by its alpha, and a light (in
// world space, `light_from` the direction it comes from) that either lights only the alpha, which
// then adds the light's colour (opaque materials), or is one more diffuse light.
struct ColorOverlay3D {
  bool color = false;
  uint8_t rgba[4] = {};
  bool light = false, light_alpha = false;
  uint8_t light_rgba[4] = {};
  float light_from[3] = {0, 0, 1};
};

// A floor line of a stage's collision (coll_data), scaled like the stage: its two ends, and the
// lines joined to it at each end (indices into the same list, -1 none or not a floor).
struct StageFloor { float x0 = 0, y0 = 0, x1 = 0, y1 = 0; int before = -1, after = -1; };

class HsdModel {
public:
  struct Joint {
    uint32_t offset = 0;                  // in the archive
    int parent = -1;
    uint32_t flags = 0;
    float rot[3] = {}, scale[3] = {1, 1, 1}, pos[3] = {};   // bind pose
    bool has_inverse_bind = false;
    Mtx34 inverse_bind;                   // envelopemtx
    Mtx34 world;                          // after compute()
    float scl[3] = {1, 1, 1};             // its scale and its parents' (JObj scl), after compute()
    bool hidden = false;
  };

  // Reads the joint tree under `root` and copies the archive's data into the canvas's guest memory.
  bool load(Canvas& canvas, const Archive& archive, const char* root);
  // The same from a joint at `offset` (a model that is not a root of its archive, such as an article).
  // `shared_base`: the archive is already in guest memory there (another model of it uploaded it).
  bool load_at(Canvas& canvas, const Archive& archive, uint32_t offset, uint32_t shared_base = 0);
  uint32_t base() const { return base_; }
  bool loaded() const { return base_ != 0; }

  std::vector<Joint>& joints() { return joints_; }
  const std::vector<Joint>& joints() const { return joints_; }
  // The pose: every joint's rotation, scale and translation (the bind pose until changed).
  struct Srt { float rot[3], scale[3], pos[3]; };
  std::vector<Srt>& pose() { return pose_; }
  const std::vector<Srt>& pose() const { return pose_; }
  void reset_pose();
  // World matrices from the pose, under `root` (where the model stands).
  void compute(const Mtx34& root = Mtx34());
  // Material animations (a MatAnimJoint tree beside the joints, such as a fighter's costume
  // "_matanim_joint") at `frame`: each animated texture shows the image (and palette) the animation
  // has there, and each material its animated colours and alpha (an effect's fade). Fighters start
  // at frame 0 (ftAnim_80070308), their eyes and mouths among them.
  // `loop`: every animation looped, whatever its AObj says (a stage's loop flag); `first_joint`,
  // `siblings` and `below` as apply_anim_joint's.
  void apply_texture_animation(const Archive& archive, uint32_t matanim_joint, float frame, bool loop = false, size_t first_joint = 0,
                               bool siblings = true, bool below = true);
  // Shape animations (a ShapeAnimJoint tree beside the joints: a DynamicModelDesc's shapeanims) at
  // `frame`: each morphing mesh (POBJ_SHAPEANIM) takes the blend its track has there, and its
  // positions and normals are blended again (pobj.c drawShapeAnim). Without one, such meshes show
  // their first shape (the blend starts at 0). Tournament mode's tiled sphere is made this way.
  void apply_shape_animation(Canvas& canvas, const Archive& archive, uint32_t shapeanim_joint, float frame);
  // One TexAnim (HSD_TexAnim, as HSD_TObjAddAnimAll takes it) on the textures of joint `joint`'s
  // first mesh, at `frame` (HSD_TObjReqAnimAll with the rate at 0: the HUD's digits and icons).
  bool apply_tex_anim(const Archive& archive, uint32_t texanim, int joint, float frame);
  // One texture's animation alone: the `index`-th texture counting through the meshes in tree order
  // and each material's textures in order (ftParts_80075240), at `frame`, from the MatAnimJoint tree
  // beside the joints (as apply_texture_animation reads it). False when it has none.
  bool apply_texture_animation_of(const Archive& archive, uint32_t matanim_joint, int index, float frame);
  // The same, with joint `pinned` placed at `world` (its children follow): a joint held by a
  // constraint to another model's (HSD's position and orientation constraints, RObj types 1 and 4).
  void compute_pinned(const Mtx34& root, int pinned, const Mtx34& world);
  // Joint `j` and everything under it again, its parent as it is.
  void compute_below(int j);
  Mtx34 local_matrix(size_t i);   // joint i under its parent; its parent's scl first
  // Draws every visible mesh: opaque first, then cut-out, then translucent (HSD's three passes).
  void draw(Canvas& canvas, const View3D& view) const;
  // Drawn for a picture that is lit afterwards (portrait_studio.h), until set back to 0. 1: its own colours with no
  // light on them and no highlight. 2: the light alone, on everything as if white, untextured and solid. 3: white where
  // the material takes light, black where it doesn't.
  void set_studio_pass(int pass) const { studio_ = pass; }
  // Meshes (DObjs) in tree order; a fighter hides its low-detail and alternate parts.
  int mesh_count() const { return (int)dobjs_.size(); }
  // Mesh `index`'s joint and how many polygon lists it has (the Cosmetics menu's camera).
  int mesh_joint(int index) const { return index >= 0 && index < (int)dobjs_.size() ? dobjs_[(size_t)index].joint : -1; }
  int mesh_parts(int index) const { return index >= 0 && index < (int)dobjs_.size() ? (int)dobjs_[(size_t)index].pobjs.size() : 0; }
  // The joints a mesh that bends follows (none: it is fixed to its own).
  std::vector<int> mesh_bones(int index) const {
    std::vector<int> out;
    if (mesh_parts(index)) for (const PObj& p : dobjs_[(size_t)index].pobjs) for (const Envelope& e : p.envelopes) for (const auto& j : e.parts) if (j.first >= 0) out.push_back(j.first);
    return out;
  }
  // The ambient and diffuse colours (RGBA each) of every material whose HSD_Material is at `at` in the archive.
  // The konstant and the first register (RGBA each) of every texture whose own TEV stage holds them at `at` in the
  // archive (HSD_TObjTev +0x10): an effect's colours (Fire Fox's fire).
  void set_tev_colours(uint32_t at, const uint8_t colours[8]) {
    for (auto& d : dobjs_) for (auto& t : d.material.textures) if (t.tev.on && t.tev.at + 0x10 == at && at) { std::memcpy(t.tev.konst, colours, 4); std::memcpy(t.tev.tev0, colours + 4, 4); }
  }
  void set_material_colours(uint32_t at, const uint8_t colours[8]) {
    for (auto& d : dobjs_) if (d.material.colours == at && at) { std::memcpy(d.material.ambient, colours, 4); std::memcpy(d.material.diffuse, colours + 4, 4); }
  }
  // One colour (RGB) of the materials whose HSD_Material holds byte `at` of the archive: its ambient (the material's
  // first bytes), diffuse (four on) or specular (eight on).
  void set_material_rgb(uint32_t at, const uint8_t rgb[3]) {
    for (auto& d : dobjs_) {
      if (!d.material.colours || at < d.material.colours) continue;
      const uint32_t k = at - d.material.colours;
      if (k == 0 || k == 4 || k == 8) std::memcpy(k == 0 ? d.material.ambient : k == 4 ? d.material.diffuse : d.material.specular, rgb, 3);
    }
  }
  void set_mesh_visible(int index, bool visible) { if (index >= 0 && index < (int)dobjs_.size()) dobjs_[(size_t)index].visible = visible; }
  // Every mesh's visibility, to put back after drawing with others (a fighter's shadow).
  std::vector<bool> mesh_visibility() const { std::vector<bool> v; for (const DObj& d : dobjs_) v.push_back(d.visible); return v; }
  void set_mesh_visibility(const std::vector<bool>& v) { for (size_t i = 0; i < dobjs_.size() && i < v.size(); ++i) dobjs_[i].visible = v[i]; }
  // Drawn mirrored left to right (the versus screen's right-hand side): the root matrix flips x and
  // the faces' winding is turned round for culling.
  void set_mirrored(bool on) { mirrored_ = on; }
  // Every material drawn whatever is in front of it (lb_80011C18 with RENDER_ZMODE_ALWAYS: efLib_Create does
  // this for the effects marked so, the shield and the Reflector among them).
  void draw_over_all() { for (auto& d : dobjs_) d.material.render_mode |= 1u << 27; }
  // Drawn over everything already on the picture, in the order drawn (no depth test): a model of
  // its own camera's that the game draws after the match's (the HUD).
  void set_overlay(bool on) { overlay_ = on; }
  // With set_overlay: every mesh in the tree's order, translucent ones among the others (a menu's
  // flat parts, laid over each other as their tree lists them), instead of opaque ones first.
  void set_tree_order(bool on) { tree_order_ = on; }
  // What the model draws times this colour and alpha, each 0 to 2 (null: as it is). For materials
  // without a specular colour (it takes their konstant).
  void set_tint(const float* rgba) { tinted_ = rgba != nullptr; for (int k = 0; k < 4; ++k) tint_[k] = rgba ? rgba[k] : 1.0f; }
  // The `nth` mesh (DObj) of joint `joint`, as set_mesh_visible counts them; -1 none.
  int mesh_of(int joint, int nth) const;
  // The picture mesh `mesh`'s texture `tobj` shows now (its animation's last), for Canvas::image.
  Texture mesh_texture(int mesh, int tobj = 0) const;
  // Part `pobj` of mesh `mesh`: its position array as the disc has it (one entry per index its display
  // list uses), and other positions in its place: big-endian f32 xyz in guest memory (upload_positions;
  // 0: the disc's own again). A menu plate made wider keeps its corners' vertices apart this way.
  std::vector<std::array<float, 3>> mesh_positions(const Archive& archive, int mesh, int pobj = 0) const;
  static uint32_t upload_positions(Canvas& canvas, const std::vector<std::array<float, 3>>& positions);
  void set_mesh_positions(int mesh, int pobj, uint32_t at);
  // Mesh `nth` of the joint a MatAnimJoint goes with: its material's own tracks alone (colours, alpha)
  // at `frame`, its texture's left where they are.
  void apply_material_colours(const Archive& archive, uint32_t matanim_joint, int joint, int nth, float frame);
  // A colour animation over the model (none: null).
  void set_color_overlay(const ColorOverlay3D* o) { coloverlay_ = o ? *o : ColorOverlay3D{}; }
  const ColorOverlay3D& color_overlay() const { return coloverlay_; }
  // The passes of a model with an outline (Mr. Game & Watch and his items: ftDrawCommon_80080E18, ftMaterial_800BF6BC):
  // the outline in one colour mixed in by its alpha and without writing depth; the body as ever; the outline's
  // shape again into the depth alone.
  enum class Layer : uint8_t { Body, Outline, OutlineDepth };
  void set_layer(Layer layer, const uint8_t* rgba = nullptr) { layer_ = layer; if (rgba) std::memcpy(layer_rgba_, rgba, 4); }
  // Every material's diffuse colour (ftMaterial_800BFB4C, it_80278574).
  void set_diffuse(const uint8_t rgba[4]) { for (auto& d : dobjs_) std::memcpy(d.material.diffuse, rgba, sizeof d.material.diffuse); }
  // A texture shown in place of one of the model's (tobj `tobj` of joint `joint`'s first material
  // that has it): the image an HSD_TObj's imagedesc is pointed at (Pokemon Stadium's screen).
  bool set_texture_image(int joint, int tobj, const Texture& image);
  // A picture projected onto the model from the world (Fountain of Dreams' reflection on its pool,
  // grIzumi_801CBE64): every texture whose texels are at `image_at` in the archive shows `image`,
  // clamped, at the coordinates set_texture_projection's matrix gives a point of the world
  // (projective: divided by its third row), multiplying what the material draws
  // (TEX_COORD_SHADOW, TEX_LIGHTMAP_SHADOW). How many it found.
  int set_projected_texture(uint32_t image_at, const Texture& image);
  void set_texture_projection(const Mtx34& world_to_texture) { projection_ = world_to_texture; }
  // Render mode flags of joint `joint`'s first textured material set and cleared, and its diffuse
  // colour (HSD_MObjSetFlags / ClearFlags / SetDiffuseColor); null keeps the colour.
  bool set_material_mode(int joint, uint32_t set, uint32_t clear, const uint8_t* diffuse);
  // The diffuse colour of the `nth` mesh of joint `joint` (HSD_MObjSetDiffuseColor on its mobj),
  // textured or not. False if it has none.
  bool set_mesh_diffuse(int joint, int nth, const uint8_t rgb[3]);
  // efLib_SetTevKonstColor and the like: the TEV colours of texture `tobj` of the first mesh of
  // `joint` (a null pointer or a negative alpha leaves that one as it is). False if it has none.
  bool set_texture_tev(int joint, int tobj, const uint8_t* konst_rgb, const uint8_t* tev0_rgb, int konst_alpha);
  // The materials (by their MObjDesc's offset in the archive) that take the fighters' shadows
  // (map_head +0x28: grDatFiles' RENDER_SHADOW). Returns how many meshes took it.
  // Which shadows fall on what hangs from a joint (grDisplay_801C5B90, the stage's on_check_shadow_render):
  // given where the fighter stands. None: all of them.
  using ShadowRule = std::function<bool(const float fighter[3], int joint)>;
  void set_shadow_rule(ShadowRule rule) { shadow_rule_ = std::move(rule); }
  // Material flags set and cleared on everything under `joint` (grMaterial_801C8858, _801C8A04).
  void set_material_flags(int joint, uint32_t set, uint32_t clear);
  int set_shadow_receivers(const std::vector<uint32_t>& mobj_descs);
  // The model as a shadow's picture sees it (HSD_ShadowStartRender: HSD_JObjDispAll with
  // RENDER_SHADOW skips the materials): its opaque and texture-edged meshes flat in `grey`, unlit,
  // untextured, over what is there.
  void draw_silhouette(Canvas& c, const View3D& v, uint8_t grey) const;
  // Bounds of the bind pose's joints (for framing a camera).
  void bounds(float lo[3], float hi[3]) const;

private:
  struct Attr { uint32_t attr = 0, type = 0, count = 0, comp = 0, frac = 0, stride = 0, data = 0; bool has_data = false; };
  struct Envelope { std::vector<std::pair<int, float>> parts; };
  struct PObj {
    uint16_t flags = 0;
    uint32_t list = 0, list_size = 0;     // display list (archive offset, bytes)
    std::vector<Attr> attrs;
    int joint = -1;                       // SKIN with a joint: the shared-vertex second matrix
    std::vector<Envelope> envelopes;
    // POBJ_SHAPEANIM: its HSD_ShapeSetDesc (archive offset); the blend (AVERAGE: one value; ADDITIVE:
    // one per shape); the blended positions and normals as big-endian f32 xyz in guest memory, which
    // the display list's position and normal indices read in place of the mesh's own arrays.
    uint32_t shape = 0, shape_pos = 0, shape_nrm = 0;
    std::vector<float> shape_blend;
  };
  void blend_shape(Canvas& canvas, const Archive& archive, PObj& p);
  struct TObj {
    uint32_t texmap = 0, source = 0, flags = 0, wrap_s = 0, wrap_t = 0, repeat_s = 1, repeat_t = 1;
    float scale[3] = {1, 1, 1}, rot[3] = {}, trans[3] = {};
    float blending = 1;
    // HSD_TObjTev: a TEV stage of the texture's own before its colour map (tobj.c's
    // MakeColorGenTExp): its inputs, operation, and the konstant and two registers it reads.
    struct Tev {
      bool on = false;
      uint8_t color_op = 0, alpha_op = 0, color_bias = 0, alpha_bias = 0, color_scale = 0, alpha_scale = 0, color_clamp = 1, alpha_clamp = 1;
      uint8_t color_in[4] = {15, 15, 15, 15}, alpha_in[4] = {7, 7, 7, 7};
      uint8_t konst[4] = {}, tev0[4] = {}, tev1[4] = {};
      uint32_t active = 0;
      uint32_t at = 0;                    // where it is in the archive
    } tev;
    uint32_t image = 0, width = 0, height = 0, format = 0, tlut = 0, tlut_format = 0, tlut_entries = 0;
    uint32_t min_filter = 1, mag_filter = 1;
    bool absolute = false;   // `image` is a guest address of its own (set_texture_image), not in the archive
    bool projected = false;  // set_projected_texture's: from the world through set_texture_projection's matrix
    uint32_t built_flags = 0;   // a projected one's flags as the material's stages were built, before it was made one
  };
  struct MObj {
    uint32_t desc = 0;   // its MObjDesc in the archive
    uint32_t colours = 0;   // its HSD_Material there
    uint32_t render_mode = 0;
    uint8_t ambient[4] = {128, 128, 128, 255}, diffuse[4] = {255, 255, 255, 255}, specular[4] = {255, 255, 255, 255};
    float alpha = 1, shininess = 50;
    std::vector<TObj> textures;
    bool has_pe = false;
    uint8_t pe_flags = 0, alpha_ref0 = 0, alpha_ref1 = 0, dst_alpha = 0, blend_type = 0, src_factor = 0, dst_factor = 0, logic_op = 0,
            z_comp = 0, alpha_comp0 = 0, alpha_op = 0, alpha_comp1 = 0;
  };
  struct DObj {
    int joint = -1;
    MObj material;
    std::vector<PObj> pobjs;
    bool visible = true;
    uint8_t pass = 1;                 // View3D's kSolid.. bit: set as it is read, kept if the material changes
  };

  void read_joint(const Archive& a, uint32_t at, int parent);
  void read_dobj(const Archive& a, uint32_t at, int joint);
  int joint_at(uint32_t offset) const;
  int skeleton_of(int joint) const;
  // The lights of one draw, in view space: up to four (each also a specular light when it says so).
  struct Lighting {
    uint8_t ambient[4] = {191, 191, 191, 255};
    struct Light { uint8_t color[4] = {255, 255, 255, 255}; float vec[3] = {}, pos[3] = {}; bool specular = false, is_near = false; float angle[3] = {1, 0, 0}, distance[3] = {1, 0, 0}; } lights[4];
    int diffuse_count = 0;
    bool falloff = false;       // a point or spot light is among them: the diffuse channel's attenuation is on
    bool alpha_light = false;   // the colour animation's light on alpha (view space travel, colour)
    float alpha_vec[3] = {}, alpha_pos[3] = {};
  };
  void draw_dobj(Canvas& c, const View3D& v, const DObj& d, const Lighting& lighting) const;
  void apply_matanim_colours(const Archive& a, uint32_t matanim, MObj& m, float frame, bool loop);
  void apply_texanim(const Archive& a, uint32_t texanim, MObj& m, float frame, int only = -1, bool force_loop = false);

  uint32_t base_ = 0;                     // guest physical address of the archive's data
  bool mirrored_ = false;
  Mtx34 projection_;   // set_texture_projection
  ShadowRule shadow_rule_;
  bool overlay_ = false, tree_order_ = false, tinted_ = false;
  Layer layer_ = Layer::Body;
  uint8_t layer_rgba_[4] = {};
  float tint_[4] = {1, 1, 1, 1};
  ColorOverlay3D coloverlay_;
  mutable int silhouette_ = -1;   // draw_silhouette's grey while it draws, else -1
  mutable int studio_ = 0;                // a picture lit afterwards (set_studio_pass)
  std::vector<Joint> joints_;
  std::vector<Srt> pose_;
  std::vector<DObj> dobjs_;
};

}  // namespace launcher
