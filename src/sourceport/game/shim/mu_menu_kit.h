/* What the port's pages in Melee's own menus draw with (Options > Sound, Video, Controllers): the screens' block letters, the
 * glowing words at a box's side, the text font, flat pictures and shapes, and models off the disc. All in the scene's
 * units, in the menu's own camera. SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef MU_MENU_KIT_H
#define MU_MENU_KIT_H
#include <Runtime/platform.h>
#include <dolphin/mtx.h>
struct HSD_JObj;
struct HSD_TObj;
struct HSD_ImageDesc;

#define MK_MODEL(name) { name "_joint", name "_animjoint", name "_matanim_joint", name "_shapeanim_joint" }

int mk_letters(void);      /* before anything below: 0 when this disc's pictures aren't the ones expected */

/* models */
struct HSD_JObj* mk_load(const char* const names[4]);      /* a copy with its animations; HSD_JObjRemoveAll ends it */
struct HSD_JObj* mk_joint(struct HSD_JObj* root, int i);
struct HSD_TObj* mk_tobj_of(struct HSD_JObj* root, int i, int mesh);
const struct HSD_ImageDesc* mk_image_of(struct HSD_JObj* root, int i, int mesh);
void mk_pose(struct HSD_JObj* j, f32 frame);
void mk_show(struct HSD_JObj* j, f32 dx, f32 dy);          /* from this joint down, as it stands, moved */

/* flat drawing. MK_PICTURES: a picture times the colour; MK_LETTERS: the colour, as solid as the picture is bright;
 * MK_SHAPES: a colour at each corner. mk_models() goes back to the game's own drawing: call it when done. */
enum { MK_MODELS, MK_PICTURES, MK_SHAPES, MK_LETTERS };
void mk_start(void);       /* at the head of a draw callback */
void mk_models(void);
void mk_shifted(Mtx m, f32 dx, f32 dy);
void mk_flat(int how, f32 dy);
void mk_color(int r, int g, int b);
void mk_color4(int r, int g, int b, int a);
void mk_texture(const void* px, int w, int h, int format);
void mk_image(const struct HSD_ImageDesc* d);
void mk_quad(f32 x0, f32 y0, f32 x1, f32 y1, f32 z, f32 u0, f32 v0, f32 u1, f32 v1);   /* y0 is the top */

/* words */
const struct HSD_ImageDesc* mk_side(const char* word, int w);   /* kept by the pointer: pass the same one each time */
f32 mk_block_width(const char* s);                              /* on letters 16 high */
void mk_block_word(const char* s, f32 x, f32 y, f32 z, f32 h, f32 max, int right);
void mk_block_wide(const char* s, f32 x0, f32 x1, f32 y, f32 z, f32 h);   /* filling x0 to x1 */
void mk_block_into(unsigned char* px, int w, const char* s, int cx, int cy, int max, int h);   /* black, on an I4 picture */
f32 mk_block_at(const char* s, f32 u, f32 v);                   /* a word's own picture, to draw it into another */
f32 mk_line_width(const char* s);                               /* in the font's pixels, 0.0521 units each at size 1 */
void mk_line(const char* s, f32 x, f32 y, f32 z, f32 max);
void mk_text(const char* s, f32 x, f32 y, f32 z, f32 max, f32 size, int how);
#endif
