#include "shared/forge_sdk.h"
#include "shared/cimgui_min.h"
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
 * When 0-mhgu-sdk is not loaded, gracefully falls back to standalone style-
 * scoped hook mode without crashing.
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
#define SDK_MAGIC_SRG4            0x34475253u /* "SRG4" -> mhgu::StyleRegistryV4 */
#define SDK_MAGIC_SSI4            0x34495353u /* "SSI4" -> mhgu::StyleStartupV4  */
#define SDK_MAGIC_SMN1            0x314E4D53u /* "SMN1" -> mhgu::StyleManualV1   */

/* Verified MHGU 1.4.0 Virtual Addresses (base = 0x00200000) */
#define VA_GET_ART_SLOTS          0x004778ACu /* (mgr, style_id) -> 2/3/1/1/3/1 */
#define OP0_GET_ART_SLOTS         0xE3510005u
#define OP1_GET_ART_SLOTS         0x83A00000u

#define VA_GET_STICK_WORLD_YAW    0x0047F5D0u /* (player) -> u16 world yaw (0..65535) */
#define OP0_GET_STICK_WORLD_YAW   0xE92D4010u
#define OP1_GET_STICK_WORLD_YAW   0xE1A04000u

#define VA_SET_ACTION             0x004831E0u /* (player, grp, act, flags) */
#define OP0_SET_ACTION            0xE92D4800u
#define OP1_SET_ACTION            0xE3A0CC25u

#define VA_SET_DEMON_MODE         0x004A2560u /* (player, on_0_or_1) */
#define OP0_SET_DEMON_MODE        0xE302274Au
#define OP1_SET_DEMON_MODE        0xE7F0C002u

#define VA_SET_EVADE_INVINCIBLE   0x004A6844u /* (player, evade_type) */
#define OP0_SET_EVADE_INVINCIBLE  0xE92D48F0u
#define OP1_SET_EVADE_INVINCIBLE  0xE1A04000u

#define VA_EXEC_CMD_TABLE         0x004E9D54u /* (player) */
#define OP0_EXEC_CMD_TABLE        0xE92D4FF0u
#define OP1_EXEC_CMD_TABLE        0xE28DB01Cu

#define VA_W11_UPDATE_DEMON       0x013C11D0u /* (player) per-frame w11 demon/gauge */
#define OP0_W11_UPDATE_DEMON      0xE92D4830u
#define OP1_W11_UPDATE_DEMON      0xE1A04000u

/* Verified global manager offsets relative to main_text */
#define OFF_SPLAYER_MGR           0x01885B58u
#define OFF_PAD_SINGLETON_PTR     0x0188C670u
#define OFF_LOCAL_SLOT_MGR        0x0188CA48u

/* Verified uPlayer field offsets (MHGU 1.4.0, w11 Dual Blades) */
#define UPL_EQUIP_INFO_PTR        0x13C4u /* void* */
#define EQUIP_WEAPON_TYPE         0x04D4u /* u8: 11 = Dual Blades (w11) */
#define EQUIP_HUNTING_STYLE       0x04D9u /* u8: 0=Guild..5=Valor */

#define UPL_WEAPON_FLAGS          0x13CCu /* u32: & 1 = active quest/weapon init */
#define UPL_HP                    0x13D6u /* int16_t */
#define UPL_STAMINA               0x13E0u /* float (max ~150.0f) */
#define UPL_STICK_MAG             0x1410u /* uint16_t: left stick magnitude (>= 0x32 active) */
#define UPL_YAW_ANGLE             0x14A0u /* uint32_t: player facing yaw (0..65535 = 360 deg) */
#define UPL_AIRBORNE              0x2505u /* uint8_t */
#define UPL_ACTION_GROUP          0x2506u /* uint16_t: 0x01=common, 0x10=weapon, 0x40=hit/status */
#define UPL_ACTION_ID             0x250Au /* uint16_t */
#define UPL_ACTION_FLAGS          0x2510u /* uint32_t */
#define UPL_DEMON_STATE           0x2749u /* uint8_t: bit0=DemonMode, bits1..2=Archdemon flags */
#define UPL_DEMON_GAUGE           0x2780u /* int32_t: Demon/Weapon gauge (0..100) */
#define UPL_INVINCIBLE_TIMER      0x2B40u /* float: 30fps evade i-frames */
#define UPL_W11_DEMON_VISUAL      0x3334u /* uint8_t: w11 demon stance/visual byte */
#define UPL_W11_ARCH_DECAY_TIMER  0x3350u /* float: counts down from 120.0f to drain 6 gauge */

/* Native pad offsets (verified in plugin_mod_manager.c) */
#define PAD_OFF_HELD              0x6BF4u
#define PAD_OFF_TRIG              0x6BFCu
#define PAD_BIT_Y                 0x8000u

/* Verified w11 default action IDs (group 0x10, from 0x013BB104 switch table) */
#define W11_ACT_DEMON_DASH_DEF    0x004Eu /* fn 0x013BE61C (evade/dash w/ stamina) */
#define W11_ACT_SPIN_RUSH_DEF     0x001Bu /* fn 0x013BECE8 (gauge-linked rush/spin) */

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
    0x32424457u,
    0x00020000u,
    1u, 0u, 0u, 0u,
    0u, 0u, 0u, 0.0f, 0u,
    0u, 0u, 0u, 0u,
    0, 0.0f,
    0u, 0u, 0u,
    0u, 0u, {0u, 0u, 0u}
};

typedef uint32_t (*fn_get_art_slots_t)(void *mgr, uint32_t style_id);
typedef uint32_t (*fn_get_stick_yaw_t)(void *player);
typedef void (*fn_set_action_t)(void *player, uint32_t grp, uint32_t act, uint32_t flags);
typedef void (*fn_set_demon_t)(void *player, uint32_t on);
typedef void (*fn_set_evade_t)(void *player, uint32_t evade_type);
typedef void (*fn_exec_cmd_t)(void *player);
typedef void (*fn_w11_update_demon_t)(void *player);
typedef void (*fn_vtable_exit_demon_t)(void *player, uint32_t reason);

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
    "世界风格高频连段与360度自由转向，\r\n"
    "开放3个狩技槽并支持鬼人化瞬切。\r\n"
    "收招按B可滑步取消、按A接突进连斩，\r\n"
    "鬼人耐力与强化槽续航全面优化。\r\n"
    "详见猎人笔记的武器操作指南。";

static const char g_world_style_manual[] =
    "世界风格双剑 基本操作\r\n"
    "{R} / {ZR}\t鬼人化 / 收招快速开关鬼人\r\n"
    "{X} / {A}\t连斩派生与攻击起手自由转向\r\n"
    "{B}\t攻击后摇鬼人滑步取消（高无敌帧）\r\n"
    "滑步后 {A}\t派生小陀螺突进连斩\r\n"
    "{ANALOG}\t攻击起手与连段中360度转向微调\r\n"
    "狩技槽\t独立解锁3个狩技槽并单独存档\r\n"
    "\r\n"
    "<COL FFD25AFF>世界风格双剑 特性说明</COL>\r\n"
    "・采用独立狩猎风格存档，不覆盖原版六种\r\n"
    "  风格，可与极之形双剑共存自由切换。\r\n"
    "・鬼人化耐力消耗降低，鬼人槽获取提升，\r\n"
    "  鬼人强化槽衰减放缓，滑步返还少量耐力。\r\n"
    "・按住 {Y} 纳刀或使用道具时自动避让输入。\r\n"
    "・可在 Forge 菜单实时微调无敌帧、转向速度\r\n"
    "  与鬼人键位方案（R 或 ZR）。";

static const MhguStyleServiceV4 *g_sdk_style_api  = NULL;
static bool                      g_sdk_registered = false;
static bool                      g_sdk_manual_ok  = false;
static uint32_t                  g_sdk_reg_err    = 0xFFFFFFFFu;
static volatile bool             g_sdk_selected_cache = false;

/* Process-lifetime fallback startup queue if our NRO loads before 0-mhgu-sdk */
#define SDK_QUEUE_CAP 32
static fn_sdk_init_cb_t g_sdk_queue_cbs[SDK_QUEUE_CAP];
static uint32_t         g_sdk_queue_len = 0;
static MhguPublished    g_sdk_startup_pub;
static bool             g_sdk_startup_published = false;

static uint32_t              g_main_text              = 0;
static fn_get_art_slots_t    g_orig_get_art_slots     = NULL;
static fn_get_stick_yaw_t    g_fn_get_stick_yaw       = NULL;
static fn_set_action_t       g_fn_set_action          = NULL;
static fn_set_demon_t        g_fn_set_demon           = NULL;
static fn_set_evade_t        g_orig_set_evade         = NULL;
static fn_exec_cmd_t         g_orig_exec_cmd          = NULL;
static fn_w11_update_demon_t g_orig_w11_update_demon  = NULL;

static bool g_hook_evade_ok    = false;
static bool g_hook_cmd_ok      = false;
static bool g_hook_demon_ok    = false;
static bool g_hook_arts_ok     = false;
static bool g_fn_action_ok     = false;
static bool g_fn_demon_ok      = false;
static bool g_fn_yaw_ok        = false;

/* ============================================================================
 * M2 Configurable Parameters (live-tunable in Forge menu)
 * ============================================================================ */
static bool  g_cfg_enable              = true;
static int   g_cfg_style_scope         = 0;     /* 0=All Styles, 1=Guild Only, 2..6=Specific */
static int   g_cfg_control_scheme      = 0;     /* 0=GU (R Demon), 1=World (ZR Demon) */
static bool  g_cfg_show_hud            = true;

/* World Dash & Evade */
static bool  g_cfg_dash_iframe_on      = true;
static int   g_cfg_dash_iframes        = 10;    /* 30fps frames (~0.33s) */
static float g_cfg_dash_stamina_refund = 6.0f;  /* Stamina refunded on Demon/Archdemon dash */

/* World Demon Mode Stamina & Gauge Economy */
static bool  g_cfg_demon_economy_on    = true;
static float g_cfg_demon_drain_scale   = 0.65f; /* 0.65x Demon stamina drain */
static float g_cfg_arch_decay_scale    = 0.50f; /* 0.50x Archdemon gauge decay speed */
static float g_cfg_gauge_gain_mult     = 1.25f; /* 1.25x Demon gauge build rate */

/* World Cancel & Flow State Machine */
static bool  g_cfg_quick_demon_toggle  = true;  /* Instant Demon toggle during recovery */
static bool  g_cfg_world_dash_cancel   = true;  /* Cancel attack recovery into Demon Dash (B) */
static bool  g_cfg_world_rush_cancel   = true;  /* Cancel recovery/dash into Spin Rush (A) */
static int   g_cfg_cancel_min_frames   = 9;     /* Minimum elapsed frames before cancel allowed */

/* World 360-degree Turning Mobility & 3 Hunter Art Slots */
static bool  g_cfg_world_turning_on    = true;  /* World-style responsive turning during w11 attacks */
static int   g_cfg_turn_startup_frames = 6;     /* Startup window frames for rapid re-aiming */
static int   g_cfg_turn_startup_deg    = 45;    /* Max deg/frame during attack/dash startup */
static int   g_cfg_turn_active_deg     = 12;    /* Max deg/frame during sustained combo/flurry */
static bool  g_cfg_three_art_slots     = true;  /* Grant 3 Hunter Art slots when using World DB */

/* Learned / Calibrated Action IDs (auto-captured during live play to match any style) */
static uint16_t g_learned_dash_grp     = 0x10u;
static uint16_t g_learned_dash_act     = W11_ACT_DEMON_DASH_DEF;
static bool     g_learned_dash_locked  = false;

static uint16_t g_learned_rush_grp     = 0x10u;
static uint16_t g_learned_rush_act     = W11_ACT_SPIN_RUSH_DEF;
static bool     g_learned_rush_locked  = false;
static bool     g_cfg_auto_learn_acts  = true;

/* Diagnostics */
static bool g_cfg_log_transitions      = false;

/* Frame-rate-independent input buffer (0.16s window, works across 30/60/120/240fps) */
typedef struct InputBuffer {
    float btn_x;
    float btn_a;
    float btn_b;
    float btn_demon;
    float btn_xa;
} InputBuffer;

static InputBuffer g_input_buf         = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
static uint32_t    g_toggle_cooldown   = 0;
static uint32_t    g_cancel_cooldown   = 0;
static uint16_t    g_cur_act_grp       = 0xFFFFu;
static uint16_t    g_cur_act_id        = 0xFFFFu;
static uint32_t    g_cur_act_frames    = 0;
static bool        g_last_is_db_known  = false;
static int32_t     g_prev_demon_gauge  = 0;
static float       g_gauge_frac_accum  = 0.0f;

/* Rolling Action Transition History */
#define HIST_CAP 8
typedef struct ActionHistEntry {
    uint16_t grp;
    uint16_t act;
    uint32_t flags;
    uint32_t frame;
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

static bool is_sdk_world_style_selected(void) {
    if (!g_sdk_registered || !g_sdk_style_api || !g_sdk_style_api->selected) return false;
    if (sdk_on_game_thread()) {
        bool sel = (g_sdk_style_api->selected(WEAPON_ID_DUAL_BLADES) == WORLD_DB_STYLE_ID);
        g_sdk_selected_cache = sel;
        return sel;
    }
    return g_sdk_selected_cache;
}

static bool is_style_selected(uint8_t style) {
    if (g_sdk_registered) {
        return is_sdk_world_style_selected();
    }
    /* Fallback when 0-mhgu-sdk is not installed */
    if (g_cfg_style_scope == 0) return true;
    return (int)style == (g_cfg_style_scope - 1);
}

static bool is_any_menu_open(void) {
    if (forge_graphics_isMenuVisible()) return true;
    if (forge_graphics_isMenuOpen && forge_graphics_isMenuOpen()) return true;
    return false;
}

static bool is_native_y_held(void) {
    if (!g_main_text) return false;
    uintptr_t pad = *(const volatile uintptr_t *)(uintptr_t)(g_main_text + OFF_PAD_SINGLETON_PTR);
    if (!valid_ptr(pad)) return false;
    uint32_t held = *(const volatile uint32_t *)(pad + PAD_OFF_HELD);
    return (held & PAD_BIT_Y) != 0u;
}

static bool is_demon_mode(const void *player) {
    uint8_t st = *(const volatile uint8_t *)((const uint8_t *)player + UPL_DEMON_STATE);
    return (st & 0x01u) != 0u;
}

static bool is_archdemon_active(const void *player) {
    uint8_t st = *(const volatile uint8_t *)((const uint8_t *)player + UPL_DEMON_STATE);
    int32_t g  = *(const volatile int32_t *)((const uint8_t *)player + UPL_DEMON_GAUGE);
    return ((st & 0x06u) != 0u) || (g > 0 && (st & 0x01u) == 0u);
}

static bool is_known_dash_action(uint16_t grp, uint16_t act) {
    if (grp == g_learned_dash_grp && act == g_learned_dash_act) return true;
    if (grp == 0x10u && act >= 0x4Du && act <= 0x50u) return true;
    return false;
}

static bool is_known_rush_action(uint16_t grp, uint16_t act) {
    if (grp == g_learned_rush_grp && act == g_learned_rush_act) return true;
    if (grp == 0x10u && (act == 0x1Bu || act == 0x4Au)) return true;
    return false;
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

/* Safely enter/exit Demon Mode using verified engine functions */
static void trigger_quick_demon_toggle(void *player, bool want_on) {
    if (!player) return;
    if (!want_on) {
        /* Prefer w11 vtable[0x738](player, 1) observed at VA 0x013C1264 */
        uintptr_t vtbl = *(const volatile uintptr_t *)player;
        if (valid_ptr(vtbl)) {
            uintptr_t fn_addr = *(const volatile uintptr_t *)(vtbl + 0x738u);
            if (valid_ptr(fn_addr)) {
                fn_vtable_exit_demon_t exit_fn = (fn_vtable_exit_demon_t)fn_addr;
                exit_fn(player, 1u);
                wdb_shared_state.quick_toggle_count++;
                return;
            }
        }
        /* Fallback: direct setDemonMode(player, 0) + clear w11 visual stance byte */
        if (g_fn_set_demon) {
            *(volatile uint8_t *)((uint8_t *)player + UPL_W11_DEMON_VISUAL) = 0u;
            g_fn_set_demon(player, 0u);
            wdb_shared_state.quick_toggle_count++;
        }
    } else {
        float stam = *(const volatile float *)((const uint8_t *)player + UPL_STAMINA);
        if (stam < 15.0f) return;
        if (g_fn_set_demon) {
            g_fn_set_demon(player, 1u);
            *(volatile uint8_t *)((uint8_t *)player + UPL_W11_DEMON_VISUAL) = 1u;
            wdb_shared_state.quick_toggle_count++;
        }
    }
}

/* ============================================================================
 * Hooks (all verified opcodes + Forge chain-hook compatible)
 * ============================================================================ */

/* Hook 0: Grant 3 Hunter Art slots for Dual Blades under active World DB style */
static uint32_t detour_get_art_slots(void *mgr, uint32_t style_id) {
    if (g_cfg_enable && g_cfg_three_art_slots && style_id <= 5u) {
        if (g_sdk_registered) {
            /* Standalone style mode: only override when "世界风格双剑" (ID 101) is selected */
            if (is_sdk_world_style_selected()) {
                bool is_db = g_last_is_db_known;
                void *pl = get_local_player();
                if (pl) {
                    uint8_t weapon = 0, cur_style = 0;
                    if (read_weapon_style(pl, &weapon, &cur_style)) {
                        is_db = (weapon == WEAPON_ID_DUAL_BLADES);
                        g_last_is_db_known = is_db;
                    }
                }
                if (is_db) {
                    wdb_shared_state.art_slots_override = 3u;
                    return 3u;
                }
            }
            wdb_shared_state.art_slots_override = 0u;
            return g_orig_get_art_slots(mgr, style_id);
        }

        /* Fallback mode (without 0-mhgu-sdk) */
        if (is_style_selected((uint8_t)style_id)) {
            bool is_db = false;
            void *pl = get_local_player();
            if (pl) {
                uint8_t weapon = 0, cur_style = 0;
                if (read_weapon_style(pl, &weapon, &cur_style)) {
                    is_db = (weapon == WEAPON_ID_DUAL_BLADES);
                    g_last_is_db_known = is_db;
                }
            } else {
                is_db = g_last_is_db_known;
            }
            if (is_db) {
                wdb_shared_state.art_slots_override = 3u;
                return 3u;
            }
        }
    }
    wdb_shared_state.art_slots_override = 0u;
    return g_orig_get_art_slots(mgr, style_id);
}

/* Smooth shortest-arc yaw interpolation toward left stick world direction */
static void apply_world_turning(void *player, uint16_t grp, uint32_t act_frames) {
    if (!g_cfg_world_turning_on || !g_fn_get_stick_yaw) return;
    if (grp != 0x10u) return;

    uint16_t stick_mag = *(const volatile uint16_t *)((const uint8_t *)player + UPL_STICK_MAG);
    if (stick_mag < 0x32u) return; /* Verified engine deadzone threshold at VA 0x0047FD9C */

    uint16_t target_yaw = (uint16_t)(g_fn_get_stick_yaw(player) & 0xFFFFu);
    volatile uint32_t *p_yaw = (volatile uint32_t *)((uint8_t *)player + UPL_YAW_ANGLE);
    uint16_t cur_yaw = (uint16_t)(*p_yaw & 0xFFFFu);

    int32_t diff = (int32_t)(int16_t)(target_yaw - cur_yaw);
    if (diff == 0) return;

    int deg_per_frame = (act_frames < (uint32_t)g_cfg_turn_startup_frames)
        ? g_cfg_turn_startup_deg
        : g_cfg_turn_active_deg;
    if (deg_per_frame <= 0) return;

    /* 65536 units = 360 deg -> 1 deg ~= 182 units */
    int32_t max_step = deg_per_frame * 182;
    if (max_step > 32767) max_step = 32767;

    int32_t step = diff;
    if (step > max_step)  step = max_step;
    if (step < -max_step) step = -max_step;

    uint16_t next_yaw = (uint16_t)(cur_yaw + (uint16_t)step);
    *p_yaw = (uint32_t)next_yaw;
    wdb_shared_state.turn_adjust_count++;
}

/* Hook 1: World-style Dual Blades Dash i-frames & light stamina refund */
static void detour_set_evade_invincible(void *player, uint32_t evade_type) {
    g_orig_set_evade(player, evade_type);
    if (!g_cfg_enable || !player || player != get_local_player()) return;

    uint8_t weapon = 0, style = 0;
    if (!read_weapon_style(player, &weapon, &style)) return;
    if (weapon != WEAPON_ID_DUAL_BLADES || !is_style_selected(style)) return;

    uint16_t grp = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_GROUP);
    uint16_t act = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_ID);
    bool demon_or_arch = is_demon_mode(player) || is_archdemon_active(player);

    /* Auto-learn the live Demon Dash action ID for this hunting style */
    if (g_cfg_auto_learn_acts && demon_or_arch && grp == 0x10u) {
        if (!g_learned_dash_locked || g_learned_dash_act != act) {
            g_learned_dash_grp    = grp;
            g_learned_dash_act    = act;
            g_learned_dash_locked = true;
        }
    }

    if (g_cfg_dash_iframe_on) {
        volatile float *p_timer = (volatile float *)((uint8_t *)player + UPL_INVINCIBLE_TIMER);
        float cur = *p_timer;
        float target = (float)g_cfg_dash_iframes;
        if (cur > 0.0f && cur < target) {
            *p_timer = target;
            wdb_shared_state.dash_boost_count++;
        }
    }

    /* World Dual Blades nimble dash stamina refund (Demon / Archdemon only) */
    if (demon_or_arch && g_cfg_dash_stamina_refund > 0.0f) {
        volatile float *p_stam = (volatile float *)((uint8_t *)player + UPL_STAMINA);
        float cur_s = *p_stam;
        if (cur_s >= 0.0f && cur_s < 150.0f) {
            *p_stam = clampf(cur_s + g_cfg_dash_stamina_refund, 0.0f, 150.0f);
        }
    }
}

/* Hook 2: World-style Dual Blades Demon stamina & Archdemon gauge economy */
static void detour_w11_update_demon(void *player) {
    bool active = false;
    bool pre_demon = false;
    float pre_stam = 0.0f;
    float pre_decay = 0.0f;
    int32_t pre_gauge = 0;

    if (g_cfg_enable && g_cfg_demon_economy_on && player && player == get_local_player()) {
        uint8_t weapon = 0, style = 0;
        if (read_weapon_style(player, &weapon, &style) &&
            weapon == WEAPON_ID_DUAL_BLADES && is_style_selected(style)) {
            active    = true;
            pre_demon = is_demon_mode(player);
            pre_stam  = *(const volatile float *)((const uint8_t *)player + UPL_STAMINA);
            pre_decay = *(const volatile float *)((const uint8_t *)player + UPL_W11_ARCH_DECAY_TIMER);
            pre_gauge = *(const volatile int32_t *)((const uint8_t *)player + UPL_DEMON_GAUGE);
        }
    }

    g_orig_w11_update_demon(player);
    if (!active) return;

    /* 1. Demon Mode stamina drain scaling (refund fraction of vanilla drain) */
    if (pre_demon && is_demon_mode(player) && g_cfg_demon_drain_scale < 0.999f) {
        volatile float *p_stam = (volatile float *)((uint8_t *)player + UPL_STAMINA);
        float post_stam = *p_stam;
        float drained = pre_stam - post_stam;
        if (drained > 0.0f && drained < 5.0f) {
            float keep = clampf(g_cfg_demon_drain_scale, 0.25f, 1.0f);
            float refund = drained * (1.0f - keep);
            *p_stam = clampf(post_stam + refund, 0.0f, 150.0f);
        }
    }

    /* 2. Archdemon gauge decay slowdown (extend decay timer at +0x3350) */
    if (!pre_demon && !is_demon_mode(player) && pre_gauge > 0 && g_cfg_arch_decay_scale < 0.999f) {
        volatile float *p_decay = (volatile float *)((uint8_t *)player + UPL_W11_ARCH_DECAY_TIMER);
        float post_decay = *p_decay;
        float dec_step = pre_decay - post_decay;
        if (dec_step > 0.0f && dec_step < 10.0f) {
            float scale = clampf(g_cfg_arch_decay_scale, 0.20f, 1.0f);
            *p_decay = post_decay + dec_step * (1.0f - scale);
        }
    }
}

/* Hook 3: World-style Dual Blades Flow & Cancel State Machine (execCmdTable) */
static void detour_exec_cmd_table(void *player) {
    bool is_local = (player && player == get_local_player());
    uint16_t pre_grp = 0, pre_act = 0;
    if (is_local) {
        pre_grp = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_GROUP);
        pre_act = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_ID);
    }

    g_orig_exec_cmd(player);

    if (!is_local || !g_cfg_enable) return;
    if (is_any_menu_open()) return;

    uint8_t weapon = 0, style = 0;
    if (!read_weapon_style(player, &weapon, &style)) return;
    if (weapon != WEAPON_ID_DUAL_BLADES || !is_style_selected(style)) return;

    /* Strict safety guards matching plugin_mod_manager.c */
    uint8_t  airborne     = *(const volatile uint8_t  *)((const uint8_t *)player + UPL_AIRBORNE);
    int16_t  hp           = *(const volatile int16_t  *)((const uint8_t *)player + UPL_HP);
    uint32_t weapon_flags = *(const volatile uint32_t *)((const uint8_t *)player + UPL_WEAPON_FLAGS);
    uint16_t post_grp     = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_GROUP);
    uint16_t post_act     = *(const volatile uint16_t *)((const uint8_t *)player + UPL_ACTION_ID);

    /* Track elapsed frames in current action */
    if (post_grp != g_cur_act_grp || post_act != g_cur_act_id) {
        g_cur_act_grp    = post_grp;
        g_cur_act_id     = post_act;
        g_cur_act_frames = 0;
    } else {
        if (g_cur_act_frames < 10000u) g_cur_act_frames++;
    }

    if (g_toggle_cooldown > 0u) g_toggle_cooldown--;
    if (g_cancel_cooldown > 0u) g_cancel_cooldown--;

    if (hp <= 0 || airborne != 0u || (weapon_flags & 1u) == 0u) return;
    if (post_grp == 0x40u) return; /* Never interfere with hitstun/knockdown/status */

    /* World-style 360-degree responsive turning during w11 attacks & dashes */
    apply_world_turning(player, post_grp, g_cur_act_frames);

    bool vanilla_changed = (post_grp != pre_grp || post_act != pre_act);
    bool demon = is_demon_mode(player);
    bool arch  = is_archdemon_active(player);

    /* Auto-learn Demon Flurry Rush (Spin Slash) when player triggers it via A */
    if (vanilla_changed && g_cfg_auto_learn_acts && (demon || arch) &&
        post_grp == 0x10u && g_input_buf.btn_a > 0.0f &&
        !is_known_dash_action(post_grp, post_act)) {
        if (!g_learned_rush_locked) {
            g_learned_rush_grp    = post_grp;
            g_learned_rush_act    = post_act;
            g_learned_rush_locked = true;
        }
    }

    /* Only apply World cancels when vanilla command table did NOT already transition */
    if (vanilla_changed) return;
    if (is_native_y_held()) return; /* Respect Y sheathe/item hold */

    /* Priority 1: Quick Demon Mode Toggle (R or ZR during recovery, or anytime while in Demon Mode) */
    if (g_cfg_quick_demon_toggle && g_input_buf.btn_demon > 0.0f && g_toggle_cooldown == 0u) {
        bool allow_exit  = demon && (post_grp == 0x10u || post_grp == 0x01u) &&
                           (post_grp == 0x01u || g_cur_act_frames >= (uint32_t)g_cfg_cancel_min_frames);
        bool allow_enter = !demon && post_grp == 0x10u &&
                           g_cur_act_frames >= (uint32_t)g_cfg_cancel_min_frames;
        if (allow_exit || allow_enter) {
            g_input_buf.btn_demon = 0.0f;
            g_toggle_cooldown     = 14u;
            trigger_quick_demon_toggle(player, !demon);
            return;
        }
    }

    if (!g_fn_set_action || g_cancel_cooldown > 0u) return;

    /* Priority 2: World Dash Cancel (B during weapon attack recovery in Demon/Archdemon) */
    if (g_cfg_world_dash_cancel && (demon || arch) &&
        g_input_buf.btn_b > 0.0f && post_grp == 0x10u &&
        !is_known_dash_action(post_grp, post_act) &&
        g_cur_act_frames >= (uint32_t)g_cfg_cancel_min_frames) {
        float stam = *(const volatile float *)((const uint8_t *)player + UPL_STAMINA);
        if (stam >= 12.0f) {
            g_input_buf.btn_b = 0.0f;
            g_cancel_cooldown = 10u;
            g_fn_set_action(player, g_learned_dash_grp, g_learned_dash_act, 0u);
            wdb_shared_state.dash_cancel_count++;
            return;
        }
    }

    /* Priority 3: World Flurry Rush (Spin Slash) Cancel (A from recovery or dash end) */
    if (g_cfg_world_rush_cancel && (demon || arch) &&
        g_input_buf.btn_a > 0.0f && post_grp == 0x10u &&
        !is_known_rush_action(post_grp, post_act)) {
        uint32_t req_frames = is_known_dash_action(post_grp, post_act)
            ? 7u
            : (uint32_t)(g_cfg_cancel_min_frames + 3);
        if (g_cur_act_frames >= req_frames) {
            g_input_buf.btn_a = 0.0f;
            g_cancel_cooldown = 12u;
            g_fn_set_action(player, g_learned_rush_grp, g_learned_rush_act, 0u);
            wdb_shared_state.rush_cancel_count++;
            return;
        }
    }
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
    if (pair_matches_or_hooked(VA_SET_ACTION, OP0_SET_ACTION, OP1_SET_ACTION, &addr)) {
        g_fn_set_action = (fn_set_action_t)(uintptr_t)addr;
        g_fn_action_ok  = true;
    } else {
        forge_log(FORGE_LOG_ERROR, "[world_db_m2] setAction opcode mismatch at 0x%08X", addr);
    }

    if (pair_matches_or_hooked(VA_SET_DEMON_MODE, OP0_SET_DEMON_MODE, OP1_SET_DEMON_MODE, &addr)) {
        g_fn_set_demon = (fn_set_demon_t)(uintptr_t)addr;
        g_fn_demon_ok  = true;
    } else {
        forge_log(FORGE_LOG_ERROR, "[world_db_m2] setDemonMode opcode mismatch at 0x%08X", addr);
    }

    if (pair_matches_or_hooked(VA_GET_STICK_WORLD_YAW, OP0_GET_STICK_WORLD_YAW, OP1_GET_STICK_WORLD_YAW, &addr)) {
        g_fn_get_stick_yaw = (fn_get_stick_yaw_t)(uintptr_t)addr;
        g_fn_yaw_ok        = true;
    } else {
        forge_log(FORGE_LOG_ERROR, "[world_db_m2] getStickWorldYaw opcode mismatch at 0x%08X", addr);
    }

    g_hook_arts_ok = install_checked_hook(
        "getHunterArtSlotCount", VA_GET_ART_SLOTS,
        OP0_GET_ART_SLOTS, OP1_GET_ART_SLOTS,
        (void *)detour_get_art_slots, (void **)&g_orig_get_art_slots);

    g_hook_evade_ok = install_checked_hook(
        "setEvadeInvincible", VA_SET_EVADE_INVINCIBLE,
        OP0_SET_EVADE_INVINCIBLE, OP1_SET_EVADE_INVINCIBLE,
        (void *)detour_set_evade_invincible, (void **)&g_orig_set_evade);

    g_hook_cmd_ok = install_checked_hook(
        "execCmdTable", VA_EXEC_CMD_TABLE,
        OP0_EXEC_CMD_TABLE, OP1_EXEC_CMD_TABLE,
        (void *)detour_exec_cmd_table, (void **)&g_orig_exec_cmd);

    g_hook_demon_ok = install_checked_hook(
        "w11_updateDemon", VA_W11_UPDATE_DEMON,
        OP0_W11_UPDATE_DEMON, OP1_W11_UPDATE_DEMON,
        (void *)detour_w11_update_demon, (void **)&g_orig_w11_update_demon);

    /* Register as an independent hunting style in 0-mhgu-sdk (order-independent) */
    sdk_register_when_ready();
}

FORGE_EXPORT void forge_onUpdate(float dt) {
    float step = (dt > 0.0005f && dt < 0.25f) ? dt : (1.0f / 60.0f);
    g_frame_seq++;

    wdb_shared_state.enabled        = g_cfg_enable ? 1u : 0u;
    wdb_shared_state.control_scheme = (uint8_t)g_cfg_control_scheme;

    void *pl = get_local_player();
    if (!pl) {
        wdb_shared_state.is_db_equipped = 0u;
        wdb_shared_state.style_active   = 0u;
        return;
    }

    uint8_t weapon = 0, style = 0;
    if (!read_weapon_style(pl, &weapon, &style)) {
        wdb_shared_state.is_db_equipped = 0u;
        wdb_shared_state.style_active   = 0u;
        return;
    }

    wdb_shared_state.is_db_equipped   = (weapon == WEAPON_ID_DUAL_BLADES) ? 1u : 0u;
    g_last_is_db_known                = (weapon == WEAPON_ID_DUAL_BLADES);
    bool style_active_now             = (wdb_shared_state.is_db_equipped && is_style_selected(style));
    wdb_shared_state.style_id         = (g_sdk_registered && style_active_now) ? (uint8_t)WORLD_DB_STYLE_ID : style;
    wdb_shared_state.style_active     = style_active_now ? 1u : 0u;
    wdb_shared_state.action_group     = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_ACTION_GROUP);
    wdb_shared_state.action_id        = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_ACTION_ID);
    wdb_shared_state.action_flags     = *(const volatile uint32_t *)((const uint8_t *)pl + UPL_ACTION_FLAGS);
    wdb_shared_state.invincible_timer = *(const volatile float    *)((const uint8_t *)pl + UPL_INVINCIBLE_TIMER);
    wdb_shared_state.stamina          = *(const volatile float    *)((const uint8_t *)pl + UPL_STAMINA);
    wdb_shared_state.is_demon_mode    = is_demon_mode(pl) ? 1u : 0u;
    wdb_shared_state.is_archdemon     = is_archdemon_active(pl) ? 1u : 0u;

    int32_t cur_gauge = *(const volatile int32_t *)((const uint8_t *)pl + UPL_DEMON_GAUGE);
    /* World Demon gauge build multiplier when landing attacks in Demon Mode */
    if (g_cfg_enable && g_cfg_demon_economy_on && wdb_shared_state.style_active &&
        wdb_shared_state.is_demon_mode && g_cfg_gauge_gain_mult > 1.01f) {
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

    if (!wdb_shared_state.is_db_equipped) return;

    /* Update frame-rate-independent input buffer (0.16s) */
    if (!is_any_menu_open()) {
        uint32_t demon_btn = (g_cfg_control_scheme == 1) ? FORGE_BTN_ZR : FORGE_BTN_R;
        g_input_buf.btn_x     = (g_input_buf.btn_x     > step) ? (g_input_buf.btn_x     - step) : 0.0f;
        g_input_buf.btn_a     = (g_input_buf.btn_a     > step) ? (g_input_buf.btn_a     - step) : 0.0f;
        g_input_buf.btn_b     = (g_input_buf.btn_b     > step) ? (g_input_buf.btn_b     - step) : 0.0f;
        g_input_buf.btn_demon = (g_input_buf.btn_demon > step) ? (g_input_buf.btn_demon - step) : 0.0f;
        g_input_buf.btn_xa    = (g_input_buf.btn_xa    > step) ? (g_input_buf.btn_xa    - step) : 0.0f;

        if (forge_input_isPressed(FORGE_BTN_X)) g_input_buf.btn_x     = 0.16f;
        if (forge_input_isPressed(FORGE_BTN_A)) g_input_buf.btn_a     = 0.16f;
        if (forge_input_isPressed(FORGE_BTN_B)) g_input_buf.btn_b     = 0.16f;
        if (forge_input_isPressed(demon_btn))   g_input_buf.btn_demon = 0.16f;
        if (forge_input_isDown(FORGE_BTN_X) && forge_input_isDown(FORGE_BTN_A)) {
            g_input_buf.btn_xa = 0.16f;
        }
    }

    /* Record action transitions for telemetry / calibration */
    if (wdb_shared_state.action_group != g_last_grp ||
        wdb_shared_state.action_id    != g_last_act) {
        g_last_grp = wdb_shared_state.action_group;
        g_last_act = wdb_shared_state.action_id;

        uint32_t idx = g_hist_count % HIST_CAP;
        g_hist[idx].grp   = g_last_grp;
        g_hist[idx].act   = g_last_act;
        g_hist[idx].flags = wdb_shared_state.action_flags;
        g_hist[idx].frame = g_frame_seq;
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
    if (!g_cfg_enable || !g_cfg_show_hud || !wdb_shared_state.style_active) return;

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

    /* Bar 2: Stamina (0..150) */
    float s_frac = clampf(wdb_shared_state.stamina / 150.0f, 0.0f, 1.0f);
    float by2 = y0 + 42.0f;
    ImDrawList_AddRectFilled(dl, (ImVec2){bx0, by2}, (ImVec2){bx0 + bw, by2 + 8.0f},
                             IM_COL32(42, 44, 56, 220), 3.0f, 0);
    if (s_frac > 0.01f) {
        ImU32 s_col = (wdb_shared_state.stamina < 25.0f)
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

    if (g_sdk_registered) {
        igTextColored((ImVec4){0.45f, 1.0f, 0.55f, 1.0f},
                      "独立风格已注册: %s (ID=%u | 状态=%s | 手册=%s)",
                      g_world_style_name, (unsigned)WORLD_DB_STYLE_ID,
                      g_sdk_selected_cache ? "已装备" : "未装备",
                      g_sdk_manual_ok ? "已载入" : "未载入");
        igText("请在道具箱【切换风格】中选择「%s」启用（不干扰原版风格与极之形）", g_world_style_name);
    } else {
        igTextColored((ImVec4){1.0f, 0.80f, 0.35f, 1.0f},
                      "未检测到 0-mhgu-sdk (当前为兼容回退模式, rc=%u)",
                      (unsigned)g_sdk_reg_err);
    }

    igCheckbox("启用世界风格双剑战斗机制", &g_cfg_enable);
    igCheckbox("显示左下角鬼人/耐力/无敌帧 HUD", &g_cfg_show_hud);

    if (!g_sdk_registered) {
        const char *scopes = "全部狩猎风格 (推荐)\0仅工会风格 (独立世界风格)\0仅强袭风格\0仅空战风格\0仅武士道风格\0仅炼金风格\0仅勇气风格\0";
        igCombo_Str("生效风格范围 (兼容模式)", &g_cfg_style_scope, scopes, 7);
    }

    const char *schemes = "GU 按键 (R 鬼人化)\0世界按键 (ZR 鬼人化)\0";
    igCombo_Str("鬼人键位方案", &g_cfg_control_scheme, schemes, 2);

    igSeparator();
    igTextColored((ImVec4){1.0f, 0.55f, 0.55f, 1.0f}, "世界双刀核心战斗机制:");
    igCheckbox("收招瞬切鬼人化 (攻击后摇按 R/ZR 快速开关鬼人)", &g_cfg_quick_demon_toggle);
    igCheckbox("收招自由滑步取消 (攻击后摇按 B 派生鬼人滑步)", &g_cfg_world_dash_cancel);
    igCheckbox("随时派生小陀螺突进 (收招/滑步后按 A 接突进连斩)", &g_cfg_world_rush_cancel);
    igSliderInt("取消最小起手帧 (防误吞)", &g_cfg_cancel_min_frames, 4, 20, "%d 帧", 0);

    igCheckbox("鬼人/鬼人强化滑步无敌帧增强", &g_cfg_dash_iframe_on);
    if (g_cfg_dash_iframe_on) {
        igSliderInt("滑步无敌帧 (30fps)", &g_cfg_dash_iframes, 6, 18, "%d 帧", 0);
    }
    igSliderFloat("鬼人滑步耐力返还", &g_cfg_dash_stamina_refund, 0.0f, 15.0f, "+%.1f", 0);

    igSeparator();
    igTextColored((ImVec4){0.55f, 0.90f, 1.0f, 1.0f}, "世界双刀转向性能与狩技槽:");
    igCheckbox("启用世界双刀 360° 自由转向", &g_cfg_world_turning_on);
    if (g_cfg_world_turning_on) {
        igSliderInt("起手快速转向窗口", &g_cfg_turn_startup_frames, 1, 15, "%d 帧", 0);
        igSliderInt("起手转向速度 (度/帧)", &g_cfg_turn_startup_deg, 10, 90, "%d°/f", 0);
        igSliderInt("连斩中持续转向速度", &g_cfg_turn_active_deg, 0, 35, "%d°/f", 0);
    }
    igCheckbox("双刀解锁 3 个狩技槽 (道具箱/战斗HUD通用)", &g_cfg_three_art_slots);

    igSeparator();
    igCheckbox("启用世界风格鬼人耐力与鬼人槽续航", &g_cfg_demon_economy_on);
    if (g_cfg_demon_economy_on) {
        igSliderFloat("鬼人耐力消耗倍率", &g_cfg_demon_drain_scale, 0.30f, 1.00f, "%.2fx", 0);
        igSliderFloat("鬼人强化槽衰减倍率", &g_cfg_arch_decay_scale, 0.20f, 1.00f, "%.2fx", 0);
        igSliderFloat("鬼人槽命中获取倍率", &g_cfg_gauge_gain_mult, 1.00f, 2.00f, "%.2fx", 0);
    }

    igSeparator();
    igText("Hooks: Evade=%s Cmd=%s Demon=%s Arts=%s | API: Act=%s Dem=%s Yaw=%s",
           g_hook_evade_ok ? "OK" : "FAIL",
           g_hook_cmd_ok   ? "OK" : "FAIL",
           g_hook_demon_ok ? "OK" : "FAIL",
           g_hook_arts_ok  ? "OK" : "FAIL",
           g_fn_action_ok  ? "OK" : "FAIL",
           g_fn_demon_ok   ? "OK" : "FAIL",
           g_fn_yaw_ok     ? "OK" : "FAIL");
    igText("武器=%s | 风格=%u(%s) | 鬼人=%u 强化=%u 槽=%d 耐力=%.1f",
           wdb_shared_state.is_db_equipped ? "双刀(w11)" : "非双刀",
           (unsigned)wdb_shared_state.style_id,
           wdb_shared_state.style_active ? "已激活" : "未生效",
           (unsigned)wdb_shared_state.is_demon_mode,
           (unsigned)wdb_shared_state.is_archdemon,
           (int)wdb_shared_state.demon_gauge,
           (double)wdb_shared_state.stamina);
    igText("触发统计: 滑步=%u 瞬切=%u 滑步取消=%u 突进=%u 转向=%u 狩技槽=%u",
           (unsigned)wdb_shared_state.dash_boost_count,
           (unsigned)wdb_shared_state.quick_toggle_count,
           (unsigned)wdb_shared_state.dash_cancel_count,
           (unsigned)wdb_shared_state.rush_cancel_count,
           (unsigned)wdb_shared_state.turn_adjust_count,
           (unsigned)(wdb_shared_state.art_slots_override ? wdb_shared_state.art_slots_override : 0u));
    igText("动作状态: grp=%u act=0x%03X(%u) f=%u iframe=%.1f | 滑步ID=0x%02X(%s) 突进ID=0x%02X(%s)",
           (unsigned)wdb_shared_state.action_group,
           (unsigned)wdb_shared_state.action_id,
           (unsigned)wdb_shared_state.action_id,
           (unsigned)g_cur_act_frames,
           (double)wdb_shared_state.invincible_timer,
           (unsigned)g_learned_dash_act, g_learned_dash_locked ? "自动" : "默认",
           (unsigned)g_learned_rush_act, g_learned_rush_locked ? "自动" : "默认");

    igCheckbox("自动学习当前风格的滑步/突进动作ID", &g_cfg_auto_learn_acts);
    if (igButton("重置自动学习ID", (ImVec2){0.0f, 0.0f})) {
        g_learned_dash_grp    = 0x10u;
        g_learned_dash_act    = W11_ACT_DEMON_DASH_DEF;
        g_learned_dash_locked = false;
        g_learned_rush_grp    = 0x10u;
        g_learned_rush_act    = W11_ACT_SPIN_RUSH_DEF;
        g_learned_rush_locked = false;
    }

    if (igCollapsingHeader_TreeNodeFlags("开发者诊断 / 动作历史与内存探测器", 0)) {
        igCheckbox("将双刀动作切换记录写入 log.txt", &g_cfg_log_transitions);

        igTextColored((ImVec4){0.75f, 0.88f, 1.0f, 1.0f}, "最近动作切换:");
        uint32_t shown = (g_hist_count < HIST_CAP) ? g_hist_count : HIST_CAP;
        for (uint32_t i = 0; i < shown; i++) {
            uint32_t idx = (g_hist_count - 1u - i) % HIST_CAP;
            igText("  #%u  grp=%u  act=0x%03X (%u)  flags=0x%08X",
                   (unsigned)i,
                   (unsigned)g_hist[idx].grp,
                   (unsigned)g_hist[idx].act,
                   (unsigned)g_hist[idx].act,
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
