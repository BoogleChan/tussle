/* Our words written in Melee's own letters, cut from the disc's pictures as the game runs (shim/mu_letters.c).
 * docs/codebase-notes.md ("Writing our words in Melee's letters"). */
#ifndef MU_LETTERS_H
#define MU_LETTERS_H

struct HSD_ImageDesc;

enum { MU_PLATE_W = 224, MU_PLATE_H = 56, MU_PLATE_BYTES = MU_PLATE_W * MU_PLATE_H / 2 };

/* A stage select name plate's picture (224x56 I4, as the plates are) with our own two lines: `small` in the plates'
 * small upright serif line (where the series goes: "Mushroom Kingdom"), `big` in their big italic line (the stage's
 * name). Each centred, narrowed when too wide. pics: the plate's texture animation's pictures (its table, n of them).
 * Returns 1 when made, 0 when the pictures aren't the plates this was worked out on (then out is blank). */
int mu_stage_plate_write(struct HSD_ImageDesc* const* pics, int n, const char* small, const char* big,
                         unsigned char* out);

/* Online Play's words: its list on the main menu's preview (128x104) and its page's title (168x28), I4 pictures as the
 * disc's are, each letter copied from where tools/melee_mockup/examples/online-play/letters.py found it
 * (mu_online_words.h). lists: the pictures of MenMainConTop_Top's joint 22 and of MenMainPanel_Top's joints 85, 84 and
 * 82, as their texture animations hold them. Returns 1 when both are made, 0 when the pictures aren't those (another
 * disc's or language's); then neither is to be shown. Call it again when the menu is loaded again. */
enum { MU_ONLINE_LIST_W = 128, MU_ONLINE_LIST_H = 104, MU_ONLINE_TITLE_W = 168, MU_ONLINE_TITLE_H = 28 };
int mu_online_words(const void* const lists[4], struct HSD_ImageDesc** list, struct HSD_ImageDesc** title);

#endif
