/* The game around the importer's test: two live fighters, the items' disc data, and the few functions it calls.
 * This half sees the decomp's headers. */
#include <mu_native.h>
#include <mu_tmce_console.h>
#include <string.h>
#include <melee/ft/types.h>
#include <melee/ft/fighter.h>
#include <melee/it/types.h>
#include <melee/it/it_3F14.h>
#include <melee/it/it_279C.h>
#include <melee/it/it_3F2F.h>
#include <melee/pl/player.h>
#include <sysdolphin/baselib/gobj.h>

extern int printf(const char*, ...);
int test_main(void);

unsigned char test_live[2][0x3000] __attribute__((aligned(16)));
unsigned char test_player[6][0x1000] __attribute__((aligned(16)));
static CmSubject camera[2];
static HSD_GObj fighters[2];
static u8 lab[512] __attribute__((aligned(8)));
static HSD_GObj event_gobj;
static HSD_GObj* heads[64];
HSD_GObj** HSD_GObjPLinkHead = heads;
HSD_GObjLibInitDataType HSD_GObjLibInitData;
static struct FighterPartsTable parts_unused;

static struct { u32 x[16]; } logic_states[4];
ItemLogicTable it_803F14C4[43], it_803F3100[118], it_803F23CC[47], it_803F4D20[30];
Article* it_804A0F60[30];
ArticleSlot *it_804D6D24, *it_804D6D30, *it_804D6D38;
Fighter_804D653C_t *Fighter_804D653C, *Fighter_804D6538, *it_804D6D04;
struct { void *w[64]; } test_event_vars;

void test_set_event(void* gobj);
void* mu_training_ce_console_function(unsigned a) { return (void*) (0x200000000ULL + a); }
HSD_GObj* Player_GetEntityAtIndex(int slot, int i) { return slot < 2 && i == 0 ? &fighters[slot] : NULL; }
StaticPlayer* Player_GetPtrForSlot(int slot) { if (slot < 0 || slot > 5) __builtin_trap(); return (void*) test_player[slot]; }

int test_overlay_ok(const void* overlay, int index)
{
    const ColorOverlay* co = overlay; /* 0x55555555 is no animation: none runs */
    return co->x28_colanim.i == 0 && co->x8_ptr1 == NULL;
}

int test_item_ok(const void* item, int k)
{
    const Item* ip = item;
    int index = ip->kind - 43;
    return ip->xC4_article_data == (Article*) 0x80400000ULL && ip->xB8_itemLogicTable == &it_803F3100[index] &&
           ip->xBC_itemStateContainer == it_803F3100[index].states && (u64) ip->xC8_joint == 0x80402000ULL &&
           (u64) ip->x524_cmd.u == 0x80401230ULL && ip->xD0_itemStateDesc == NULL && ip->xBBC_dynamicBoneTable == NULL &&
           ip->x520_cameraBox == NULL;
}

static void be(u64 at, u32 v) { *(u32*) at = __builtin_bswap32(v); }

int test_game(void)
{
    int i, k;
    ((u8*) &HSD_GObjLibInitData)[2] = 23; /* the number of process lists */
    /* ft_data and its x8, whose x11 is the bone a fighter is held by */
    be(0x80100008, 0x80100100);
    ((u8*) 0x80100100)[0x11] = 4;
    for (i = 0; i < 2; i++) {
        Fighter* fp = (Fighter*) test_live[i];
        memset(fp, 0xEE, sizeof(*fp));
        fp->kind = 1; /* Fox */
        fp->ft_data = (void*) 0x80100000ULL;
        fp->parts = (void*) (0x80110000ULL + i * 0x10000);
        fp->x890_cameraBox = &camera[i];
        fp->x18 = 341;
        fp->x20_actionStateList = fp->x1C_actionStateList = (void*) 0x80200000ULL;
        for (k = 0; k < 140; k++) fp->parts[k].joint = (void*) (0x80300000ULL + k * 0x100);
        fighters[i].user_data = fp;
        fighters[i].next = i ? NULL : &fighters[1];
    }
    heads[8] = &fighters[0];
    *(void**) lab = (void*) 0x1234;
    event_gobj.user_data = lab;
    test_set_event(&event_gobj);
    /* every item's article: model description at +0x200, whose joint is at 0x80402000 */
    be(0x80400000 + offsetof(Article, x10_modelDesc), 0x80400200);
    be(0x80400200, 0x80402000);
    it_804D6D38 = (void*) 0x80500000ULL;
    it_804D6D24 = it_804D6D30 = it_804D6D38;
    for (k = 0; k < 0x100; k++) be(0x80500000 + k * 4, 0x80400000);
    for (k = 0; k < 118; k++) it_803F3100[k].states = (void*) logic_states;
    for (k = 0; k < 43; k++) it_803F14C4[k].states = (void*) logic_states;
    for (k = 0; k < 47; k++) it_803F23CC[k].states = (void*) logic_states;
    Fighter_804D653C = Fighter_804D6538 = it_804D6D04 = (void*) 0x80600000ULL;
    return test_main();
}
