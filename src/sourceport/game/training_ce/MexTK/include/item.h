#ifndef MEX_H_ITEM
#define MEX_H_ITEM

#include "structs.h"
#include "datatypes.h"
#include "obj.h"
#include "gx.h"
#include "color.h"
#include "dynamics.h"
#include <stdbool.h>

// Item IDs
enum ItemID
{
    ITEM_CAPSULE,
    ITEM_BOX,
    ITEM_BARREL,
    ITEM_EGG,
    ITEM_PARTYBALL,
    ITEM_BARRELCANNON,
    ITEM_BOBOMB,
    ITEM_MRSATURN,
    ITEM_HEARTCONTAINER,
    ITEM_MAXIMTOMATO,
    ITEM_STARMAN,
    ITEM_HOMERUNBAT,
    ITEM_BEAMSWORD,
    ITEM_PARASOL,
    ITEM_GREENSHELL,
    ITEM_REDSHELL,
    ITEM_RAYGUN,
    ITEM_FREEZIE,
    ITEM_FOOD,
    ITEM_MOTIONSENSORBOMB,
    ITEM_FLIPPER,
    ITEM_SUPERSCOPE,
    ITEM_STARROD,
    ITEM_LIPSSTICK,
    ITEM_FAN,
    ITEM_FIREFLOWER,
    ITEM_SUPERMUSHROOM,
    ITEM_POISONMUSHROOM,
    ITEM_HAMMER,
    ITEM_WARPSTAR,
    ITEM_SCREWATTACK,
    ITEM_BUNNYHOOD,
    ITEM_METALBOX,
    ITEM_CLOAKINGDEVICE,
    ITEM_POKEBALL,
    ITEM_RAYGUNUNK,
    ITEM_STARRODSTAR,
    ITEM_LIPSSTICKDUST,
    ITEM_SUPERSCOPEBEAM,
    ITEM_RAYGUNBEAM,
    ITEM_HAMMERHEAD,
    ITEM_FLOWER,
    ITEM_YOSHISEGG,
    ITEM_GOOMBA,
    ITEM_REDEAD,
    ITEM_OCTAROK,
    ITEM_OTTOSEA,
    ITEM_STONE,
    ITEM_MARIOFIRE,
    ITEM_DRMARIOPILL,
    ITEM_KIRBYCUTTER,
    ITEM_KIRBYHAMMER,
    ITEM_KIRBYABILITYSTAR,
    ITEM_53,
    ITEM_FOXLASER,
    ITEM_FALCOLASER,
    ITEM_FOXILLUSION,
    ITEM_FALCOPHANTASM,
    ITEM_LINKBOMB,
    ITEM_CLINKBOMB,
    ITEM_LINKBOOMERANG,
    ITEM_CLINKBOOMERANG,
    ITEM_LINKHOOKSHOT,
    ITEM_CLINKHOOKSHOT,
    ITEM_LINKARROW,
    ITEM_CLINKARROW,
    ITEM_NESSPKFIRE,
    ITEM_NESSPKFIREEXPLODE,
    ITEM_NESSPKFLASH,
    ITEM_NESSPKTHUNDER,
    ITEM_NESSPKTHUNDER1,
    ITEM_NESSPKTHUNDER2,
    ITEM_NESSPKTHUNDER3,
    ITEM_NESSPKTHUNDER4,
    ITEM_FOXGUN,
    ITEM_FALCOGUN,
    ITEM_LINKBOW,
    ITEM_CLINKBOW,
    ITEM_NESSPKFLASHEXPLODE,
    ITEM_SHEIKNEEDLETHROWN,
    ITEM_SHEIKNEEDLEHELD,
    ITEM_PIKACHUTHUNDER,
    ITEM_PICHUTHUNDER,
    ITEM_MARIOCAPE,
    ITEM_DRMARIOCAPE,
    ITEM_SHEIKSMOKE,
    ITEM_YOSHIEGGTHROWN,
    ITEM_87,
    ITEM_YOSHISTAR,
    ITEM_89,
    ITEM_90,
    ITEM_91,
    ITEM_92,
    ITEM_SAMUSBOMB,
    ITEM_SAMUSCHARGESHOT,
    ITEM_SAMUSMISSILE,
    ITEM_SAMUSGRAPPLE,
    ITEM_SHEIKCHAIN,
    ITEM_PEACHBOMBER,
    ITEM_PEACHTURNIP,
    ITEM_BOWSERFLAME,
    ITEM_NESSBAT,
    ITEM_NESSYOYO,
    ITEM_PEACHPARASOL,
    ITEM_PEACHTOAD,
    ITEM_LUIGIFIRE,
    ITEM_ICECLIMBERICE,
    ITEM_ICECLIMBERBLIZZARD,
    ITEM_ZELDAFIRE,
    ITEM_ZELDAFIREEXPLODE,
    ITEM_110,
    ITEM_PEACHTOADSPORE,
    ITEM_MEWTWOSHADOWBALL,
    ITEM_ICECLIMBERROPE,
    ITEM_GAWPESTICIDE,
    ITEM_GAWMANHOLE,
    ITEM_GAWFIRE,
    ITEM_GAWPARACHUTE,
    ITEM_GAWTURTLE,
    ITEM_GAWSPERKY,
    ITEM_GAWJUDGE,
    ITEM_119,
    ITEM_GAWSAUSAGE,
    ITEM_CLINKMILK,
    ITEM_GAWFIREFIGHTER,

    // pokemon
    ITEM_POKERANDOM = 160,
    ITEM_GOLDEEN,
    ITEM_CHICORITA,
    ITEM_SNORLAX,
    ITEM_BLASTOISE,
    ITEM_WEEZING,
    ITEM_CHARIZARD,
    ITEM_MOLTRES,
    ITEM_ZAPDOS,
    ITEM_ARCTICUNO,
    ITEM_WOBBUFFET,
    ITEM_SCIZOR,
    ITEM_UNOWN,
    ITEM_ENTEI,
    ITEM_RAIKOU,
    ITEM_SUICUNE,
    ITEM_BELLOSSOM,
    ITEM_ELECTRODE,
    ITEM_LUGIA,
    ITEM_HOOH,
    ITEM_DITTO,
    ITEM_CLEFAIRY,
    ITEM_TOGEPI,
    ITEM_MEW,
    ITEM_CELEBI,
    ITEM_STARYU,
    ITEM_CHANSEY,
    ITEM_PORYGON2,
    ITEM_CYNDAQUIL,
    ITEM_MARILL,
    ITEM_VENUSAUR,

    // stage
    ITEM_OLDGOOMBA = 208,
    ITEM_TARGET,
    ITEM_BIRDOEGG = 236,
};

// ItemStateChange Flags
#define ITEMSTATE_UPDATEANIM 0x2
#define ITEMSTATE_GRAB 0x4
#define ITEMSTATE_KEEPHIT 0x10 // dont remove hitboxes on state change

// Item hold_kind definitions
enum ItHoldKind
{
    ITHOLD_NONE,      // no hand change
    ITHOLD_OPENIN,    // open palm, facing inwards (towards fighter)
    ITHOLD_SWORD,     // closed palm, holding thin long object
    ITHOLD_OPENDOWN,  // open palm, facing down
    ITHOLD_OPENFRONT, // open palm, facing forward
};
enum ItUnkKind
{
    ITUNK_HAND,  // held item, like a capsule
    ITUNK_HEAVY, // overhead item, like a crate
    ITUNK_2,
    ITUNK_3,
    ITUNK_4,
    ITUNK_5,
    ITUNK_6,
    ITUNK_7,
    ITUNK_NONE, // unable to be held
};

/*** Structs ***/

struct ItemStateDesc
{
    void *anim_joint;
    void *matanim_joint;
    void *param;
    void *script;
};

struct ItemDesc
{
    int *common_attributes;
    int *unqiue_attributes;
    int *hurtboxes;
    ItemStateDesc *states;
    ItemModelDesc *model;
    int *dynamics;
};

struct itCommonData
{
    int x00;
    int x04;
    int x08;
    int x0C;
    int x10;
    int x14;
    int x18;
    int x1C;
    int x20;
    int x24;
    int x28;
    int x2C;
    int x30;
    int x34;
    int x38;
    int x3C;
    int x40;
    int x44;
    float x48;
    float x4C;
    float x50;
    float x54;
    float x58;
    float x5C;
    float x60;
    float x64;
    float x68;
    float x6C;
    float x70;
    float x74;
    float x78;
    float x7C;
    float x80;
    float x84;
    float x88;
    float x8C;
    float x90;
    float x94;
    float x98;
    float x9C;
    float xA0;
    float xA4;
    float xA8;
    float xAC;
    float xB0;
    int xB4;
    float xB8;
    float xBC;
    float xC0;
    float xC4;
    float xC8;
    float xCC;
    float xD0;
    float xD4;
    int xD8;
    int xDC;
    float xE0;
    float xE4;
    float xE8;
    float xEC;
    float xF0;
    float xF4;
    float xF8;
    int xFC;
    int x100;
    int x104;
    int x108;
    int x10C;
    int x110;
    int x114;
    int x118;
    int x11C;
    int x120;
    int x124;
    int x128;
    int x12C;
    int x130;
    int x134;
    int x138;
    int x13C;
    int x140;
    float x144;
    int x148;
    float x14C;
    float x150;
    float x154;
    float x158;
    float x15C;
};

struct itPublicData
{
    itCommonData *common_data;
    ItemDesc **common_items;
    ItemDesc **adventure_items;
    ItemDesc **pokemon_items;
    int *x10;
    int *x14;
};

struct ItemModelDesc {
    JOBJDesc *joint;    // 0x00
    u32 bone_count;     // 0x04
    int bone_attach_id; // 0x08
    u8 bit_field;       // 0x0C
};

struct __attribute__((scalar_storage_order("big-endian"))) itData /* disc data: big-endian, pointers are 4-byte slots (MEX_DP) */
{
    unsigned int param;
    unsigned int param_ext;
    unsigned int hurtboxes;
    unsigned int states;
    unsigned int model;
    unsigned int dynamics;
};

struct __attribute__((scalar_storage_order("big-endian"))) itCommonAttr /* disc data: big-endian, pointers are 4-byte slots (MEX_DP) */
{
    char is_heavy : 1;
    char x0_78 : 4;
    char hold_kind : 3;
    unsigned char x1_1 : 1;
    unsigned char x1_2 : 1;
    unsigned char x1_3 : 1;
    unsigned char x1_4 : 1;
    unsigned char x1_5 : 1;
    unsigned char cam_kind : 2;
    unsigned char x1_8 : 1;
    char flags4;
    float throw_speed_mult;
    int x8;
    float spin_speed;
    float fall_speed;
    float fall_speed_max;
    float x18;
    float dmg_mult;
    int x20;
    int x24;
    int x28;
    int x2c;
    int x30;
    float x34;
    struct __attribute__((scalar_storage_order("big-endian"))) {
        float X;
        float Y;
    } grab_range;
    float ecb_top;
    float ecb_bot;
    float ecb_right;
    float ecb_left;
    float weight;
    int x54;
    int x58;
    int x5c;
    float scale;
    int destroy_gfx;
    int x68;
    int x6c;
    int x70;
    int x74;
    int destroy_sfx;
    int x7c;
    int x80;
    int x84;
    int x88;
    int x8c;
    int x90;
    int x94;
    int x98;
    int x9c;
};

struct ItemState
{
    int state;
    void *animCallback;
    void *physCallback;
    void *collCallback;
};

struct SpawnItem
{
    GOBJ *parent_gobj;
    GOBJ *parent_gobj2;
    int it_kind;
    int hold_kind;
    int unk2;
    Vec3 pos;
    Vec3 pos2;
    Vec3 vel;
    float facing_direction;
    short damage;
    short unk5;
    int unk6;
#ifdef MU_NATIVE
    unsigned char : 7; /* the game keeps this flag byte most significant bit first */
#endif
    unsigned char is_raycast_below : 1; // 0x44, 0x80 = perform initial collision check
    int is_spin;
};
#ifdef MU_NATIVE
/* Kept plain, not a generated twin: TM-CE fills it with designated initializers, and on a twin (a union)
 * only the last field named would be kept (Egg-ercise and Float Cancel spawned capsules at 0,0). */
_Static_assert(sizeof(struct SpawnItem) == 88 && __builtin_offsetof(struct SpawnItem, it_kind) == 16 &&
               __builtin_offsetof(struct SpawnItem, pos) == 28 && __builtin_offsetof(struct SpawnItem, vel) == 52 &&
               __builtin_offsetof(struct SpawnItem, damage) == 68 && __builtin_offsetof(struct SpawnItem, is_spin) == 80,
               "SpawnItem must match the game's");
#endif

struct itHit /* native twin, generated */
{
    union {
        char _mex_native_size[520];
        struct { int active; };
        struct { char _p2294[4]; int x4; };
        struct { char _p2295[8]; int dmg; };
        struct { char _p2296[12]; float dmg_f; };
        struct { char _p2297[16]; Vec3 offset; };
        struct { char _p2298[28]; float size; };
        struct { char _p2299[32]; int angle; };
        struct { char _p2300[36]; int kb_growth; };
        struct { char _p2301[40]; int wdsk; };
        struct { char _p2302[44]; int kb; };
        struct { char _p2303[48]; int attribute; };
        struct { char _p2304[52]; int shield_dmg; };
        struct { char _p2305[56]; int hitsound_severity; };
        struct { char _p2306[60]; int hitsound_kind; };
        struct { char _p2307[64]; unsigned char x401 : 1; };
        struct { char _p2308[64]; unsigned char : 1; unsigned char x402 : 1; };
        struct { char _p2309[64]; unsigned char : 2; unsigned char hit_air : 1; };
        struct { char _p2310[64]; unsigned char : 3; unsigned char hit_ground : 1; };
        struct { char _p2311[65]; unsigned char : 3; unsigned char x405 : 1; };
        struct { char _p2312[65]; unsigned char : 2; unsigned char x406 : 1; };
        struct { char _p2313[65]; unsigned char : 1; unsigned char x407 : 1; };
        struct { char _p2314[65]; unsigned char x408 : 1; };
        struct { char _p2315[64]; unsigned char : 7; unsigned char x41_80 : 1; };
        struct { char _p2316[64]; unsigned char : 6; unsigned char x41_40 : 1; };
        struct { char _p2317[64]; unsigned char : 5; unsigned char x41_20 : 1; };
        struct { char _p2318[64]; unsigned char : 4; unsigned char x41_10 : 1; };
        struct { char _p2319[65]; unsigned char : 4; unsigned char timed_rehit_on_item : 1; };
        struct { char _p2320[65]; unsigned char : 5; unsigned char timed_rehit_on_fighter : 1; };
        struct { char _p2321[65]; unsigned char : 6; unsigned char timed_rehit_on_shield : 1; };
        struct { char _p2322[65]; unsigned char : 7; unsigned char can_reflect : 1; };
        struct { char _p2323[66]; unsigned char can_absorb : 1; };
        struct { char _p2324[66]; unsigned char : 1; unsigned char x42_40 : 1; };
        struct { char _p2325[66]; unsigned char : 2; unsigned char hit_facing : 1; };
        struct { char _p2326[66]; unsigned char : 3; unsigned char can_deflect : 1; };
        struct { char _p2327[66]; unsigned char : 4; unsigned char unk_reflect : 1; };
        struct { char _p2328[66]; unsigned char : 5; unsigned char no_hurt : 1; };
        struct { char _p2329[66]; unsigned char : 6; unsigned char ignore_ungrab_hurtbox : 1; };
        struct { char _p2330[66]; unsigned char : 7; unsigned char x42_01 : 1; };
        struct { char _p2331[67]; unsigned char hit_item : 1; };
        struct { char _p2332[67]; unsigned char : 1; unsigned char x432 : 1; };
        struct { char _p2333[67]; unsigned char : 2; unsigned char hit_all : 1; };
        struct { char _p2334[67]; unsigned char : 3; unsigned char x434 : 1; };
        struct { char _p2335[67]; unsigned char : 4; unsigned char x435 : 1; };
        struct { char _p2336[67]; unsigned char : 5; unsigned char x436 : 1; };
        struct { char _p2337[67]; unsigned char : 6; unsigned char x437 : 1; };
        struct { char _p2338[67]; unsigned char : 7; unsigned char x438 : 1; };
        struct { char _p2339[68]; int x44; };
        struct { char _p2340[72]; JOBJ *bone; };
        struct { char _p2341[80]; Vec3 pos; };
        struct { char _p2342[92]; Vec3 pos_prev; };
        struct { char _p2343[104]; Vec3 pos_coll; };
        struct { char _p2344[116]; float coll_distance; };
        struct { char _p2346[120]; struct {
            union {
                char _mex_span[16];
                struct { void *data; };
                struct { char _p2345[8]; int timer; };
            };
        } victims[24]; };
        struct { char _p2347[504]; int x134; };
    };
};

struct ItHurt /* native twin, generated */
{
    union {
        char _mex_native_size[72];
        struct { int hurt_status; };
        struct { char _p2363[4]; Vec3 hurt1_offset; };
        struct { char _p2364[16]; Vec3 hurt2_offset; };
        struct { char _p2365[28]; float scale; };
        struct { char _p2366[32]; JOBJ *jobj; };
        struct { char _p2367[40]; unsigned char is_updated : 1; };
        struct { char _p2368[40]; unsigned char : 1; unsigned char x24_2 : 1; };
        struct { char _p2369[40]; unsigned char : 2; unsigned char x24_3 : 1; };
        struct { char _p2370[40]; unsigned char : 3; unsigned char x24_4 : 1; };
        struct { char _p2371[40]; unsigned char : 4; unsigned char x24_5 : 1; };
        struct { char _p2372[40]; unsigned char : 5; unsigned char x24_6 : 1; };
        struct { char _p2373[40]; unsigned char : 6; unsigned char x24_7 : 1; };
        struct { char _p2374[40]; unsigned char : 7; unsigned char x24_8 : 1; };
        struct { char _p2375[44]; Vec3 hurt1_pos; };
        struct { char _p2376[56]; Vec3 hurt2_pos; };
        struct { char _p2377[68]; int bone_index; };
    };
};

struct ItDynamics
{
    int dynamics_num;            // 0x8 number of dynamic bonesets for this fighter
    DynamicsDesc *dynamics_desc; // 0x4 boneset data array (one for each boneset)
};

struct ItDynamicBoneset
{
    int apply_phys_num;     // if this is 256, dyanmics are not processed
    JOBJ *root_bone;        // 0x4, is referenced when adding aobjs @ 80268c24, im guessing to skip adding the anims for dyn bones
    DynamicBoneset boneset; // 0x8
};

struct ItemLinkData
{
    ItemLinkData *prev;
    ItemLinkData *next;
    Vec3 vel;
    Vec3 pos;
    Vec3 x20;
    u8 x2C_flags;
    CollData coll_data;
    int x1CC;
    GOBJ* x1D0_GObj;
    JOBJ* x1D4_JObj;
};

struct ItemData /* native twin, generated */
{
    union {
        char _mex_native_size[5416];
        struct { char _p1077[8]; GOBJ *item; };
        struct { char _p1078[16]; int x8; };
        struct { char _p1079[20]; int spawn_kind; };
        struct { char _p1080[24]; int kind; };
        struct { char _p1081[28]; int x14; };
        struct { char _p1082[32]; int x18; };
        struct { char _p1083[36]; int x1c; };
        struct { char _p1084[40]; u8 team_id; };
        struct { char _p1085[44]; int state; };
        struct { char _p1086[48]; int x28; };
        struct { char _p1087[52]; float facing_direction; };
        struct { char _p1088[56]; int x30; };
        struct { char _p1089[60]; float spin_unk; };
        struct { char _p1090[64]; float scale; };
        struct { char _p1091[68]; int x3c; };
        struct { char _p1092[72]; Vec3 self_vel; };
        struct { char _p1093[84]; Vec3 pos; };
        struct { char _p1094[96]; Vec3 vel_unk; };
        struct { char _p1095[108]; Vec3 vel_unk2; };
        struct { char _p1096[120]; Vec3 vel_nudge; };
        struct { char _p1097[132]; Vec3 x7c; };
        struct { char _p1098[144]; Vec3 x88; };
        struct { char _p1099[156]; int x94; };
        struct { char _p1100[160]; int x98; };
        struct { char _p1101[164]; int x9c; };
        struct { char _p1102[168]; int xa0; };
        struct { char _p1103[172]; int xa4; };
        struct { char _p1104[176]; int xa8; };
        struct { char _p1105[180]; int xac; };
        struct { char _p1106[184]; int xb0; };
        struct { char _p1107[188]; int xb4; };
        struct { char _p1108[192]; struct 
{
  ItemState *item_states;
  void (*OnCreate)(GOBJ *item);
  void (*OnDestroy)(GOBJ *item);
  void (*OnPickup)(GOBJ *item);
  void (*OnDrop)(GOBJ *item);
  void (*OnThrow)(GOBJ *item);
  int (*OnGiveDamage)(GOBJ *item);
  int (*OnTakeDamage)(GOBJ *item);
  void (*OnEnterAir)(GOBJ *item);
  void (*OnReflect)(GOBJ *item);
  void (*x28)(GOBJ *item);
  void (*x2c)(GOBJ *item);
  int (*OnShieldBounce)(GOBJ *item);
  int (*OnShieldHit)(GOBJ *item);
  void (*x38)(GOBJ *item);
} *it_func; };
        struct { char _p1109[200]; ItemState *item_states; };
        struct { char _p1110[208]; int air_state; };
        struct { char _p1111[216]; itData *itData; };
        struct { char _p1112[224]; JOBJDesc *joint; };
        struct { char _p1113[232]; itCommonAttr *common_attr; };
        struct { char _p1114[240]; ItemStateDesc *desc; };
        struct { char _p1121[248]; struct {
            union {
                char _mex_span[40];
                struct { int apply_phys_num; };
                struct { char _p1115[8]; JOBJ *root_bone; };
                struct { char _p1120[16]; struct {
                    union {
                        char _mex_span[24];
                        struct { DynamicBoneData *data; };
                        struct { char _p1116[8]; int bone_num; };
                        struct { char _p1117[12]; float x8; };
                        struct { char _p1118[16]; float xc; };
                        struct { char _p1119[20]; float x10; };
                    };
                } boneset; };
            };
        } dynamics_boneset[24]; };
        struct { char _p1122[1208]; int dynamics_num; };
        struct { char _p1123[1216]; CollData coll_data; };
        struct { char _p1124[1672]; int ecb_bot_lock_frames; };
        struct { char _p1125[1680]; GOBJ *fighter_gobj; };
        struct { char _p1126[1696]; CmSubject *camera_subject; };
        struct { char _p1127[1704]; int x524; };
        struct { char _p1128[1708]; int x528; };
        struct { char _p1129[1712]; int *script_parse; };
        struct { char _p1130[1720]; int x530; };
        struct { char _p1131[1728]; int x534; };
        struct { char _p1132[1752]; int x540; };
        struct { char _p1133[1756]; int x544; };
        struct { char _p1134[1760]; ColorOverlay color; };
        struct { char _p1135[1920]; int x5c8; };
        struct { char _p1136[1924]; float current_frame; };
        struct { char _p1137[1928]; float framerate; };
        struct { char _p1138[1936]; itHit hitbox[4]; };
        struct { char _p1139[4016]; int hit_exception_id; };
        struct { char _p1140[4020]; int hurt_num; };
        struct { char _p1141[4024]; ItHurt it_hurt[2]; };
        struct { char _p1146[4168]; struct {
            union {
                char _mex_span[20];
                struct { int xb54; };
                struct { char _p1142[4]; int xb58; };
                struct { char _p1143[8]; float x1; };
                struct { char _p1144[12]; float x2; };
                struct { char _p1145[16]; float y; };
            };
        } footstool; };
        struct { char _p1147[4188]; int dynamics_xb68; };
        struct { char _p1148[4192]; int xb6c; };
        struct { char _p1149[4196]; int xb70; };
        struct { char _p1150[4200]; int xb74; };
        struct { char _p1151[4204]; int xb78; };
        struct { char _p1152[4216]; int xb80; };
        struct { char _p1153[4220]; int xb84; };
        struct { char _p1154[4224]; int xb88; };
        struct { char _p1155[4228]; int xb8c; };
        struct { char _p1156[4232]; int xb90; };
        struct { char _p1157[4240]; int xb94; };
        struct { char _p1158[4244]; int xb98; };
        struct { char _p1159[4248]; int xb9c; };
        struct { char _p1160[4252]; int xba0; };
        struct { char _p1161[4264]; int xba8; };
        struct { char _p1162[4268]; int xbac; };
        struct { char _p1163[4272]; int xbb0; };
        struct { char _p1164[4276]; int xbb4; };
        struct { char _p1165[4280]; int xbb8; };
        struct { char _p1166[4288]; JOBJ **bones; };
        struct { char _p1177[4296]; struct {
            union {
                char _mex_span[46];
                struct { GOBJ *child; };
                struct { char _p1167[16]; int xc; };
                struct { char _p1168[24]; int x14; };
                struct { char _p1169[28]; int x18; };
                struct { char _p1170[32]; int x1c; };
                struct { char _p1171[36]; float x20; };
                struct { char _p1172[40]; short lifetime; };
                struct { char _p1173[42]; char x26; };
                struct { char _p1174[43]; char x27; };
                struct { char _p1175[44]; char x28; };
                struct { char _p1176[45]; char x29; };
            };
        } effect; };
        struct { char _p1178[4344]; int xbec; };
        struct { char _p1179[4348]; int xbf0; };
        struct { char _p1180[4352]; int xbf4; };
        struct { char _p1181[4356]; int xbf8; };
        struct { char _p1182[4360]; int xbfc; };
        struct { char _p1183[4364]; int xc00; };
        struct { char _p1184[4368]; int xc04; };
        struct { char _p1185[4372]; int xc08; };
        struct { char _p1186[4376]; int xc0c; };
        struct { char _p1187[4380]; int xc10; };
        struct { char _p1188[4384]; int xc14; };
        struct { char _p1189[4388]; int xc18; };
        struct { char _p1190[4392]; float ecb_top; };
        struct { char _p1191[4396]; float ecb_bottom; };
        struct { char _p1192[4400]; float ecb_right; };
        struct { char _p1193[4404]; float ecb_left; };
        struct { char _p1194[4408]; int xc2c; };
        struct { char _p1195[4412]; int xc30; };
        struct { char _p1243[4416]; struct {
            union {
                char _mex_span[208];
                struct { int dealt; };
                struct { char _p1196[4]; int xc38; };
                struct { char _p1197[8]; int xc3c; };
                struct { char _p1198[12]; int xc40; };
                struct { char _p1199[16]; int xc44; };
                struct { char _p1200[20]; int xc48; };
                struct { char _p1201[24]; int xc4c; };
                struct { char _p1202[28]; int xc50; };
                struct { char _p1203[32]; float shield_hit_angle; };
                struct { char _p1204[36]; float shield_hit_xc58; };
                struct { char _p1205[40]; float shield_hit_xc5c; };
                struct { char _p1206[44]; float shield_hit_xc60; };
                struct { char _p1207[48]; GOBJ *reflect; };
                struct { char _p1208[56]; float xc68; };
                struct { char _p1209[60]; int xc6c; };
                struct { char _p1210[64]; int xc70; };
                struct { char _p1211[68]; int xc74; };
                struct { char _p1212[72]; int xc78; };
                struct { char _p1213[76]; int xc7c; };
                struct { char _p1214[80]; int xc80; };
                struct { char _p1215[84]; int xc84; };
                struct { char _p1216[88]; int xc88; };
                struct { char _p1217[92]; int xc8c; };
                struct { char _p1218[96]; GOBJ *xc90; };
                struct { char _p1219[104]; int xc94; };
                struct { char _p1220[108]; int xc98; };
                struct { char _p1221[112]; int total; };
                struct { char _p1222[116]; int recent; };
                struct { char _p1223[120]; int xca4; };
                struct { char _p1224[124]; int xca8; };
                struct { char _p1225[128]; int angle; };
                struct { char _p1226[132]; int source_ply; };
                struct { char _p1227[136]; int xcb4; };
                struct { char _p1228[140]; float givedmg_direction; };
                struct { char _p1229[144]; float hitlag_frames; };
                struct { char _p1230[148]; int xcc0; };
                struct { char _p1231[152]; int xcc4; };
                struct { char _p1232[156]; float kb; };
                struct { char _p1233[160]; float takedmg_direction; };
                struct { char _p1234[164]; float xcd0; };
                struct { char _p1235[168]; float xcd4; };
                struct { char _p1236[172]; float xcd8; };
                struct { char _p1237[176]; float xcdc; };
                struct { char _p1238[180]; float xce0; };
                struct { char _p1239[184]; float xce4; };
                struct { char _p1240[188]; float xce8; };
                struct { char _p1241[192]; GOBJ *source_fighter; };
                struct { char _p1242[200]; GOBJ *source_item; };
            };
        } dmg; };
        struct { char _p1244[4624]; GOBJ *hit_fighter; };
        struct { char _p1245[4632]; GOBJ *detected_fighter; };
        struct { char _p1246[4640]; GOBJ *unk_fighter; };
        struct { char _p1247[4648]; GOBJ *grabbed_fighter; };
        struct { char _p1248[4656]; GOBJ *attacker_item; };
        struct { char _p1249[4664]; u8 xd08; };
        struct { char _p1250[4665]; u8 xd09; };
        struct { char _p1251[4666]; u8 xd0A; };
        struct { char _p1252[4667]; u8 xd0B; };
        struct { char _p1253[4668]; int xd0c; };
        struct { char _p1254[4672]; int xd10; };
        struct { char _p1264[4680]; struct {
            union {
                char _mex_span[80];
                struct { void (*anim)(GOBJ *item); };
                struct { char _p1255[8]; void (*phys)(GOBJ *item); };
                struct { char _p1256[16]; void (*coll)(GOBJ *item); };
                struct { char _p1257[24]; void (*accessory)(GOBJ *item); };
                struct { char _p1258[32]; void (*on_detect)(GOBJ *item); };
                struct { char _p1259[40]; void (*on_enter_hitlag)(GOBJ *item); };
                struct { char _p1260[48]; void (*on_exit_hitlag)(GOBJ *item); };
                struct { char _p1261[56]; void *jumped_on; };
                struct { char _p1262[64]; void (*grabFt_onIt)(GOBJ *item); };
                struct { char _p1263[72]; void (*grabFt_onFt)(GOBJ *fighter, GOBJ *item); };
            };
        } cb; };
        struct { char _p1265[4760]; float spin_speed; };
        struct { char _p1266[4764]; int xd40; };
        struct { char _p1267[4768]; float lifetime; };
        struct { char _p1268[4772]; int xd48; };
        struct { char _p1269[4776]; int xd4c; };
        struct { char _p1270[4780]; int land_num; };
        struct { char _p1271[4784]; int throw_num; };
        struct { char _p1272[4788]; int xd58; };
        struct { char _p1273[4792]; int xd5c; };
        struct { char _p1274[4796]; int xd60; };
        struct { char _p1275[4800]; int xd64; };
        struct { char _p1276[4804]; int xd68; };
        struct { char _p1277[4808]; int xd6c; };
        struct { char _p1278[4812]; int xd70; };
        struct { char _p1279[4816]; int xd74; };
        struct { char _p1280[4820]; int xd78; };
        struct { char _p1281[4824]; int destroy_sfx; };
        struct { char _p1282[4828]; int xd80; };
        struct { char _p1283[4832]; int xd84; };
        struct { char _p1284[4836]; int atk_kind; };
        struct { char _p1285[4840]; u16 atk_instance; };
        struct { char _p1286[4844]; int xd90; };
        struct { char _p1287[4848]; int xd94; };
        struct { char _p1288[4852]; int xd98; };
        struct { char _p1289[4856]; float xd9c; };
        struct { char _p1290[4860]; int xda0; };
        struct { char _p1291[4867]; unsigned char : 7; unsigned char xda4_80 : 1; };
        struct { char _p1292[4867]; unsigned char : 6; unsigned char xda4_40 : 1; };
        struct { char _p1293[4867]; unsigned char : 5; unsigned char xda4_20 : 1; };
        struct { char _p1294[4867]; unsigned char : 4; unsigned char xda4_10 : 1; };
        struct { char _p1295[4867]; unsigned char : 3; unsigned char xda4_08 : 1; };
        struct { char _p1296[4867]; unsigned char : 2; unsigned char xda4_04 : 1; };
        struct { char _p1297[4867]; unsigned char : 1; unsigned char xda4_02 : 1; };
        struct { char _p1298[4867]; unsigned char xda4_01 : 1; };
        struct { char _p1299[4866]; unsigned char : 7; unsigned char xda5_80 : 1; };
        struct { char _p1300[4866]; unsigned char : 6; unsigned char xda5_40 : 1; };
        struct { char _p1301[4866]; unsigned char : 5; unsigned char xda5_20 : 1; };
        struct { char _p1302[4866]; unsigned char : 4; unsigned char xda5_10 : 1; };
        struct { char _p1303[4866]; unsigned char : 3; unsigned char xda5_08 : 1; };
        struct { char _p1304[4866]; unsigned char : 2; unsigned char xda5_04 : 1; };
        struct { char _p1305[4866]; unsigned char : 1; unsigned char xda5_02 : 1; };
        struct { char _p1306[4866]; unsigned char xda5_01 : 1; };
        struct { char _p1307[4866]; char xda6; };
        struct { char _p1308[4867]; char xda7; };
        struct { char _p1309[4868]; char xda8; };
        struct { char _p1310[4869]; char xda9; };
        struct { char _p1311[4870]; unsigned char : 7; unsigned char xdaa1 : 1; };
        struct { char _p1312[4870]; unsigned char : 6; unsigned char show_center_sphere : 1; };
        struct { char _p1313[4870]; unsigned char : 5; unsigned char show_item_pickup : 1; };
        struct { char _p1314[4870]; unsigned char : 4; unsigned char show_footstool : 1; };
        struct { char _p1315[4870]; unsigned char : 3; unsigned char xda8_x8 : 1; };
        struct { char _p1316[4870]; unsigned char : 2; unsigned char show_dynamics : 1; };
        struct { char _p1317[4870]; unsigned char : 1; unsigned char show_hit : 1; };
        struct { char _p1318[4870]; unsigned char show_model : 1; };
        struct { char _p1323[4872]; struct {
            union {
                char _mex_span[20];
                struct { int flag1; };
                struct { char _p1319[4]; int flag2; };
                struct { char _p1320[8]; int flag3; };
                struct { char _p1321[12]; int flag4; };
                struct { char _p1322[16]; int flag5; };
            };
        } itcmd_var; };
        struct { char _p1324[4892]; int xdc0; };
        struct { char _p1325[4896]; int xdc4; };
        struct { char _p1326[4901]; u8 xdc9_1 : 1; };
        struct { char _p1327[4901]; u8 : 1; u8 is_hitlag : 1; };
        struct { char _p1328[4901]; u8 : 2; u8 freeze : 1; };
        struct { char _p1329[4901]; u8 : 3; u8 xdc9_10 : 1; };
        struct { char _p1330[4902]; u16 : 1; u16 xdca1 : 1; };
        struct { char _p1331[4902]; u16 xdca2 : 1; };
        struct { char _p1332[4900]; u16 : 15; u16 xdca3 : 1; };
        struct { char _p1333[4902]; u16 : 3; u16 xdca4 : 1; };
        struct { char _p1334[4902]; u16 : 4; u16 xdca5 : 1; };
        struct { char _p1335[4902]; u16 : 5; u16 can_hold : 1; };
        struct { char _p1336[4902]; u16 : 6; u16 xdca7 : 1; };
        struct { char _p1337[4902]; u16 : 7; u16 rotate_axis : 2; };
        struct { char _p1338[4902]; u16 : 9; u16 rotate_axis_enable : 1; };
        struct { char _p1339[4902]; u16 : 10; u16 xdcb_x20 : 1; };
        struct { char _p1340[4902]; u16 : 11; u16 xdcb_x10 : 1; };
        struct { char _p1341[4902]; u16 : 12; u16 can_nudge : 1; };
        struct { char _p1342[4902]; u16 : 15; u16 xdcb_7 : 1; };
        struct { char _p1343[4904]; unsigned char xdcc1 : 1; };
        struct { char _p1344[4904]; unsigned char : 1; unsigned char xdcc2 : 1; };
        struct { char _p1345[4904]; unsigned char : 2; unsigned char xdcc3 : 1; };
        struct { char _p1346[4904]; unsigned char : 3; unsigned char isCheckBlastzone : 1; };
        struct { char _p1347[4904]; unsigned char : 7; unsigned char isCheckRightBlastzone : 1; };
        struct { char _p1348[4904]; unsigned char : 6; unsigned char isCheckLeftBlastzone : 1; };
        struct { char _p1349[4904]; unsigned char : 5; unsigned char isCheckUpBlastzone : 1; };
        struct { char _p1350[4904]; unsigned char : 4; unsigned char isCheckDownBlastzone : 1; };
        struct { char _p1351[4905]; unsigned char cam_kind : 2; };
        struct { char _p1352[4905]; unsigned char : 2; unsigned char no_play_hold_drop_throw_sfx : 1; };
        struct { char _p1353[4905]; unsigned char : 3; unsigned char xdcd4 : 1; };
        struct { char _p1354[4905]; unsigned char : 4; unsigned char xdcd5 : 1; };
        struct { char _p1355[4905]; unsigned char : 5; unsigned char xdcd6 : 1; };
        struct { char _p1356[4905]; unsigned char : 6; unsigned char xdcd7 : 1; };
        struct { char _p1357[4905]; unsigned char : 7; unsigned char xdcd8 : 1; };
        struct { char _p1358[4906]; unsigned char : 7; unsigned char xdce1 : 1; };
        struct { char _p1359[4906]; unsigned char : 6; unsigned char xdce2 : 1; };
        struct { char _p1360[4906]; unsigned char : 5; unsigned char xdce3 : 1; };
        struct { char _p1361[4906]; unsigned char : 4; unsigned char xdce4 : 1; };
        struct { char _p1362[4906]; unsigned char : 3; unsigned char xdce5 : 1; };
        struct { char _p1363[4906]; unsigned char : 2; unsigned char xdce6 : 1; };
        struct { char _p1364[4906]; unsigned char : 1; unsigned char is_detect : 1; };
        struct { char _p1365[4906]; unsigned char xdce8 : 1; };
        struct { char _p1366[4907]; unsigned char : 7; unsigned char xdcf1 : 1; };
        struct { char _p1367[4907]; unsigned char : 6; unsigned char xdcf2 : 1; };
        struct { char _p1368[4907]; unsigned char : 5; unsigned char xdcf3 : 1; };
        struct { char _p1369[4907]; unsigned char : 4; unsigned char xdcf4 : 1; };
        struct { char _p1370[4907]; unsigned char : 3; unsigned char xdcf5 : 1; };
        struct { char _p1371[4907]; unsigned char : 2; unsigned char xdcf6 : 1; };
        struct { char _p1372[4907]; unsigned char : 1; unsigned char is_hurt_by_fighter : 1; };
        struct { char _p1373[4907]; unsigned char xdcf8 : 1; };
        struct { char _p1374[4908]; unsigned char : 7; unsigned char is_footstool : 1; };
        struct { char _p1375[4908]; unsigned char : 6; unsigned char xdd0_x40 : 1; };
        struct { char _p1376[4908]; unsigned char : 5; unsigned char xdd0_x20 : 1; };
        struct { char _p1377[4908]; unsigned char : 4; unsigned char xdd0_x10 : 1; };
        struct { char _p1378[4908]; unsigned char : 3; unsigned char is_grabbable : 1; };
        struct { char _p1379[4908]; unsigned char : 2; unsigned char xdd0_x04 : 1; };
        struct { char _p1380[4908]; unsigned char : 1; unsigned char xdd0_x02 : 1; };
        struct { char _p1381[4908]; unsigned char xdd0_x01 : 1; };
        struct { char _p1507[4912]; union itvars {
            char _mex_span[504];
                struct { int var1; };
                struct { char _p1382[4]; int var2; };
                struct { char _p1383[12]; int var3; };
                struct { char _p1384[16]; int var4; };
                struct { char _p1385[16]; int var5; };
                struct { char _p1386[20]; int var6; };
                struct { char _p1387[24]; int var7; };
                struct { char _p1388[28]; int var8; };
                struct { char _p1389[32]; int var9; };
                struct { char _p1390[36]; int var10; };
                struct { char _p1391[40]; int var11; };
                struct { char _p1392[44]; int var12; };
                struct { char _p1393[48]; int xe04; };
                struct { char _p1394[52]; int xe08; };
                struct { char _p1395[56]; int xe0c; };
                struct { char _p1396[60]; int xe10; };
                struct { char _p1397[64]; int xe14; };
                struct { char _p1398[68]; int xe18; };
                struct { char _p1399[72]; int xe1c; };
                struct { char _p1400[76]; int xe20; };
                struct { char _p1401[80]; int xe24; };
                struct { char _p1402[84]; int xe28; };
                struct { char _p1403[88]; int xe2c; };
                struct { char _p1404[92]; int xe30; };
                struct { char _p1405[96]; int xe34; };
                struct { char _p1406[100]; int xe38; };
                struct { char _p1407[104]; int xe3c; };
                struct { char _p1408[108]; int xe40; };
                struct { char _p1409[112]; int xe44; };
                struct { char _p1410[116]; int xe48; };
                struct { char _p1411[120]; int xe4c; };
                struct { char _p1412[124]; int xe50; };
                struct { char _p1413[128]; int xe54; };
                struct { char _p1414[132]; int xe58; };
                struct { char _p1415[136]; int xe5c; };
                struct { char _p1416[140]; int xe60; };
                struct { char _p1417[144]; int xe64; };
                struct { char _p1418[148]; int xe68; };
                struct { char _p1419[152]; int xe6c; };
                struct { char _p1420[156]; int xe70; };
                struct { char _p1421[160]; int xe74; };
                struct { char _p1422[164]; int xe78; };
                struct { char _p1423[168]; int xe7c; };
                struct { char _p1424[172]; int xe80; };
                struct { char _p1425[176]; int xe84; };
                struct { char _p1426[180]; int xe88; };
                struct { char _p1427[184]; int xe8c; };
                struct { char _p1428[188]; int xe90; };
                struct { char _p1429[192]; int xe94; };
                struct { char _p1430[196]; int xe98; };
                struct { char _p1431[200]; int xe9c; };
                struct { char _p1432[204]; int xea0; };
                struct { char _p1433[208]; int xea4; };
                struct { char _p1434[212]; int xea8; };
                struct { char _p1435[216]; int xeac; };
                struct { char _p1436[220]; int xeb0; };
                struct { char _p1437[224]; int xeb4; };
                struct { char _p1438[228]; int xeb8; };
                struct { char _p1439[232]; int xebc; };
                struct { char _p1440[236]; int xec0; };
                struct { char _p1441[240]; int xec4; };
                struct { char _p1442[244]; int xec8; };
                struct { char _p1443[248]; int xecc; };
                struct { char _p1444[252]; int xed0; };
                struct { char _p1445[256]; int xed4; };
                struct { char _p1446[260]; int xed8; };
                struct { char _p1447[264]; int xedc; };
                struct { char _p1448[268]; int xee0; };
                struct { char _p1449[272]; int xee4; };
                struct { char _p1450[276]; int xee8; };
                struct { char _p1451[280]; int xeec; };
                struct { char _p1452[284]; int xef0; };
                struct { char _p1453[288]; int xef4; };
                struct { char _p1454[292]; int xef8; };
                struct { char _p1455[296]; int xefc; };
                struct { char _p1456[300]; int xf00; };
                struct { char _p1457[304]; int xf04; };
                struct { char _p1458[308]; int xf08; };
                struct { char _p1459[312]; int xf0c; };
                struct { char _p1460[316]; int xf10; };
                struct { char _p1461[320]; int xf14; };
                struct { char _p1462[324]; int xf18; };
                struct { char _p1463[328]; int xf1c; };
                struct { char _p1464[332]; int xf20; };
                struct { char _p1465[336]; int xf24; };
                struct { char _p1466[340]; int xf28; };
                struct { char _p1467[344]; int xf2c; };
                struct { char _p1468[348]; int xf30; };
                struct { char _p1469[352]; int xf34; };
                struct { char _p1470[356]; int xf38; };
                struct { char _p1471[360]; int xf3c; };
                struct { char _p1472[364]; int xf40; };
                struct { char _p1473[368]; int xf44; };
                struct { char _p1474[372]; int xf48; };
                struct { char _p1475[376]; int xf4c; };
                struct { char _p1476[380]; int xf50; };
                struct { char _p1477[384]; int xf54; };
                struct { char _p1478[388]; int xf58; };
                struct { char _p1479[392]; int xf5c; };
                struct { char _p1480[396]; int xf60; };
                struct { char _p1481[400]; int xf64; };
                struct { char _p1482[404]; int xf68; };
                struct { char _p1483[408]; int xf6c; };
                struct { char _p1484[412]; int xf70; };
                struct { char _p1485[416]; int xf74; };
                struct { char _p1486[420]; int xf78; };
                struct { char _p1487[424]; int xf7c; };
                struct { char _p1488[428]; int xf80; };
                struct { char _p1489[432]; int xf84; };
                struct { char _p1490[436]; int xf88; };
                struct { char _p1491[440]; int xf8c; };
                struct { char _p1492[448]; int xf90; };
                struct { char _p1493[448]; int xf94; };
                struct { char _p1494[452]; int xf98; };
                struct { char _p1495[456]; int xf9c; };
                struct { char _p1496[460]; int xfa0; };
                struct { char _p1497[464]; int xfa4; };
                struct { char _p1498[468]; int xfa8; };
                struct { char _p1499[472]; int xfac; };
                struct { char _p1500[476]; int xfb0; };
                struct { char _p1501[480]; int xfb4; };
                struct { char _p1502[484]; int xfb8; };
                struct { char _p1503[488]; int xfbc; };
                struct { char _p1504[492]; int xfc0; };
                struct { char _p1505[496]; int xfc4; };
                struct { char _p1506[500]; int xfc8; };
        } item_var; };
    };
};

/*** static reference ***/

extern char mu_mx_it_804D6D28[] __asm__("it_804D6D28");
static itPublicData **stc_itPublicData = (void *)(mu_mx_it_804D6D28 + 0);
extern char mu_mx_it_804D6D38[] __asm__("it_804D6D38");
static ItemDesc **stc_itdesc_enemies = (void *)(mu_mx_it_804D6D38 + 0);
// static HSD_ObjAllocData *stc_item_alloc_data = (void*)0x804A0BE0;
extern void *mu_tmce_ref_stc_item_alloc_data;
#define stc_item_alloc_data ((HSD_ObjAllocData *)((char *)mu_tmce_ref_stc_item_alloc_data + 0))
extern char mu_mx_item_link_alloc_data[] __asm__("item_link_alloc_data");
static HSD_ObjAllocData *stc_item_link_alloc_data = (void *)(mu_mx_item_link_alloc_data + 0);

/*** Functions ***/
void Item_IndexStageItem(ItemDesc *item_desc, int index);
void Item_OnUserDataRemove(void *userdata);
void Item_Hold(GOBJ *item, GOBJ *fighter, int boneID);
void Item_Catch(GOBJ *fighter, int unk);
void Item_StoreItemDataToCharItemTable(int articleData, int articleID);
void Items_StoreTimeout(GOBJ *item, float timeout);
GOBJ *Item_CreateItem(SpawnItem *item_spawn); // sorry for confusion, use this one for best results
GOBJ *Item_CreateItem1(SpawnItem *item_spawn);
GOBJ *Item_CreateItem2(SpawnItem *item_spawn);
GOBJ *Item_CreateItem3(SpawnItem *item_spawn);
GOBJ *Item_CreateMapItem(int index, int initial_state, void *data, JOBJ *jobj, void *onHit, void *onHurt, void *onUnk);
void Item_InitGObjObject(GOBJ *item);
void Item_Destroy(GOBJ *item);
int Item_CollGround_PassLedge(GOBJ *item, void *callback);
int Item_CollGround_StopLedge(GOBJ *item, void *callback);
int Item_CollAir_Bounce(GOBJ *item, void *callback);
int Item_CollAir_Land(GOBJ *item, void *callback);
int Item_CollAir_NoCB(GOBJ *item);
void Item_SetGroundedUpright(GOBJ *item);
void ItemStateChange(GOBJ *item, int stateID, int flags);
int ItemFrameTimer(GOBJ *item);
void Item_PlaceOnGroundBelow(GOBJ *item);
int Item_CheckIfTouchingWall(GOBJ *item, float *unk[]);
void Item_InitGrab(ItemData *item, int unk, void *OnItem, void *OnFighter);
void Item_ResetAllHitPlayers(ItemData *item);
int Item_CountActiveItems(int itemID);
void Item_CopyDevelopState(GOBJ *item, GOBJ *fighter);
void GXLink_Item(GOBJ *gobj, int pass);
void Item_UpdateSpin(GOBJ *item, float unk);
void Item_SetAirborne(ItemData *ip);
void Item_SetGrounded(ItemData *ip);
void Item_SetLifeTimer(GOBJ *item, float lifetime); // sets frames until item is destroyed
int Item_DecLifeTimer(GOBJ *item);                  // returns isEnd bool
JOBJ *Item_GetBoneJOBJ(GOBJ *item, int bone_index);
int Item_CheckIfEnabled(); // returns bool regarding if items are enabled for this match
int Item_GetGroundAirState(GOBJ *item);
void Item_UpdatePhysAndColl(GOBJ *item);
void Item_ProjectileVelocityCalculate(GOBJ *item, float fall_speed, float max_fall_speed);
void Item_PlayOnDestroySFXAgain(ItemData *, int sfxid, int volume, int panning);
void Item_UpdatePositionCollision(GOBJ *item);
void Item_ScaleToPlayerSize(GOBJ *item);
void Item_AnimateAndUpdateSubactions(GOBJ *item);
void Barrel_EnterBreak(GOBJ *item);
void Item_EnableHitlagFlag(GOBJ *item);
void Item_ReflectVelocity(GOBJ *item);
void Item_Throw(GOBJ *item, float unk, Vec3 *pos, Vec3 *vel);
JOBJ *Item_GetHeldBone(GOBJ *item);
void Item_BounceOffVictim(GOBJ *item);
void Item_BounceOffShield(GOBJ *item);
int Item_GenerateHitExceptionID();
int Item_CheckHeavy(GOBJ *item);
void Item_SetUngrabbable(GOBJ *item);
void Item_SetJobjHidden(GOBJ *item);
float Item_GetHitboxDamage(GOBJ *item);
void Item_SetHitboxDamage(itHit *hitbox, int damage, GOBJ *item);
void Item_RemoveAllHitboxes(GOBJ *item);
void Item_SetHurtboxTangibility(GOBJ *item, int tangibility);
void Item_CreateHurtbox(GOBJ *item, float x1, float y1, float z1, float x2, float y2, float z2, float size);
void Item_UpdateHurtboxes(GOBJ *item);
void Item_UpdateAnimationAndScriptTimers(GOBJ *item);
void Item_ClearVelocity(GOBJ *item);
void Item_ResetVelocity(GOBJ *item);
void Item_UpdateECBTopN(GOBJ *item);
int Item_GetWallCollFlags(GOBJ *item);
void Item_UpdateHitboxDamage(itHit *hit, int dmg, GOBJ *item);
GOBJ *Item_GiveOwnershipToAttacker(GOBJ *item);
char Item_GetHoldKind(GOBJ *item);
float Item_GetDistanceFromPointSquared(GOBJ *item, Vec3 *position);
void Item_DestroyAndRemoveGrabbed(GOBJ *item, int flag, float damage);
bool Item_RemoveFighterReference(GOBJ *item, GOBJ *fighter);
void Item_ClearHitlagFlag(GOBJ *item);
void Egg_Destroy(GOBJ *egg_gobj);
void Item_FindModelFromKind(GOBJ *item);
void Item_AttachToFighterBone(GOBJ *item, char item_bone, GOBJ *fighter, char fighter_bone);
#endif
