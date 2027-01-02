#include "shared/forge_sdk.h"
#include "shared/cimgui_min.h"
#include "world_db_audio_ids.h"
#include "world_db_fx_ids.h"
#include "world_db_mot_ids.h"
#include "world_db_weapon_pose.h"
#include "world_db_mhw_data.h"
#include <stddef.h>

/*
 * ============================================================================
 * MHGU World-Style Dual Blades (Standalone Hunting Style via 0-mhgu-sdk)
 * Target: MHGU 1.4.0 (MHGURecomp / Forge 2.0.0, ARM32 NRO, -mfloat-abi=softfp)
 *
 * Registers "世界风格双剑" (Style ID 101, weapon=11, independent=1, art_slots=3)
 * through 0-mhgu-sdk's C ABI (mhgu::StyleRegistryV4 / StyleStartupV4 /
 * StyleManualV1), appearing directly in the equipment box "Change Style &
 * Hunter Arts" menu alongside Extreme Style Dual Blades with dedicated save
 * persistence, 3 Hunter Art slots, and Hunter's Notes weapon guide.
 *
 * Gameplay requires both successful registration and a live local hunter using style 101.
 * ============================================================================
 */

/* Verified 0-mhgu-sdk MT Type Table offsets (relative to main_text) */
#define OFF_MT_CRC                0x007CBDB4u /* u32(const char *name, i32 len) */
#define OFF_MT_INIT_DTI           0x007AEDCCu /* u32*(u32 *dti, const char *name, 5x u32) */
#define OFF_MT_FIND_DTI           0x007AEF68u /* const u32*(u32 hash) */
#define OFF_MT_STARTUP_THREAD     0x018A61C8u /* 0x18A6190 + 56 (startup thread ptr) */
#define OFF_NN_GET_CUR_THREAD     0x013EFFD4u /* u32(void) */

/* Custom style identity (10..=65535; 10..=18 are used by Frontier/MHXR) */
#define WORLD_DB_STYLE_ID         101u
#define SDK_MAGIC_HPT1            0x31545048u /* "HPT1" -> mhgu::HunterPartyV1 */
#define SDK_MAGIC_SRG4            0x34475253u /* "SRG4" -> mhgu::StyleRegistryV4 */
#define SDK_MAGIC_SSI4            0x34495353u /* "SSI4" -> mhgu::StyleStartupV4  */
#define SDK_MAGIC_SMN1            0x314E4D53u /* "SMN1" -> mhgu::StyleManualV1   */

/* Verified MHGU 1.4.0 Virtual Addresses (base = 0x00200000) */
#define VA_GET_STICK_WORLD_YAW    0x0047F5D0u /* (player) -> u16 world yaw (0..65535) */
#define OP0_GET_STICK_WORLD_YAW   0xE92D4010u
#define OP1_GET_STICK_WORLD_YAW   0xE1A04000u

#define VA_GET_PARAM              0x00482870u /* hardfp float (player, idx) -> s0 (w11 evade extender params) */
#define OP0_GET_PARAM             0xE302263Cu
#define OP1_GET_PARAM             0xE7900002u

#define VA_DISPATCH               0x00482DA8u /* (player) -> u32 per-logic-frame player dispatch */
#define OP0_DISPATCH              0xE3A01C25u
#define OP1_DISPATCH              0xE1A02000u

#define VA_SET_EVADE_INVINCIBLE   0x004A6844u /* (player, evade_type) */
#define OP0_SET_EVADE_INVINCIBLE  0xE92D48F0u
#define OP1_SET_EVADE_INVINCIBLE  0xE1A04000u

#define VA_CHANGE_ACTION          0x004AB670u /* (player, grp, act, flags) -> void standard action transition */
#define OP0_CHANGE_ACTION         0xE92D47F0u
#define OP1_CHANGE_ACTION         0xE24DD018u

#define VA_EXEC_COMMAND           0x004E9D54u /* (player) -> void per-frame command table executor (0x49BE2C) */
#define OP0_EXEC_COMMAND          0xE92D4FF0u
#define OP1_EXEC_COMMAND          0xE28DB01Cu

#define VA_GET_WEAPON_R_MASK      0x0085F93Cu /* (void) -> u32 native R mask (0x0040 or 0x0800) */
#define OP0_GET_WEAPON_R_MASK     0xE59F001Cu
#define OP1_GET_WEAPON_R_MASK     0xE304146Eu

#define VA_W11_UPDATE_DEMON       0x013C11D0u /* (player) per-frame w11 demon/gauge */
#define OP0_W11_UPDATE_DEMON      0xE92D4830u
#define OP1_W11_UPDATE_DEMON      0xE1A04000u

#define VA_W11_DEMON_DASH         0x013C17DCu /* w11_vt[0x790](player, dir, mode) demon dash kinematics */
#define OP0_W11_DEMON_DASH        0xE92D41F0u
#define OP1_W11_DEMON_DASH        0xED2D8B08u

#define VA_W11_DEMON_FLURRY_1     0x013BC5F4u /* w11 act 0x12 (Blade Dance) handler */
#define OP0_W11_DEMON_FLURRY_1    0xE92D4070u
#define OP1_W11_DEMON_FLURRY_1    0xE24DD008u

/* Verified global manager offsets relative to main_text */
#define OFF_SPLAYER_MGR           0x01885B58u
#define OFF_LOCAL_SLOT_MGR        0x0188CA48u

/* Verified uPlayer field offsets (MHGU 1.4.0, cross-checked against super-wzk/mhgu-mods mhgu-sdk) */
#define UPL_ACT_PHASE             0x0005u /* uint8_t: action state phase (0=init -> 1/2=active) */
#define UPL_SIM_DELTA             0x001Cu /* float: 30fps logic simulation delta (~2.0f at 60fps LMT clock) */
#define UPL_LMT_MOTION_ID         0x04B4u /* uint32_t: current LMT motion ID */
#define UPL_BLEND_COUNTDOWN       0x04F4u /* float: blend countdown (verified NOT hitstop; true hitstop is +0x27AC/+0x27B0) */
#define UPL_ANIM_TOTAL            0x0504u /* float: current LMT animation total frames (60fps) */
#define UPL_MOTION_SPEED          0x050Cu /* float: active cMotion speed multiplier (verified 0x0027B9E8, default 1.0f) */
#define UPL_MODEL_YAW             0x0FECu /* uint16_t: actual model world facing yaw (0..65535) */
#define UPL_DASH_VEL_X            0x1010u /* float: world velocity X (velocity[0]) */
#define UPL_DASH_VEL_Z            0x1018u /* float: world velocity Z (velocity[2]) */
#define UPL_DASH_ACC_X            0x1020u /* float: world acceleration X (acceleration[0]) */
#define UPL_DASH_ACC_Z            0x1028u /* float: world acceleration Z (acceleration[2]) */

#define UPL_EQUIP_INFO_PTR        0x13C4u /* void* */
#define EQUIP_WEAPON_TYPE         0x04D4u /* u8: 11 = Dual Blades (w11) */
#define EQUIP_HUNTING_STYLE       0x04D9u /* u8: 0=Guild..5=Valor */

#define UPL_WEAPON_FLAGS          0x13CCu /* u32: & 1 = commands_enabled / quest init */
#define UPL_HP                    0x13D6u /* int16_t */
#define UPL_STAMINA               0x13E0u /* float: current stamina (max ~1500.0f; evade costs 150.0f) */
#define UPL_STAMINA_MAX           0x13E4u /* float: current max stamina cap (verified at applyStamina 0x4A3F74) */
#define UPL_SHARPNESS_LEVEL       0x13F0u /* int32_t: current sharpness tier (0=Red, 1=Orange, 2=Yellow..6=Purple) */
#define UPL_PAD_HELD              0x13F4u /* uint16_t: menu-filtered native held buttons */
#define UPL_PAD_TRIG              0x13F8u /* uint16_t: menu-filtered native rising-edge buttons */
#define UPL_STICK_MAG             0x1410u /* uint16_t: left stick magnitude (>= 0x32 active) */
#define UPL_WEAPON_CMD_BANK       0x1424u /* uint32_t[4]: parsed weapon command bank (bit 11 = X+A) */
#define UPL_ITEM_SEL_A            0x1434u /* uint8_t: bit 6 (0x40) = item selector active */
#define UPL_COMBO_STATE           0x1444u /* uint32_t: b0=pending, b1=X, b2=A, b6=X+A (verified 0x13BAEF0) */
#define UPL_TARGET_YAW            0x14A0u /* uint32_t: target facing yaw (0..65535 = 360 deg) */
#define UPL_DASH_EXTRA_DUR        0x14B0u /* float: w11_demonDash evade-extender param 0x25 */
#define UPL_ANIM_FRAME            0x14D0u /* float: hitstop-aware 60fps LMT current frame (0x4811D0) */
#define UPL_CMD_TBL_ID            0x24ACu /* uint32_t: active cmd table ID (0x7D0 = w11 Group 0) */
#define UPL_CMD_LATCH             0x24B0u /* uint8_t[0x30]: execCmdTable pre-input latch */
#define UPL_CMD_LATCH_SIZE        0x30u
#define UPL_AIRBORNE              0x2505u /* uint8_t */
#define UPL_ACTION_GROUP          0x2506u /* uint16_t: 0x01=common, 0x10=weapon, 0x40=hit/status */
#define UPL_ACTION_ID             0x250Au /* uint16_t */
#define UPL_ACTION_FLAGS          0x2510u /* uint32_t */
#define UPL_ACTION_FORCED         0x2515u /* uint8_t: bit 2 (0x04) = forced action gate */
#define UPL_WEAPON_DRAWN          0x2749u /* uint8_t: bit0=weapon drawn (vt[0x178]), bit1=aura/HUD flag */
#define UPL_ITEM_SEL_B            0x2770u /* uint8_t: bit 0 (0x01) = item selector active */
#define UPL_DEMON_GAUGE           0x2780u /* int32_t: Demon/Weapon gauge (0..100) */
#define UPL_INVINCIBLE_TIMER      0x2B40u /* float: 30fps evade i-frames */
#define UPL_W11_ARCH_DECAY_TIMER  0x3350u /* float: counts down from 120.0f to drain 2 gauge (1 Alchemy) */
#define UPL_W11_DEMON_FLAGS       0x3370u /* uint8_t: bit0=isDemonMode (vt[0x4C4]), bit1=isArchdemon (vt[0x4C8]) */

/* Verified menu-filtered player button bitmasks (uPlayer + 0x13F4 / 0x13F8, per mhgu-sdk input.rs) */
#define UPL_BTN_Y                 0x0010u
#define UPL_BTN_X                 0x0020u
#define UPL_BTN_R_DEF             0x0040u /* Default R mask; use getWeaponRMask() for swap support */
#define UPL_BTN_B                 0x0080u
#define UPL_BTN_A                 0x0100u
#define UPL_BTN_ZR                0x0800u
#define UPL_BTN_ZL_DEF            0x0200u /* Default ZL mask (verified 0x0085F9B4: cfg[0x446e]==0 -> 0x0200) */
#define UPL_BTN_ZL_SWAP           0x0400u /* Swapped ZL mask (verified 0x0085F9B4: cfg[0x446e]!=0 -> 0x0400) */
#define UPL_COMBO_PENDING         0x0001u /* uPlayer + 0x1444 bit 0: lenient X+A window pending */
#define UPL_COMBO_X               0x0002u /* uPlayer + 0x1444 bit 1: resolved single X pulse (0x13BAFB0) */
#define UPL_COMBO_A               0x0004u /* uPlayer + 0x1444 bit 2: resolved single A pulse (0x13BAFC0) */
#define UPL_COMBO_XA              0x0040u /* uPlayer + 0x1444 bit 6: resolved X+A chord pulse (0x13BAF50) */
#define UPL_WEAPON_CMD_XA_BIT     (1u << 11) /* uPlayer + 0x1424 bit 11: parsed X+A command */
/* Verified at 0x013BAFC0..0x013BB000 & 0x00485E54: single-A sets bits 1 (0x10 L), 2 (0x11 R), 10 (0x1C/0x1D) */
#define W11_CMD_MASK_ROUNDSLASH   ((1u << 1) | (1u << 2) | (1u << 10))

#define W11_CMD_TBL_GROUP0        0x07D0u /* plcmd_w11_guild Group 0 (drawn idle / walk / demon run) */

/* Verified w11 action groups & IDs (from main_image.bin & w11_m0.arc plcmd_w11_guild) */
#define W11_GRP_COMMON            0x0001u
#define W11_GRP_MOVE              0x0002u
#define W11_GRP_WEAPON            0x0010u

/* Common group (grp = 0x01) evades & idle; Move group (grp = 0x02) walk/demon run */
#define W11_ACT_COMMON_IDLE       0x0000u /* Drawn idle (grp=1, act=0; verified 0x002CD7A4) */
#define W11_ACT_MOVE_WALK_RUN     0x0000u /* Drawn walk / Demon run (grp=2, act=0; verified 0x002E5810) */
#define W11_ACT_ROLL_F            0x0006u /* Normal forward roll */
#define W11_ACT_ROLL_L            0x000Du /* Normal left roll */
#define W11_ACT_ROLL_R            0x000Eu /* Normal right roll */
#define W11_ACT_DEMON_DASH_F      0x0040u /* Demon/Archdemon dash forward (vt[0x790]) */
#define W11_ACT_DEMON_DASH_L      0x0041u /* Demon/Archdemon dash left/side */
#define W11_ACT_DEMON_DASH_R      0x0042u /* Demon/Archdemon dash right/side */
#define W11_ACT_DEMON_DASH_SPEC   0x00CCu /* Special demon evade (vt[0x790]) */
#define W11_ACT_DEMON_EVADE_EX    0x00C6u /* Style/exempt evade */

/* Weapon group (grp = 0x10) moves */
#define W11_ACT_NORM_SLASH_1      0x0000u /* Normal double slash opener */
#define W11_ACT_NORM_SLASH_2      0x0001u /* Normal return stroke */
#define W11_ACT_NORM_SLASH_3      0x0002u /* Normal circle slash */
#define W11_ACT_NORM_SPIN_L       0x0003u /* Normal left roundslash */
#define W11_ACT_NORM_SPIN_R       0x0004u /* Normal right roundslash */
#define W11_ACT_NORM_A_CHAIN_1    0x0005u /* Normal A-combo follow-up 1 */
#define W11_ACT_NORM_A_CHAIN_2    0x0006u /* Normal A-combo follow-up 2 */
#define W11_ACT_NORM_LUNGE        0x0007u /* Normal lunging slash (X+A) */
#define W11_ACT_NORM_LUNGE_ALT    0x0009u /* Normal/Arch lunging slash alt */
#define W11_ACT_NORM_DRAW_SLASH   0x000Cu /* Unsheathe double slash opener */
#define W11_ACT_DEMON_ENTER_1     0x000Du /* Vanilla draw/enter Demon Mode (anim 0x1479) */
#define W11_ACT_DEMON_ENTER_2     0x000Eu /* Vanilla combo enter Demon Mode (anim 0x139A) */
#define W11_ACT_DEMON_EXIT        0x000Fu /* Vanilla exit Demon Mode (anim 0x139B) */
#define W11_ACT_DEMON_SPIN_L      0x0010u /* Demon left roundslash (anim 0x13F3) */
#define W11_ACT_DEMON_SPIN_R      0x0011u /* Demon right roundslash (anim 0x13F2) */
#define W11_ACT_DEMON_FLURRY_1    0x0012u /* Blade Dance / Demon Flurry (anim 0x13F7) */
#define W11_ACT_DEMON_FLURRY_2    0x0013u /* Low-sharpness (Red/Orange) Demon Dance abort stagger (anim 5221) */
#define W11_ACT_EVADE_RISING      0x0015u /* Post-roll/dash rising slash (anim 0x13F6, flags 0x1000) */
#define W11_ACT_DEMON_SLASH_1     0x0016u /* Demon Fangs (X opener, anim 0x13FE) */
#define W11_ACT_DEMON_SLASH_2     0x0017u /* Twofold / Sixfold Demon Slash (X combo, anim 0x13FA) */
#define W11_ACT_ARCH_SLASH_1      0x0018u /* Archdemon double slash opener */
#define W11_ACT_ARCH_SLASH_2      0x0019u /* Archdemon return stroke */
#define W11_ACT_ARCH_SLASH_3      0x001Au /* Archdemon circle slash */
#define W11_ACT_ARCH_FLURRY       0x001Bu /* Archdemon Demon Flurry (X+A, anim 0x13FF, -20 gauge) */
#define W11_ACT_ARCH_SPIN_L       0x001Cu /* Archdemon A-combo roundslash L */
#define W11_ACT_ARCH_SPIN_R       0x001Du /* Archdemon A-combo roundslash R */
#define W11_ACT_DEMON_SLASH_ALT   0x001Eu /* Demon X opener alt (anim 0x13FB) */
#define W11_ACT_SPIN_RUSH_INIT    0x003Au /* Spin Rush windup->rush (anim 0x1400 -> 0x1401) */
#define W11_ACT_SPIN_RUSH_STAND   0x003Bu /* Demon/Archdemon Spin Rush opener (anim 0x1401, 0 gauge) */
#define W11_ACT_SPIN_RUSH_COMBO   0x003Cu /* Demon/Archdemon Spin Rush combo (anim 0x1401, 0 gauge) */
#define W11_ACT_SPIN_RUSH_DRAW    0x003Du /* Draw/unsheathe Spin Rush (anim 0x1478, 0 gauge) */
#define W11_ACT_DEMON_ENTER_3     0x0044u /* Vanilla drawn enter Demon Mode (anim 0x139A) */

#define WEAPON_ID_DUAL_BLADES     11u
#define DEMON_GAUGE_MAX           100

/* Exported shared state block (M2 v2.0; prefix layout backward-compatible with M1) */
typedef struct WdbSharedState {
    uint32_t magic;            /* 'WDB2' = 0x32424457 */
    uint32_t version;          /* 0x00020000 (M2 v2.0) */
    uint8_t  enabled;
    uint8_t  is_db_equipped;
    uint8_t  control_scheme;   /* 0 = GU (R Demon), 1 = World (ZR Demon) */
    uint8_t  style_id;
    uint16_t action_group;
    uint16_t action_id;
    uint32_t action_flags;
    float    invincible_timer;
    uint32_t dash_boost_count;
    /* M2 additions */
    uint8_t  is_demon_mode;
    uint8_t  is_archdemon;
    uint8_t  style_active;     /* 1 when World DB rules apply to current style */
    uint8_t  _pad0;
    int32_t  demon_gauge;
    float    stamina;
    uint32_t quick_toggle_count;
    uint32_t dash_cancel_count;
    uint32_t rush_cancel_count;
    uint32_t turn_adjust_count;
    uint8_t  art_slots_override;
    uint8_t  _pad1[3];
} WdbSharedState;

FORGE_EXPORT WdbSharedState wdb_shared_state = {
    .magic = 0x32424457u, .version = 0x00020000u
};

typedef uint32_t (*fn_get_stick_yaw_t)(void *player);
typedef uint32_t (*fn_get_r_mask_t)(void);
typedef void (*fn_change_action_t)(void *player, uint32_t grp, uint32_t act, uint32_t flags);
typedef void (*fn_set_evade_t)(void *player, uint32_t evade_type);
typedef void (*fn_exec_command_t)(void *player);
typedef uint32_t (*fn_dispatch_t)(void *player);
typedef void (*fn_w11_update_demon_t)(void *player);
typedef void (*fn_w11_demon_dash_t)(void *player, uint32_t dir, uint32_t mode);
typedef void (*fn_w11_demon_flurry1_t)(void *player, uint32_t mode);
typedef void (*fn_vtable_demon_t)(void *player, uint32_t mode);

/* ============================================================================
 * 0-mhgu-sdk C ABI Definitions (verified against StyleRegistryV4 & db_extreme)
 * ============================================================================ */
typedef struct MhguPublished {
    uint32_t    dti[8];
    uint32_t    magic;
    const void *api;
} MhguPublished;

typedef void (*fn_sdk_init_cb_t)(void);

typedef struct MhguStartupService {
    void (*enqueue)(fn_sdk_init_cb_t init_cb);
    void (*drain)(void);
} MhguStartupService;

typedef struct MhguStyle {
    uint32_t id;          /* +0x00: custom style ID (10..65535) */
    uint32_t weapon;      /* +0x04: GU weapon type (11 = Dual Blades) */
    void    *encode;      /* +0x08: Option<Motion> (NULL = native) */
    void    *decode;      /* +0x0C: Option<Motion> (NULL = native) */
    uint8_t  independent; /* +0x10: 1 = neutral Guild base & hide Valor HUD */
    uint8_t  art_slots;   /* +0x11: 0..3 Hunter Art slots */
    uint8_t  _pad[2];     /* +0x12..0x13 */
    void    *controls;    /* +0x14: Option<&HunterController> (NULL = passive native moveset) */
    void    *request;     /* +0x18: Option<Request> */
    uint32_t actions[8];  /* +0x1C..0x3B: private action bitset */
    void    *guard;       /* +0x3C: Option<guard::Policy> */
    void    *commands;    /* +0x40: Option<command::Bind> */
} MhguStyle;

_Static_assert(sizeof(MhguStyle) == 0x44u, "MhguStyle size mismatch");
_Static_assert(offsetof(MhguStyle, independent) == 0x10u, "independent offset mismatch");
_Static_assert(offsetof(MhguStyle, art_slots)   == 0x11u, "art_slots offset mismatch");
_Static_assert(offsetof(MhguStyle, controls)    == 0x14u, "controls offset mismatch");
_Static_assert(offsetof(MhguStyle, actions)     == 0x1Cu, "actions offset mismatch");
_Static_assert(offsetof(MhguStyle, commands)    == 0x40u, "commands offset mismatch");

typedef struct MhguStyleServiceV4 {
    uint32_t (*reg)(const MhguStyle *style, const char *name, const char *details);
    uint32_t (*selected)(uint32_t weapon);
    uint32_t (*attack)(uint32_t actor, const void *attack);
    uint32_t (*take_guard)(uint32_t actor);
} MhguStyleServiceV4;

/* SDK HunterPartyV1. dual_blades_extreme.nro 0x1ab40 / 0x1abec resolves
 * a generation-checked handle before querying the hunter's current style. */
typedef struct MhguHunterRef {
    const void *player;
    uint32_t generation;
    uint8_t slot, kind; /* 1 = local, 2 = replicated */
    uint16_t reserved;
} MhguHunterRef;

typedef struct MhguHunterPartyV1 {
    void *snapshot;
    uint32_t (*resolve)(const void *player, MhguHunterRef *out);
    void *unused[6];
    uint32_t (*style)(const MhguHunterRef *hunter);
} MhguHunterPartyV1;

_Static_assert(sizeof(MhguHunterRef) == 12, "HPT1 hunter layout");
_Static_assert(offsetof(MhguHunterPartyV1, style) == 0x20, "HPT1 style offset");

typedef struct MhguManualServiceV1 {
    bool (*bind)(uint32_t style_id, const uint8_t *text_ptr, size_t text_len);
} MhguManualServiceV1;

typedef uint32_t (*fn_mt_crc_t)(const char *name, int32_t len);
typedef const uint32_t *(*fn_mt_find_dti_t)(uint32_t hash);
typedef uint32_t *(*fn_mt_init_dti_t)(uint32_t *dti, const char *name,
                                      uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t e);
typedef uint32_t (*fn_nn_cur_thread_t)(void);

static const MhguStyle g_world_db_style = {
    WORLD_DB_STYLE_ID,
    WEAPON_ID_DUAL_BLADES,
    NULL,
    NULL,
    1u, /* independent: neutral Guild moveset base, hides Valor HUD */
    3u, /* art_slots: 3 Hunter Art slots */
    {0u, 0u},
    NULL, /* passive style: keep full native w11 moveset & demon animations */
    NULL,
    {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u},
    NULL,
    NULL
};

static const char g_world_style_name[] = "世界风格双剑";
static const char g_world_style_desc[] =
    "照搬世界双刀完整派生与360度自由转向，\r\n"
    "进出鬼人化0耐力消耗、滑步对齐世界原版距离。\r\n"
    "鬼人/强化按A出小陀螺突进，二回旋斩接ZL钩爪升龙软化，\r\n"
    "收招按B鬼人滑步取消，开放3个狩技槽。\r\n"
    "详见猎人笔记的武器操作指南。";

static const char g_world_style_manual[] =
    "世界风格双剑 基本操作（照搬世界/冰原派生）\r\n"
    "{R} / {ZR}\t进出鬼人化动作0耐力消耗（收招可快速开关）\r\n"
    "鬼人 {X}\t鬼人反手斩 → 二连/六连斩（末段可循环）\r\n"
    "鬼人/强化 {A}\t鬼人突进连斩（小陀螺）→ 左右回旋斩 → 二回旋斩\r\n"
    "鬼人 {X}+{A}\t鬼人乱舞 / 鬼人强化 {X}+{A} 鬼人强化连斩\r\n"
    "二回旋斩后 {ZL}\t冰原钩爪升龙上身挂怪（鬼人 {A}→{A}→{ZL}）\r\n"
    "挂怪期间 {X}/{B}\t处决并软化该部位（3分钟）/ 按 {B} 主动松手\r\n"
    "{B}\t世界原版距离鬼人滑步（全向转向/支持后摇取消）\r\n"
    "滑步后 {A}/{X}\t派生小陀螺突进 / 鬼人反手斩\r\n"
    "{ANALOG}\t攻击起手、连段与后/斜向滑步360度自由转向\r\n"
    "狩技槽\t独立解锁3个狩技槽并单独存档\r\n"
    "\r\n"
    "<COL FFD25AFF>世界风格双剑 特性说明</COL>\r\n"
    "・进/出鬼人化动作期间耐力消耗为0，鬼人化持续\r\n"
    "  期间按世界节奏正常消耗耐力（可在菜单微调）。\r\n"
    "・鬼人滑步1.00x对齐《世界》原版无回距距离，兼容\r\n"
    "  回避距离UP且无穿墙风险（菜单可调0.60x-3.00x）。\r\n"
    "・鬼人二回旋斩后按ZL可派生冰原钩爪升龙，挂怪后\r\n"
    "  按X处决软化部位（持续3分钟，触发弱点特效）。\r\n"
    "・采用独立狩猎风格存档，不覆盖原版六种风格，\r\n"
    "  可与极之形双剑共存自由切换。";

static const MhguHunterPartyV1 *g_sdk_party;
static MhguHunterRef g_active_hunter;
static uint8_t g_active_base_style;
static const MhguStyleServiceV4 *g_sdk_style_api  = NULL;
static bool                      g_sdk_registered = false;
static bool                      g_sdk_manual_ok  = false;
static uint32_t                  g_sdk_reg_err    = 0xFFFFFFFFu;

/* Process-lifetime fallback startup queue if our NRO loads before 0-mhgu-sdk */
#define SDK_QUEUE_CAP 32
static fn_sdk_init_cb_t g_sdk_queue_cbs[SDK_QUEUE_CAP];
static uint32_t         g_sdk_queue_len = 0;
static MhguPublished    g_sdk_startup_pub;
static bool             g_sdk_startup_published = false;

static uint32_t              g_main_text              = 0;
static uint32_t              g_addr_get_param         = 0;
static fn_get_stick_yaw_t    g_fn_get_stick_yaw       = NULL;
static fn_get_r_mask_t       g_fn_get_r_mask          = NULL;
static fn_change_action_t    g_fn_change_action       = NULL;
static fn_set_evade_t        g_orig_set_evade         = NULL;
static fn_exec_command_t     g_orig_exec_command      = NULL;
static fn_dispatch_t         g_orig_dispatch          = NULL;
static fn_w11_update_demon_t   g_orig_w11_update_demon  = NULL;
static fn_w11_demon_dash_t     g_orig_w11_demon_dash    = NULL;
static fn_w11_demon_flurry1_t  g_orig_w11_demon_flurry1 = NULL;

typedef struct WdbFlurrySharpGuard {
    void    *pl;
    int32_t  saved_level;
    bool     active;
} WdbFlurrySharpGuard;

static WdbFlurrySharpGuard g_flurry_sharp_guard = { NULL, 0, false };

static bool g_hook_evade_ok    = false;
static bool g_hook_exec_ok     = false;
static bool g_hook_dispatch_ok = false;
static bool g_hook_demon_ok    = false;
static bool g_hook_dash_ok     = false;
static bool g_hook_flurry1_ok  = false;
static bool g_fn_action_ok     = false;
static bool g_fn_yaw_ok        = false;
static bool g_fn_rmask_ok      = false;
static bool g_fn_param_ok      = false;

/* ============================================================================
 * M2 Configurable Parameters (live-tunable in Forge menu)
 * ============================================================================ */
static bool  g_cfg_enable              = true;
static int   g_cfg_control_scheme      = 0;     /* 0=GU (R Demon), 1=World (ZR Demon) */
static bool  g_cfg_show_hud            = false;

/* World Dash & Evade */
static bool  g_cfg_dash_iframe_on      = true;
static int   g_cfg_dash_iframes        = 10;    /* 30fps frames (~0.33s) */
static float g_cfg_dash_dist_scale     = 1.00f; /* 1.00x = authentic MHW no-EE Demon Dash distance */
static float g_cfg_dash_stamina_refund = 45.0f; /* Stamina refunded on Demon/Archdemon dash (1500 scale; dash costs 150) */
static bool  g_cfg_dash_recovery_half  = true;  /* MHW video-aligned dash recovery (18f atk / 22f chain / 25f run) */
static float g_cfg_hitbox_reach_scale  = 2.50f; /* 2.50x base Dual Blades attack hitbox reach & radius (2x prior 1.25x) */
static float g_cfg_dance_reach_mult    = 1.50f; /* 1.50x extra reach multiplier for Blade Dance (2.50 * 1.50 = 3.75x) */
static float g_cfg_motion_speed_mult   = 1.00f; /* Global multiplier on top of per-move MHW speed profile */
static bool  g_cfg_world_mv_on         = true;  /* Align all Dual Blades Motion Values to MHW/Iceborne exact values */
static float g_cfg_mv_scale            = 1.50f; /* Global 1.50x Motion Value multiplier across ALL Dual Blades moves */

/* World Demon Mode Stamina & Gauge Economy */
static bool  g_cfg_toggle_zero_stam    = true;  /* Enter/Exit Demon Mode animation costs 0 stamina */
static bool  g_cfg_demon_economy_on    = true;
static float g_cfg_demon_drain_scale   = 0.65f; /* 0.65x World Demon continuous stamina drain */
static float g_cfg_arch_decay_scale    = 0.50f; /* 0.50x Archdemon gauge decay speed */
static float g_cfg_gauge_gain_mult     = 1.25f; /* 1.25x Demon gauge build rate */

/* World Moveset & Cancel Flow State Machine */
static bool  g_cfg_world_moveset_on    = true;  /* Full MHW Dual Blades combo & cancel tree */
static bool  g_cfg_quick_demon_toggle  = true;  /* Fast Demon toggle during attack recovery / post-dash */
static bool  g_cfg_world_dash_cancel   = true;  /* Cancel attack recovery into directional Demon Dash (B) */
static bool  g_cfg_world_rush_cancel   = true;  /* World A -> Spin Rush (0x3B / 0x3C) */
static int   g_cfg_cancel_frame_offset = 0;     /* LMT 60fps cancel window offset (0 = exact vanilla window) */

/* World-LS-Style Startup-Only Turning (locked mid-swing except Roundslash) */
static bool  g_cfg_world_turning_on    = true;  /* Startup-only eased re-aim (t*(2-t)), locked mid-attack except Roundslash */
static int   g_cfg_turn_normal_max_deg = 20;    /* Max startup turn for normal/demon slashes (World LS: 3641 = 20 deg) */
static int   g_cfg_turn_heavy_max_deg  = 45;    /* Max startup turn for Spin Rush / Blade Dance (World LS: 8192 = 45 deg) */
static int   g_cfg_turn_spin_deg       = 18;    /* Max deg/frame steering allowed ONLY during Roundslash (0x03/04/10/11/1C/1D) */

/* Diagnostics */
static bool g_cfg_log_transitions      = false;

/* M3 Audio / Red-Black VFX / MHW Retarget Motion Toggles */
static bool g_cfg_m3_audio_on          = true;  /* MHW Dual Blades native DSPADPCM audio bank */
static bool g_cfg_m3_fx_on             = true;  /* Red-Black Demon native PEL/EFL particles & glow */
static bool g_cfg_tender_fx_on         = true;  /* Tenderized monster part amber-gold 3D VFX */
static float g_cfg_tender_fx_scale     = 1.00f; /* Tenderized part VFX scale multiplier (0.60..1.60) */
static bool g_cfg_m3_mot_on            = true;  /* MHW retargeted locomotion/dash/toggle animations */
static bool g_cfg_m3_mot_attacks_on    = true;  /* MHW retargeted Demon X1/X2/X3 & Spin Rush */
static bool g_cfg_m3_mot_dance_on      = true;  /* 269f MHW Blade Dance with full 16-hit PMA & grip fix */
static int  g_cfg_dir_type             = 0;     /* B5: 0=Type 1 (Camera-relative), 1=Type 2 (Character-relative) */
static bool g_cfg_world_hitstop_on     = true;  /* C2: Exact wp02.col Hitstop duration (+0x27AC/+0x27B0) */
static bool g_cfg_world_trans_on       = true;  /* B2: Exact mMotionTransRateZ/X root-motion scaling */
static bool g_cfg_world_mbd_on         = true;  /* B2: Exact w02_00.mbd blend & start frames */
static bool g_cfg_world_shake_on       = true;  /* E3: wp02_shake.csk camera shake curves */
static bool g_cfg_world_camera_on      = true;  /* E4: wp02_setting.cms camera FOV/offset zoom */

/* MHW 3-stage Demon X combo tracker (0=inactive, 1=DemonFangs 123, 2=Twofold 114, 3=Sixfold 129) */
static uint8_t g_wdb_demon_x_stage     = 0u;
static bool    g_speed_override_active = false;
static float   g_native_speed           = 1.00f;
static float   g_dbg_cur_speed         = 1.00f;

/* World-LS-style per-attack startup-only turning & mid-attack yaw lock */
typedef struct WdbTurnState {
    bool     active;
    uint16_t grp;
    uint16_t act;
    uint8_t  last_phase;
    bool     is_roundslash;
    uint16_t origin_yaw;
    int32_t  delta_yaw;
    uint16_t cur_yaw;
    uint16_t locked_yaw;
    float    duration;
    float    age;
} WdbTurnState;

static WdbTurnState g_turn_state       = {0};

static void     wdb_m3_register_sdk_assets(void);
static void     wdb_m3_init(void);
static void     wdb_m3_combat_tick(void *pl, uint16_t grp, uint16_t act, uint32_t act_frames);
static uint32_t wdb_get_active_custom_slot(const void *pl);
static float    wdb_mhw_compute_speed(const void *pl, uint16_t grp, uint16_t act);
static void     wdb_mhw_apply_turning_pre(void *pl, uint16_t grp, uint16_t act);
static void     wdb_mhw_reset_runtime(void *pl);
static void wdb_air_reset(void *pl);
static bool wdb_air_command(void *pl, uint16_t grp);
static void wdb_air_dispatch(void *pl, bool rush);
static void wdb_air_watchdog(void *pl);
static bool wdb_claw_command(void *pl, uint16_t grp, uint16_t act);
static bool wdb_claw_dispatch(void *pl);
static bool wdb_pos_lock_active(const void *pl);
static bool wdb_claw_invincible(const void *pl);
static void wdb_claw_watchdog(void *pl);
static void wdb_claw_draw_tender_scars(void);
static void __attribute__((unused)) wdb_fx_emit_at(void *pl, WdbFxEventId evt, float px, float py, float pz);
static void wdb_claw_leave(void *pl);

/* Logic-frame input buffer (synced directly with uPlayer + 0x13F4/13F8/1444 inside execCmdTable) */
typedef struct InputBuffer {
    int btn_x;
    int btn_a;
    int btn_b;
    int btn_demon;
    int btn_xa;
} InputBuffer;

static InputBuffer g_input_buf         = {0, 0, 0, 0, 0};
static bool        g_a_consumed_press  = false; /* Deduplicate pad_trig vs delayed UPL_COMBO_A */
static bool        g_x_consumed_press  = false; /* Deduplicate pad_trig vs delayed UPL_COMBO_X */
static bool        g_hook_set_spd_ok   = false; /* Installed uCharacter::setMotionSpeed hook (0x0073A0F8) */
static uint32_t    g_toggle_cooldown   = 0;
static uint32_t    g_toggle_stam_grace = 0; /* Zero-stamina protection window on quick toggle */
static uint32_t    g_cancel_cooldown   = 0;
static uint16_t    g_cur_act_grp       = 0xFFFFu;
static uint16_t    g_cur_act_id        = 0xFFFFu;
static uint32_t    g_cur_act_frames    = 0;
static int32_t     g_prev_demon_gauge  = 0;
static float       g_gauge_frac_accum  = 0.0f;
static uint32_t    g_dbg_cmd_tbl       = 0;
static uint32_t    g_dbg_cmd_bank0     = 0;
static uint16_t    g_dbg_pad_held      = 0;
static uint16_t    g_dbg_pad_trig      = 0;
static uint32_t    g_dbg_pad_comb      = 0;
static uint8_t     g_dbg_act_phase     = 0;
static float       g_dbg_anim_frame    = 0.0f;
static uint16_t    g_last_mod_grp      = 0xFFFFu;
static uint16_t    g_last_mod_act      = 0xFFFFu;
static uint32_t    g_last_mod_seq      = 0u;
static float       g_hud_stamina_max   = 1500.0f;
static uint32_t    g_dash_ext_count     = 0;
static float       g_dbg_dash_v0        = 0.0f;
static float       g_dbg_dash_acc       = 0.0f;

/* Rolling Action Transition History */
#define HIST_CAP 8
typedef struct ActionHistEntry {
    uint16_t grp;
    uint16_t act;
    uint32_t flags;
    uint32_t frame;
    uint32_t bank0;
    uint8_t  by_mod;
} ActionHistEntry;

static ActionHistEntry g_hist[HIST_CAP];
static uint32_t        g_hist_count = 0;
static uint32_t        g_frame_seq  = 0;
static uint16_t        g_last_grp   = 0xFFFFu;
static uint16_t        g_last_act   = 0xFFFFu;

/* Read-only uPlayer Offset Diff Probe (kept for M3 research) */
#define PROBE_WORDS 1024
#define DIFF_MAX    16

typedef struct ProbeDiff {
    uint32_t offset;
    uint32_t before_u32;
    uint32_t after_u32;
} ProbeDiff;

static int       g_probe_region_idx = 2; /* default +0x3000..3FFF */
static uint32_t  g_probe_snap[PROBE_WORDS];
static bool      g_probe_has_snap   = false;
static ProbeDiff g_probe_diffs[DIFF_MAX];
static int       g_probe_diff_count = 0;

/* ============================================================================
 * Helpers
 * ============================================================================ */

static inline bool valid_ptr(uintptr_t p) {
    return p >= 0x00100000u && p < 0xF0000000u && ((p & 3u) == 0u);
}

static inline float clampf(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void *get_local_player(void) {
    if (!g_main_text) return NULL;
    uintptr_t mgr = *(const volatile uintptr_t *)(uintptr_t)(g_main_text + OFF_SPLAYER_MGR);
    uintptr_t lsm = *(const volatile uintptr_t *)(uintptr_t)(g_main_text + OFF_LOCAL_SLOT_MGR);
    if (!valid_ptr(mgr) || !valid_ptr(lsm)) return NULL;
    uint32_t slot = *(const volatile uint32_t *)(lsm + 0x30u);
    if (slot > 3u) return NULL;
    uintptr_t pl = *(const volatile uintptr_t *)(mgr + 0x1Cu + slot * 4u);
    if (!valid_ptr(pl)) return NULL;
    return (void *)pl;
}

static bool read_weapon_style(const void *player, uint8_t *out_weapon, uint8_t *out_style) {
    uintptr_t eq = *(const volatile uintptr_t *)((const uint8_t *)player + UPL_EQUIP_INFO_PTR);
    if (!valid_ptr(eq)) return false;
    *out_weapon = *(const volatile uint8_t *)(eq + EQUIP_WEAPON_TYPE);
    *out_style  = *(const volatile uint8_t *)(eq + EQUIP_HUNTING_STYLE);
    return true;
}

static bool str_eq(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (*a != *b) return false;
        a++;
        b++;
    }
    return *a == *b;
}

static size_t str_len_bytes(const char *s) {
    size_t n = 0;
    if (!s) return 0;
    while (s[n] != '\0') n++;
    return n;
}

static bool sdk_on_game_thread(void) {
    if (!g_main_text) return false;
    uint32_t owner = *(const volatile uint32_t *)(uintptr_t)(g_main_text + OFF_MT_STARTUP_THREAD);
    if (owner == 0u) return false;
    fn_nn_cur_thread_t cur_fn = (fn_nn_cur_thread_t)(uintptr_t)(g_main_text + OFF_NN_GET_CUR_THREAD);
    return cur_fn() == owner;
}

static const uint32_t *sdk_find_descriptor(const char *name) {
    if (!g_main_text || !name) return NULL;
    fn_mt_crc_t crc_fn = (fn_mt_crc_t)(uintptr_t)(g_main_text + OFF_MT_CRC);
    fn_mt_find_dti_t find_fn = (fn_mt_find_dti_t)(uintptr_t)(g_main_text + OFF_MT_FIND_DTI);
    uint32_t hash = crc_fn(name, -1) & 0x7FFFFFFFu;
    return find_fn(hash);
}

static const void *sdk_find_service(const char *name, uint32_t magic) {
    const uint32_t *ptr = sdk_find_descriptor(name);
    if (!ptr) return NULL;
    const char *found_name = (const char *)(uintptr_t)ptr[1];
    if (!str_eq(found_name, name)) return NULL;
    const MhguPublished *pub = (const MhguPublished *)ptr;
    if (pub->magic != magic) return NULL;
    return pub->api;
}

static bool sdk_publish_service(MhguPublished *storage, const char *name, uint32_t magic, const void *api) {
    if (!g_main_text || !storage || !name || !api) return false;
    if (sdk_find_descriptor(name) != NULL) return false;
    for (int i = 0; i < 8; i++) storage->dti[i] = 0u;
    storage->magic = magic;
    storage->api   = api;
    fn_mt_init_dti_t init_fn = (fn_mt_init_dti_t)(uintptr_t)(g_main_text + OFF_MT_INIT_DTI);
    init_fn(storage->dti, name, 0u, 0u, 0u, 0u, 0u);
    return true;
}

static void sdk_local_enqueue(fn_sdk_init_cb_t cb) {
    if (!cb || g_sdk_queue_len >= SDK_QUEUE_CAP) return;
    g_sdk_queue_cbs[g_sdk_queue_len++] = cb;
}

static void sdk_local_drain(void) {
    uint32_t count = g_sdk_queue_len;
    g_sdk_queue_len = 0;
    for (uint32_t i = 0; i < count; i++) {
        fn_sdk_init_cb_t cb = g_sdk_queue_cbs[i];
        g_sdk_queue_cbs[i] = NULL;
        if (cb) cb();
    }
}

static const MhguStartupService g_sdk_local_startup = {
    sdk_local_enqueue,
    sdk_local_drain
};

static void register_world_style_cb(void) {
    if (g_sdk_registered) return;
    const MhguStyleServiceV4 *reg_api =
        (const MhguStyleServiceV4 *)sdk_find_service("mhgu::StyleRegistryV4", SDK_MAGIC_SRG4);
    if (!reg_api || !reg_api->reg || !reg_api->selected) {
        forge_log(FORGE_LOG_WARN, "[world_db] 0-mhgu-sdk StyleRegistryV4 unavailable");
        return;
    }
    uint32_t rc = reg_api->reg(&g_world_db_style, g_world_style_name, g_world_style_desc);
    g_sdk_reg_err = rc;
    if (rc != 0u) {
        forge_log(FORGE_LOG_ERROR, "[world_db] StyleRegistryV4.register failed: rc=%u (id=%u)",
                  (unsigned)rc, (unsigned)WORLD_DB_STYLE_ID);
        return;
    }
    g_sdk_party = sdk_find_service("mhgu::HunterPartyV1", SDK_MAGIC_HPT1);
    g_sdk_style_api  = reg_api;
    g_sdk_registered = true;
    forge_log(FORGE_LOG_INFO,
              "[world_db] Registered standalone style '%s' (ID=%u, weapon=11, art_slots=3)",
              g_world_style_name, (unsigned)WORLD_DB_STYLE_ID);

    const MhguManualServiceV1 *man_api =
        (const MhguManualServiceV1 *)sdk_find_service("mhgu::StyleManualV1", SDK_MAGIC_SMN1);
    if (man_api && man_api->bind) {
        g_sdk_manual_ok = man_api->bind(
            WORLD_DB_STYLE_ID,
            (const uint8_t *)g_world_style_manual,
            str_len_bytes(g_world_style_manual));
        forge_log(FORGE_LOG_INFO, "[world_db] StyleManualV1 bind=%s",
                  g_sdk_manual_ok ? "OK" : "FAIL");
    }

    wdb_m3_register_sdk_assets();
}

static void sdk_register_when_ready(void) {
    if (!sdk_on_game_thread()) {
        forge_log(FORGE_LOG_WARN, "[world_db] Not on game thread during init; skipping SDK queue");
        return;
    }
    if (sdk_find_service("mhgu::StyleRegistryV4", SDK_MAGIC_SRG4) != NULL) {
        register_world_style_cb();
        return;
    }
    const MhguStartupService *queue =
        (const MhguStartupService *)sdk_find_service("mhgu::StyleStartupV4", SDK_MAGIC_SSI4);
    if (queue && queue->enqueue) {
        queue->enqueue(register_world_style_cb);
        forge_log(FORGE_LOG_INFO, "[world_db] Queued style registration on existing StyleStartupV4");
        return;
    }
    if (!g_sdk_startup_published &&
        sdk_publish_service(&g_sdk_startup_pub, "mhgu::StyleStartupV4", SDK_MAGIC_SSI4, &g_sdk_local_startup)) {
        g_sdk_startup_published = true;
        sdk_local_enqueue(register_world_style_cb);
        forge_log(FORGE_LOG_INFO, "[world_db] Published StyleStartupV4 queue awaiting 0-mhgu-sdk");
    }
}

/* SRG4 +4 (SDK 0x1101b0) can fall back to a per-weapon selection.
 * HPT1 +0x20 (0x10e3bc) validates the actual actor. The native style byte
 * is only a carrier (even 5 is possible for 101), never a custom style ID. */
static bool wdb_selected(void) {
    return g_cfg_enable && g_sdk_registered && g_sdk_style_api &&
           g_sdk_style_api->selected &&
           g_sdk_style_api->selected(WEAPON_ID_DUAL_BLADES) == WORLD_DB_STYLE_ID;
}

static bool wdb_resolve_local(const void *pl, MhguHunterRef *hunter) {
    return g_sdk_party && g_sdk_party->resolve && g_sdk_party->style &&
           g_sdk_party->resolve(pl, hunter) && hunter->player == pl &&
           hunter->kind == 1u && hunter->slot < 4u;
}

/* A worker may revoke eligibility, never grant it. As in Frontier, only
 * resolve actor handles on the game thread. Check equipment on every hook. */
static bool wdb_active_for(const void *pl) {
    uint8_t weapon, base;
    return pl && pl == g_active_hunter.player && pl == get_local_player() &&
           read_weapon_style(pl, &weapon, &base) && weapon == WEAPON_ID_DUAL_BLADES &&
           base == g_active_base_style && wdb_selected() &&
           g_sdk_party && g_sdk_party->style &&
           g_sdk_party->style(&g_active_hunter) == WORLD_DB_STYLE_ID;
}

static bool wdb_refresh_style(void *pl);

static float get_stamina_max(const void *player) {
    if (!player) return 1500.0f;
    float mx = *(const volatile float *)((const uint8_t *)player + UPL_STAMINA_MAX);
    if (mx >= 250.0f && mx <= 3000.0f) return mx;
    return 1500.0f;
}

/* Call MHGU hardfp float getParam(player, idx) at VA 0x00482870 safely from softfp C */
static float call_get_param_f32(void *player, uint32_t param_idx) {
    if (!g_fn_param_ok || !g_addr_get_param || !player) return 0.0f;
    uintptr_t tbl = *(const volatile uintptr_t *)((const uint8_t *)player + 0x263Cu);
    if (!valid_ptr(tbl)) return 0.0f;
    register uint32_t r0  __asm__("r0")  = (uint32_t)(uintptr_t)player;
    register uint32_t r1  __asm__("r1")  = param_idx;
    register uint32_t r12 __asm__("r12") = g_addr_get_param;
    __asm__ volatile(
        "blx r12\n\t"
        "vmov r0, s0\n\t"
        : "+r"(r0), "+r"(r1), "+r"(r12)
        :
        : "r2", "r3", "lr", "cc", "memory",
          "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7",
          "s8", "s9", "s10", "s11", "s12", "s13", "s14", "s15"
    );
    union { uint32_t u; float f; } cv;
    cv.u = r0;
    return cv.f;
}

/* Matches mhgu-sdk movement::ground_idle(current) + drawn idle 1:48 + Group 0 cmd_tbl fallback */
static bool is_ground_idle_move(uint16_t grp, uint16_t act, uint32_t cmd_tbl) {
    if (grp == W11_GRP_COMMON && (act == 0u || act == 46u || act == 48u)) return true;
    if (grp == W11_GRP_MOVE   && (act == 0u || act == 30u)) return true;
    if (cmd_tbl == W11_CMD_TBL_GROUP0 && grp != W11_GRP_WEAPON) return true;
    return false;
}

static bool is_any_menu_open(void) {
    if (forge_graphics_isMenuVisible()) return true;
    if (forge_graphics_isMenuOpen && forge_graphics_isMenuOpen()) return true;
    return false;
}

static bool is_weapon_drawn(const void *player) {
    uint8_t st = *(const volatile uint8_t *)((const uint8_t *)player + UPL_WEAPON_DRAWN);
    return (st & 0x01u) != 0u;
}

static bool is_demon_mode(const void *player) {
    uint8_t fl = *(const volatile uint8_t *)((const uint8_t *)player + UPL_W11_DEMON_FLAGS);
    return (fl & 0x01u) != 0u;
}

static bool is_archdemon_active(const void *player) {
    uint8_t fl = *(const volatile uint8_t *)((const uint8_t *)player + UPL_W11_DEMON_FLAGS);
    return (fl & 0x02u) != 0u;
}

static bool is_known_dash_action(uint16_t grp, uint16_t act) {
    return (grp == W11_GRP_COMMON) &&
           ((act >= W11_ACT_DEMON_DASH_F && act <= W11_ACT_DEMON_DASH_R) ||
            act == W11_ACT_DEMON_DASH_SPEC || act == W11_ACT_DEMON_EVADE_EX);
}

static bool is_known_roll_action(uint16_t grp, uint16_t act) {
    return (grp == W11_GRP_COMMON) &&
           (act == W11_ACT_ROLL_F || act == W11_ACT_ROLL_L || act == W11_ACT_ROLL_R);
}

static bool is_known_rush_action(uint16_t grp, uint16_t act) {
    return (grp == W11_GRP_WEAPON) &&
           (act == W11_ACT_SPIN_RUSH_INIT ||
            act == W11_ACT_SPIN_RUSH_STAND ||
            act == W11_ACT_SPIN_RUSH_COMBO ||
            act == W11_ACT_SPIN_RUSH_DRAW);
}

/* Read authoritative hitstop-aware 60fps LMT current animation frame (verified at 0x004811D0) */
static float get_anim_frame(const void *player) {
    if (!player) return 0.0f;
    return *(const volatile float *)((const uint8_t *)player + UPL_ANIM_FRAME);
}

/* Apply optional user LMT cancel offset without bypassing phase locks or allowing mid-swing cuts */
static float apply_cancel_offset(float base_lmt_frame) {
    if (base_lmt_frame >= 9000.0f) return base_lmt_frame;
    float adj = base_lmt_frame + (float)g_cfg_cancel_frame_offset;
    float floor_f = base_lmt_frame * 0.5f;
    if (floor_f < 6.0f) floor_f = 6.0f;
    return (adj < floor_f) ? floor_f : adj;
}

/* B1: Data-driven MHW cMotion dynamic per-frame speed curve evaluator (written to uPlayer + 0x050C;
 * NEVER touches +0x14B0 so Demon Dash distance extension remains intact). */
static float get_target_motion_speed(const void *player, uint16_t grp, uint16_t act) {
    return wdb_mhw_compute_speed(player, grp, act);
}

static void apply_motion_speed(void *player, uint16_t grp, uint16_t act) {
    float target = get_target_motion_speed(player, grp, act);
    if (target > 1.001f || target < 0.999f) {
        volatile float *speed = (volatile float *)((uint8_t *)player + UPL_MOTION_SPEED);
        if (!g_speed_override_active || *speed != g_dbg_cur_speed) g_native_speed = *speed;
        *speed = target;
        g_speed_override_active = true;
        g_dbg_cur_speed         = target;
    } else if (g_speed_override_active) {
        volatile float *speed = (volatile float *)((uint8_t *)player + UPL_MOTION_SPEED);
        if (*speed == g_dbg_cur_speed) *speed = g_native_speed;
        g_speed_override_active = false;
        g_dbg_cur_speed         = 1.00f;
    }
}

static void restore_motion_speed_if_needed(void *player) {
    if (g_speed_override_active && player) {
        volatile float *speed = (volatile float *)((uint8_t *)player + UPL_MOTION_SPEED);
        if (*speed == g_dbg_cur_speed) *speed = g_native_speed;
    }
    g_speed_override_active = false;
    g_dbg_cur_speed         = 1.00f;
}

/* MHW video-calibrated 60fps LMT Evade-cancel StartFrame per action & phase. */
static float get_evade_cancel_lmt_frame(const void *player, uint16_t act, uint8_t phase, bool demon_or_arch) {
    if (phase == 0u) return 9999.0f;
    uint32_t cslot = wdb_get_active_custom_slot(player);
    bool half = g_cfg_dash_recovery_half;
    if (cslot == WDB_MOT_DEMON_FANGS) {
        return 22.0f; /* 22f @ 1.15x = 0.32s */
    }
    if (cslot == WDB_MOT_TWOFOLD_SLASH) {
        return 24.0f; /* 24f @ 1.25x = 0.32s */
    }
    if (cslot == WDB_MOT_SIXFOLD_SLASH) {
        return 90.0f; /* 90f @ 1.22x = 1.23s (~0.20s after f75 6th hit) */
    }
    if (cslot == WDB_MOT_DEMON_DANCE) {
        /* MHW video #2: dodge cancel at 3.40-3.45s (234f @ 1.14x = 3.42s, ~0.44s after f204 finisher) */
        return 234.0f;
    }

    switch (act) {
        case W11_ACT_SPIN_RUSH_INIT:
        case W11_ACT_SPIN_RUSH_STAND:
        case W11_ACT_SPIN_RUSH_COMBO:
        case W11_ACT_SPIN_RUSH_DRAW:
            return (phase >= 2u) ? (half ? 34.0f : 44.0f) : 9999.0f;
        case W11_ACT_DEMON_ENTER_1:
        case W11_ACT_DEMON_ENTER_2:
        case W11_ACT_DEMON_ENTER_3:
            return (phase >= 2u) ? 24.0f : 9999.0f; /* right after f20 vt[0x734] Demon activation */
        case W11_ACT_DEMON_SPIN_L:
        case W11_ACT_DEMON_SPIN_R:
        case W11_ACT_ARCH_SPIN_L:
        case W11_ACT_ARCH_SPIN_R:
            return (phase >= 2u) ? (half ? 6.0f : 10.0f) : 9999.0f;
        case W11_ACT_DEMON_SLASH_1:
        case W11_ACT_DEMON_SLASH_ALT:
            return (phase >= 2u) ? (half ? 30.0f : 42.0f) : 9999.0f;
        case W11_ACT_DEMON_SLASH_2:
            return half ? 64.0f : 78.0f;
        case W11_ACT_DEMON_FLURRY_1:
            return 154.0f; /* Vanilla 183f Blade Dance dodge-cancel fallback */
        case W11_ACT_EVADE_RISING:
            if (half) return demon_or_arch ? 10.0f : 15.0f;
            return demon_or_arch ? 16.0f : 22.0f;
        case W11_ACT_NORM_SLASH_1:
        case W11_ACT_NORM_DRAW_SLASH:
        case W11_ACT_ARCH_SLASH_1:
            return half ? 15.0f : 22.0f;
        case W11_ACT_NORM_SLASH_2:
        case W11_ACT_ARCH_SLASH_2:
            return half ? 24.0f : 34.0f;
        case W11_ACT_NORM_SLASH_3:
        case W11_ACT_ARCH_SLASH_3:
            return half ? 34.0f : 48.0f;
        case W11_ACT_NORM_SPIN_L:
        case W11_ACT_NORM_SPIN_R:
            return half ? 16.0f : 24.0f;
        case W11_ACT_NORM_A_CHAIN_1:
        case W11_ACT_NORM_A_CHAIN_2:
            return (phase >= 2u) ? (half ? 34.0f : 48.0f) : 9999.0f;
        case W11_ACT_NORM_LUNGE:
        case W11_ACT_NORM_LUNGE_ALT:
            return half ? 18.0f : 26.0f;
        default:
            return 9999.0f;
    }
}

/* MHW video-calibrated 60fps LMT Attack-cancel StartFrame per action & phase. */
static float get_attack_cancel_lmt_frame(const void *player, uint16_t act, uint8_t phase) {
    if (phase == 0u) return 9999.0f;
    uint32_t cslot = wdb_get_active_custom_slot(player);
    if (cslot == WDB_MOT_DEMON_FANGS)   return 25.0f;   /* 25f @ 1.15x = 0.36s (MHW cancel@25, video ~0.40s) */
    if (cslot == WDB_MOT_TWOFOLD_SLASH) return 28.0f;   /* 28f @ 1.25x = 0.37s (MHW cancel@28, video ~0.35s) */
    if (cslot == WDB_MOT_SIXFOLD_SLASH) return 94.0f;   /* 94f @ 1.22x = 1.28s (MHW cancel@94, ~0.26s after 6th hit) */
    if (cslot == WDB_MOT_DEMON_DANCE)   return 248.0f; /* Locked until f248 free state (only dodge cancels early at f234) */

    switch (act) {
        case W11_ACT_SPIN_RUSH_INIT:
        case W11_ACT_SPIN_RUSH_STAND:
        case W11_ACT_SPIN_RUSH_COMBO:
        case W11_ACT_SPIN_RUSH_DRAW:
            return (phase >= 2u) ? 52.0f : 9999.0f;
        case W11_ACT_DEMON_ENTER_1:
        case W11_ACT_DEMON_ENTER_2:
        case W11_ACT_DEMON_ENTER_3:
            return (phase >= 2u) ? 26.0f : 9999.0f; /* post-f20 Demon activation */
        case W11_ACT_DEMON_SPIN_L:
        case W11_ACT_DEMON_SPIN_R:
        case W11_ACT_ARCH_SPIN_L:
        case W11_ACT_ARCH_SPIN_R:
            return (phase >= 2u) ? 18.0f : 9999.0f;
        case W11_ACT_DEMON_SLASH_1:
        case W11_ACT_DEMON_SLASH_ALT:
            return (phase >= 2u) ? 48.0f : 9999.0f;
        case W11_ACT_DEMON_SLASH_2:
            return 84.0f;
        case W11_ACT_DEMON_FLURRY_1:
        case W11_ACT_DEMON_FLURRY_2:
            return 9999.0f; /* Blade Dance recovery cannot be attack-cancelled before free state */
        case W11_ACT_EVADE_RISING:
            return 20.0f;
        case W11_ACT_NORM_SLASH_1:
        case W11_ACT_NORM_DRAW_SLASH:
        case W11_ACT_ARCH_SLASH_1:
            return 26.0f;
        case W11_ACT_NORM_SLASH_2:
        case W11_ACT_ARCH_SLASH_2:
            return 38.0f;
        case W11_ACT_NORM_SLASH_3:
        case W11_ACT_ARCH_SLASH_3:
            return 56.0f;
        case W11_ACT_NORM_SPIN_L:
        case W11_ACT_NORM_SPIN_R:
            return 32.0f;
        case W11_ACT_NORM_A_CHAIN_1:
        case W11_ACT_NORM_A_CHAIN_2:
            return (phase >= 2u) ? 56.0f : 9999.0f;
        case W11_ACT_NORM_LUNGE:
        case W11_ACT_NORM_LUNGE_ALT:
            return 34.0f;
        default:
            return 9999.0f;
    }
}

static bool is_demon_enter_anim(uint16_t grp, uint16_t act) {
    return (grp == W11_GRP_WEAPON) &&
           (act == W11_ACT_DEMON_ENTER_1 || act == W11_ACT_DEMON_ENTER_2 ||
            act == W11_ACT_DEMON_ENTER_3);
}

static bool is_demon_toggle_anim(uint16_t grp, uint16_t act) {
    return is_demon_enter_anim(grp, act) ||
           ((grp == W11_GRP_WEAPON) && (act == W11_ACT_DEMON_EXIT));
}

static bool is_blade_dance_act(const void *player, uint16_t grp, uint16_t act) {
    if (grp != W11_GRP_WEAPON) return false;
    return (act == W11_ACT_DEMON_FLURRY_1 || act == W11_ACT_DEMON_FLURRY_2 ||
            wdb_get_active_custom_slot(player) == WDB_MOT_DEMON_DANCE);
}

static bool is_flurry_locked(const void *player, uint16_t grp, uint16_t act, uint32_t frames) {
    if (grp != W11_GRP_WEAPON) return false;
    if (act == W11_ACT_DEMON_FLURRY_1) {
        uint32_t cslot = wdb_get_active_custom_slot(player);
        float anim_f   = get_anim_frame(player);
        if (cslot == WDB_MOT_DEMON_DANCE) {
            return (anim_f < 234.0f); /* Strictly locked until f234 (3.42s) dodge-cancel window */
        }
        return (anim_f < 154.0f);
    }
    if (act == W11_ACT_DEMON_FLURRY_2 && frames < 48u) return true;
    return false;
}

static bool is_demon_x_combo_act(uint16_t grp, uint16_t act) {
    return (grp == W11_GRP_WEAPON) &&
           (act == W11_ACT_DEMON_SLASH_1 || act == W11_ACT_DEMON_SLASH_2 || act == W11_ACT_DEMON_SLASH_ALT);
}

static void clear_cmd_latch(void *player) {
    volatile uint8_t *latch = (volatile uint8_t *)((uint8_t *)player + UPL_CMD_LATCH);
    for (uint32_t i = 0; i < UPL_CMD_LATCH_SIZE; i++) {
        latch[i] = 0u;
    }
}

static void clear_input_buf(void) {
    g_input_buf.btn_x     = 0;
    g_input_buf.btn_a     = 0;
    g_input_buf.btn_b     = 0;
    g_input_buf.btn_demon = 0;
    g_input_buf.btn_xa    = 0;
}

static uint16_t get_weapon_r_mask(void) {
    if (g_fn_get_r_mask) {
        uint32_t m = g_fn_get_r_mask();
        if (m != 0u) return (uint16_t)(m & 0xFFFFu);
    }
    return UPL_BTN_R_DEF;
}

/* Matches native 0x0085F9B4: cfg[0x446e]==0 -> 0x0200 (ZL), swapped -> 0x0400 */
static uint16_t get_weapon_zl_mask(void) {
    return (get_weapon_r_mask() == UPL_BTN_ZR) ? UPL_BTN_ZL_SWAP : UPL_BTN_ZL_DEF;
}

/* Pick forward/left/right evade action ID relative to player facing yaw */
static uint16_t pick_relative_evade_act(void *player, bool demon_or_arch) {
    uint16_t f_act = demon_or_arch ? W11_ACT_DEMON_DASH_F : W11_ACT_ROLL_F;
    uint16_t l_act = demon_or_arch ? W11_ACT_DEMON_DASH_L : W11_ACT_ROLL_L;
    uint16_t r_act = demon_or_arch ? W11_ACT_DEMON_DASH_R : W11_ACT_ROLL_R;
    if (!g_fn_get_stick_yaw) return f_act;

    uint16_t stick_mag = *(const volatile uint16_t *)((const uint8_t *)player + UPL_STICK_MAG);
    if (stick_mag < 0x32u) return f_act;

    uint16_t target_yaw = (uint16_t)(g_fn_get_stick_yaw(player) & 0xFFFFu);
    uint16_t cur_yaw    = *(const volatile uint16_t *)((const uint8_t *)player + UPL_MODEL_YAW);
    int32_t diff = (int32_t)(int16_t)(target_yaw - cur_yaw);

    /* +/- 45..135 deg -> side dash/roll; otherwise forward */
    if (diff > 8192 && diff < 24576) return l_act;
    if (diff < -8192 && diff > -24576) return r_act;
    return f_act;
}

/* Pick left/right roundslash based on relative left-stick direction */
static uint16_t pick_relative_spin_act(void *player, uint16_t left_act, uint16_t right_act) {
    if (!g_fn_get_stick_yaw) return left_act;
    uint16_t stick_mag = *(const volatile uint16_t *)((const uint8_t *)player + UPL_STICK_MAG);
    if (stick_mag < 0x32u) return left_act;
    uint16_t target_yaw = (uint16_t)(g_fn_get_stick_yaw(player) & 0xFFFFu);
    uint16_t cur_yaw    = *(const volatile uint16_t *)((const uint8_t *)player + UPL_MODEL_YAW);
    int32_t diff = (int32_t)(int16_t)(target_yaw - cur_yaw);
    return (diff < 0) ? right_act : left_act;
}

static void copy_name(char *dst, size_t cap, const char *src) {
    size_t i = 0;
    while (i + 1 < cap && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

static inline float u32_as_f32(uint32_t u) {
    union { uint32_t u; float f; } cv;
    cv.u = u;
    return cv.f;
}

/* Safely enter/exit Demon Mode via verified w11 vtable[0x734]/vtable[0x738] (zero stamina cost & threshold) */
static void trigger_quick_demon_toggle(void *player, bool want_on) {
    if (!player) return;
    uintptr_t vtbl = *(const volatile uintptr_t *)player;
    if (!valid_ptr(vtbl)) return;

    uint32_t slot_off = want_on ? 0x734u : 0x738u;
    uintptr_t fn_addr = *(const volatile uintptr_t *)(vtbl + slot_off);
    if (!valid_ptr(fn_addr)) return;

    fn_vtable_demon_t toggle_fn = (fn_vtable_demon_t)fn_addr;
    toggle_fn(player, 1u);
    wdb_shared_state.quick_toggle_count++;
}

/* ============================================================================
 * Hooks (all verified opcodes + Forge chain-hook compatible)
 * ============================================================================ */

/* The SDK already owns getHunterArtSlotCount (0x152978), using the
 * registered style's art_slots. Never intercept native or preview queries. */

/* B6: Delegate startup-only AttackAdjustAngle + per-frame mTurnSpeed to world_db_fsm_vm.inc */
static void apply_world_turning_pre(void *player, uint16_t grp, uint16_t act) {
    wdb_mhw_apply_turning_pre(player, grp, act);
}

/* Re-assert locked yaw after g_orig_dispatch (32-bit write matching 0x004A8DBC & 0x0049C5B4)
 * so vanilla mid-attack turners or action transitions cannot steer non-roundslash attacks. */
static void apply_world_turning_post(void *player, uint16_t post_grp, uint16_t post_act) {
    if (!g_turn_state.active) return;
    if (post_grp != W11_GRP_WEAPON || post_grp != g_turn_state.grp || post_act != g_turn_state.act) {
        return;
    }
    *(volatile uint32_t *)((uint8_t *)player + UPL_MODEL_YAW)  = (uint32_t)g_turn_state.cur_yaw;
    *(volatile uint32_t *)((uint8_t *)player + UPL_TARGET_YAW) = (uint32_t)g_turn_state.cur_yaw;
}

/* Restore only values still owned by this instance. Native timers may have
 * expired or been replaced while the equipment screen was open. */
typedef struct WdbFloatOverride {
    float original, written;
    bool pending;
} WdbFloatOverride;

static WdbFloatOverride g_evade_override, g_armor_override, g_hitstop_override[2];

static void wdb_override_float(WdbFloatOverride *state, volatile float *dst, float value) {
    if (!state->pending || *dst != state->written) state->original = *dst;
    state->pending = true;
    state->written = value;
    *dst = value;
}

static void wdb_restore_float(WdbFloatOverride *state, void *pl, uint32_t offset) {
    if (pl && state->pending) {
        volatile float *dst = (volatile float *)((uint8_t *)pl + offset);
        if (*dst == state->written) *dst = state->original;
    }
    state->pending = false;
}

/* Hook 1: World-style Dual Blades Dash i-frames & proportional stamina refund (D1/D3 skill-safe:
 * never adds stamina under Dash Juice / zero-cost buffs; scales proportionally with Constitution). */
static void detour_set_evade_invincible(void *player, uint32_t evade_type) {
    float pre_stam = 0.0f;
    bool track_stam = wdb_active_for(player);
    if (track_stam) {
        pre_stam = *(const volatile float *)((const uint8_t *)player + UPL_STAMINA);
    }

    g_orig_set_evade(player, evade_type);
    if (!track_stam || !wdb_active_for(player)) return;

    bool demon_or_arch = is_demon_mode(player) || is_archdemon_active(player);

    if (g_cfg_dash_iframe_on) {
        volatile float *p_timer = (volatile float *)((uint8_t *)player + UPL_INVINCIBLE_TIMER);
        float cur = *p_timer;
        float target = (float)g_cfg_dash_iframes;
        /* Preserve higher native Evade Window (+1/+2) values without clobbering */
        if (cur > 0.0f && cur < target) {
            wdb_override_float(&g_evade_override, p_timer, target);
            wdb_shared_state.dash_boost_count++;
        }
    }

    /* D3 proportional stamina refund: only refund a fraction of ACTUAL spent stamina (0 under Dash Juice) */
    if (demon_or_arch && g_cfg_dash_stamina_refund > 0.0f) {
        float max_stam = get_stamina_max(player);
        volatile float *p_stam = (volatile float *)((uint8_t *)player + UPL_STAMINA);
        float post_stam = *p_stam;
        float spent = pre_stam - post_stam;
        if (spent > 5.0f && spent < 400.0f && post_stam < max_stam) {
            float ratio = clampf(g_cfg_dash_stamina_refund / 150.0f, 0.0f, 0.85f);
            *p_stam = clampf(post_stam + spent * ratio, 0.0f, max_stam);
        }
    }
}

/* Hook 1b: Demon Dash kinematics — when M3 MHW motions are active, detect and clear
 * native MHGU Evade Extender velocity (whose X-axis sign opposes MHW[21/22] root motion
 * and whose Z-axis would double-stack in detour_update_floor) so detour_update_floor can
 * apply one unified, direction-correct scale. In legacy non-M3 mode, preserve velocity boost. */
static void detour_w11_demon_dash(void *player, uint32_t dir, uint32_t mode) {
    bool track = (g_cfg_enable && wdb_active_for(player));
    uint8_t pre_phase = 0u;
    if (track) {
        pre_phase = *(const volatile uint8_t *)((const uint8_t *)player + UPL_ACT_PHASE);
    }

    g_orig_w11_demon_dash(player, dir, mode);

    if (!track || pre_phase != 0u || !wdb_active_for(player) ||
        *(const volatile uint8_t *)((const uint8_t *)player + UPL_ACT_PHASE) != 1u ||
        dir > 6u) {
        return;
    }

    if (g_cfg_m3_mot_on) {
        /* Prevent double-stacking native MHGU Evade Extender vel/acc in detour_update_floor:
         * detour_update_floor multiplies (LMT_root + EE_vel) by MHW base (2.0x Z / 1.6x X) * slider.
         * Pre-dividing non-zero native EE vel/acc by mhw_base yields (mhw_base * LMT_root + 1.0x * EE_vel) * slider,
         * keeping native EE active and deceleration timing intact without doubling its boost. */
        volatile float *p_vel = NULL;
        volatile float *p_acc = NULL;
        float mhw_base = 1.0f;
        if (dir == 0u || dir == 3u || dir == 4u) {
            p_vel = (volatile float *)((uint8_t *)player + UPL_DASH_VEL_Z);
            p_acc = (volatile float *)((uint8_t *)player + UPL_DASH_ACC_Z);
            mhw_base = 2.0f;
        } else {
            p_vel = (volatile float *)((uint8_t *)player + UPL_DASH_VEL_X);
            p_acc = (volatile float *)((uint8_t *)player + UPL_DASH_ACC_X);
            mhw_base = 1.6f;
        }
        float cur_v = *p_vel;
        if (cur_v < -0.001f || cur_v > 0.001f) {
            *p_vel = cur_v / mhw_base;
            *p_acc = (*p_acc) / mhw_base;
        }
        return;
    }

    if (g_cfg_dash_dist_scale > 1.001f) {
        /* At default 1.50x slider, extra = 1.00 -> exact 1.0x MHGU native Evade Extender boost */
        float extra = (clampf(g_cfg_dash_dist_scale, 1.0f, 2.0f) - 1.0f) * 2.0f;
        float v0_ee  = call_get_param_f32(player, 0x23u);
        float acc_ee = call_get_param_f32(player, 0x24u);
        float dur_ee = call_get_param_f32(player, 0x25u);

        /* Sanity fallback if param lookup is unavailable or returns 0 */
        if (!(v0_ee > 0.1f && v0_ee < 80.0f)) {
            v0_ee  = 8.5f;
            acc_ee = -0.55f;
            dur_ee = 1.0f;
        }
        if (!(dur_ee > 0.01f && dur_ee < 10.0f)) {
            dur_ee = 1.0f;
        }

        float add_v = v0_ee * extra;
        float add_a = acc_ee * extra;
        g_dbg_dash_v0  = add_v;
        g_dbg_dash_acc = add_a;

        /* Verified jump table at 0x013C1B90:
         * dir 0/3/4 -> +vel_z/+acc_z (+0x1018/+0x1028)
         * dir 2/5   -> +vel_x/+acc_x (+0x1010/+0x1020)
         * dir 1/6   -> -vel_x/-acc_x (+0x1010/+0x1020) */
        volatile float *p_vel = NULL;
        volatile float *p_acc = NULL;
        float sign = 1.0f;
        if (dir == 0u || dir == 3u || dir == 4u) {
            p_vel = (volatile float *)((uint8_t *)player + UPL_DASH_VEL_Z);
            p_acc = (volatile float *)((uint8_t *)player + UPL_DASH_ACC_Z);
            sign  = 1.0f;
        } else if (dir == 2u || dir == 5u) {
            p_vel = (volatile float *)((uint8_t *)player + UPL_DASH_VEL_X);
            p_acc = (volatile float *)((uint8_t *)player + UPL_DASH_ACC_X);
            sign  = 1.0f;
        } else {
            p_vel = (volatile float *)((uint8_t *)player + UPL_DASH_VEL_X);
            p_acc = (volatile float *)((uint8_t *)player + UPL_DASH_ACC_X);
            sign  = -1.0f;
        }

        float cur_v = *p_vel;
        if (cur_v > -0.001f && cur_v < 0.001f) {
            *p_vel = sign * add_v;
            *p_acc = sign * add_a;
            *(volatile float *)((uint8_t *)player + UPL_DASH_EXTRA_DUR) = dur_ee;
        } else {
            *p_vel = cur_v + sign * add_v;
            *p_acc = *p_acc + sign * add_a;
        }
        g_dash_ext_count++;
    }
}

/* Hook 2: Zero stamina cost during Demon enter/exit animations; World continuous drain while active.
 * NOTE: MHGU internal stamina scale is 0..1500.0f (max stored at uPlayer + 0x13E4). */
static void detour_w11_update_demon(void *player) {
    bool active = wdb_active_for(player);
    bool pre_demon = false;
    bool zero_drain_this_frame = false;
    float pre_stam = 0.0f;
    float max_stam = 1500.0f;
    float pre_decay = 0.0f;
    int32_t pre_gauge = 0;

    if (active) {
        pre_demon = is_demon_mode(player);
        pre_stam  = *(const volatile float *)((const uint8_t *)player + UPL_STAMINA);
        max_stam  = get_stamina_max(player);
        pre_decay = *(const volatile float *)((const uint8_t *)player + UPL_W11_ARCH_DECAY_TIMER);
        pre_gauge = *(const volatile int32_t *)((const uint8_t *)player + UPL_DEMON_GAUGE);

        uint16_t cur_grp = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_GROUP);
        uint16_t cur_act = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_ID);
        bool in_toggle_act = is_demon_toggle_anim(cur_grp, cur_act) || (g_toggle_stam_grace > 0u);
        if (g_toggle_stam_grace > 0u) g_toggle_stam_grace--;

        /* Zero stamina cost strictly during Enter/Exit Demon Mode action (0x0D/0x0E/0x0F/0x44 & quick toggle) */
        if (wdb_claw_invincible(player) || (g_cfg_toggle_zero_stam && in_toggle_act)) {
            zero_drain_this_frame = true;
        } else if (g_cfg_demon_economy_on && pre_demon && g_cfg_demon_drain_scale <= 0.001f) {
            zero_drain_this_frame = true;
        }

        if (zero_drain_this_frame && pre_stam < 20.0f) {
            *(volatile float *)((uint8_t *)player + UPL_STAMINA) = 20.0f;
        }
    }

    g_orig_w11_update_demon(player);
    if (!active || !wdb_active_for(player)) return;

    /* 1. Demon stamina handling (NEVER clamp to 150.0f; true cap is uPlayer + 0x13E4 ~= 1500.0f) */
    if (zero_drain_this_frame) {
        *(volatile float *)((uint8_t *)player + UPL_STAMINA) = pre_stam;
    } else if (g_cfg_demon_economy_on && pre_demon && is_demon_mode(player) &&
               g_cfg_demon_drain_scale < 0.999f) {
        volatile float *p_stam = (volatile float *)((uint8_t *)player + UPL_STAMINA);
        float post_stam = *p_stam;
        float drained = pre_stam - post_stam;
        if (drained > 0.0f && drained < 50.0f) {
            float keep = clampf(g_cfg_demon_drain_scale, 0.0f, 1.0f);
            float refund = drained * (1.0f - keep);
            *p_stam = clampf(post_stam + refund, 0.0f, max_stam);
        }
    }

    /* 2. Archdemon gauge decay slowdown (extend decay timer at +0x3350) */
    if (g_cfg_demon_economy_on && !pre_demon && !is_demon_mode(player) &&
        pre_gauge > 0 && g_cfg_arch_decay_scale < 0.999f) {
        volatile float *p_decay = (volatile float *)((uint8_t *)player + UPL_W11_ARCH_DECAY_TIMER);
        float post_decay = *p_decay;
        float dec_step = pre_decay - post_decay;
        if (dec_step > 0.0f && dec_step < 10.0f) {
            float scale = clampf(g_cfg_arch_decay_scale, 0.20f, 1.0f);
            *p_decay = post_decay + dec_step * (1.0f - scale);
        }
    }
}

/* Dispatch a World-style action via w11::change_action (vtable[0x2F8] = 0x013BACE8, fallback 0x004AB670)
 * so w11 state (+0x3372 bit 0 and +0x335C..0x336B) resets cleanly, and consume all pending input.
 * NOTE: change_action is void; verify transition by reading back UPL_ACTION_GROUP / UPL_ACTION_ID. */
static bool dispatch_world_action(void *player, uint16_t grp, uint16_t act, uint32_t flags, uint32_t cooldown) {
    fn_change_action_t fn = g_fn_change_action;
    if (player) {
        uintptr_t vtbl = *(const volatile uintptr_t *)player;
        if (valid_ptr(vtbl)) {
            uintptr_t vfn = *(const volatile uintptr_t *)(vtbl + 0x2F8u);
            if (valid_ptr(vfn)) {
                fn = (fn_change_action_t)vfn;
            }
        }
    }
    if (!fn) return false;
    fn(player, grp, act, flags);
    uint16_t now_grp = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_GROUP);
    uint16_t now_act = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_ID);
    if (now_grp == grp && now_act == act) {
        g_cancel_cooldown = cooldown;
        g_cur_act_grp     = grp;
        g_cur_act_id      = act;
        g_cur_act_frames  = 0;
        g_turn_state.active = false;
        g_last_mod_grp    = grp;
        g_last_mod_act    = act;
        g_last_mod_seq    = g_frame_seq;
        clear_input_buf();
        clear_cmd_latch(player);
        /* Clear this frame's resolved weapon command pulses so vanilla exec_command won't re-consume them */
        volatile uint32_t *p_comb = (volatile uint32_t *)((uint8_t *)player + UPL_COMBO_STATE);
        *p_comb &= ~(UPL_COMBO_X | UPL_COMBO_A | UPL_COMBO_XA);
        volatile uint32_t *p_bank = (volatile uint32_t *)((uint8_t *)player + UPL_WEAPON_CMD_BANK);
        p_bank[0] = 0u;
        p_bank[1] = 0u;
        p_bank[2] = 0u;
        p_bank[3] = 0u;
        return true;
    }
    return false;
}

/* Dispatch MHW 3-stage Demon X combo (1=DemonFangs 123, 2=Twofold 114, 3=Sixfold 129).
 * Alternates 0x16 <-> 0x17 whenever already in a Demon X action so the engine always
 * runs a full phase-0 motion transition, blend, and custom PMA cursor reset. */
static bool dispatch_mhw_demon_x_stage(void *player, uint16_t cur_grp, uint16_t cur_act, uint8_t stage) {
    uint8_t prev_stage = g_wdb_demon_x_stage;
    uint16_t target_act = W11_ACT_DEMON_SLASH_1;
    if (cur_grp == W11_GRP_WEAPON && cur_act == W11_ACT_DEMON_SLASH_1) {
        target_act = W11_ACT_DEMON_SLASH_2;
    }
    g_wdb_demon_x_stage = stage;
    if (dispatch_world_action(player, W11_GRP_WEAPON, target_act, 0u, 6u)) {
        return true;
    }
    g_wdb_demon_x_stage = prev_stage;
    return false;
}

/* In Demon / Archdemon mode (and during Demon Enter 0x0D/0x0E/0x44), vanilla exec_command must
 * NEVER steal single-A into Roundslash (0x10/0x11/0x1C/0x1D); post-Spin-Rush Roundslash is
 * dispatched directly by the MHW FSM / try_world_moveset_pre. */
#include "world_db_fsm_vm.inc"
#ifdef WDB_TEST_PROBE
#include "world_db_test_probe.inc"
#endif

static bool should_mask_vanilla_roundslash(bool demon, bool arch, uint16_t grp, uint16_t act) {
    if (!g_cfg_world_moveset_on || !g_cfg_world_rush_cancel) return false;
    return demon || arch || is_demon_enter_anim(grp, act);
}

/*
 * Per-logic-frame World Dual Blades moveset & cancel router (invoked inside dispatch 0x282DA8).
 * Uses native menu-filtered inputs (uPlayer + 0x13F4/13F8/1424/1444) and hitstop-aware LMT frames (+0x14D0).
 */
static bool try_world_moveset_pre(void *player, uint16_t grp, uint16_t act,
                                  uint16_t pad_held, bool combo_pending) {
    bool drawn       = is_weapon_drawn(player);
    bool demon       = is_demon_mode(player);
    bool arch        = is_archdemon_active(player);
    int32_t gauge    = *(const volatile int32_t *)((const uint8_t *)player + UPL_DEMON_GAUGE);
    bool can_arch_fl = arch && (gauge > 0);
    bool in_dash     = is_known_dash_action(grp, act);
    bool in_roll     = is_known_roll_action(grp, act);
    bool in_group0   = !in_dash && !in_roll && is_ground_idle_move(grp, act, g_dbg_cmd_tbl);
    bool flurry_lock = is_flurry_locked(player, grp, act, g_cur_act_frames);
    uint8_t phase    = *(const volatile uint8_t *)((const uint8_t *)player + UPL_ACT_PHASE);
    float anim_f     = get_anim_frame(player);
    uint32_t cslot   = wdb_get_active_custom_slot(player);
    uint16_t stick_m = *(const volatile uint16_t *)((const uint8_t *)player + UPL_STICK_MAG);
    float evade_f    = apply_cancel_offset(get_evade_cancel_lmt_frame(player, act, phase, demon || arch));
    float attack_f   = apply_cancel_offset(get_attack_cancel_lmt_frame(player, act, phase));
    bool in_demon_enter = is_demon_enter_anim(grp, act);
    bool in_demon_exit  = (grp == W11_GRP_WEAPON && act == W11_ACT_DEMON_EXIT);
    bool can_evade_cancel  = (grp == W11_GRP_WEAPON) && !in_demon_exit &&
                             (!in_demon_enter || demon) && (anim_f >= evade_f);
    bool can_attack_cancel = (grp == W11_GRP_WEAPON) && !in_demon_exit &&
                             (!in_demon_enter || demon) && (anim_f >= attack_f);
    bool use_mhw_demon_x   = g_cfg_m3_mot_on && g_cfg_m3_mot_attacks_on;

    /* 1. Demon Mode toggle (R or ZR):
     *    - Standing/moving (ground idle/walk/demon run): let vanilla enter/exit animation play for R
     *      (0 stamina via Hook 2), or trigger vanilla 0x44/0x0F if using World ZR scheme.
     *    - Attack recovery / post-dash: instant zero-stamina quick toggle at authentic evade-cancel window
     *      (NEVER allowed during Blade Dance recovery before returning to free state). */
    float dash_act_f = g_cfg_dash_recovery_half ? 18.0f : 22.0f; /* 18f @ 1.00x = 0.30s (post wide-stance brake) */
    bool in_blade_dance_lock = is_blade_dance_act(player, grp, act) && (anim_f < 248.0f);
    if (g_input_buf.btn_demon > 0 && g_toggle_cooldown == 0u && !flurry_lock && !in_blade_dance_lock) {
        if (drawn && in_group0 && g_cfg_control_scheme == 1 && g_fn_change_action) {
            g_input_buf.btn_demon = 0;
            g_toggle_cooldown     = 14u;
            g_toggle_stam_grace   = 12u;
            return dispatch_world_action(player, W11_GRP_WEAPON,
                                         demon ? W11_ACT_DEMON_EXIT : W11_ACT_DEMON_ENTER_3, 0u, 10u);
        }
        if (g_cfg_quick_demon_toggle && !is_demon_toggle_anim(grp, act) &&
            ((in_dash && anim_f >= dash_act_f) || can_evade_cancel)) {
            g_input_buf.btn_demon = 0;
            if (!demon && g_fn_change_action) {
                if (dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_DEMON_ENTER_3, 0u, 10u)) {
                    g_toggle_cooldown   = 14u;
                    g_toggle_stam_grace = 12u;
                    return true;
                }
                return false;
            }
            g_toggle_cooldown     = 14u;
            g_toggle_stam_grace   = 12u;
            trigger_quick_demon_toggle(player, !demon);
            clear_cmd_latch(player);
            return true;
        }
    }

    if (!g_cfg_world_moveset_on || !g_fn_change_action || g_cancel_cooldown > 0u || flurry_lock) {
        return false;
    }

    /* Defer single-button A/X while native lenient X+A chord window is still pending */
    bool allow_single_a = !combo_pending && ((pad_held & UPL_BTN_X) == 0u);
    bool allow_single_x = !combo_pending && ((pad_held & UPL_BTN_A) == 0u);

    /* 2. Ground idle / walk / demon run: World MHW openers */
    if (drawn && in_group0 && (demon || arch)) {
        if (g_input_buf.btn_xa > 0 && (demon || can_arch_fl)) {
            g_input_buf.btn_xa = 0;
            g_input_buf.btn_x  = 0;
            g_input_buf.btn_a  = 0;
            return dispatch_world_action(player, W11_GRP_WEAPON,
                                         demon ? W11_ACT_DEMON_FLURRY_1 : W11_ACT_ARCH_FLURRY, 0u, 12u);
        }
        if (g_cfg_world_rush_cancel && g_input_buf.btn_a > 0 && allow_single_a) {
            g_input_buf.btn_a = 0;
            if (dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_SPIN_RUSH_STAND, 0u, 10u)) {
                wdb_shared_state.rush_cancel_count++;
                return true;
            }
        }
        /* Demon X opener -> MHW Stage 1 Demon Fangs (MHW[123], 70f, zero GU 9f windup) */
        if (demon && use_mhw_demon_x && g_input_buf.btn_x > 0 && allow_single_x) {
            g_input_buf.btn_x = 0;
            return dispatch_mhw_demon_x_stage(player, grp, act, 1u);
        }
    }

    /* 3. Post-Demon-Dash (grp 0x01, act 0x40..0x42 / 0xCC): halved recovery & World follow-ups */
    if (in_dash && (demon || arch)) {
        if (anim_f >= dash_act_f) {
            if (g_input_buf.btn_xa > 0 && (demon || can_arch_fl)) {
                g_input_buf.btn_xa = 0;
                g_input_buf.btn_x  = 0;
                g_input_buf.btn_a  = 0;
                return dispatch_world_action(player, W11_GRP_WEAPON,
                                             demon ? W11_ACT_DEMON_FLURRY_1 : W11_ACT_ARCH_FLURRY, 0u, 12u);
            }
            if (g_cfg_world_rush_cancel && g_input_buf.btn_a > 0 && allow_single_a) {
                g_input_buf.btn_a = 0;
                if (dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_SPIN_RUSH_COMBO, 0u, 10u)) {
                    wdb_shared_state.rush_cancel_count++;
                    return true;
                }
            }
            if (g_input_buf.btn_x > 0 && allow_single_x) {
                g_input_buf.btn_x = 0;
                if (demon && use_mhw_demon_x) {
                    return dispatch_mhw_demon_x_stage(player, grp, act, 1u);
                }
                return dispatch_world_action(player, W11_GRP_WEAPON,
                                             demon ? W11_ACT_DEMON_SLASH_1 : W11_ACT_ARCH_SLASH_1, 0u, 10u);
            }
        }
        /* Chain Demon Dash -> Demon Dash: 22f @ 1.00x = 0.367s (MHW video #4->#5 = 0.35-0.40s) */
        float chain_dash_f = g_cfg_dash_recovery_half ? 22.0f : 30.0f;
        if (g_cfg_dash_recovery_half && g_input_buf.btn_b > 0 && anim_f >= chain_dash_f) {
            float stam = *(const volatile float *)((const uint8_t *)player + UPL_STAMINA);
            if (stam >= 100.0f) {
                g_input_buf.btn_b = 0;
                uint16_t evade_act = pick_relative_evade_act(player, true);
                if (dispatch_world_action(player, W11_GRP_COMMON, evade_act, 0u, 8u)) {
                    wdb_shared_state.dash_cancel_count++;
                    return true;
                }
            }
        }
        /* Post-dash free-move recovery cancel: 25f @ 1.00x = 0.417s (MHW video #3/#5 = 0.40-0.45s) */
        if (g_cfg_dash_recovery_half && anim_f >= 25.0f && stick_m >= 0x32u &&
            g_input_buf.btn_x == 0 && g_input_buf.btn_a == 0 &&
            g_input_buf.btn_b == 0 && g_input_buf.btn_xa == 0) {
            return dispatch_world_action(player, W11_GRP_MOVE, W11_ACT_MOVE_WALK_RUN, 0u, 4u);
        }
    }

    /* 4. Post-Normal-Roll (grp 0x01, act 0x06/0x0D/0x0E) -> Rising Slash (0x15, flags 0x1000) */
    if (in_roll && !demon && !arch && g_cur_act_frames >= 10u && g_input_buf.btn_x > 0) {
        g_input_buf.btn_x = 0;
        return dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_EVADE_RISING, 0x1000u, 10u);
    }

    /* 5. Weapon attack recovery cancels & MHW combo branches (grp == 0x10, gated by LMT anim_f) */
    if (grp != W11_GRP_WEAPON || in_demon_exit || (in_demon_enter && !demon)) {
        return false;
    }

    /* 5a. Directional Evade / Demon Dash Cancel (B) at MHWI-paced Evade StartFrame */
    if (g_cfg_world_dash_cancel && g_input_buf.btn_b > 0 && can_evade_cancel) {
        float stam = *(const volatile float *)((const uint8_t *)player + UPL_STAMINA);
        if (stam >= 100.0f) {
            g_input_buf.btn_b = 0;
            uint16_t evade_act = pick_relative_evade_act(player, demon || arch);
            if (dispatch_world_action(player, W11_GRP_COMMON, evade_act, 0u, 8u)) {
                wdb_shared_state.dash_cancel_count++;
                return true;
            }
        }
    }

    /* 5a2. Free-move return to drawn walk / Demon run (grp=2, act=0) at MHW video-aligned free-state frames */
    {
        float free_move_f = 9999.0f;
        if (cslot == WDB_MOT_DEMON_FANGS) {
            free_move_f = 56.0f; /* MHW freeMove@60 */
        } else if (cslot == WDB_MOT_TWOFOLD_SLASH) {
            free_move_f = 56.0f; /* MHW freeMove@60 */
        } else if (cslot == WDB_MOT_SIXFOLD_SLASH) {
            free_move_f = 142.0f; /* 142f @ 1.22x = 1.94s (MHW video natural return to free state = 1.95s) */
        } else if (cslot == WDB_MOT_DEMON_DANCE) {
            free_move_f = 248.0f; /* 248f @ 1.14x = 3.63s (full stand-up free state; only dodge cancels early at f234) */
        } else if (is_known_rush_action(grp, act) && phase >= 2u) {
            free_move_f = 56.0f;
        } else if (in_demon_enter && demon && phase >= 2u) {
            free_move_f = 30.0f;
        }
        if (anim_f >= free_move_f && stick_m >= 0x32u &&
            g_input_buf.btn_x == 0 && g_input_buf.btn_a == 0 &&
            g_input_buf.btn_b == 0 && g_input_buf.btn_xa == 0) {
            return dispatch_world_action(player, W11_GRP_MOVE, W11_ACT_MOVE_WALK_RUN, 0u, 4u);
        }
    }

    if (!can_attack_cancel) {
        return false;
    }

    /* 5b. Demon Mode MHW combo tree (at MHWI-paced Attack StartFrame) */
    if (demon) {
        if (g_input_buf.btn_xa > 0) {
            g_input_buf.btn_xa = 0;
            g_input_buf.btn_x  = 0;
            g_input_buf.btn_a  = 0;
            return dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_DEMON_FLURRY_1, 0u, 12u);
        }
        /* Post-Demon-Enter (0x0D/0x0E/0x44, after f20 activation & f26 cancel): A -> Spin Rush (0x3B), X -> Demon Fangs */
        if (in_demon_enter) {
            if (g_cfg_world_rush_cancel && g_input_buf.btn_a > 0 && allow_single_a) {
                g_input_buf.btn_a = 0;
                if (dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_SPIN_RUSH_STAND, 0u, 10u)) {
                    wdb_shared_state.rush_cancel_count++;
                    return true;
                }
            }
            if (g_input_buf.btn_x > 0 && allow_single_x) {
                g_input_buf.btn_x = 0;
                if (use_mhw_demon_x) {
                    return dispatch_mhw_demon_x_stage(player, grp, act, 1u);
                }
                return dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_DEMON_SLASH_1, 0u, 10u);
            }
            return false;
        }
        /* Post-Blade Dance once returned to free state (anim_f >= 248f) -> normal MHW openers */
        if (cslot == WDB_MOT_DEMON_DANCE) {
            if (g_cfg_world_rush_cancel && g_input_buf.btn_a > 0 && allow_single_a) {
                g_input_buf.btn_a = 0;
                if (dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_SPIN_RUSH_COMBO, 0u, 10u)) {
                    wdb_shared_state.rush_cancel_count++;
                    return true;
                }
            }
            if (g_input_buf.btn_x > 0 && allow_single_x) {
                g_input_buf.btn_x = 0;
                if (use_mhw_demon_x) {
                    return dispatch_mhw_demon_x_stage(player, grp, act, 1u);
                }
                return dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_DEMON_SLASH_1, 0u, 10u);
            }
            return false;
        }
        if (act == W11_ACT_DEMON_FLURRY_1 || act == W11_ACT_DEMON_FLURRY_2) {
            return false;
        }
        /* Exact MHW 3-stage Demon X chain: Stage 1 (123, @25f) -> Stage 2 (114, @28f) -> Stage 3 (129, @94f) -> Stage 1 */
        if (use_mhw_demon_x &&
            (cslot == WDB_MOT_DEMON_FANGS || cslot == WDB_MOT_TWOFOLD_SLASH || cslot == WDB_MOT_SIXFOLD_SLASH)) {
            if (g_cfg_world_rush_cancel && g_input_buf.btn_a > 0 && allow_single_a) {
                g_input_buf.btn_a = 0;
                if (dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_SPIN_RUSH_COMBO, 0u, 10u)) {
                    wdb_shared_state.rush_cancel_count++;
                    return true;
                }
            }
            if (g_input_buf.btn_x > 0 && allow_single_x) {
                g_input_buf.btn_x = 0;
                uint8_t next_stage = (cslot == WDB_MOT_DEMON_FANGS) ? 2u
                                   : (cslot == WDB_MOT_TWOFOLD_SLASH) ? 3u : 1u;
                return dispatch_mhw_demon_x_stage(player, grp, act, next_stage);
            }
            return false;
        }
        /* From Spin Rush (0x3A/0x3B/0x3C, phase>=2, animF>=60): A -> Roundslash, X -> MHW Demon Fangs */
        if (is_known_rush_action(grp, act)) {
            if (g_input_buf.btn_a > 0 && allow_single_a) {
                g_input_buf.btn_a = 0;
                uint16_t spin_act = pick_relative_spin_act(player, W11_ACT_DEMON_SPIN_L, W11_ACT_DEMON_SPIN_R);
                return dispatch_world_action(player, W11_GRP_WEAPON, spin_act, 0u, 10u);
            }
            if (g_input_buf.btn_x > 0 && allow_single_x) {
                g_input_buf.btn_x = 0;
                if (use_mhw_demon_x) {
                    return dispatch_mhw_demon_x_stage(player, grp, act, 1u);
                }
                return dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_DEMON_SLASH_1, 0u, 10u);
            }
        }
        /* From Demon Roundslash (0x10/0x11, phase>=2, animF>=22): X -> MHW Demon Fangs, A -> Spin Rush */
        if (act == W11_ACT_DEMON_SPIN_L || act == W11_ACT_DEMON_SPIN_R) {
            if (g_input_buf.btn_x > 0 && allow_single_x) {
                g_input_buf.btn_x = 0;
                if (use_mhw_demon_x) {
                    return dispatch_mhw_demon_x_stage(player, grp, act, 1u);
                }
                return dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_DEMON_SLASH_1, 0u, 10u);
            }
            if (g_cfg_world_rush_cancel && g_input_buf.btn_a > 0 && allow_single_a) {
                g_input_buf.btn_a = 0;
                if (dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_SPIN_RUSH_COMBO, 0u, 10u)) {
                    wdb_shared_state.rush_cancel_count++;
                    return true;
                }
            }
        }
        /* Fallback when MHW motion redirect is off OR after quick-toggling Demon Mode mid-Normal/Archdemon attack */
        if (g_cfg_world_rush_cancel && g_input_buf.btn_a > 0 && allow_single_a) {
            g_input_buf.btn_a = 0;
            if (dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_SPIN_RUSH_COMBO, 0u, 10u)) {
                wdb_shared_state.rush_cancel_count++;
                return true;
            }
        }
        if (act == W11_ACT_DEMON_SLASH_2 && g_input_buf.btn_x > 0 && allow_single_x) {
            g_input_buf.btn_x = 0;
            return dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_DEMON_SLASH_1, 0u, 10u);
        }
    }

    /* 5c. Archdemon Mode MHW combo tree (at authentic Attack StartFrame) */
    if (!demon && arch) {
        if (g_input_buf.btn_xa > 0 && can_arch_fl && act != W11_ACT_ARCH_FLURRY) {
            g_input_buf.btn_xa = 0;
            g_input_buf.btn_x  = 0;
            g_input_buf.btn_a  = 0;
            return dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_ARCH_FLURRY, 0u, 12u);
        }
        if (is_known_rush_action(grp, act)) {
            if (g_input_buf.btn_a > 0 && allow_single_a) {
                g_input_buf.btn_a = 0;
                uint16_t spin_act = pick_relative_spin_act(player, W11_ACT_ARCH_SPIN_L, W11_ACT_ARCH_SPIN_R);
                return dispatch_world_action(player, W11_GRP_WEAPON, spin_act, 0u, 10u);
            }
            if (g_input_buf.btn_x > 0 && allow_single_x) {
                g_input_buf.btn_x = 0;
                return dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_ARCH_SLASH_1, 0u, 10u);
            }
        }
        if (act == W11_ACT_ARCH_SPIN_L || act == W11_ACT_ARCH_SPIN_R) {
            if (g_input_buf.btn_x > 0 && allow_single_x) {
                g_input_buf.btn_x = 0;
                return dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_ARCH_SLASH_1, 0u, 10u);
            }
            if (g_cfg_world_rush_cancel && g_input_buf.btn_a > 0 && allow_single_a) {
                g_input_buf.btn_a = 0;
                if (dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_SPIN_RUSH_COMBO, 0u, 10u)) {
                    wdb_shared_state.rush_cancel_count++;
                    return true;
                }
            }
        }
        if (act == W11_ACT_ARCH_SLASH_1 || act == W11_ACT_ARCH_SLASH_2 || act == W11_ACT_ARCH_SLASH_3) {
            if (g_cfg_world_rush_cancel && g_input_buf.btn_a > 0 && allow_single_a) {
                g_input_buf.btn_a = 0;
                if (dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_SPIN_RUSH_COMBO, 0u, 10u)) {
                    wdb_shared_state.rush_cancel_count++;
                    return true;
                }
            }
        }
    }

    /* 5d. Normal Mode MHW smooth X <-> A combo linking (at authentic Attack StartFrame) */
    if (!demon && !arch) {
        if (act == W11_ACT_NORM_SLASH_1 || act == W11_ACT_NORM_SLASH_2 ||
            act == W11_ACT_NORM_SLASH_3 || act == W11_ACT_NORM_DRAW_SLASH) {
            if (g_input_buf.btn_a > 0 && allow_single_a) {
                g_input_buf.btn_a = 0;
                uint16_t spin_act = pick_relative_spin_act(player, W11_ACT_NORM_SPIN_L, W11_ACT_NORM_SPIN_R);
                return dispatch_world_action(player, W11_GRP_WEAPON, spin_act, 0u, 10u);
            }
        } else if (act == W11_ACT_NORM_SPIN_L || act == W11_ACT_NORM_SPIN_R ||
                   act == W11_ACT_NORM_A_CHAIN_1 || act == W11_ACT_NORM_A_CHAIN_2) {
            if (g_input_buf.btn_x > 0 && allow_single_x) {
                g_input_buf.btn_x = 0;
                return dispatch_world_action(player, W11_GRP_WEAPON, W11_ACT_NORM_SLASH_1, 0u, 10u);
            }
        }
    }

    return false;
}

/* Called only after the local style and weapon have been validated. */
static bool wdb_combat_context_allowed(const void *player, uint16_t cur_grp) {
    if (is_any_menu_open()) return false;
    uint8_t  airborne     = *(const volatile uint8_t  *)((const uint8_t *)player + UPL_AIRBORNE);
    int16_t  hp           = *(const volatile int16_t  *)((const uint8_t *)player + UPL_HP);
    uint32_t weapon_flags = *(const volatile uint32_t *)((const uint8_t *)player + UPL_WEAPON_FLAGS);
    uint8_t  forced_act   = *(const volatile uint8_t  *)((const uint8_t *)player + UPL_ACTION_FORCED);
    uint8_t  item_sel_a   = *(const volatile uint8_t  *)((const uint8_t *)player + UPL_ITEM_SEL_A);
    uint8_t  item_sel_b   = *(const volatile uint8_t  *)((const uint8_t *)player + UPL_ITEM_SEL_B);
    bool item_bar_open    = ((item_sel_a & 0x40u) != 0u) || ((item_sel_b & 0x01u) != 0u);
    return (hp > 0 && airborne == 0u && (weapon_flags & 1u) != 0u &&
            (forced_act & 0x04u) == 0u && !item_bar_open && cur_grp != 0x40u);
}

/* Hook 3a: Per-frame command table executor (VA 0x004E9D54, called at 0x0049BE2C BEFORE playerDispatch 0x0049BE8C).
 * Intercepts World Dual Blades inputs BEFORE vanilla exec_command can consume A into Roundslash (0x10/0x11). */
static void detour_exec_command(void *player) {
#ifdef WDB_TEST_PROBE
    if (player && player == get_local_player()) test_input.valid = 0;
#endif
    if (!player || player != get_local_player() || !wdb_refresh_style(player)) {
        g_orig_exec_command(player);
        return;
    }

    uint16_t pre_grp = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_GROUP);
    uint16_t pre_act = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_ID);

    if (wdb_claw_command(player, pre_grp, pre_act) || wdb_air_command(player, pre_grp)) return;
    if (!wdb_combat_context_allowed(player, pre_grp)) {
        clear_input_buf();
        wdb_mhw_reset_runtime(player);
        g_a_consumed_press = false;
        g_x_consumed_press = false;
        g_orig_exec_command(player);
        return;
    }

    /* D5: Detect zone/area transitions and cleanly reset MHW combat/camera state */
    uint8_t cur_area = *(const volatile uint8_t *)((const uint8_t *)player + 0x0013u);
    if (g_mhw_rt.last_area != cur_area) {
        g_mhw_rt.last_area = cur_area;
        wdb_mhw_reset_runtime(player);
    }

    /* Strictly isolate sheathed state (including crouch, crawl, gather, sheathed roll & item use):
     * NEVER capture combat inputs, run MHW combat FSM, or shield vanilla commands while sheathed! */
    if (!is_weapon_drawn(player)) {
        clear_input_buf();
        wdb_mhw_clear_buf();
        g_mhw_rt.pending_mhw_slot = 0u;
        g_mhw_rt.cur_fsm_id       = 0u;
        g_a_consumed_press        = false;
        g_x_consumed_press        = false;
        g_orig_exec_command(player);
        return;
    }

    uint16_t pad_held    = *(const volatile uint16_t *)((const uint8_t *)player + UPL_PAD_HELD);
    uint16_t pad_trig    = *(const volatile uint16_t *)((const uint8_t *)player + UPL_PAD_TRIG);
    uint32_t combo_state = *(const volatile uint32_t *)((const uint8_t *)player + UPL_COMBO_STATE);
    volatile uint32_t *p_bank = (volatile uint32_t *)((uint8_t *)player + UPL_WEAPON_CMD_BANK);
    uint32_t wp_bank0    = p_bank[0];
    bool combo_pending   = (combo_state & UPL_COMBO_PENDING) != 0u;

    g_dbg_pad_held   = pad_held;
    g_dbg_pad_trig   = pad_trig;
    g_dbg_pad_comb   = combo_state;
#ifdef WDB_TEST_PROBE
    test_input.valid = 1;
    test_input.held = pad_held;
    test_input.trig = pad_trig;
    test_input.combo = combo_state;
    test_input.consumed_before = g_a_consumed_press;
    test_input.fsm = g_mhw_rt.cur_fsm_id;
    test_input.slot = g_mhw_rt.cur_mhw_slot;
    test_input.bind = g_mhw_rt.bind_seq;
    test_input.now = test_input.a = test_input.al = test_input.ar = 0;
#endif
    g_dbg_cmd_bank0  = wp_bank0;
    g_dbg_cmd_tbl    = *(const volatile uint32_t *)((const uint8_t *)player + UPL_CMD_TBL_ID);
    g_dbg_act_phase  = *(const volatile uint8_t  *)((const uint8_t *)player + UPL_ACT_PHASE);
    g_dbg_anim_frame = get_anim_frame(player);

    /* Unlock single-press deduplication on new physical edge OR full button release after combo settles */
    if ((pad_trig & UPL_BTN_A) != 0u ||
        (((pad_held & UPL_BTN_A) == 0u) && ((combo_state & (UPL_COMBO_PENDING | UPL_COMBO_A)) == 0u))) {
        g_a_consumed_press = false;
    }
    if ((pad_trig & UPL_BTN_X) != 0u ||
        (((pad_held & UPL_BTN_X) == 0u) && ((combo_state & (UPL_COMBO_PENDING | UPL_COMBO_X)) == 0u))) {
        g_x_consumed_press = false;
    }

    if ((pad_held & UPL_BTN_Y) != 0u) {
        clear_input_buf();
        g_a_consumed_press = true;
        g_x_consumed_press = true;
        g_orig_exec_command(player);
        return;
    }

    if (g_input_buf.btn_x     > 0) g_input_buf.btn_x--;
    if (g_input_buf.btn_a     > 0) g_input_buf.btn_a--;
    if (g_input_buf.btn_b     > 0) g_input_buf.btn_b--;
    if (g_input_buf.btn_demon > 0) g_input_buf.btn_demon--;
    if (g_input_buf.btn_xa    > 0) g_input_buf.btn_xa--;

    uint16_t demon_mask = (g_cfg_control_scheme == 1) ? UPL_BTN_ZR : get_weapon_r_mask();
    bool xa_now = ((combo_state & UPL_COMBO_XA) != 0u) ||
                  ((wp_bank0 & UPL_WEAPON_CMD_XA_BIT) != 0u) ||
                  (((pad_held & (UPL_BTN_X | UPL_BTN_A)) == (UPL_BTN_X | UPL_BTN_A)) &&
                   ((pad_trig & (UPL_BTN_X | UPL_BTN_A)) != 0u));
    bool x_now  = !g_x_consumed_press && (
                    ((combo_state & UPL_COMBO_X) != 0u) ||
                    (!combo_pending && ((pad_trig & UPL_BTN_X) != 0u) && ((pad_held & UPL_BTN_A) == 0u)));
    bool in_rs1_cmd = (g_mhw_rt.cur_fsm_id == 6u || g_mhw_rt.cur_fsm_id == 7u ||
                       g_mhw_rt.cur_fsm_id == 60u || g_mhw_rt.cur_fsm_id == 61u);
    if (in_rs1_cmd && g_mhw_rt.rs_need_fresh_a != 0u && (pad_trig & UPL_BTN_A) != 0u) {
        g_mhw_rt.rs_fresh_a_seen = 1u;
        g_a_consumed_press       = false;
    }
    bool a_now  = !g_a_consumed_press && (
                    ((!in_rs1_cmd || g_mhw_rt.rs_fresh_a_seen != 0u) && ((combo_state & UPL_COMBO_A) != 0u)) ||
                    (!combo_pending && ((pad_trig & UPL_BTN_A) != 0u) && ((pad_held & UPL_BTN_X) == 0u)));

    /* Last-button-wins 10-frame pre-input buffer with per-press deduplication */
    if (xa_now) {
        g_input_buf.btn_xa = 10;
        g_input_buf.btn_x  = 0;
        g_input_buf.btn_a  = 0;
        g_a_consumed_press = true;
        g_x_consumed_press = true;
    } else {
        if (x_now) {
            g_input_buf.btn_x  = 10;
            g_input_buf.btn_a  = 0;
            g_x_consumed_press = true;
        }
        if (a_now) {
            g_input_buf.btn_a  = 10;
            g_input_buf.btn_x  = 0;
            g_a_consumed_press = true;
        }
    }
    if ((pad_trig & UPL_BTN_B) != 0u) {
        g_input_buf.btn_b = 10;
        g_input_buf.btn_x = 0;
        g_input_buf.btn_a = 0;
    }
    if ((pad_trig & demon_mask) != 0u) {
        g_input_buf.btn_demon = 10;
    }

    /* B3: Capture exact MHW two-stage input buffer (even BUF bits -> odd EXE bits) */
    {
        const WdbMhwClipDesc *cur_clip = wdb_mhw_get_active_clip(player);
        const WdbMhwTlKey *cur_tl = cur_clip ? wdb_mhw_eval_tl(cur_clip, g_dbg_anim_frame) : NULL;
        bool in_idle_mv = !is_known_dash_action(pre_grp, pre_act) &&
                          !is_known_roll_action(pre_grp, pre_act) &&
                          is_ground_idle_move(pre_grp, pre_act, g_dbg_cmd_tbl);
        bool is_free = in_idle_mv || (cur_tl && ((cur_tl->inp6 & WDB_INP6_DRAWN_FREE) != 0u));
        wdb_mhw_capture_inputs(player, cur_tl, is_free,
                               x_now, a_now, xa_now,
                               (pad_trig & UPL_BTN_B) != 0u,
                               (pad_trig & demon_mask) != 0u);
#ifdef WDB_TEST_PROBE
        test_input.now = a_now;
        test_input.a = g_mhw_rt.buf_a;
        test_input.al = g_mhw_rt.buf_al;
        test_input.ar = g_mhw_rt.buf_ar;
#endif
    }

    /* B4: Data-driven MHW wp02_action.fsm is SOLE owner whenever MHW motion retarget is active;
     * NEVER fall through to legacy try_world_moveset_pre on an FSM-owned state! */
    {
        bool fsm_owned = false;
        if (wdb_mhw_try_fsm_step(player, pre_grp, pre_act, pad_held, combo_pending, &fsm_owned)) {
            return;
        }
        if (!fsm_owned && try_world_moveset_pre(player, pre_grp, pre_act, pad_held, combo_pending)) {
            return;
        }
    }

    /* B3: Data-driven vanilla plcmd shield until authentic MHW freeMove frame opens */
    if (wdb_mhw_should_shield_vanilla_cmd(player, pre_grp, pre_act)) {
        clear_cmd_latch(player);
        return;
    }

    /* Shield MHW Demon X1/X2/X3, 269f Blade Dance, Demon Dash & Spin Rush from vanilla plcmd
     * prematurely firing GU cancels or cutting authentic MHW recovery windows. */
    uint32_t cslot = wdb_get_active_custom_slot(player);
    if (cslot == WDB_MOT_DEMON_FANGS || cslot == WDB_MOT_TWOFOLD_SLASH || cslot == WDB_MOT_SIXFOLD_SLASH) {
        float free_move_f = (cslot == WDB_MOT_SIXFOLD_SLASH) ? 142.0f : 56.0f;
        if (g_dbg_anim_frame < free_move_f) {
            clear_cmd_latch(player);
            return;
        }
    } else if (cslot == WDB_MOT_DEMON_DANCE) {
        /* Shield Blade Dance recovery from all vanilla cancels until full free state (f248);
         * early dodge cancel (f234) is already handled by try_world_moveset_pre above. */
        if (g_dbg_anim_frame < 248.0f) {
            clear_cmd_latch(player);
            return;
        }
    } else if (cslot == WDB_MOT_DEMON_FLURRY_1 || cslot == WDB_MOT_DEMON_FLURRY_FIN) {
        /* Authentic MHW Archdemon Demon Flurry (119 -> 139@f78) NEVER has FREE_MOVE;
         * block vanilla plcmd across both segments so movement cannot interrupt it. */
        clear_cmd_latch(player);
        return;
    } else if (pre_grp == W11_GRP_WEAPON && (pre_act == W11_ACT_DEMON_FLURRY_1 || pre_act == W11_ACT_DEMON_FLURRY_2)) {
        clear_cmd_latch(player);
        return;
    } else if (cslot == 0u && is_known_dash_action(pre_grp, pre_act) && g_dbg_anim_frame < 25.0f) {
        /* Legacy non-M3 fallback shield before f25; M3 clips are shielded by wdb_mhw_should_shield_vanilla_cmd
         * using exact MHW FREE_MOVE frames (f22 fwd / f25 side). */
        clear_cmd_latch(player);
        return;
    } else if (is_known_rush_action(pre_grp, pre_act)) {
        /* Block vanilla Tbl 0x7E7 from pre-latching forced 0x15/0x23 Rising Slash during Spin Rush;
         * try_world_moveset_pre already handles X / A / X+A / B / R / free-move cleanly without filler slash. */
        clear_cmd_latch(player);
        return;
    } else if (is_demon_enter_anim(pre_grp, pre_act) && g_dbg_anim_frame < 30.0f) {
        /* Shield Demon Enter (0x0D/0x0E/0x44, Tbl 0x7DB) from prematurely firing vanilla Roundslash (0x10/0x11)
         * before try_world_moveset_pre dispatches Spin Rush (0x3B) / Demon Fangs / Blade Dance. */
        clear_cmd_latch(player);
        return;
    }

    /* Prevent vanilla exec_command from EVER stealing single-A into Roundslash (0x10/0x11/0x1C/0x1D)
     * in Demon / Archdemon / Demon Enter states (post-Spin-Rush Roundslash is handled directly above). */
    bool demon = is_demon_mode(player);
    bool arch  = is_archdemon_active(player);
    if (should_mask_vanilla_roundslash(demon, arch, pre_grp, pre_act)) {
        p_bank[0] = wp_bank0 & ~W11_CMD_MASK_ROUNDSLASH;
    }

    g_orig_exec_command(player);
}

/* Hook 3b: Per-logic-frame player dispatch (VA 0x00482DA8, runs at 0x0049BE8C AFTER exec_command).
 * Tracks action elapsed frames, cooldowns, and applies World 360-degree turning. */
static uint32_t detour_dispatch(void *player) {
    if (!wdb_active_for(player)) return g_orig_dispatch(player);
    /* 0x0049BE9C sets uPlayer+0x2500 bit 1 when re-entering playerDispatch a second time in the
     * same logic frame after an action transition; pass straight through without double-ticking,
     * but still re-assert locked yaw for non-roundslash attacks. */
    if (player && (((*(const volatile uint32_t *)((const uint8_t *)player + 0x2500u)) & 0x02u) != 0u)) {
#ifdef WDB_TEST_PROBE
        uint32_t pre2 = TEST_U(player,UPL_MOTION_SPEED);
#endif
        uint32_t ret2 = g_orig_dispatch(player);
#ifdef WDB_TEST_PROBE
        TEST_ROW('R',TEST_STATE(player),test_bound(player),pre2,TEST_U(player,UPL_MOTION_SPEED));
#endif
        if (wdb_active_for(player) && g_turn_state.active) {
            uint16_t g2 = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_GROUP);
            uint16_t a2 = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_ID);
            apply_world_turning_post(player, g2, a2);
        }
        return ret2;
    }

    uint16_t pre_grp = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_GROUP);
    uint16_t pre_act = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_ID);

    /* A rush can be replaced by a common ledge action before or inside dispatch. */
    bool rush = is_demon_mode(player) &&
                (is_known_rush_action(pre_grp, pre_act) ||
                 (pre_grp == W11_GRP_COMMON && is_known_rush_action(g_cur_act_grp, g_cur_act_id)) ||
                 wdb_get_active_custom_slot(player) == WDB_MOT_DEMON_FLURRY_RUSH);
    if (pre_grp != g_cur_act_grp || pre_act != g_cur_act_id) {
        g_cur_act_grp    = pre_grp;
        g_cur_act_id     = pre_act;
        g_cur_act_frames = 0;
    } else if (g_cur_act_frames < 10000u) {
        g_cur_act_frames++;
    }

    if (g_toggle_cooldown > 0u) g_toggle_cooldown--;
    if (g_cancel_cooldown > 0u) g_cancel_cooldown--;

    bool active_wdb = wdb_combat_context_allowed(player, pre_grp);
    if (active_wdb) {
        g_dbg_cmd_tbl    = *(const volatile uint32_t *)((const uint8_t *)player + UPL_CMD_TBL_ID);
        g_dbg_act_phase  = *(const volatile uint8_t  *)((const uint8_t *)player + UPL_ACT_PHASE);
        g_dbg_anim_frame = get_anim_frame(player);
        apply_world_turning_pre(player, pre_grp, pre_act);
        if (!g_hook_set_spd_ok) apply_motion_speed(player, pre_grp, pre_act);
    } else {
        g_turn_state.active = false;
        restore_motion_speed_if_needed(player);
    }

#ifdef WDB_TEST_PROBE
    uint32_t before = 0, initial = 0;
    float target = 0;
    if (active_wdb) {
        ++test_seq;
        initial = TEST_U(player,UPL_ANIM_FRAME);
        target = get_target_motion_speed(player,pre_grp,pre_act);
        before = TEST_U(player,UPL_MOTION_SPEED);
    }
#endif
    uint32_t ret = g_orig_dispatch(player);
#ifdef WDB_TEST_PROBE
    uint32_t after = active_wdb ? TEST_U(player,UPL_MOTION_SPEED) : 0;
#endif

    if (!wdb_active_for(player)) return ret;
    if (wdb_claw_dispatch(player)) return ret;
    if (*(const volatile uint8_t *)((const uint8_t *)player + UPL_AIRBORNE)) {
        wdb_air_dispatch(player, rush);
        return ret;
    }
    if (!active_wdb) wdb_air_watchdog(player);
    /* Keep action tracker, locked yaw & dynamic motion speed in sync after vanilla dispatch */
    if (active_wdb) {
        uint16_t post_grp = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_GROUP);
        uint16_t post_act = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_ID);
        if (post_grp != g_cur_act_grp || post_act != g_cur_act_id) {
            g_cur_act_grp    = post_grp;
            g_cur_act_id     = post_act;
            g_cur_act_frames = 0;
        }
        apply_world_turning_post(player, post_grp, post_act);
        /* Keep cur_mhw_slot cleanly synchronized with the actually bound custom slot */
        {
            uint32_t bound_cs = wdb_get_active_custom_slot(player);
            if (bound_cs != 0u) {
                uint16_t bound_mhw = wdb_mhw_from_slot((uint8_t)bound_cs);
                if (bound_mhw != 0u && bound_mhw != g_mhw_rt.cur_mhw_slot) {
                    g_mhw_rt.prev_mhw_slot = g_mhw_rt.cur_mhw_slot;
                    g_mhw_rt.cur_mhw_slot  = bound_mhw;
                    g_mhw_rt.cur_fsm_id    = wdb_mhw_fsm_id_from_slot(bound_mhw);
                }
            } else if (!is_weapon_drawn(player)) {
                g_mhw_rt.cur_mhw_slot = 0u;
                g_mhw_rt.cur_fsm_id   = 0u;
            }
        }
        if (!g_hook_set_spd_ok) apply_motion_speed(player, post_grp, post_act);
        if (!is_demon_x_combo_act(g_cur_act_grp, g_cur_act_id)) {
            g_wdb_demon_x_stage = 0u;
        } else if (g_wdb_demon_x_stage == 0u) {
            uint32_t cs = wdb_get_active_custom_slot(player);
            if (cs == WDB_MOT_DEMON_FANGS)        g_wdb_demon_x_stage = 1u;
            else if (cs == WDB_MOT_TWOFOLD_SLASH) g_wdb_demon_x_stage = 2u;
            else if (cs == WDB_MOT_SIXFOLD_SLASH) g_wdb_demon_x_stage = 3u;
        }
        wdb_m3_combat_tick(player, g_cur_act_grp, g_cur_act_id, g_cur_act_frames);
#ifdef WDB_TEST_PROBE
        test_dispatch(player,target,before,after,initial);
#endif
    }

    return ret;
}

static bool pair_matches_or_hooked(uint32_t va, uint32_t exp_op0, uint32_t exp_op1, uint32_t *out_addr) {
    uint32_t addr = mhgu_addr(g_main_text, va);
    if (out_addr) *out_addr = addr;
    const volatile uint32_t *ins = (const volatile uint32_t *)(uintptr_t)addr;
    uint32_t op0 = ins[0];
    uint32_t op1 = ins[1];
    if (op0 == 0xE51FF004u) return true;
    return (op0 == exp_op0 && op1 == exp_op1);
}

static bool install_checked_hook(const char *label, uint32_t va,
                                 uint32_t exp_op0, uint32_t exp_op1,
                                 void *detour, void **out_orig) {
    uint32_t addr = mhgu_addr(g_main_text, va);
    const volatile uint32_t *ins = (const volatile uint32_t *)(uintptr_t)addr;
    uint32_t op0 = ins[0];
    uint32_t op1 = ins[1];
    if (op0 == 0xE51FF004u) {
        forge_log(FORGE_LOG_INFO,
                  "[world_db_m2] %s at 0x%08X already hooked (chaining -> 0x%08X)",
                  label, addr, op1);
    } else if (op0 != exp_op0 || op1 != exp_op1) {
        forge_log(FORGE_LOG_ERROR,
                  "[world_db_m2] %s opcode mismatch at 0x%08X: got 0x%08X/0x%08X exp 0x%08X/0x%08X",
                  label, addr, op0, op1, exp_op0, exp_op1);
        return false;
    }
    ForgeHook hk = forge_hook_create((void *)(uintptr_t)addr, detour, out_orig);
    if (!hk.original || !*out_orig) {
        forge_log(FORGE_LOG_ERROR, "[world_db_m2] %s forge_hook_create failed at 0x%08X", label, addr);
        return false;
    }
    forge_log(FORGE_LOG_INFO, "[world_db_m2] %s hooked at 0x%08X", label, addr);
    return true;
}

#include "world_db_m3_runtime.inc"

/* Bypass MHGU vanilla low-sharpness (Red=0 / Orange=1) Demon Dance abort at f58
 * (0x013BC6DC..0x013BC720 -> act 0x13 / anim 5221), aligning with MHW behavior.
 * detour_pma_tick (0x013BC72C) restores the real uPlayer+0x13F0 BEFORE spawnHit/
 * initPlayerHit runs so sharpness damage & bounce rules stay 100% untouched. */
static void detour_w11_demon_flurry1(void *pl, uint32_t mode) {
    bool armed = false;
    if (g_cfg_enable && g_cfg_world_moveset_on && g_hook_pma_ok && wdb_active_for(pl)) {
        uint8_t phase     = *(const volatile uint8_t *)((const uint8_t *)pl + UPL_ACT_PHASE);
        uint8_t mot_flags = *(const volatile uint8_t *)((const uint8_t *)pl + 0x04B6u);
        int32_t sharp     = *(const volatile int32_t *)((const uint8_t *)pl + UPL_SHARPNESS_LEVEL);
        if (phase == 1u && (mot_flags & 0x04u) == 0u && sharp <= 1 && get_anim_frame(pl) >= 46.0f) {
            g_flurry_sharp_guard.pl          = pl;
            g_flurry_sharp_guard.saved_level = sharp;
            g_flurry_sharp_guard.active      = true;
            *(volatile int32_t *)((uint8_t *)pl + UPL_SHARPNESS_LEVEL) = 2;
            armed = true;
        }
    }
    g_orig_w11_demon_flurry1(pl, mode);
    if (armed && g_flurry_sharp_guard.active) {
        *(volatile int32_t *)((uint8_t *)pl + UPL_SHARPNESS_LEVEL) = g_flurry_sharp_guard.saved_level;
        g_flurry_sharp_guard.active = false;
        g_flurry_sharp_guard.pl     = NULL;
    }
}

/* Only the current, generation-matched actor can be safely dereferenced.
 * On despawn, discard references without touching the old player or models. */
static void wdb_leave_style(void *pl) {
    wdb_claw_leave(pl);
    g_flurry_sharp_guard.active = false;
    g_flurry_sharp_guard.pl     = NULL;
    g_active_hunter = (MhguHunterRef){0};
    g_active_base_style = 0u;
    /* Keep the exported ABI header. Avoid a freestanding __aeabi_memclr import. */
    __builtin_memset_inline(&wdb_shared_state.enabled, 0,
                            sizeof(wdb_shared_state) - offsetof(WdbSharedState, enabled));
    clear_input_buf();
    g_a_consumed_press = g_x_consumed_press = false;
    g_toggle_cooldown = g_toggle_stam_grace = g_cancel_cooldown = 0u;
    g_cur_act_grp = g_cur_act_id = g_last_grp = g_last_act = 0xFFFFu;
    g_last_mod_grp = g_last_mod_act = 0xFFFFu;
    g_cur_act_frames = g_last_mod_seq = g_hist_count = 0u;
    g_prev_demon_gauge = 0;
    g_gauge_frac_accum = 0.0f;
    __builtin_memset_inline(&g_turn_state, 0, sizeof(g_turn_state));
    g_mhw_rt.last_area = 0xFFu;
    g_mhw_rt.bind_seq = 0u;
    g_mhw_rt.fsm_step_count = g_mhw_rt.link_bridge_count = g_mhw_rt.mbd_blend_count = 0u;
    g_mhw_rt.hitstop_override_count = g_mhw_rt.floor_trans_count = g_mhw_rt.shake_fire_count = 0u;
    wdb_air_reset(pl);
    wdb_mhw_reset_runtime(pl);
    wdb_restore_float(&g_evade_override, pl, UPL_INVINCIBLE_TIMER);
    wdb_restore_float(&g_armor_override, pl, UPL_FLURRY_SUPERARMOR);
    /* Do not revive elapsed hitstop when the native timer has returned to zero. */
    if (pl && *(const volatile float *)((uint8_t *)pl + UPL_TRUE_HITSTOP_A) <= 0.0f &&
        *(const volatile float *)((uint8_t *)pl + UPL_TRUE_HITSTOP_B) <= 0.0f) {
        g_hitstop_override[0].pending = g_hitstop_override[1].pending = false;
    }
    wdb_restore_float(&g_hitstop_override[0], pl, UPL_TRUE_HITSTOP_A);
    wdb_restore_float(&g_hitstop_override[1], pl, UPL_TRUE_HITSTOP_B);
    wdb_m3_leave_style(pl);
}

/* Run at frame update even in the item box, and before command processing.
 * Worker hooks never publish an active style from a cached weapon choice. */
static bool wdb_refresh_style(void *pl) {
    if (!sdk_on_game_thread()) return wdb_active_for(pl);
    uint8_t weapon = 0, base = 0;
    bool equipped = pl && read_weapon_style(pl, &weapon, &base) &&
                    weapon == WEAPON_ID_DUAL_BLADES;
    if (g_sdk_registered && !g_sdk_party)
        g_sdk_party = sdk_find_service("mhgu::HunterPartyV1", SDK_MAGIC_HPT1);

    MhguHunterRef current = {0};
    uint32_t srg4_sel = (g_cfg_enable && g_sdk_registered && g_sdk_style_api && g_sdk_style_api->selected)
                        ? g_sdk_style_api->selected(WEAPON_ID_DUAL_BLADES) : 0u;
    bool selected = equipped && (srg4_sel == WORLD_DB_STYLE_ID);
    bool resolved = pl && (equipped || g_active_hunter.player) && wdb_resolve_local(pl, &current);
    bool same = resolved && g_active_hunter.player == pl &&
                g_active_hunter.generation == current.generation && g_active_hunter.slot == current.slot;
    uint32_t live_style = resolved ? g_sdk_party->style(&current) : 0u;
    bool active = selected && live_style == WORLD_DB_STYLE_ID;
    bool leaving = g_active_hunter.player && (!active || !same || base != g_active_base_style);
    {
        static uint32_t s_diag_style_sig = 0xFFFFFFFFu;
        uint32_t sig = ((uint32_t)weapon & 0x1Fu) | (((uint32_t)base & 0xFu) << 5) |
                       (((uint32_t)srg4_sel & 0xFFu) << 9) | (((uint32_t)resolved & 1u) << 17) |
                       (((uint32_t)live_style & 0xFFu) << 18) | (((uint32_t)active & 1u) << 26);
        if (g_cfg_log_transitions && sig != s_diag_style_sig) {
            s_diag_style_sig = sig;
            forge_log(FORGE_LOG_INFO,
                      "[world_db_diag] style: pl=%p wp=%u base=%u srg4=%u res=%u hpt1=%u act=%u",
                      pl, (unsigned)weapon, (unsigned)base, (unsigned)srg4_sel,
                      (unsigned)resolved, (unsigned)live_style, (unsigned)active);
        }
    }
    if (g_cfg_log_transitions && (leaving || (active && !g_active_hunter.player))) {
        forge_log(FORGE_LOG_INFO, "[world_db] weapon=%u base=%u selected101=%u actor_style=%u active=%u",
                  (unsigned)weapon, (unsigned)base, (unsigned)selected, (unsigned)live_style, (unsigned)active);
    }
    if (leaving) wdb_leave_style(same ? pl : NULL);
    if (active && !g_active_hunter.player) {
        g_prev_demon_gauge = *(const volatile int32_t *)((const uint8_t *)pl + UPL_DEMON_GAUGE);
        g_active_base_style = base;
        g_active_hunter = current;
    }
    wdb_shared_state.enabled = g_cfg_enable && g_sdk_registered && g_sdk_party &&
                               g_sdk_party->resolve && g_sdk_party->style;
    wdb_shared_state.control_scheme = (uint8_t)g_cfg_control_scheme;
    wdb_shared_state.is_db_equipped = equipped;
    wdb_shared_state.style_id = active ? WORLD_DB_STYLE_ID : base;
    wdb_shared_state.style_active = active;
    return active;
}

/* ============================================================================
 * Read-only Probe (kept for M3 research)
 * ============================================================================ */

static uint32_t probe_base_offset(void) {
    return (uint32_t)(g_probe_region_idx + 1) * 0x1000u;
}

static void probe_take_snapshot(void *player) {
    if (!player) return;
    uint32_t base = probe_base_offset();
    const volatile uint32_t *src = (const volatile uint32_t *)((const uint8_t *)player + base);
    for (int i = 0; i < PROBE_WORDS; i++) {
        g_probe_snap[i] = src[i];
    }
    g_probe_has_snap = true;
    g_probe_diff_count = 0;
    forge_log(FORGE_LOG_INFO, "[world_db_m2] Probe snapshot taken: uPlayer+0x%04X..0x%04X",
              base, base + PROBE_WORDS * 4u);
}

static void probe_compare_snapshot(void *player) {
    if (!player || !g_probe_has_snap) return;
    uint32_t base = probe_base_offset();
    const volatile uint32_t *src = (const volatile uint32_t *)((const uint8_t *)player + base);
    g_probe_diff_count = 0;
    forge_log(FORGE_LOG_INFO, "[world_db_m2] === Probe Diff (uPlayer+0x%04X..0x%04X) ===",
              base, base + PROBE_WORDS * 4u);
    for (int i = 0; i < PROBE_WORDS; i++) {
        uint32_t cur = src[i];
        if (cur != g_probe_snap[i]) {
            uint32_t off = base + (uint32_t)i * 4u;
            if (g_probe_diff_count < DIFF_MAX) {
                g_probe_diffs[g_probe_diff_count].offset     = off;
                g_probe_diffs[g_probe_diff_count].before_u32 = g_probe_snap[i];
                g_probe_diffs[g_probe_diff_count].after_u32  = cur;
                g_probe_diff_count++;
            }
            forge_log(FORGE_LOG_INFO,
                      "[world_db_m2]   +0x%04X: 0x%08X -> 0x%08X (f32: %.3f -> %.3f)",
                      off, g_probe_snap[i], cur,
                      (double)u32_as_f32(g_probe_snap[i]), (double)u32_as_f32(cur));
        }
    }
}

/* ============================================================================
 * Persistent Forge Menu Config (savedata:/world_db_cfg.bin)
 * ============================================================================ */
#define WDB_CFG_MAGIC   0x47464357u /* "WCFG" */
#define WDB_CFG_VERSION 1u
#define WDB_CFG_PATH    "savedata:/world_db_cfg.bin"

typedef struct WdbSavedConfig {
    uint32_t magic;
    uint32_t version;
    uint8_t  enable;
    uint8_t  show_hud;
    uint8_t  dash_iframe_on;
    uint8_t  dash_recovery_half;
    uint8_t  world_mv_on;
    uint8_t  toggle_zero_stam;
    uint8_t  demon_economy_on;
    uint8_t  world_moveset_on;
    uint8_t  quick_demon_toggle;
    uint8_t  world_dash_cancel;
    uint8_t  world_rush_cancel;
    uint8_t  world_turning_on;
    uint8_t  log_transitions;
    uint8_t  m3_audio_on;
    uint8_t  m3_fx_on;
    uint8_t  tender_fx_on;
    uint8_t  m3_mot_on;
    uint8_t  m3_mot_attacks_on;
    uint8_t  m3_mot_dance_on;
    uint8_t  world_hitstop_on;
    uint8_t  world_trans_on;
    uint8_t  world_mbd_on;
    uint8_t  world_shake_on;
    uint8_t  world_camera_on;
    int32_t  control_scheme;
    int32_t  dash_iframes;
    int32_t  cancel_frame_offset;
    int32_t  turn_normal_max_deg;
    int32_t  turn_heavy_max_deg;
    int32_t  turn_spin_deg;
    int32_t  dir_type;
    float    dash_dist_scale;
    float    dash_stamina_refund;
    float    hitbox_reach_scale;
    float    dance_reach_mult;
    float    motion_speed_mult;
    float    mv_scale;
    float    demon_drain_scale;
    float    arch_decay_scale;
    float    gauge_gain_mult;
    float    tender_fx_scale;
} WdbSavedConfig;

static bool     g_cfg_loaded        = false;
static bool     g_cfg_unsaved       = false;
static bool     g_cfg_save_req      = false;
static uint8_t  g_cfg_status_code   = 0u; /* 0=default, 1=loaded, 2=saved, 3=unavailable/err */

static int wdb_clamp_i32(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static void wdb_cfg_reset_defaults(void) {
    g_cfg_enable              = true;
    g_cfg_control_scheme      = 0;
    g_cfg_show_hud            = false;
    g_cfg_dash_iframe_on      = true;
    g_cfg_dash_iframes        = 10;
    g_cfg_dash_dist_scale     = 1.00f;
    g_cfg_dash_stamina_refund = 45.0f;
    g_cfg_dash_recovery_half  = true;
    g_cfg_hitbox_reach_scale  = 2.50f;
    g_cfg_dance_reach_mult    = 1.50f;
    g_cfg_motion_speed_mult   = 1.00f;
    g_cfg_world_mv_on         = true;
    g_cfg_mv_scale            = 1.50f;
    g_cfg_toggle_zero_stam    = true;
    g_cfg_demon_economy_on    = true;
    g_cfg_demon_drain_scale   = 0.65f;
    g_cfg_arch_decay_scale    = 0.50f;
    g_cfg_gauge_gain_mult     = 1.25f;
    g_cfg_world_moveset_on    = true;
    g_cfg_quick_demon_toggle  = true;
    g_cfg_world_dash_cancel   = true;
    g_cfg_world_rush_cancel   = true;
    g_cfg_cancel_frame_offset = 0;
    g_cfg_world_turning_on    = true;
    g_cfg_turn_normal_max_deg = 20;
    g_cfg_turn_heavy_max_deg  = 45;
    g_cfg_turn_spin_deg       = 18;
    g_cfg_log_transitions     = false;
    g_cfg_m3_audio_on         = true;
    g_cfg_m3_fx_on            = true;
    g_cfg_tender_fx_on        = true;
    g_cfg_tender_fx_scale     = 1.00f;
    g_cfg_m3_mot_on           = true;
    g_cfg_m3_mot_attacks_on   = true;
    g_cfg_m3_mot_dance_on     = true;
    g_cfg_dir_type            = 0;
    g_cfg_world_hitstop_on    = true;
    g_cfg_world_trans_on      = true;
    g_cfg_world_mbd_on        = true;
    g_cfg_world_shake_on      = true;
    g_cfg_world_camera_on     = true;
}

static void wdb_cfg_pack(WdbSavedConfig *dst) {
    __builtin_memset_inline(dst, 0, sizeof(*dst));
    dst->magic               = WDB_CFG_MAGIC;
    dst->version             = WDB_CFG_VERSION;
    dst->enable              = g_cfg_enable ? 1u : 0u;
    dst->show_hud            = g_cfg_show_hud ? 1u : 0u;
    dst->dash_iframe_on      = g_cfg_dash_iframe_on ? 1u : 0u;
    dst->dash_recovery_half  = g_cfg_dash_recovery_half ? 1u : 0u;
    dst->world_mv_on         = g_cfg_world_mv_on ? 1u : 0u;
    dst->toggle_zero_stam    = g_cfg_toggle_zero_stam ? 1u : 0u;
    dst->demon_economy_on    = g_cfg_demon_economy_on ? 1u : 0u;
    dst->world_moveset_on    = g_cfg_world_moveset_on ? 1u : 0u;
    dst->quick_demon_toggle  = g_cfg_quick_demon_toggle ? 1u : 0u;
    dst->world_dash_cancel   = g_cfg_world_dash_cancel ? 1u : 0u;
    dst->world_rush_cancel   = g_cfg_world_rush_cancel ? 1u : 0u;
    dst->world_turning_on    = g_cfg_world_turning_on ? 1u : 0u;
    dst->log_transitions     = g_cfg_log_transitions ? 1u : 0u;
    dst->m3_audio_on         = g_cfg_m3_audio_on ? 1u : 0u;
    dst->m3_fx_on            = g_cfg_m3_fx_on ? 1u : 0u;
    dst->tender_fx_on        = g_cfg_tender_fx_on ? 1u : 0u;
    dst->m3_mot_on           = g_cfg_m3_mot_on ? 1u : 0u;
    dst->m3_mot_attacks_on   = g_cfg_m3_mot_attacks_on ? 1u : 0u;
    dst->m3_mot_dance_on     = g_cfg_m3_mot_dance_on ? 1u : 0u;
    dst->world_hitstop_on    = g_cfg_world_hitstop_on ? 1u : 0u;
    dst->world_trans_on      = g_cfg_world_trans_on ? 1u : 0u;
    dst->world_mbd_on        = g_cfg_world_mbd_on ? 1u : 0u;
    dst->world_shake_on      = g_cfg_world_shake_on ? 1u : 0u;
    dst->world_camera_on     = g_cfg_world_camera_on ? 1u : 0u;
    dst->control_scheme      = g_cfg_control_scheme;
    dst->dash_iframes        = g_cfg_dash_iframes;
    dst->cancel_frame_offset = g_cfg_cancel_frame_offset;
    dst->turn_normal_max_deg = g_cfg_turn_normal_max_deg;
    dst->turn_heavy_max_deg  = g_cfg_turn_heavy_max_deg;
    dst->turn_spin_deg       = g_cfg_turn_spin_deg;
    dst->dir_type            = g_cfg_dir_type;
    dst->dash_dist_scale     = g_cfg_dash_dist_scale;
    dst->dash_stamina_refund = g_cfg_dash_stamina_refund;
    dst->hitbox_reach_scale  = g_cfg_hitbox_reach_scale;
    dst->dance_reach_mult    = g_cfg_dance_reach_mult;
    dst->motion_speed_mult   = g_cfg_motion_speed_mult;
    dst->mv_scale            = g_cfg_mv_scale;
    dst->demon_drain_scale   = g_cfg_demon_drain_scale;
    dst->arch_decay_scale    = g_cfg_arch_decay_scale;
    dst->gauge_gain_mult     = g_cfg_gauge_gain_mult;
    dst->tender_fx_scale     = g_cfg_tender_fx_scale;
}

static void wdb_cfg_apply(const WdbSavedConfig *src) {
    g_cfg_enable              = (src->enable != 0u);
    g_cfg_show_hud            = (src->show_hud != 0u);
    g_cfg_dash_iframe_on      = (src->dash_iframe_on != 0u);
    g_cfg_dash_recovery_half  = (src->dash_recovery_half != 0u);
    g_cfg_world_mv_on         = (src->world_mv_on != 0u);
    g_cfg_toggle_zero_stam    = (src->toggle_zero_stam != 0u);
    g_cfg_demon_economy_on    = (src->demon_economy_on != 0u);
    g_cfg_world_moveset_on    = (src->world_moveset_on != 0u);
    g_cfg_quick_demon_toggle  = (src->quick_demon_toggle != 0u);
    g_cfg_world_dash_cancel   = (src->world_dash_cancel != 0u);
    g_cfg_world_rush_cancel   = (src->world_rush_cancel != 0u);
    g_cfg_world_turning_on    = (src->world_turning_on != 0u);
    g_cfg_log_transitions     = (src->log_transitions != 0u);
    g_cfg_m3_audio_on         = (src->m3_audio_on != 0u);
    g_cfg_m3_fx_on            = (src->m3_fx_on != 0u);
    g_cfg_tender_fx_on        = (src->tender_fx_on != 0u);
    g_cfg_m3_mot_on           = (src->m3_mot_on != 0u);
    g_cfg_m3_mot_attacks_on   = (src->m3_mot_attacks_on != 0u);
    g_cfg_m3_mot_dance_on     = (src->m3_mot_dance_on != 0u);
    g_cfg_world_hitstop_on    = (src->world_hitstop_on != 0u);
    g_cfg_world_trans_on      = (src->world_trans_on != 0u);
    g_cfg_world_mbd_on        = (src->world_mbd_on != 0u);
    g_cfg_world_shake_on      = (src->world_shake_on != 0u);
    g_cfg_world_camera_on     = (src->world_camera_on != 0u);
    g_cfg_control_scheme      = wdb_clamp_i32(src->control_scheme, 0, 1);
    g_cfg_dash_iframes        = wdb_clamp_i32(src->dash_iframes, 6, 18);
    g_cfg_cancel_frame_offset = wdb_clamp_i32(src->cancel_frame_offset, -10, 10);
    g_cfg_turn_normal_max_deg = wdb_clamp_i32(src->turn_normal_max_deg, 0, 45);
    g_cfg_turn_heavy_max_deg  = wdb_clamp_i32(src->turn_heavy_max_deg, 0, 90);
    g_cfg_turn_spin_deg       = wdb_clamp_i32(src->turn_spin_deg, 0, 45);
    g_cfg_dir_type            = wdb_clamp_i32(src->dir_type, 0, 1);
    g_cfg_dash_dist_scale     = clampf(src->dash_dist_scale, 0.60f, 3.00f);
    g_cfg_dash_stamina_refund = clampf(src->dash_stamina_refund, 0.0f, 150.0f);
    g_cfg_hitbox_reach_scale  = clampf(src->hitbox_reach_scale, 1.00f, 6.00f);
    g_cfg_dance_reach_mult    = clampf(src->dance_reach_mult, 1.00f, 2.00f);
    g_cfg_motion_speed_mult   = clampf(src->motion_speed_mult, 0.80f, 1.30f);
    g_cfg_mv_scale            = clampf(src->mv_scale, 0.50f, 3.00f);
    g_cfg_demon_drain_scale   = clampf(src->demon_drain_scale, 0.00f, 1.00f);
    g_cfg_arch_decay_scale    = clampf(src->arch_decay_scale, 0.20f, 1.00f);
    g_cfg_gauge_gain_mult     = clampf(src->gauge_gain_mult, 1.00f, 2.00f);
    g_cfg_tender_fx_scale     = clampf(src->tender_fx_scale, 0.60f, 1.60f);
}

static bool wdb_cfg_io_available(void) {
    return forge_fs_mountSaveData && forge_fs_unmountSaveData &&
           fopen && fread && fwrite && fclose;
}

static void wdb_cfg_try_load(void) {
    if (g_cfg_loaded) return;
    if (!wdb_cfg_io_available()) {
        g_cfg_loaded = true;
        g_cfg_status_code = 3u;
        return;
    }
    if (!forge_fs_mountSaveData()) {
        return; /* Retry on a later game-thread frame once save singleton is ready */
    }
    g_cfg_loaded = true;
    WdbSavedConfig cfg;
    __builtin_memset_inline(&cfg, 0, sizeof(cfg));
    bool ok = false;
    void *f = fopen(WDB_CFG_PATH, "rb");
    if (f) {
        size_t n = fread(&cfg, 1u, sizeof(cfg), f);
        fclose(f);
        if (n == sizeof(cfg) && cfg.magic == WDB_CFG_MAGIC && cfg.version == WDB_CFG_VERSION) {
            wdb_cfg_apply(&cfg);
            ok = true;
        }
    }
    forge_fs_unmountSaveData();
    if (ok) {
        g_cfg_status_code = 1u;
        forge_log(FORGE_LOG_INFO, "[world_db_m2] loaded persistent config from %s", WDB_CFG_PATH);
    }
}

static bool wdb_cfg_save_now(void) {
    if (!wdb_cfg_io_available()) {
        g_cfg_status_code = 3u;
        return false;
    }
    if (!forge_fs_mountSaveData()) {
        g_cfg_status_code = 3u;
        return false;
    }
    WdbSavedConfig cfg;
    wdb_cfg_pack(&cfg);
    bool ok = false;
    void *f = fopen(WDB_CFG_PATH, "wb");
    if (f) {
        size_t n = fwrite(&cfg, 1u, sizeof(cfg), f);
        int rc = fclose(f);
        ok = (rc == 0 && n == sizeof(cfg));
    }
    forge_fs_unmountSaveData();
    g_cfg_status_code = ok ? 2u : 3u;
    if (ok) {
        forge_log(FORGE_LOG_INFO, "[world_db_m2] saved persistent config to %s", WDB_CFG_PATH);
    } else {
        forge_log(FORGE_LOG_WARN, "[world_db_m2] failed to save config to %s", WDB_CFG_PATH);
    }
    return ok;
}

static void wdb_cfg_tick(void) {
    if (!sdk_on_game_thread()) return;
    if (!g_cfg_loaded) {
        wdb_cfg_try_load();
    }
    if (g_cfg_save_req) {
        g_cfg_save_req = false;
        if (wdb_cfg_save_now()) {
            g_cfg_unsaved = false;
        }
    }
}

/* ============================================================================
 * Forge Plugin Entry Points
 * ============================================================================ */

FORGE_EXPORT void forge_onLoad(PluginInitParam *param) {
    if (!param) return;
    param->major = 2;
    param->minor = 0;
    param->patch = 0;
    copy_name(param->name, sizeof(param->name), "WorldDualBlades");
}

FORGE_EXPORT void forge_onInit(void) {
    g_main_text = forge_mem_getMainTextAddr();
    forge_log(FORGE_LOG_INFO, "[world_db_m2] init main_text=0x%08X", g_main_text);

    uint32_t addr = 0;
    if (pair_matches_or_hooked(VA_CHANGE_ACTION, OP0_CHANGE_ACTION, OP1_CHANGE_ACTION, &addr)) {
        g_fn_change_action = (fn_change_action_t)(uintptr_t)addr;
        g_fn_action_ok     = true;
    } else {
        forge_log(FORGE_LOG_ERROR, "[world_db_m2] changeAction opcode mismatch at 0x%08X", addr);
    }

    if (pair_matches_or_hooked(VA_GET_STICK_WORLD_YAW, OP0_GET_STICK_WORLD_YAW, OP1_GET_STICK_WORLD_YAW, &addr)) {
        g_fn_get_stick_yaw = (fn_get_stick_yaw_t)(uintptr_t)addr;
        g_fn_yaw_ok        = true;
    } else {
        forge_log(FORGE_LOG_ERROR, "[world_db_m2] getStickWorldYaw opcode mismatch at 0x%08X", addr);
    }

    if (pair_matches_or_hooked(VA_GET_WEAPON_R_MASK, OP0_GET_WEAPON_R_MASK, OP1_GET_WEAPON_R_MASK, &addr)) {
        g_fn_get_r_mask = (fn_get_r_mask_t)(uintptr_t)addr;
        g_fn_rmask_ok   = true;
    } else {
        forge_log(FORGE_LOG_WARN, "[world_db_m2] getWeaponRMask opcode mismatch at 0x%08X (fallback 0x0040)", addr);
    }

    if (pair_matches_or_hooked(VA_GET_PARAM, OP0_GET_PARAM, OP1_GET_PARAM, &addr)) {
        g_addr_get_param = addr;
        g_fn_param_ok    = true;
    } else {
        forge_log(FORGE_LOG_WARN, "[world_db_m2] getParam opcode mismatch at 0x%08X (using fallback dash params)", addr);
    }

    g_hook_evade_ok = install_checked_hook(
        "setEvadeInvincible", VA_SET_EVADE_INVINCIBLE,
        OP0_SET_EVADE_INVINCIBLE, OP1_SET_EVADE_INVINCIBLE,
        (void *)detour_set_evade_invincible, (void **)&g_orig_set_evade);

    g_hook_dash_ok = install_checked_hook(
        "w11_demonDash", VA_W11_DEMON_DASH,
        OP0_W11_DEMON_DASH, OP1_W11_DEMON_DASH,
        (void *)detour_w11_demon_dash, (void **)&g_orig_w11_demon_dash);

    g_hook_exec_ok = install_checked_hook(
        "execCommand", VA_EXEC_COMMAND,
        OP0_EXEC_COMMAND, OP1_EXEC_COMMAND,
        (void *)detour_exec_command, (void **)&g_orig_exec_command);

    g_hook_dispatch_ok = install_checked_hook(
        "playerDispatch", VA_DISPATCH,
        OP0_DISPATCH, OP1_DISPATCH,
        (void *)detour_dispatch, (void **)&g_orig_dispatch);

    g_hook_demon_ok = install_checked_hook(
        "w11_updateDemon", VA_W11_UPDATE_DEMON,
        OP0_W11_UPDATE_DEMON, OP1_W11_UPDATE_DEMON,
        (void *)detour_w11_update_demon, (void **)&g_orig_w11_update_demon);

    g_hook_flurry1_ok = install_checked_hook(
        "w11_demonFlurry1", VA_W11_DEMON_FLURRY_1,
        OP0_W11_DEMON_FLURRY_1, OP1_W11_DEMON_FLURRY_1,
        (void *)detour_w11_demon_flurry1, (void **)&g_orig_w11_demon_flurry1);

    wdb_m3_init();

    /* Register as an independent hunting style in 0-mhgu-sdk (order-independent) */
    sdk_register_when_ready();
}

FORGE_EXPORT void forge_onUpdate(float dt) {
    (void)dt;
    g_frame_seq++;
    wdb_cfg_tick();
#ifdef WDB_TEST_PROBE
    if (test_used && !wdb_shared_state.style_active) test_flush();
#endif

    void *pl = get_local_player();
    if (!wdb_refresh_style(pl)) return;
    wdb_air_watchdog(pl);
    wdb_claw_watchdog(pl);
    wdb_shared_state.action_group     = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_ACTION_GROUP);
    wdb_shared_state.action_id        = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_ACTION_ID);
    wdb_shared_state.action_flags     = *(const volatile uint32_t *)((const uint8_t *)pl + UPL_ACTION_FLAGS);
    wdb_shared_state.invincible_timer = *(const volatile float    *)((const uint8_t *)pl + UPL_INVINCIBLE_TIMER);
    wdb_shared_state.stamina          = *(const volatile float    *)((const uint8_t *)pl + UPL_STAMINA);
    g_hud_stamina_max                 = get_stamina_max(pl);
    wdb_shared_state.is_demon_mode    = is_demon_mode(pl) ? 1u : 0u;
    wdb_shared_state.is_archdemon     = is_archdemon_active(pl) ? 1u : 0u;
#ifdef WDB_TEST_PROBE
    test_update(pl);
#endif

    int32_t cur_gauge = *(const volatile int32_t *)((const uint8_t *)pl + UPL_DEMON_GAUGE);
    /* World Demon gauge build multiplier when landing attacks in Demon Mode */
    if (g_cfg_demon_economy_on && wdb_shared_state.is_demon_mode && g_cfg_gauge_gain_mult > 1.01f) {
        int32_t delta = cur_gauge - g_prev_demon_gauge;
        if (delta > 0 && delta <= 40 && cur_gauge < DEMON_GAUGE_MAX) {
            g_gauge_frac_accum += (float)delta * (g_cfg_gauge_gain_mult - 1.0f);
            int32_t bonus = (int32_t)g_gauge_frac_accum;
            if (bonus > 0) {
                g_gauge_frac_accum -= (float)bonus;
                cur_gauge += bonus;
                if (cur_gauge > DEMON_GAUGE_MAX) cur_gauge = DEMON_GAUGE_MAX;
                *(volatile int32_t *)((uint8_t *)pl + UPL_DEMON_GAUGE) = cur_gauge;
            }
        }
    }
    g_prev_demon_gauge = cur_gauge;
    wdb_shared_state.demon_gauge = cur_gauge;

    /* Record action transitions for telemetry / calibration */
    if (wdb_shared_state.action_group != g_last_grp ||
        wdb_shared_state.action_id    != g_last_act) {
        g_last_grp = wdb_shared_state.action_group;
        g_last_act = wdb_shared_state.action_id;

        uint32_t idx = g_hist_count % HIST_CAP;
        g_hist[idx].grp    = g_last_grp;
        g_hist[idx].act    = g_last_act;
        g_hist[idx].flags  = wdb_shared_state.action_flags;
        g_hist[idx].frame  = g_frame_seq;
        g_hist[idx].bank0  = g_dbg_cmd_bank0;
        g_hist[idx].by_mod = (g_last_mod_grp == g_last_grp &&
                              g_last_mod_act == g_last_act &&
                              (g_frame_seq - g_last_mod_seq) <= 3u) ? 1u : 0u;
        g_hist_count++;

        if (g_cfg_log_transitions) {
            forge_log(FORGE_LOG_INFO,
                      "[world_db_m2] w11 act: grp=%u act=0x%03X (%u) demon=%u arch=%u gauge=%d stam=%.1f",
                      g_last_grp, g_last_act, g_last_act,
                      (unsigned)wdb_shared_state.is_demon_mode,
                      (unsigned)wdb_shared_state.is_archdemon,
                      (int)wdb_shared_state.demon_gauge,
                      (double)wdb_shared_state.stamina);
        }
    }
}

FORGE_EXPORT void forge_onImGuiInit(void *ctx, void *alloc_fn, void *free_fn) {
    (void)alloc_fn;
    (void)free_fn;
    if (ctx) igSetCurrentContext(ctx);
}

/* ============================================================================
 * M2 In-Combat HUD (pure vector geometry, zero textures)
 * ============================================================================ */

FORGE_EXPORT void forge_onImGuiFreeRender(void) {
#ifdef WDB_TEST_PROBE
    test_ms = (uint32_t)((float)igGetTime() * 1000.0f);
#endif
    void *pl = get_local_player();
    if (!wdb_active_for(pl)) return;

    wdb_claw_draw_tender_scars();

    if (!g_cfg_show_hud) return;

    ImGuiIO_Guest *io = igGetIO_Nil();
    ImDrawList *dl = igGetForegroundDrawList_Nil();
    if (!io || !dl) return;

    float sh = io->DisplaySize.y;
    if (sh < 200.0f) return;

    float x0 = 24.0f;
    float y0 = sh - 98.0f;
    float w  = 258.0f;
    float h  = 74.0f;

    ImU32 bg_col = wdb_shared_state.is_demon_mode
        ? IM_COL32(42, 12, 18, 200)
        : (wdb_shared_state.is_archdemon ? IM_COL32(34, 14, 34, 195) : IM_COL32(16, 18, 26, 185));
    ImDrawList_AddRectFilled(dl, (ImVec2){x0, y0}, (ImVec2){x0 + w, y0 + h}, bg_col, 7.0f, 0);

    const char *mode_txt = wdb_shared_state.is_demon_mode
        ? (g_cfg_control_scheme == 1 ? "WORLD STYLE DB [DEMON] | ZR" : "WORLD STYLE DB [DEMON] | R")
        : (wdb_shared_state.is_archdemon
            ? (g_cfg_control_scheme == 1 ? "WORLD STYLE DB [ARCHDEMON] | ZR" : "WORLD STYLE DB [ARCHDEMON] | R")
            : (g_cfg_control_scheme == 1 ? "WORLD STYLE DB | ZR Demon" : "WORLD STYLE DB | R Demon"));
    ImU32 title_col = wdb_shared_state.is_demon_mode
        ? IM_COL32(255, 86, 86, 255)
        : (wdb_shared_state.is_archdemon ? IM_COL32(236, 122, 255, 255) : IM_COL32(215, 224, 240, 255));
    ImDrawList_AddText_Vec2(dl, (ImVec2){x0 + 10.0f, y0 + 6.0f}, title_col, mode_txt, NULL);

    float bx0 = x0 + 10.0f;
    float bw  = w - 20.0f;

    /* Bar 1: Demon Gauge (0..100) */
    float g_frac = clampf((float)wdb_shared_state.demon_gauge / (float)DEMON_GAUGE_MAX, 0.0f, 1.0f);
    float by1 = y0 + 28.0f;
    ImDrawList_AddRectFilled(dl, (ImVec2){bx0, by1}, (ImVec2){bx0 + bw, by1 + 9.0f},
                             IM_COL32(42, 44, 56, 220), 3.0f, 0);
    if (g_frac > 0.01f) {
        ImU32 g_col = (wdb_shared_state.demon_gauge >= DEMON_GAUGE_MAX)
            ? IM_COL32(255, 58, 96, 255)
            : IM_COL32(235, 92, 64, 255);
        ImDrawList_AddRectFilled(dl, (ImVec2){bx0, by1}, (ImVec2){bx0 + bw * g_frac, by1 + 9.0f},
                                 g_col, 3.0f, 0);
    }

    /* Bar 2: Stamina (0..max_stam, typically 1500.0f) */
    float s_cap  = (g_hud_stamina_max >= 250.0f) ? g_hud_stamina_max : 1500.0f;
    float s_frac = clampf(wdb_shared_state.stamina / s_cap, 0.0f, 1.0f);
    float by2 = y0 + 42.0f;
    ImDrawList_AddRectFilled(dl, (ImVec2){bx0, by2}, (ImVec2){bx0 + bw, by2 + 8.0f},
                             IM_COL32(42, 44, 56, 220), 3.0f, 0);
    if (s_frac > 0.01f) {
        ImU32 s_col = (wdb_shared_state.stamina < s_cap * 0.20f)
            ? IM_COL32(255, 110, 50, 255)
            : IM_COL32(245, 205, 66, 255);
        ImDrawList_AddRectFilled(dl, (ImVec2){bx0, by2}, (ImVec2){bx0 + bw * s_frac, by2 + 8.0f},
                                 s_col, 3.0f, 0);
    }

    /* Bar 3: Real-time Dash i-frame meter */
    float max_if = (g_cfg_dash_iframes > 0) ? (float)g_cfg_dash_iframes : 10.0f;
    float i_frac = clampf(wdb_shared_state.invincible_timer / max_if, 0.0f, 1.0f);
    float by3 = y0 + 55.0f;
    ImDrawList_AddRectFilled(dl, (ImVec2){bx0, by3}, (ImVec2){bx0 + bw, by3 + 7.0f},
                             IM_COL32(42, 44, 56, 200), 2.5f, 0);
    if (i_frac > 0.01f) {
        ImDrawList_AddRectFilled(dl, (ImVec2){bx0, by3}, (ImVec2){bx0 + bw * i_frac, by3 + 7.0f},
                                 IM_COL32(110, 232, 255, 255), 2.5f, 0);
    }
}

/* ============================================================================
 * Forge Settings Panel
 * ============================================================================ */

FORGE_EXPORT void forge_onImGuiRender(void) {
    if (!igCollapsingHeader_TreeNodeFlags("世界风格双剑 (独立风格 / World Dual Blades)", 0)) {
        return;
    }

    if (g_sdk_registered && (!g_sdk_party || !g_sdk_party->resolve || !g_sdk_party->style)) {
        igText("缺少 HunterPartyV1，世界双剑已停用。");
    } else if (g_sdk_registered) {
        igTextColored((ImVec4){0.45f, 1.0f, 0.55f, 1.0f},
                      "独立风格已注册: %s (ID=%u | 状态=%s | 手册=%s)",
                      g_world_style_name, (unsigned)WORLD_DB_STYLE_ID,
                      wdb_shared_state.style_active ? "生效中" : "未生效",
                      g_sdk_manual_ok ? "已载入" : "未载入");
        igText("请在道具箱【切换风格】中选择「%s」启用（不干扰原版风格与极之形）", g_world_style_name);
    } else {
        igTextColored((ImVec4){1.0f, 0.80f, 0.35f, 1.0f},
                      "独立风格未注册，世界双剑已停用 (rc=%u)",
                      (unsigned)g_sdk_reg_err);
    }

    bool cfg_changed = false;
    if (igButton("保存配置", (ImVec2){0.0f, 0.0f})) {
        g_cfg_save_req = true;
    }
    igSameLine(0.0f, 8.0f);
    if (igButton("恢复默认设置", (ImVec2){0.0f, 0.0f})) {
        wdb_cfg_reset_defaults();
        g_cfg_unsaved = true;
    }
    igSameLine(0.0f, 10.0f);
    const char *cfg_st_txt = g_cfg_save_req ? "正在保存..." :
                             (g_cfg_unsaved ? "有未保存修改（请点击保存）" :
                             (g_cfg_status_code == 2u ? "已保存到存档" :
                             (g_cfg_status_code == 1u ? "已从存档加载" :
                             (g_cfg_status_code == 3u ? "存档接口不可用" : "默认配置"))));
    igText("配置状态: %s", cfg_st_txt);

    cfg_changed |= igCheckbox("启用世界风格双剑战斗机制", &g_cfg_enable);
    cfg_changed |= igCheckbox("显示左下角鬼人/耐力/无敌帧 HUD", &g_cfg_show_hud);

    const char *schemes = "GU 按键 (R 鬼人化)\0世界按键 (ZR 鬼人化)\0";
    cfg_changed |= igCombo_Str("鬼人键位方案", &g_cfg_control_scheme, schemes, 2);

    igSeparator();
    igTextColored((ImVec4){1.0f, 0.55f, 0.55f, 1.0f}, "世界双刀核心战斗机制 (照搬 MHW 派生):");
    cfg_changed |= igCheckbox("启用完整世界双刀派生树 (X/A/X+A/滑步连段)", &g_cfg_world_moveset_on);
    cfg_changed |= igCheckbox("进出鬼人化动作耐力消耗为 0 (仅进出动作免耗耐)", &g_cfg_toggle_zero_stam);
    cfg_changed |= igCheckbox("攻击后摇/滑步后快速开关鬼人化 (R/ZR)", &g_cfg_quick_demon_toggle);
    cfg_changed |= igCheckbox("收招方向自适应鬼人滑步取消 (攻击后摇按 B)", &g_cfg_world_dash_cancel);
    cfg_changed |= igCheckbox("鬼人/强化按 A 直接派生小陀螺突进连斩 (0x3B/0x3C)", &g_cfg_world_rush_cancel);
    cfg_changed |= igSliderInt("派生取消窗口微调 (0=原版LMT帧, 负值更早)", &g_cfg_cancel_frame_offset, -10, 10, "%+d LMT帧", 0);

    cfg_changed |= igSliderFloat("鬼人滑步距离倍率 (1.00x=世界原版无回距)", &g_cfg_dash_dist_scale, 0.60f, 3.00f, "%.2fx", 0);
    cfg_changed |= igCheckbox("旧版滑步后摇加速 (仅关闭世界动作重定向时生效)", &g_cfg_dash_recovery_half);
    cfg_changed |= igSliderFloat("全招式攻速整体倍率 (1.00x=世界视频基准)", &g_cfg_motion_speed_mult, 0.80f, 1.30f, "%.2fx", 0);
    cfg_changed |= igSliderFloat("双刀基础攻击距离倍率 (2.50x=全招式翻倍)", &g_cfg_hitbox_reach_scale, 1.00f, 6.00f, "%.2fx", 0);
    cfg_changed |= igSliderFloat("鬼人乱舞额外距离倍率 (1.50x)", &g_cfg_dance_reach_mult, 1.00f, 2.00f, "%.2fx", 0);
    cfg_changed |= igCheckbox("全招式动作值对齐《世界》原版基准", &g_cfg_world_mv_on);
    cfg_changed |= igSliderFloat("全招式动作值倍率 (1.50x)", &g_cfg_mv_scale, 0.50f, 3.00f, "%.2fx", 0);
    cfg_changed |= igCheckbox("鬼人/鬼人强化滑步无敌帧增强", &g_cfg_dash_iframe_on);
    if (g_cfg_dash_iframe_on) {
        cfg_changed |= igSliderInt("滑步无敌帧 (30fps)", &g_cfg_dash_iframes, 6, 18, "%d 帧", 0);
    }
    cfg_changed |= igSliderFloat("鬼人滑步耐力返还 (满耐1500/滑步耗150)", &g_cfg_dash_stamina_refund, 0.0f, 150.0f, "+%.0f", 0);

    igSeparator();
    igTextColored((ImVec4){0.55f, 0.90f, 1.0f, 1.0f}, "世界太刀同款转向机制 (除回旋斩外进行中锁死方向):");
    cfg_changed |= igCheckbox("启用起手一次性缓出定向 (进行中锁死, 回旋斩例外)", &g_cfg_world_turning_on);
    if (g_cfg_world_turning_on) {
        cfg_changed |= igSliderInt("普通/鬼人连斩起手最大转向角 (0.08s)", &g_cfg_turn_normal_max_deg, 0, 45, "±%d°", 0);
        cfg_changed |= igSliderInt("小陀螺(瞬锁)/乱舞起手最大转向角", &g_cfg_turn_heavy_max_deg, 0, 90, "±%d°", 0);
        cfg_changed |= igSliderInt("左右回旋斩专属自由转向速度", &g_cfg_turn_spin_deg, 0, 45, "%d°/f", 0);
    }

    igSeparator();
    cfg_changed |= igCheckbox("启用世界风格鬼人持续耐力与鬼人槽续航", &g_cfg_demon_economy_on);
    if (g_cfg_demon_economy_on) {
        cfg_changed |= igSliderFloat("鬼人化持续耐力消耗倍率 (0.65x=世界)", &g_cfg_demon_drain_scale, 0.00f, 1.00f, "%.2fx", 0);
        cfg_changed |= igSliderFloat("鬼人强化槽衰减倍率", &g_cfg_arch_decay_scale, 0.20f, 1.00f, "%.2fx", 0);
        cfg_changed |= igSliderFloat("鬼人槽命中获取倍率", &g_cfg_gauge_gain_mult, 1.00f, 2.00f, "%.2fx", 0);
    }

    igSeparator();
    igTextColored((ImVec4){1.0f, 0.45f, 0.45f, 1.0f}, "M3 视听质感与《世界》动作重定向:");
    cfg_changed |= igCheckbox("启用《世界》双刀原包音效 (world_db_audio.arc)", &g_cfg_m3_audio_on);
    cfg_changed |= igCheckbox("启用《世界》原版克制特效与微光 (world_db_fx.arc)", &g_cfg_m3_fx_on);
    cfg_changed |= igCheckbox("启用软化部位白色爪痕标记 (3分钟/零闪烁)", &g_cfg_tender_fx_on);
    if (g_cfg_tender_fx_on) {
        cfg_changed |= igSliderFloat("  └ 软化爪痕大小倍率", &g_cfg_tender_fx_scale, 0.60f, 1.60f, "%.2fx", 0);
    }
    cfg_changed |= igCheckbox("启用《世界》双刀动作重定向 (66全量动作/3个LinkMotion/量化反手握姿)", &g_cfg_m3_mot_on);
    if (g_cfg_m3_mot_on) {
        cfg_changed |= igCheckbox("  └ 重定向全套《世界》战斗动作与动态分段变速曲线 (B1)", &g_cfg_m3_mot_attacks_on);
        cfg_changed |= igCheckbox("  └ 重定向《世界》269帧鬼人乱舞 (16段原版MV=175+1.5x距离)", &g_cfg_m3_mot_dance_on);
    }
    const char *dir_types = "类型1: 镜头基准方向 (世界默认)\0类型2: 角色朝向基准\0";
    cfg_changed |= igCombo_Str("方向派生操控类型 (B5)", &g_cfg_dir_type, dir_types, 2);
    cfg_changed |= igCheckbox("启用《世界》原版根位移倍率 (mMotionTransRateZ/X, B2)", &g_cfg_world_trans_on);
    cfg_changed |= igCheckbox("启用《世界》原版融合帧与起播帧 (w02_00.mbd, B2)", &g_cfg_world_mbd_on);
    cfg_changed |= igCheckbox("启用《世界》原版精确卡肉时长 (wp02.col Hitstop, C2)", &g_cfg_world_hitstop_on);
    cfg_changed |= igCheckbox("启用《世界》原版镜头震动 (wp02_shake.csk 35组, E3)", &g_cfg_world_shake_on);
    cfg_changed |= igCheckbox("启用《世界》原版视角动态缩放 (wp02_setting.cms 9组, E4)", &g_cfg_world_camera_on);
    if (cfg_changed) {
        g_cfg_unsaved = true;
    }
    igText("MHW数据驱动引擎: Slot=%u FSM=%u | 步进=%u Link=%u MBD=%u Floor=%u Hitstop=%u Shake=%u",
           (unsigned)g_mhw_rt.cur_mhw_slot,
           (unsigned)g_mhw_rt.cur_fsm_id,
           (unsigned)g_mhw_rt.fsm_step_count,
           (unsigned)g_mhw_rt.link_bridge_count,
           (unsigned)g_mhw_rt.mbd_blend_count,
           (unsigned)g_mhw_rt.floor_trans_count,
           (unsigned)g_mhw_rt.hitstop_override_count,
           (unsigned)g_mhw_rt.shake_fire_count);
    igText("新增引擎Hook: SetSpd=%s PlayLayer=%s Floor=%s ContactStop=%s CamPrep=%s CamFin=%s",
           g_hook_set_spd_ok ? "OK" : "FAIL",
           g_hook_play_layer_ok ? "OK" : "FAIL",
           g_hook_floor_ok ? "OK" : "FAIL",
           g_hook_contact_ok ? "OK" : "FAIL",
           g_hook_cam_prep_ok ? "OK" : "FAIL",
           g_hook_cam_fin_ok ? "OK" : "FAIL");
    igText("M3资产: 音效=%s(%u) | 特效=%s(%u) | 动作=%s(ARV1=%s SPL1=%s Bank=%u 映射=%u) | 发光=%s/%s",
           g_audio_ready ? "OK" : (g_audio_failed ? "FAIL" : "WAIT"),
           (unsigned)g_audio_play_count,
           g_fx_ready ? "OK" : (g_fx_failed ? "FAIL" : "WAIT"),
           (unsigned)g_fx_emit_count,
           (g_mot_bound_bank >= UPL_LMT_CUSTOM_BANK_MIN) ? "OK" : (g_mot_load_failed ? "FAIL" : "WAIT"),
           g_sdk_arv1_ok ? "OK" : "NO",
           g_sdk_spl1_ok ? "OK" : "NO",
           (unsigned)g_mot_bound_bank,
           (unsigned)g_mot_remap_count,
           g_hook_rgb1_ok ? "OK" : "NO",
           g_hook_rgb2_ok ? "OK" : "NO");
    igText("战斗修正钩子: 反手握持=%s(%u) | 自定义PMA=%s(Hit=%u) | 动作值=%s(%u) | 距离=%s(%u) | X段=%u | 倍速=%.2fx",
           g_hook_wep_pose_ok ? "OK" : "FAIL",
           (unsigned)g_wep_pose_count,
           (g_hook_pma_ok && g_fn_spawn_hit_ok) ? "OK" : "FAIL",
           (unsigned)g_custom_hit_count,
           g_hook_init_hit_ok ? "OK" : "FAIL",
           (unsigned)g_mv_override_count,
           g_hook_reach_ok ? "OK" : "FAIL",
           (unsigned)g_reach_scale_count,
           (unsigned)g_wdb_demon_x_stage,
           (double)g_dbg_cur_speed);

    igSeparator();
    igText("Hooks: Evade=%s Dash=%s Exec=%s Disp=%s Demon=%s Flurry=%s | API: Act=%s Yaw=%s R=%s Prm=%s",
           g_hook_evade_ok    ? "OK" : "FAIL",
           g_hook_dash_ok     ? "OK" : "FAIL",
           g_hook_exec_ok     ? "OK" : "FAIL",
           g_hook_dispatch_ok ? "OK" : "FAIL",
           g_hook_demon_ok    ? "OK" : "FAIL",
           g_hook_flurry1_ok  ? "OK" : "FAIL",
           g_fn_action_ok     ? "OK" : "FAIL",
           g_fn_yaw_ok        ? "OK" : "FAIL",
           g_fn_rmask_ok      ? "OK" : "DEF",
           g_fn_param_ok      ? "OK" : "DEF");
    igText("武器=%s | 风格=%u(%s) | 鬼人=%u 强化=%u 槽=%d 耐力=%.0f/%.0f",
           wdb_shared_state.is_db_equipped ? "双刀(w11)" : "非双刀",
           (unsigned)wdb_shared_state.style_id,
           wdb_shared_state.style_active ? "已激活" : "未生效",
           (unsigned)wdb_shared_state.is_demon_mode,
           (unsigned)wdb_shared_state.is_archdemon,
           (int)wdb_shared_state.demon_gauge,
           (double)wdb_shared_state.stamina,
           (double)g_hud_stamina_max);
    igText("触发统计: 无敌=%u 长滑=%u(v=%.1f a=%.2f) 快切=%u 滑步取消=%u 突进连斩=%u 转向=%u",
           (unsigned)wdb_shared_state.dash_boost_count,
           (unsigned)g_dash_ext_count,
           (double)g_dbg_dash_v0,
           (double)g_dbg_dash_acc,
           (unsigned)wdb_shared_state.quick_toggle_count,
           (unsigned)wdb_shared_state.dash_cancel_count,
           (unsigned)wdb_shared_state.rush_cancel_count,
           (unsigned)wdb_shared_state.turn_adjust_count);
    igText("动作: grp=%u act=0x%03X(%u) ph=%u animF=%.1f f=%u cmdTbl=0x%X | pad H=0x%04X T=0x%04X C=0x%X",
           (unsigned)wdb_shared_state.action_group,
           (unsigned)wdb_shared_state.action_id,
           (unsigned)wdb_shared_state.action_id,
           (unsigned)g_dbg_act_phase,
           (double)g_dbg_anim_frame,
           (unsigned)g_cur_act_frames,
           (unsigned)g_dbg_cmd_tbl,
           (unsigned)g_dbg_pad_held,
           (unsigned)g_dbg_pad_trig,
           (unsigned)g_dbg_pad_comb);

    if (igCollapsingHeader_TreeNodeFlags("开发者诊断 / 动作历史与内存探测器", 0)) {
        igCheckbox("将风格与双刀动作切换记录写入 log.txt", &g_cfg_log_transitions);

        igTextColored((ImVec4){0.75f, 0.88f, 1.0f, 1.0f}, "最近动作切换:");
        uint32_t shown = (g_hist_count < HIST_CAP) ? g_hist_count : HIST_CAP;
        for (uint32_t i = 0; i < shown; i++) {
            uint32_t idx = (g_hist_count - 1u - i) % HIST_CAP;
            igText("  #%u [%s] grp=%u act=0x%03X(%u) bank=0x%X flags=0x%X",
                   (unsigned)i,
                   g_hist[idx].by_mod ? "MOD" : "原版",
                   (unsigned)g_hist[idx].grp,
                   (unsigned)g_hist[idx].act,
                   (unsigned)g_hist[idx].act,
                   (unsigned)g_hist[idx].bank0,
                   (unsigned)g_hist[idx].flags);
        }

        igSeparator();
        const char *regions = "+0x1000..1FFF\0+0x2000..2FFF\0+0x3000..3FFF\0+0x4000..4FFF\0";
        igCombo_Str("扫描区间 (uPlayer)", &g_probe_region_idx, regions, 4);

        void *pl = get_local_player();
        if (igButton("1. 拍摄基准快照", (ImVec2){0.0f, 0.0f})) {
            probe_take_snapshot(pl);
        }
        igSameLine(0.0f, 8.0f);
        if (igButton("2. 对比变化", (ImVec2){0.0f, 0.0f})) {
            probe_compare_snapshot(pl);
        }

        if (g_probe_has_snap) {
            igText("已捕获差异: %d 项 (完整列表见 log.txt)", g_probe_diff_count);
            for (int i = 0; i < g_probe_diff_count; i++) {
                igText("  +0x%04X: 0x%08X -> 0x%08X (f32: %.2f -> %.2f)",
                       (unsigned)g_probe_diffs[i].offset,
                       (unsigned)g_probe_diffs[i].before_u32,
                       (unsigned)g_probe_diffs[i].after_u32,
                       (double)u32_as_f32(g_probe_diffs[i].before_u32),
                       (double)u32_as_f32(g_probe_diffs[i].after_u32));
            }
        }
    }
}
