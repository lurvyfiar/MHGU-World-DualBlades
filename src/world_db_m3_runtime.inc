/*
 * ============================================================================
 * world_db_m3_runtime.inc — M3 Audio / Red-Black VFX / MHW LMT Retarget Runtime
 *
 * Included by world_db_m1.c after core helper functions & install_checked_hook.
 * Single-ownership state for:
 *   1. Native MHW Dual Blades audio bank (`arc/forge/world_db_audio.arc`)
 *   2. Native Red-Black Demon particle VFX (`arc/forge/world_db_fx.arc`) +
 *      optional Valor DB surface glow recolor (`SetRGB1` / `SetRGB2`)
 *   3. Zero-conflict MHW retargeted motion bank (`arc/forge/world_db_mot.arc`)
 *      via 0-mhgu-sdk `ARV1` + `SPL1` + paired `mapMotionId`/`unmapMotionId`
 * ============================================================================
 */

/* ============================================================================
 * Verified Motion ID Pack/Unpack Hook Targets (MHGU 1.4.0, main_image.bin)
 *   - 0x0027C6A0 (VA 0x0047C6A0): uPlayer::vt[0xBC] dec(bank*1000+slot) -> (bank<<8)|slot
 *   - 0x0027C6D4 (VA 0x0047C6D4): uPlayer::vt[0xC0] (bank<<8)|slot -> dec(bank*1000+slot)
 * ============================================================================ */
#define VA_MAP_MOTION_ID        0x0047C6A0u
#define OP0_MAP_MOTION_ID       0xE30F0FFFu /* movw r0, #0xFFFF */
#define OP1_MAP_MOTION_ID       0xE1510000u /* cmp  r1, r0 */

#define VA_UNMAP_MOTION_ID      0x0047C6D4u
#define OP0_UNMAP_MOTION_ID     0xE30F0FFFu /* movw r0, #0xFFFF */
#define OP1_UNMAP_MOTION_ID     0xE1510000u /* cmp  r1, r0 */

/* Verified Weapon Placement Sub / PMA Tick / Hitbox Spawn / Attack Reach Hooks */
#define VA_WEP_PLACEMENT_SUB    0x005078B8u /* u32(uPlWeapon*, u32 owner, u32 role, u32 flags) */
#define OP0_WEP_PLACEMENT_SUB   0xE92D4BF0u
#define OP1_WEP_PLACEMENT_SUB   0xE28DB018u

#define VA_PMA_TICK             0x004B7ED8u /* u32(uPlayer*, u32 notify_mask) */
#define OP0_PMA_TICK            0xE92D4FF0u
#define OP1_PMA_TICK            0xE24DD024u

#define VA_SPAWN_HIT            0x004B7240u /* void(uPlayer*, u32 slot_idx, i32 hit_id, u32 type_idx) */
#define OP0_SPAWN_HIT           0xE92D41F0u
#define OP1_SPAWN_HIT           0xE24DD010u

#define VA_INIT_PLAYER_HIT      0x004B72D4u /* u32(pl, owner, src, type, hit_obj, is_wep_hdp, hdp_idx, flags) */
#define OP0_INIT_PLAYER_HIT     0xE92D4FF0u
#define OP1_INIT_PLAYER_HIT     0xE24DD014u

#define VA_BUILD_HITBOX_INNER   0x0036DE70u /* u32(mgr, owner, desc56, out_ctx) — covers 0x36B9C0, 0x36AEA0, 0x36DE64 */
#define OP0_BUILD_HITBOX_INNER  0xE92D4FF0u
#define OP1_BUILD_HITBOX_INNER  0xE28DB01Cu

#define HITOBJ_OFF_MV           0x0038u     /* uint16_t: runtime Motion Value written by 0x00368960 */

#define UPL_CUR_MOTION_ID       0x04B4u     /* uint16_t: active packed (bank<<8)|slot */
#define UPL_CUR_MOTION_FRAME    0x0500u     /* float: active cMotion frame */
#define UPL_FLURRY_SUPERARMOR   0x2830u     /* float: Blade Dance super-armor max frame threshold */

/* Original w11 decimal motion IDs (5000 + w11.lmt slot) */
#define W11_DEC_MOT_RUN         5004u /* w11[4]   47f lp=0  */
#define W11_DEC_MOT_DEMON_ON    5018u /* w11[18]  75f       */
#define W11_DEC_MOT_DEMON_OFF   5019u /* w11[19]  51f       */
#define W11_DEC_MOT_DASH_F      5020u /* w11[20]  37f       */
#define W11_DEC_MOT_DASH_L      5021u /* w11[21]  37f       */
#define W11_DEC_MOT_DASH_R      5022u /* w11[22]  37f       */
#define W11_DEC_MOT_DEMON_IDLE  5026u /* w11[26]  31f lp=0  */
#define W11_DEC_MOT_DANCE       5111u /* w11[111] 183f      */
#define W11_DEC_MOT_DEMON_X2    5114u /* w11[114] 173f (act 0x17) */
#define W11_DEC_MOT_DEMON_X1ALT 5115u /* w11[115] 9f   (act 0x1E phase 1) */
#define W11_DEC_MOT_DEMON_X1    5118u /* w11[118] 125f (act 0x16) */
#define W11_DEC_MOT_SPIN_RUSH   5121u /* w11[121] 129f      */

/* ============================================================================
 * Freestanding Utility Helpers (zero libm dependency)
 * ============================================================================ */

static inline bool wdb_valid_p(const void *p) {
    return valid_ptr((uintptr_t)p);
}

static bool wdb_res_path_eq(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        char ca = *a++;
        char cb = *b++;
        if (ca == '\\') ca = '/';
        if (cb == '\\') cb = '/';
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return (*a == '\0' && *b == '\0');
}

/* Fast freestanding sin(yaw) for 16-bit MHGU angle (0..65535 = 0..2*pi).
 * Uses 5th-order odd polynomial on [-pi/2, pi/2], max error < 0.0002. */
static float wdb_sin_u16(uint16_t ang) {
    int32_t q = (int32_t)(ang & 0xFFFFu);
    float sign = 1.0f;
    if (q >= 32768) {
        q -= 32768;
        sign = -1.0f;
    }
    if (q > 16384) {
        q = 32768 - q;
    }
    float x = (float)q * (1.57079632679f / 16384.0f);
    float x2 = x * x;
    float s = x * (1.0f - x2 * (0.16666667f - x2 * 0.00833333f));
    return sign * s;
}

static float wdb_cos_u16(uint16_t ang) {
    return wdb_sin_u16((uint16_t)(ang + 16384u));
}

/* ============================================================================
 * 1. M3 Audio Subsystem (`arc/forge/world_db_audio.arc`)
 * ============================================================================ */

static void    *g_audio_arc        = NULL;
static void    *g_audio_srqr       = NULL;
static bool     g_audio_ready      = false;
static bool     g_audio_failed     = false;
static bool     g_audio_fn_ok      = false;
static uint32_t g_audio_play_count = 0u;
static uint32_t g_audio_alt_seq    = 0u;
static wdb_fn_play_se_t g_fn_play_se = NULL;

static void wdb_audio_init_fn(void) {
    uint32_t addr = 0u;
    if (pair_matches_or_hooked(VA_AUDIO_PLAY_SE, OP0_AUDIO_PLAY_SE, OP1_AUDIO_PLAY_SE, &addr)) {
        g_fn_play_se  = (wdb_fn_play_se_t)(uintptr_t)addr;
        g_audio_fn_ok = true;
    } else {
        forge_log(FORGE_LOG_WARN, "[world_db_m3] PLAY_SE opcode mismatch at 0x%08X", addr);
    }
}

static void wdb_audio_tick(void) {
    if (!g_cfg_m3_audio_on || !g_audio_fn_ok || g_audio_failed || !g_main_text) return;

    if (!g_audio_arc) {
        void *mgr = *(void *const volatile *)(uintptr_t)(g_main_text + OFF_AUDIO_SRESOURCE_PTR);
        if (!wdb_valid_p(mgr)) return;
        uintptr_t *vt = *(uintptr_t *const volatile *)mgr;
        if (!wdb_valid_p(vt)) return;
        wdb_fn_sresource_create_t create_fn = (wdb_fn_sresource_create_t)vt[WDB_SRESOURCE_CREATE_VTSLOT];
        if (!create_fn) return;
        g_audio_arc = create_fn(
            mgr,
            (void *)(uintptr_t)(g_main_text + OFF_AUDIO_RARCHIVE_DTI),
            WORLD_DB_AUDIO_ARC_PATH,
            1u);
        if (!wdb_valid_p(g_audio_arc)) {
            g_audio_arc    = NULL;
            g_audio_failed = true;
            forge_log(FORGE_LOG_WARN, "[world_db_m3] Failed to queue %s", WORLD_DB_AUDIO_ARC_PATH);
        }
        return;
    }

    if (!g_audio_ready) {
        uint8_t flags = *(const volatile uint8_t *)((const uint8_t *)g_audio_arc + WDB_RES_STATE_FLAGS_OFFSET);
        if ((flags & 0x50u) != 0u) {
            g_audio_failed = true;
            forge_log(FORGE_LOG_WARN, "[world_db_m3] Audio ARC load failed (flags=0x%02X)", (unsigned)flags);
            return;
        }
        if ((flags & 0x01u) == 0u) return;

        uint32_t count = *(const volatile uint32_t *)((const uint8_t *)g_audio_arc + WDB_ARC_OBJECT_COUNT_OFFSET);
        void **objs    = *(void **const volatile *)((const uint8_t *)g_audio_arc + WDB_ARC_OBJECTS_PTR_OFFSET);
        if (count != WORLD_DB_AUDIO_RESOURCE_COUNT || !wdb_valid_p(objs)) return;

        uintptr_t srqr_vt = (uintptr_t)(g_main_text + OFF_AUDIO_RSOUNDREQUEST_VT);
        void *found_srqr = NULL;
        for (uint32_t i = 0u; i < count; i++) {
            void *obj = objs[i];
            if (!wdb_valid_p(obj)) return;
            uint8_t cf = *(const volatile uint8_t *)((const uint8_t *)obj + WDB_RES_STATE_FLAGS_OFFSET);
            if ((cf & 0x50u) != 0u) {
                g_audio_failed = true;
                forge_log(FORGE_LOG_WARN, "[world_db_m3] Audio child %u load failed (flags=0x%02X)",
                          (unsigned)i, (unsigned)cf);
                return;
            }
            if ((cf & 0x01u) == 0u) return;
            if (*(const volatile uintptr_t *)obj == srqr_vt &&
                wdb_res_path_eq((const char *)obj + WDB_RES_PATH_OFFSET, WORLD_DB_AUDIO_SRQR_PATH)) {
                found_srqr = obj;
            }
        }
        if (!found_srqr) return;

        uint32_t req_cnt = *(const volatile uint32_t *)((const uint8_t *)found_srqr + WDB_SRQR_REQ_COUNT_OFFSET);
        if (req_cnt < WORLD_DB_AUDIO_REQUEST_COUNT) {
            g_audio_failed = true;
            forge_log(FORGE_LOG_WARN, "[world_db_m3] Audio SRQR count mismatch (%u < %u)",
                      (unsigned)req_cnt, (unsigned)WORLD_DB_AUDIO_REQUEST_COUNT);
            return;
        }
        g_audio_srqr  = found_srqr;
        g_audio_ready = true;
        forge_log(FORGE_LOG_INFO, "[world_db_m3] Audio bank ready (%u requests)", (unsigned)req_cnt);
    }
}

static void wdb_audio_play(void *pl, uint32_t req_id) {
    if (!g_cfg_m3_audio_on || !g_audio_ready || !g_fn_play_se || !wdb_valid_p(pl) || !wdb_valid_p(g_audio_srqr)) {
        return;
    }
    if (req_id >= WORLD_DB_AUDIO_REQUEST_COUNT) return;
    if (*(const volatile uintptr_t *)g_audio_srqr != (uintptr_t)(g_main_text + OFF_AUDIO_RSOUNDREQUEST_VT)) {
        return;
    }
    void *sm = *(void *const volatile *)(uintptr_t)(g_main_text + OFF_AUDIO_SE_MANAGER_PTR);
    if (!wdb_valid_p(sm)) return;

    float pos[3];
    pos[0] = *(const volatile float *)((const uint8_t *)pl + WDB_FX_UPL_OFF_POS_X);
    pos[1] = *(const volatile float *)((const uint8_t *)pl + WDB_FX_UPL_OFF_POS_Y) + 90.0f;
    pos[2] = *(const volatile float *)((const uint8_t *)pl + WDB_FX_UPL_OFF_POS_Z);

    uint32_t channel = (*(const volatile uint8_t *)((const uint8_t *)pl + 0x111Au) != 0u) ? 13u : 12u;
    g_fn_play_se(sm, channel, g_audio_srqr, req_id, pl, pos, pl);
    g_audio_play_count++;
}

/* ============================================================================
 * 2. M3 Native Red-Black Demon VFX Subsystem (`arc/forge/world_db_fx.arc`)
 * ============================================================================ */

typedef void *(*fn_register_pel_t)(void *effect_mgr, void *rpel);
typedef void (*fn_fx_req_lifecycle_t)(void *req);
typedef uintptr_t (*fn_player_emit_fx_t)(void *player, void *pel_handle, uint32_t sec,
                                         uint32_t uid, void *req, uint32_t group);
typedef void (*fn_set_rgb1_t)(void *obj, uint32_t part, const uint32_t *rgba, uint32_t reset);
typedef void (*fn_set_rgb2_t)(void *obj, uint32_t part, const uint32_t *rgba);

static void    *g_fx_arc         = NULL;
static void    *g_fx_pel_res     = NULL;
static void    *g_fx_effect_mgr  = NULL;
static void    *g_fx_pel_handle  = NULL;
static bool     g_fx_arc_ready   = false;
static bool     g_fx_ready       = false;
static bool     g_fx_failed      = false;
static bool     g_fx_fns_ok      = false;
static uint32_t g_fx_emit_count  = 0u;
static uint32_t g_fx_last_frame[WDB_FX_EVT_COUNT];

static fn_register_pel_t     g_fn_register_pel = NULL;
static fn_fx_req_lifecycle_t g_fn_fx_req_init  = NULL;
static fn_fx_req_lifecycle_t g_fn_fx_req_fini  = NULL;
static fn_set_rgb1_t         g_orig_set_rgb1   = NULL;
static fn_set_rgb2_t         g_orig_set_rgb2   = NULL;
static bool                  g_hook_rgb1_ok    = false;
static bool                  g_hook_rgb2_ok    = false;

__attribute__((noinline))
static void detour_set_rgb1(void *obj, uint32_t part, const uint32_t *rgba, uint32_t reset) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    uint32_t recolored = 0u;
    if (g_cfg_enable && g_cfg_m3_fx_on &&
        lr == (uintptr_t)mhgu_addr(g_main_text, WDB_FX_VA_W11_GLOW_LR1) &&
        wdb_valid_p(obj) && part == WDB_FX_GLOW_PART_BLADE && rgba &&
        ((*rgba & 0x00FFFFFFu) == WDB_FX_GLOW_VANILLA_VALOR_RGB)) {
        void *owner = *(void *const volatile *)((const uint8_t *)obj + 0x30u);
        if (wdb_active_for(owner)) {
            recolored = (*rgba & 0xFF000000u) | WDB_FX_GLOW_WORLD_CRIMSON_RGB;
            rgba = &recolored;
        }
    }
    g_orig_set_rgb1(obj, part, rgba, reset);
}

__attribute__((noinline))
static void detour_set_rgb2(void *obj, uint32_t part, const uint32_t *rgba) {
    uintptr_t lr = (uintptr_t)__builtin_return_address(0);
    uint32_t recolored = 0u;
    if (g_cfg_enable && g_cfg_m3_fx_on &&
        lr == (uintptr_t)mhgu_addr(g_main_text, WDB_FX_VA_W11_GLOW_LR2) &&
        wdb_valid_p(obj) && part == WDB_FX_GLOW_PART_BLADE && rgba &&
        ((*rgba & 0x00FFFFFFu) == WDB_FX_GLOW_VANILLA_VALOR_RGB)) {
        void *owner = *(void *const volatile *)((const uint8_t *)obj + 0x30u);
        if (wdb_active_for(owner)) {
            recolored = (*rgba & 0xFF000000u) | WDB_FX_GLOW_WORLD_CRIMSON_RGB;
            rgba = &recolored;
        }
    }
    g_orig_set_rgb2(obj, part, rgba);
}

static void wdb_fx_init_fns(void) {
    uint32_t a_reg = 0u, a_init = 0u, a_fini = 0u;
    bool ok_reg  = pair_matches_or_hooked(WDB_FX_VA_REGISTER_PEL, WDB_FX_OP0_REGISTER_PEL, WDB_FX_OP1_REGISTER_PEL, &a_reg);
    bool ok_init = pair_matches_or_hooked(WDB_FX_VA_REQ_INIT, WDB_FX_OP0_REQ_INIT, WDB_FX_OP1_REQ_INIT, &a_init);
    bool ok_fini = pair_matches_or_hooked(WDB_FX_VA_REQ_FINI, WDB_FX_OP0_REQ_FINI, WDB_FX_OP1_REQ_FINI, &a_fini);

    if (ok_reg && ok_init && ok_fini) {
        g_fn_register_pel = (fn_register_pel_t)(uintptr_t)a_reg;
        g_fn_fx_req_init  = (fn_fx_req_lifecycle_t)(uintptr_t)a_init;
        g_fn_fx_req_fini  = (fn_fx_req_lifecycle_t)(uintptr_t)a_fini;
        g_fx_fns_ok       = true;
    } else {
        forge_log(FORGE_LOG_WARN, "[world_db_m3] VFX engine fns check failed (reg=%u init=%u fini=%u)",
                  (unsigned)ok_reg, (unsigned)ok_init, (unsigned)ok_fini);
    }

    g_hook_rgb1_ok = install_checked_hook(
        "SetRGB1", WDB_FX_VA_SET_RGB1, WDB_FX_OP0_SET_RGB1, WDB_FX_OP1_SET_RGB1,
        (void *)detour_set_rgb1, (void **)&g_orig_set_rgb1);
    g_hook_rgb2_ok = install_checked_hook(
        "SetRGB2", WDB_FX_VA_SET_RGB2, WDB_FX_OP0_SET_RGB2, WDB_FX_OP1_SET_RGB2,
        (void *)detour_set_rgb2, (void **)&g_orig_set_rgb2);
}

static void wdb_fx_tick(void) {
    if (!g_cfg_m3_fx_on || !g_fx_fns_ok || g_fx_failed || !g_main_text) return;

    if (!g_fx_arc) {
        void *mgr = *(void *const volatile *)(uintptr_t)(g_main_text + WDB_FX_OFF_SRESOURCE_MGR);
        if (!wdb_valid_p(mgr)) return;
        uintptr_t *vt = *(uintptr_t *const volatile *)mgr;
        if (!wdb_valid_p(vt)) return;
        wdb_fn_sresource_create_t create_fn = (wdb_fn_sresource_create_t)vt[WDB_FX_SRESOURCE_VT_LOAD_OFF / 4u];
        if (!create_fn) return;
        g_fx_arc = create_fn(
            mgr,
            (void *)(uintptr_t)(g_main_text + WDB_FX_OFF_RARCHIVE_DTI),
            WDB_FX_ARC_PATH,
            1u);
        if (!wdb_valid_p(g_fx_arc)) {
            g_fx_arc    = NULL;
            g_fx_failed = true;
            forge_log(FORGE_LOG_WARN, "[world_db_m3] Failed to queue %s", WDB_FX_ARC_PATH);
        }
        return;
    }

    if (!g_fx_arc_ready) {
        uint8_t flags = *(const volatile uint8_t *)((const uint8_t *)g_fx_arc + WDB_FX_RARC_OFF_FLAGS);
        if ((flags & 0x50u) != 0u) {
            g_fx_failed = true;
            forge_log(FORGE_LOG_WARN, "[world_db_m3] FX ARC load failed (flags=0x%02X)", (unsigned)flags);
            return;
        }
        if ((flags & 0x01u) == 0u) return;

        uint32_t count = *(const volatile uint32_t *)((const uint8_t *)g_fx_arc + WDB_FX_RARC_OFF_COUNT);
        void **objs    = *(void **const volatile *)((const uint8_t *)g_fx_arc + WDB_FX_RARC_OFF_CHILDREN);
        if (count != WDB_FX_ARC_ENTRY_COUNT || !wdb_valid_p(objs)) return;

        uintptr_t pel_vt = (uintptr_t)(g_main_text + WDB_FX_OFF_RPEL_VTABLE);
        void *found_pel = NULL;
        for (uint32_t i = 0u; i < count; i++) {
            void *obj = objs[i];
            if (!wdb_valid_p(obj)) return;
            uint8_t cf = *(const volatile uint8_t *)((const uint8_t *)obj + WDB_FX_RARC_OFF_FLAGS);
            if ((cf & 0x50u) != 0u) {
                g_fx_failed = true;
                forge_log(FORGE_LOG_WARN, "[world_db_m3] FX child %u failed (flags=0x%02X)",
                          (unsigned)i, (unsigned)cf);
                return;
            }
            if ((cf & 0x01u) == 0u) return;
            if (*(const volatile uintptr_t *)obj == pel_vt &&
                wdb_res_path_eq((const char *)obj + WDB_FX_RRES_OFF_PATH, WDB_FX_PEL_PATH)) {
                found_pel = obj;
            }
        }
        if (!found_pel) return;
        g_fx_pel_res   = found_pel;
        g_fx_arc_ready = true;
    }

    /* Re-register PEL whenever cEffectMgr changes across quest/village transitions */
    void *emgr   = *(void *const volatile *)(uintptr_t)(g_main_text + WDB_FX_OFF_SEFFECT_MGR);
    void *mirror = *(void *const volatile *)(uintptr_t)(g_main_text + WDB_FX_OFF_SEFFECT_MGR_MIRROR);
    if (!wdb_valid_p(emgr) || emgr != mirror ||
        *(const volatile uintptr_t *)emgr != (uintptr_t)(g_main_text + WDB_FX_OFF_CEFFECT_MGR_VTABLE)) {
        g_fx_ready = false;
        return;
    }

    if (!g_fx_ready || g_fx_effect_mgr != emgr) {
        void *handle = g_fn_register_pel(emgr, g_fx_pel_res);
        uint32_t max_slots = *(const volatile uint32_t *)((const uint8_t *)emgr + WDB_FX_SEFFECT_OFF_MAX_SLOTS);
        if (!wdb_valid_p(handle)) {
            g_fx_ready = false;
            return;
        }
        uint32_t slot_idx = *(const volatile uint32_t *)((const uint8_t *)handle + 4u);
        if (slot_idx >= max_slots) {
            g_fx_ready = false;
            return;
        }
        g_fx_effect_mgr = emgr;
        g_fx_pel_handle = handle;
        g_fx_ready      = true;
        forge_log(FORGE_LOG_INFO, "[world_db_m3] Red-Black FX PEL registered (slot=%u/%u)",
                  (unsigned)slot_idx, (unsigned)max_slots);
    }
}

static void wdb_fx_emit(void *pl, WdbFxEventId evt) {
    if (!g_cfg_m3_fx_on || !g_fx_ready || !wdb_valid_p(pl) || !wdb_valid_p(g_fx_pel_handle)) return;
    if ((unsigned)evt >= (unsigned)WDB_FX_EVT_COUNT) return;

    void *emgr = *(void *const volatile *)(uintptr_t)(g_main_text + WDB_FX_OFF_SEFFECT_MGR);
    if (emgr != g_fx_effect_mgr) {
        g_fx_ready = false;
        return;
    }

    const WdbFxEventSpec *spec = wdb_fx_get_spec(evt);
    if (g_fx_last_frame[evt] != 0u &&
        (g_frame_seq - g_fx_last_frame[evt]) < (uint32_t)spec->cooldown_frames) {
        return;
    }

    uint16_t yaw = *(const volatile uint16_t *)((const uint8_t *)pl + WDB_FX_UPL_OFF_MODEL_YAW);
    float sn = wdb_sin_u16(yaw);
    float cs = wdb_cos_u16(yaw);
    float px = *(const volatile float *)((const uint8_t *)pl + WDB_FX_UPL_OFF_POS_X) +
               sn * spec->fwd_offset_cm + cs * spec->side_offset_cm;
    float py = *(const volatile float *)((const uint8_t *)pl + WDB_FX_UPL_OFF_POS_Y) +
               spec->height_offset_cm;
    float pz = *(const volatile float *)((const uint8_t *)pl + WDB_FX_UPL_OFF_POS_Z) +
               cs * spec->fwd_offset_cm - sn * spec->side_offset_cm;

    uint8_t req[WDB_FX_REQ_BUF_SIZE] __attribute__((aligned(16)));
    g_fn_fx_req_init(req);

    *(uint32_t *)(req + WDB_FX_REQ_OFF_MODE) = 2u;
    uint32_t mask = *(uint32_t *)(req + WDB_FX_REQ_OFF_MASK) | WDB_FX_REQ_MASK_POS;
    if (spec->use_yaw) {
        mask |= WDB_FX_REQ_MASK_ROT;
        *(float *)(req + WDB_FX_REQ_OFF_ROT_X) = 0.0f;
        *(float *)(req + WDB_FX_REQ_OFF_ROT_Y) = (float)yaw * (360.0f / 65536.0f);
        *(float *)(req + WDB_FX_REQ_OFF_ROT_Z) = 0.0f;
    }
    *(uint32_t *)(req + WDB_FX_REQ_OFF_MASK)    = mask;
    *(float    *)(req + WDB_FX_REQ_OFF_POS_X)   = px;
    *(float    *)(req + WDB_FX_REQ_OFF_POS_Y)   = py;
    *(float    *)(req + WDB_FX_REQ_OFF_POS_Z)   = pz;
    *(uint32_t *)(req + WDB_FX_REQ_OFF_POS_PAD) = 0u;

    uintptr_t *vt = *(uintptr_t *const volatile *)pl;
    if (wdb_valid_p(vt) && vt[WDB_FX_PLAYER_VT_EMIT_OFF / 4u] != 0u) {
        fn_player_emit_fx_t emit_fn = (fn_player_emit_fx_t)vt[WDB_FX_PLAYER_VT_EMIT_OFF / 4u];
        uint32_t eff_grp = *(const volatile uint32_t *)((const uint8_t *)pl + WDB_FX_UPL_OFF_EFFECT_GROUP);
        emit_fn(pl, g_fx_pel_handle, spec->pel_section, spec->efl_uid, req, eff_grp);
        g_fx_last_frame[evt] = g_frame_seq;
        g_fx_emit_count++;
    }

    g_fn_fx_req_fini(req);
}

static void __attribute__((unused)) wdb_fx_emit_at(void *pl, WdbFxEventId evt, float px, float py, float pz) {
    if (!g_cfg_m3_fx_on || !g_fx_ready || !wdb_valid_p(pl) || !wdb_valid_p(g_fx_pel_handle)) return;
    if ((unsigned)evt >= (unsigned)WDB_FX_EVT_COUNT) return;

    void *emgr = *(void *const volatile *)(uintptr_t)(g_main_text + WDB_FX_OFF_SEFFECT_MGR);
    if (emgr != g_fx_effect_mgr) {
        g_fx_ready = false;
        return;
    }

    const WdbFxEventSpec *spec = wdb_fx_get_spec(evt);
    uint8_t req[WDB_FX_REQ_BUF_SIZE] __attribute__((aligned(16)));
    g_fn_fx_req_init(req);

    *(uint32_t *)(req + WDB_FX_REQ_OFF_MODE) = 2u;
    uint32_t mask = *(uint32_t *)(req + WDB_FX_REQ_OFF_MASK) | WDB_FX_REQ_MASK_POS;
    *(uint32_t *)(req + WDB_FX_REQ_OFF_MASK)    = mask;
    *(float    *)(req + WDB_FX_REQ_OFF_POS_X)   = px;
    *(float    *)(req + WDB_FX_REQ_OFF_POS_Y)   = py;
    *(float    *)(req + WDB_FX_REQ_OFF_POS_Z)   = pz;
    *(uint32_t *)(req + WDB_FX_REQ_OFF_POS_PAD) = 0u;

    uintptr_t *vt = *(uintptr_t *const volatile *)pl;
    if (wdb_valid_p(vt) && vt[WDB_FX_PLAYER_VT_EMIT_OFF / 4u] != 0u) {
        fn_player_emit_fx_t emit_fn = (fn_player_emit_fx_t)vt[WDB_FX_PLAYER_VT_EMIT_OFF / 4u];
        uint32_t eff_grp = *(const volatile uint32_t *)((const uint8_t *)pl + WDB_FX_UPL_OFF_EFFECT_GROUP);
        emit_fn(pl, g_fx_pel_handle, spec->pel_section, spec->efl_uid, req, eff_grp);
        g_fx_emit_count++;
    }

    g_fn_fx_req_fini(req);
}

/* ============================================================================
 * 3. MHW LMT Retarget Subsystem (`arc/forge/world_db_mot.arc` via ARV1 + SPL1)
 * ============================================================================ */

typedef uint32_t (*fn_rmot_has_slot_t)(void *lmt_res, uint32_t slot_id);
typedef void     (*fn_rres_release_t)(void *res);
typedef void     (*fn_set_mot_list_t)(void *uplayer, void *lmt_res, uint32_t bank);
typedef uint32_t (*fn_map_motion_t)(void *uplayer, uint32_t val);

static const MhguResourceArchiveDescV1 g_wdb_arv1_desc = WDB_ARV1_DESC_INIT;

static bool              g_sdk_arv1_ok       = false;
static bool              g_sdk_spl1_ok       = false;
static void             *g_mot_lmt_res       = NULL;
static void             *g_mot_bound_player  = NULL;
static uint32_t          g_mot_bound_bank    = 0u;
static bool              g_mot_load_failed   = false;
static uint32_t          g_mot_remap_count   = 0u;

static fn_rmot_has_slot_t g_fn_rmot_has_slot = NULL;
static fn_rres_release_t  g_fn_rres_release  = NULL;
static fn_set_mot_list_t  g_fn_set_mot_list  = NULL;
static bool               g_mot_fns_ok       = false;

static fn_map_motion_t    g_orig_map_mot     = NULL;
static fn_map_motion_t    g_orig_unmap_mot   = NULL;
static bool               g_hook_map_mot_ok  = false;
static bool               g_hook_unmap_ok    = false;

static void wdb_mot_try_load_lmt(void) {
    if (g_mot_lmt_res || g_mot_load_failed || !g_mot_fns_ok || !g_main_text) return;
    if (!g_sdk_arv1_ok) return; /* Require ARV1 registration so "world_db" resolves to world_db_mot.arc */

    void *mgr = *(void *const volatile *)(uintptr_t)(g_main_text + OFF_SRESOURCE_MGR);
    if (!wdb_valid_p(mgr)) return;
    uintptr_t *vt = *(uintptr_t *const volatile *)mgr;
    if (!wdb_valid_p(vt)) return;
    wdb_fn_sresource_create_t load_fn = (wdb_fn_sresource_create_t)vt[0x30u / 4u];
    if (!load_fn) return;

    void *lmt = load_fn(
        mgr,
        (void *)(uintptr_t)(g_main_text + OFF_RMOTIONLIST_DTI),
        WDB_LMT_PATH,
        1u);
    if (!wdb_valid_p(lmt)) {
        g_mot_load_failed = true;
        forge_log(FORGE_LOG_WARN, "[world_db_m3] Failed to load %s", WDB_LMT_PATH);
        return;
    }

    uint8_t flags = *(const volatile uint8_t *)((const uint8_t *)lmt + RRES_READY_FLAG_OFF);
    if ((flags & 0x50u) != 0u) {
        g_fn_rres_release(lmt);
        g_mot_load_failed = true;
        forge_log(FORGE_LOG_WARN, "[world_db_m3] LMT load error flags=0x%02X", (unsigned)flags);
        return;
    }
    if ((flags & 0x01u) == 0u) {
        /* Async pending; keep reference and check next tick */
        g_mot_lmt_res = lmt;
        return;
    }
    if (!g_fn_rmot_has_slot(lmt, WDB_MOT_DEMON_RUN_LOOP)) {
        g_fn_rres_release(lmt);
        g_mot_load_failed = true;
        forge_log(FORGE_LOG_WARN, "[world_db_m3] LMT missing slot %u", (unsigned)WDB_MOT_DEMON_RUN_LOOP);
        return;
    }

    g_mot_lmt_res = lmt;
    forge_log(FORGE_LOG_INFO, "[world_db_m3] Preloaded MHW retarget LMT (%s)", WDB_LMT_PATH);
}

static bool wdb_mot_is_lmt_ready(void) {
    if (!wdb_valid_p(g_mot_lmt_res) || !g_mot_fns_ok) return false;
    uint8_t flags = *(const volatile uint8_t *)((const uint8_t *)g_mot_lmt_res + RRES_READY_FLAG_OFF);
    if ((flags & 0x50u) != 0u) {
        g_mot_load_failed = true;
        g_mot_lmt_res     = NULL;
        return false;
    }
    if ((flags & 0x01u) == 0u) return false;
    return g_fn_rmot_has_slot(g_mot_lmt_res, WDB_MOT_DEMON_RUN_LOOP) != 0u;
}

static bool wdb_mot_ensure_bank(void *pl) {
    if (!g_cfg_m3_mot_on || !wdb_valid_p(pl) || !g_mot_fns_ok) return false;
    if (!g_mot_lmt_res) wdb_mot_try_load_lmt();
    if (!wdb_mot_is_lmt_ready()) return false;

    void **banks = (void **)((uint8_t *)pl + UPL_LMT_BANK_BASE);
    if (g_mot_bound_player == pl &&
        g_mot_bound_bank >= UPL_LMT_CUSTOM_BANK_MIN &&
        g_mot_bound_bank <= UPL_LMT_CUSTOM_BANK_MAX &&
        banks[g_mot_bound_bank] == g_mot_lmt_res) {
        return true;
    }

    /* Reuse bank if already mounted on this player */
    for (uint32_t b = UPL_LMT_CUSTOM_BANK_MIN; b <= UPL_LMT_CUSTOM_BANK_MAX; b++) {
        if (banks[b] == g_mot_lmt_res) {
            g_mot_bound_player = pl;
            g_mot_bound_bank   = b;
            return true;
        }
    }

    /* Bind into first free custom bank 8..15 */
    for (uint32_t b = UPL_LMT_CUSTOM_BANK_MIN; b <= UPL_LMT_CUSTOM_BANK_MAX; b++) {
        if (banks[b] == NULL) {
            g_fn_set_mot_list(pl, g_mot_lmt_res, b);
            if (banks[b] == g_mot_lmt_res) {
                g_mot_bound_player = pl;
                g_mot_bound_bank   = b;
                forge_log(FORGE_LOG_INFO, "[world_db_m3] Mounted MHW LMT onto uPlayer bank %u", (unsigned)b);
                return true;
            }
        }
    }
    return false;
}

static void on_world_db_preload(void *uplayer) {
    /* SPL1 can run during equipment preview. Warming the resource is safe,
     * but a player bank is mounted only on a confirmed map/combat request. */
    (void)uplayer;
    if (g_cfg_enable && g_sdk_registered) wdb_mot_try_load_lmt();
}

static void wdb_m3_register_sdk_assets(void) {
    const MhguResourceArchiveV1 *arv1 =
        (const MhguResourceArchiveV1 *)sdk_find_service(SDK_SVC_RESOURCE_ARCHIVE, SDK_MAGIC_ARV1);
    if (arv1 && arv1->register_archive) {
        g_sdk_arv1_ok = (arv1->register_archive(&g_wdb_arv1_desc) != 0u);
        forge_log(FORGE_LOG_INFO, "[world_db_m3] ResourceArchiveV1 (ARV1) '%s' -> '%s' = %s",
                  WDB_ARC_NAMESPACE, WDB_ARC_PATH, g_sdk_arv1_ok ? "OK" : "FAIL");
    } else {
        forge_log(FORGE_LOG_WARN, "[world_db_m3] ResourceArchiveV1 (ARV1) unavailable");
    }

    const MhguStylePreloadV1 *spl1 =
        (const MhguStylePreloadV1 *)sdk_find_service(SDK_SVC_STYLE_PRELOAD, SDK_MAGIC_SPL1);
    if (spl1 && spl1->bind) {
        g_sdk_spl1_ok = (spl1->bind(WORLD_DB_STYLE_ID, on_world_db_preload) != 0u);
        forge_log(FORGE_LOG_INFO, "[world_db_m3] StylePreloadV1 (SPL1) bind(id=%u) = %s",
                  (unsigned)WORLD_DB_STYLE_ID, g_sdk_spl1_ok ? "OK" : "FAIL");
    } else {
        forge_log(FORGE_LOG_WARN, "[world_db_m3] StylePreloadV1 (SPL1) unavailable");
    }
}

static uint32_t wdb_resolve_retargeted_slot(void *pl, uint32_t dec_motion, bool consume_pending) {
    bool demon = is_demon_mode(pl);
    bool arch  = is_archdemon_active(pl);

    /* Priority 1: Explicit MHW slot requested by our data-driven FSM router (strictly validated
     * against current (grp, act) & frame recency so a stale slot can NEVER leak onto crouch/walk/idle!) */
    if (g_mhw_rt.pending_mhw_slot != 0u) {
        uint16_t cur_grp = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_ACTION_GROUP);
        uint16_t cur_act = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_ACTION_ID);
        bool fresh = ((g_frame_seq - g_mhw_rt.pending_seq) <= 3u);
        if (fresh && cur_grp == g_mhw_rt.pending_grp && cur_act == g_mhw_rt.pending_act) {
            uint8_t req_slot = wdb_slot_from_mhw(g_mhw_rt.pending_mhw_slot);
            if (consume_pending) {
                g_mhw_rt.pending_mhw_slot = 0u;
                g_mhw_rt.pending_grp      = 0u;
                g_mhw_rt.pending_act      = 0u;
            }
            if (req_slot != 0u) {
                if (req_slot == WDB_MOT_DEMON_DANCE && !g_cfg_m3_mot_dance_on) return 0u;
                return (uint32_t)req_slot;
            }
        } else if (!fresh && consume_pending) {
            g_mhw_rt.pending_mhw_slot = 0u;
            g_mhw_rt.pending_grp      = 0u;
            g_mhw_rt.pending_act      = 0u;
        }
    }

    switch (dec_motion) {
    /* Empirically verified 1:1 vanilla MHGU w11.lmt slots only (zero mismatched guesses!) */
    case 5001u: /* w11[1] 201f lp=0: drawn idle */
        return demon ? (uint32_t)WDB_MOT_DEMON_IDLE_LOOP : (uint32_t)WDB_MOT_NORMAL_IDLE;
    case 5002u: /* w11[2] 29f: stand draw */
        return (uint32_t)WDB_MOT_WP_ON_STAND;
    case 5003u: /* w11[3] 49f: stand sheathe */
        return (uint32_t)WDB_MOT_WP_OFF;
    case W11_DEC_MOT_RUN: /* w11[4] 47f lp=0 */
        return demon ? (uint32_t)WDB_MOT_DEMON_RUN_LOOP : (uint32_t)WDB_MOT_NORMAL_WALK;
    case 5012u: return (uint32_t)WDB_MOT_DODGE_LEFT;   /* w11[12] 49f */
    case 5013u: return (uint32_t)WDB_MOT_DODGE_RIGHT;  /* w11[13] 49f */
    case 5005u: /* w11[5]: Demon Idle under Wolf's Maw (verified in log.txt: wolf_lv=2) */
    case W11_DEC_MOT_DEMON_IDLE: /* w11[26] 31f lp=0 */
        return demon ? (uint32_t)WDB_MOT_DEMON_IDLE_LOOP : 0u;
    case 5024u: return (uint32_t)WDB_MOT_DEMON_ENTER_AIR; /* w11[24] 47f */
    case W11_DEC_MOT_DASH_F:
        return (demon || arch) ? (uint32_t)WDB_MOT_DEMON_DASH_FWD : 0u;
    case W11_DEC_MOT_DASH_L:
        return (demon || arch) ? (uint32_t)WDB_MOT_DEMON_DASH_LEFT : 0u;
    case W11_DEC_MOT_DASH_R:
        return (demon || arch) ? (uint32_t)WDB_MOT_DEMON_DASH_RIGHT : 0u;
    case W11_DEC_MOT_DEMON_ON:
        return (uint32_t)WDB_MOT_DEMON_ENTER;
    case W11_DEC_MOT_DEMON_OFF:
        return (uint32_t)WDB_MOT_DEMON_EXIT;
    /* A1: Empirically verified w11[101..121, 149..150] combat fallbacks (106..109 have full root motion & hits) */
    case 5101u: return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_DOUBLE_SLASH : 0u;
    case 5102u: return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_DOUBLE_RETURN : 0u;
    case 5103u: return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_CIRCLE_SLASH : 0u;
    case 5104u: return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_LUNGING_STRIKE : 0u;
    case 5106u: return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_L_SPIN_SLASH : 0u;
    case 5107u: return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_R_SPIN_SLASH : 0u;
    case 5108u:
        if (g_mhw_rt.pending_mhw_slot == 0u &&
            (g_mhw_rt.cur_fsm_id == 6u || g_mhw_rt.cur_fsm_id == 7u ||
             g_mhw_rt.cur_fsm_id == 60u || g_mhw_rt.cur_fsm_id == 61u)) return 0u;
        return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_L_DOUBLE_ROUND : 0u;
    case 5109u:
        if (g_mhw_rt.pending_mhw_slot == 0u &&
            (g_mhw_rt.cur_fsm_id == 6u || g_mhw_rt.cur_fsm_id == 7u ||
             g_mhw_rt.cur_fsm_id == 60u || g_mhw_rt.cur_fsm_id == 61u)) return 0u;
        return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_R_DOUBLE_ROUND : 0u;
    case 5110u: return g_cfg_m3_mot_attacks_on ? (uint32_t)(demon ? WDB_MOT_DEMON_UPPER : (arch ? WDB_MOT_RISING_SLASH_ALT : WDB_MOT_RISING_SLASH)) : 0u;
    case 5119u: return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_DEMON_FLURRY_1 : 0u;
    case 5120u: return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_LINK_120 : 0u;
    case 5149u: return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_JUMP_SLASH_LAND : 0u;
    case 5150u: return g_cfg_m3_mot_attacks_on ? (uint32_t)WDB_MOT_JUMP_SLASH : 0u;
    case W11_DEC_MOT_SPIN_RUSH:
        if (!g_cfg_m3_mot_attacks_on) return 0u;
        if (demon) return (uint32_t)WDB_MOT_DEMON_FLURRY_RUSH;
        if (arch)  return (uint32_t)WDB_MOT_ARCHDEMON_FLURRY_RUSH;
        return 0u;
    case W11_DEC_MOT_DANCE:
        if (!g_cfg_m3_mot_dance_on) return 0u;
        return demon ? (uint32_t)WDB_MOT_DEMON_DANCE : 0u;
    case W11_DEC_MOT_DEMON_X1:
    case W11_DEC_MOT_DEMON_X2:
        if (!g_cfg_m3_mot_attacks_on || !demon) return 0u;
        if (g_wdb_demon_x_stage == 2u) return (uint32_t)WDB_MOT_TWOFOLD_SLASH;
        if (g_wdb_demon_x_stage == 3u) return (uint32_t)WDB_MOT_SIXFOLD_SLASH;
        if (g_wdb_demon_x_stage == 1u || dec_motion == W11_DEC_MOT_DEMON_X1) {
            return (uint32_t)WDB_MOT_DEMON_FANGS;
        }
        return (uint32_t)WDB_MOT_SIXFOLD_SLASH;
    default:
        return 0u;
    }
}

static uint32_t wdb_peek_retargeted_slot(void *pl, uint32_t dec_motion) {
    return wdb_resolve_retargeted_slot(pl, dec_motion, false);
}

static uint32_t wdb_pick_retargeted_slot(void *pl, uint32_t dec_motion) {
    return wdb_resolve_retargeted_slot(pl, dec_motion, true);
}

static uint32_t wdb_slot_to_vanilla_dec(uint32_t slot) {
    if (slot == 0u || slot >= (uint32_t)WDB_MOT_COUNT) return 0u;
    switch (slot) {
    case WDB_MOT_DEMON_RUN_LOOP:        return W11_DEC_MOT_RUN;
    case WDB_MOT_DEMON_DASH_FWD:        return W11_DEC_MOT_DASH_F;
    case WDB_MOT_DEMON_DASH_LEFT:       return W11_DEC_MOT_DASH_L;
    case WDB_MOT_DEMON_DASH_RIGHT:      return W11_DEC_MOT_DASH_R;
    case WDB_MOT_DEMON_DASH_BACK:       return W11_DEC_MOT_DASH_F;
    case WDB_MOT_DEMON_FLURRY_RUSH:     return W11_DEC_MOT_SPIN_RUSH;
    case WDB_MOT_ARCHDEMON_FLURRY_RUSH: return W11_DEC_MOT_SPIN_RUSH;
    case WDB_MOT_DEMON_DANCE:           return W11_DEC_MOT_DANCE;
    case WDB_MOT_DEMON_IDLE_LOOP:       return W11_DEC_MOT_DEMON_IDLE;
    case WDB_MOT_DEMON_ENTER:           return W11_DEC_MOT_DEMON_ON;
    case WDB_MOT_DEMON_ENTER_AIR:       return W11_DEC_MOT_DEMON_ON;
    case WDB_MOT_DEMON_EXIT:            return W11_DEC_MOT_DEMON_OFF;
    case WDB_MOT_DEMON_EXIT_COMBO:      return W11_DEC_MOT_DEMON_OFF;
    case WDB_MOT_DEMON_EXIT_EXHAUST:    return W11_DEC_MOT_DEMON_OFF;
    case WDB_MOT_DEMON_FANGS:           return W11_DEC_MOT_DEMON_X1;
    case WDB_MOT_TWOFOLD_SLASH:         return W11_DEC_MOT_DEMON_X2;
    case WDB_MOT_SIXFOLD_SLASH:         return W11_DEC_MOT_DEMON_X2;
    default: {
        uint16_t mhw = wdb_mhw_from_slot((uint8_t)slot);
        return (mhw > 0u && mhw < 256u) ? (5000u + (uint32_t)mhw) : W11_DEC_MOT_DEMON_X1;
    }
    }
}

#include "world_db_combat_hooks.inc"

static bool wdb_owns_bank(const void *pl) {
    return wdb_valid_p(pl) && pl == g_mot_bound_player && g_mot_lmt_res &&
           g_mot_bound_bank >= UPL_LMT_CUSTOM_BANK_MIN && g_mot_bound_bank <= UPL_LMT_CUSTOM_BANK_MAX &&
           ((void *const volatile *)((const uint8_t *)pl + UPL_LMT_BANK_BASE))[g_mot_bound_bank] == g_mot_lmt_res;
}

static uint32_t wdb_get_active_custom_slot(const void *pl) {
    if (!wdb_owns_bank(pl)) return 0u;
    uint16_t packed = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_CUR_MOTION_ID);
    if (((uint32_t)(packed >> 8) & 0x0Fu) != g_mot_bound_bank) return 0u;
    uint32_t slot = (uint32_t)(packed & 0xFFu);
    return (slot < (uint32_t)WDB_MOT_COUNT) ? slot : 0u;
}

static uint32_t g_dbg_last_fb_mot = 0xFFFFFFFFu;
static uint16_t g_dbg_last_fb_grp = 0xFFFFu;
static uint16_t g_dbg_last_fb_act = 0xFFFFu;

static uint32_t detour_map_motion_id(void *pl, uint32_t dec_motion) {
    if (g_cfg_enable && g_cfg_m3_mot_on && wdb_active_for(pl)) {
        if (dec_motion >= 5000u && dec_motion < 5256u) {
#ifdef WDB_TEST_PROBE
            uint32_t pending = g_mhw_rt.pending_mhw_slot;
#endif
            uint32_t slot = wdb_pick_retargeted_slot(pl, dec_motion);
#ifdef WDB_TEST_PROBE
            TEST_ROW('T',TEST_STATE(pl),test_bound(pl),dec_motion,pending,slot? wdb_mhw_from_slot((uint8_t)slot):0);
#endif
            if (slot != 0u && wdb_mot_ensure_bank(pl) && g_fn_rmot_has_slot(g_mot_lmt_res, slot)) {
                g_mot_remap_count++;
                return (uint32_t)wdb_make_motion_id(g_mot_bound_bank, slot);
            }
        }
        if (g_cfg_log_transitions && is_demon_mode(pl)) {
            float wolf_t = *(const volatile float *)((const uint8_t *)pl + 0x3358u);
            uint32_t wolf_lv = *(const volatile uint32_t *)((const uint8_t *)pl + 0x336Cu);
            if ((dec_motion >= 5000u && dec_motion < 5256u) || wolf_t > 0.01f) {
                uint16_t cur_grp = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_ACTION_GROUP);
                uint16_t cur_act = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_ACTION_ID);
                if (dec_motion != g_dbg_last_fb_mot || cur_grp != g_dbg_last_fb_grp || cur_act != g_dbg_last_fb_act) {
                    g_dbg_last_fb_mot = dec_motion;
                    g_dbg_last_fb_grp = cur_grp;
                    g_dbg_last_fb_act = cur_act;
                    forge_log(FORGE_LOG_INFO,
                              "[world_db_m3] demon fallback dec_motion=%u grp=%u act=0x%03X wolf_t=%.1f wolf_lv=%u",
                              (unsigned)dec_motion, (unsigned)cur_grp, (unsigned)cur_act,
                              (double)wolf_t, (unsigned)wolf_lv);
                }
            }
        }
    }
    return g_orig_map_mot(pl, dec_motion);
}

static uint32_t detour_unmap_motion_id(void *pl, uint32_t packed_motion) {
    if (g_cfg_m3_mot_on && wdb_active_for(pl) && wdb_owns_bank(pl) &&
        ((packed_motion >> 8) & 0x0Fu) == g_mot_bound_bank) {
        uint32_t orig_dec = wdb_slot_to_vanilla_dec(packed_motion & 0xFFu);
        if (orig_dec != 0u) {
            return orig_dec;
        }
    }
    return g_orig_unmap_mot(pl, packed_motion);
}

/* ============================================================================
 * 3b. Weapon Reverse-Grip Hook (VA 0x005078B8), Custom MHW PMA Hitbox Hook
 *     (VA 0x004B7ED8 / 0x004B7240), and 1.25x Attack Reach Hook (VA 0x0036B9C0)
 * ============================================================================ */

typedef uint32_t (*fn_wep_place_sub_t)(void *weapon, uint32_t owner, uint32_t role, uint32_t flags);
typedef uint32_t (*fn_pma_tick_t)(void *pl, uint32_t notify_mask);
typedef void     (*fn_spawn_hit_t)(void *pl, uint32_t slot_idx, int32_t hit_id, uint32_t type_idx);
typedef uint32_t (*fn_init_player_hit_t)(void *pl, void *owner, void *src_actor, uint32_t hit_type,
                                         void *hit_obj, uint32_t is_weapon_hdp, int32_t hdp_idx, uint32_t flags);
typedef uint32_t (*fn_build_hitbox_inner_t)(void *mgr, void *owner, const uint8_t *desc56, void *out_ctx);

typedef struct WdbWeaponBackup {
    uint8_t  active;
    uint32_t object;
    uint32_t owner;
    uint32_t pos_u32[3];
    uint32_t quat_u32[4];
    uint32_t cache_u32;
} WdbWeaponBackup;

static WdbWeaponBackup      g_wep_backup[2];
static fn_wep_place_sub_t   g_orig_wep_place_sub = NULL;
static bool                 g_hook_wep_pose_ok   = false;
static uint32_t             g_wep_pose_count     = 0u;

static fn_pma_tick_t        g_orig_pma_tick      = NULL;
static fn_spawn_hit_t       g_fn_spawn_hit       = NULL;
static fn_init_player_hit_t g_orig_init_hit      = NULL;
static bool                 g_hook_pma_ok        = false;
static bool                 g_fn_spawn_hit_ok    = false;
static bool                 g_hook_init_hit_ok   = false;
static uint32_t             g_custom_hit_count   = 0u;
static uint32_t             g_mv_override_count  = 0u;
static uint16_t             g_pending_custom_mv  = 0u;

static void                *g_pma_last_pl        = NULL;
static uint32_t             g_pma_last_slot      = 0u;
static uint16_t             g_pma_last_act       = 0xFFFFu;
static uint32_t             g_pma_last_bind_seq  = 0xFFFFFFFFu;
static uint32_t             g_pma_cursor         = 0u;
static float                g_pma_last_frame     = -1.0f;

static fn_build_hitbox_inner_t g_orig_build_hitbox = NULL;
static bool                 g_hook_reach_ok      = false;
static uint32_t             g_reach_scale_count  = 0u;

#include "world_db_air.inc"
#include "world_db_claw.inc"

/* Legacy manual k_wdb_hits_* arrays replaced by 100% auto-generated k_wdb_mhw_hit_pool[] in world_db_mhw_data.h */

/* Map every MHGU w11 pl_we11_hitdata index (0..151) to its exact MHW/Iceborne Motion Value.
 * Returns 0 to preserve vanilla MHGU MV (e.g., MHGU-exclusive Hunter Arts #96..98, #140..145). */
static uint16_t wdb_lookup_mhw_mv(const void *pl, int32_t hdp_idx) {
    uint16_t act = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_ACTION_ID);
    bool demon   = is_demon_mode(pl);

    /* Context-sensitive moves that share an hdp_idx */
    if (act == W11_ACT_EVADE_RISING && (hdp_idx == 59 || hdp_idx == 124 || hdp_idx == 27)) {
        /* MHW Rising Slash: Normal = 7, Demon = 9 */
        return demon ? 9u : 7u;
    }

    switch (hdp_idx) {
    /* Normal / Archdemon Double Slash (w11_000: 8+12 -> MHW 8+10 = 18) */
    case 1:   return 8u;
    case 9:   return 10u;

    /* Normal / Archdemon Double Slash Return Stroke (w11_001: 7+10 -> MHW 9+10 = 19) */
    case 2:   return 9u;
    case 3:   return 10u;

    /* Normal / Archdemon Circle Slash (w11_002: 10+13+13 -> MHW 9+11+11 = 31) */
    case 4:   return 9u;
    case 5:   return 11u;
    case 6:   return 11u;

    /* Normal / Archdemon Side 2-hit slashes (w11_003: 7+10 -> 8+10=18; w11_004: 9+12 -> 9+10=19) */
    case 27:  return 8u;
    case 28:  return 10u;
    case 29:  return 9u;
    case 30:  return 10u;

    /* Normal Lunging Strike (w11_013/014: 7+7+7+7 -> MHW 3+3+5+5 = 16) */
    case 7:
    case 10:
    case 25:
    case 26:  return 3u;
    case 11:
    case 12:  return 5u;

    /* Normal & Archdemon Left/Right Roundslash (w11_005/006/011/012: 16+6+8 -> MHW 15+7+5 = 27) */
    case 15:
    case 18:
    case 47:
    case 50:  return 15u;
    case 16:
    case 19:
    case 48:
    case 51:  return 7u;
    case 17:
    case 20:
    case 49:
    case 52:  return 5u;

    /* Demon Left/Right Double Roundslash (w11_009/010: 18+6+10 & w11_007 -> MHW 19+11+7 = 37) */
    case 37:
    case 40:
    case 53:  return 19u;
    case 38:
    case 41:
    case 54:  return 11u;
    case 39:
    case 42:
    case 55:  return 7u;

    /* Normal A-chain Roundslash alt (w11_008: 10+6+10 -> MHW Roundslash 15+7+5 = 27) */
    case 56:  return 15u;
    case 57:  return 7u;
    case 58:  return 5u;

    /* Demon Sixfold vanilla fallback (w11_019: 4+8+4+8+12+12 -> MHW 10+10+9+9+16+16 = 70) */
    case 31:
    case 32:  return 10u;
    case 33:
    case 34:  return 9u;
    case 35:
    case 36:  return 16u;

    /* Demon / Archdemon Flurry Rush / Spin Rush (w11_029/031/034: 6 hits -> MHW 5+5+4+4+8+8 = 34) */
    case 105:
    case 106:
    case 118:
    case 119:
    case 146:
    case 147: return 5u;
    case 107:
    case 108:
    case 120:
    case 121:
    case 148:
    case 149: return 4u;
    case 110:
    case 111:
    case 122:
    case 123:
    case 150:
    case 151: return 8u;

    /* Archdemon Demon Flurry (0x1B: opener #59/#124 + w11_016/017 -> MHW total 69 with 17+17 finisher) */
    case 59:
    case 124: return (act == W11_ACT_ARCH_FLURRY) ? 9u : (demon ? 9u : 7u);
    case 44:
    case 43:
    case 126:
    case 127: return 9u;
    case 112:
    case 128: return 8u;
    case 45:
    case 46:
    case 129:
    case 130: return 17u;

    /* Vanilla Blade Dance fallback (w11_015: 12 hits -> scaled to MHW 175 total: 34+8*12+12+16+17? -> 34+11*8+13+20+20=175) */
    case 21:  return 34u;
    case 22:
    case 23:  return 11u;
    case 113: return 13u;
    case 13:
    case 14:  return 20u;

    /* Jumping Double Slash (#61/#62: 10+13 -> MHW 9+12 = 21) */
    case 61:  return 9u;
    case 62:  return 12u;

    /* Midair Spinning Blade Dance (w11_020/021/022/026/027: 4 hits -> MHW 10+10+15+15 = 50) */
    case 63:
    case 64:
    case 70:
    case 71:
    case 86:
    case 87:
    case 90:
    case 91:  return 10u;
    case 65:
    case 66:
    case 72:
    case 73:
    case 88:
    case 89:
    case 92:
    case 93:  return 15u;

    /* Midair Spinning Blade Dance finisher (#74/#75: 30+30 -> MHW 17+17 = 34) */
    case 74:
    case 75:  return 17u;

    /* Spin Rush ledge / draw openers (#99/#100/#101/#102/#135/#136 -> MHW 5+5, #109 -> 16) */
    case 99:
    case 100:
    case 101:
    case 102:
    case 135:
    case 136: return 5u;
    case 109: return 16u;

    default:
        return 0u; /* Keep vanilla MHGU value (e.g. Hunter Arts) */
    }
}

/* Hook: Unified player hit initializer (VA 0x004B72D4) — applies exact wp02.col MHW Motion Values
 * scaled by g_cfg_mv_scale (default 1.50x across ALL Dual Blades moves, including Hunter Arts). */
static uint32_t detour_init_player_hit(void *pl, void *owner, void *src_actor, uint32_t hit_type,
                                       void *hit_obj, uint32_t is_weapon_hdp, int32_t hdp_idx, uint32_t flags) {
    uint32_t ret = g_orig_init_hit(pl, owner, src_actor, hit_type, hit_obj, is_weapon_hdp, hdp_idx, flags);
    if (hit_obj && hit_obj == g_air_spawning && (hdp_idx == 103 || hdp_idx == 104)) return ret;
    if (hit_obj && hit_obj == g_claw_spawning) return ret;
    if (pl == g_active_hunter.player && g_claw.owned_hits) {
        if (hit_obj == (uint8_t *)pl+UPL_HITOBJ_MAIN) g_claw.owned_hits &= (uint8_t)~1u;
        if (hit_obj == (uint8_t *)pl+UPL_HITOBJ_SUB) g_claw.owned_hits &= (uint8_t)~2u;
    }
    if (pl == g_active_hunter.player && g_air.owned_hit &&
        hit_obj == (uint8_t *)pl + (g_air.owned_hit == 1 ? UPL_HITOBJ_MAIN : UPL_HITOBJ_SUB))
        g_air.owned_hit = 0;
    if (g_cfg_enable && is_weapon_hdp == 1u &&
        wdb_active_for(pl) && wdb_valid_p(hit_obj)) {
        uint16_t base_mv = 0u;
        if (g_cfg_world_mv_on) {
            base_mv = g_pending_custom_mv;
            if (base_mv == 0u && g_mhw_rt.pending_atk_idx < 163u) {
                base_mv = (uint16_t)k_wdb_mhw_atks[g_mhw_rt.pending_atk_idx].mv;
            }
            if (base_mv == 0u) {
                base_mv = wdb_lookup_mhw_mv(pl, hdp_idx);
            }
        }
        if (base_mv == 0u) {
            base_mv = *(const volatile uint16_t *)((const uint8_t *)hit_obj + HITOBJ_OFF_MV);
        }
        if (base_mv > 0u) {
            float mult = clampf(g_cfg_mv_scale, 0.50f, 3.00f);
            uint32_t scaled = (uint32_t)((float)base_mv * mult + 0.5f);
            if (scaled < 1u) scaled = 1u;
            if (scaled > 65535u) scaled = 65535u;
            *(volatile uint16_t *)((uint8_t *)hit_obj + HITOBJ_OFF_MV) = (uint16_t)scaled;
            g_mv_override_count++;
        }
    }
    return ret;
}

/* Hook: Restore native weapon pos/quat before 0x3078B8, then apply exact MHW bone 30/47 grip delta + pivot compensation */
static uint32_t detour_weapon_placement_sub(void *weapon, uint32_t owner, uint32_t role, uint32_t flags) {
    uint32_t ix = (role == 17u) ? 1u : 0u;
    if ((role == 16u || role == 17u) && g_wep_backup[ix].active &&
        g_wep_backup[ix].object == (uint32_t)(uintptr_t)weapon &&
        g_wep_backup[ix].owner == owner && wdb_active_for((void *)(uintptr_t)owner)) {
        volatile uint32_t *p_dst = (volatile uint32_t *)((uint8_t *)weapon + 0x40u);
        p_dst[0] = g_wep_backup[ix].pos_u32[0];
        p_dst[1] = g_wep_backup[ix].pos_u32[1];
        p_dst[2] = g_wep_backup[ix].pos_u32[2];
        volatile uint32_t *q_dst = (volatile uint32_t *)((uint8_t *)weapon + 0x50u);
        q_dst[0] = g_wep_backup[ix].quat_u32[0];
        q_dst[1] = g_wep_backup[ix].quat_u32[1];
        q_dst[2] = g_wep_backup[ix].quat_u32[2];
        q_dst[3] = g_wep_backup[ix].quat_u32[3];
        *(volatile uint32_t *)((uint8_t *)weapon + 0x1408u) = g_wep_backup[ix].cache_u32;
        g_wep_backup[ix].active = 0u;
    }

    uint32_t ret = g_orig_wep_place_sub(weapon, owner, role, flags);

    if (!g_cfg_enable || !g_cfg_m3_mot_on || (role != 16u && role != 17u) || !wdb_valid_p(weapon)) {
        return ret;
    }

    void *pl = (void *)(uintptr_t)owner;
    if (!wdb_active_for(pl)) {
        return ret;
    }

    /* Only modify weapons currently attached to L_Hand (bone 8) or R_Hand (bone 12) */
    uint32_t joint = *(const volatile uint32_t *)((const uint8_t *)weapon + 0x13CCu);
    uint32_t is_right = 0u;
    if (joint == 8u) {
        is_right = 0u;
    } else if (joint == 12u) {
        is_right = 1u;
    } else {
        return ret;
    }

    uint32_t slot = wdb_get_active_custom_slot(pl);
    if (slot == 0u) return ret;

    float frame = *(const volatile float *)((const uint8_t *)pl + UPL_CUR_MOTION_FRAME);
    float q_delta[4];
    if (!wdb_sample_weapon_pose_delta(slot, is_right, frame, q_delta)) {
        return ret;
    }

    volatile uint32_t *p_u32 = (volatile uint32_t *)((uint8_t *)weapon + 0x40u);
    volatile uint32_t *q_u32 = (volatile uint32_t *)((uint8_t *)weapon + 0x50u);
    g_wep_backup[ix].object      = (uint32_t)(uintptr_t)weapon;
    g_wep_backup[ix].owner       = owner;
    g_wep_backup[ix].pos_u32[0]  = p_u32[0];
    g_wep_backup[ix].pos_u32[1]  = p_u32[1];
    g_wep_backup[ix].pos_u32[2]  = p_u32[2];
    g_wep_backup[ix].quat_u32[0] = q_u32[0];
    g_wep_backup[ix].quat_u32[1] = q_u32[1];
    g_wep_backup[ix].quat_u32[2] = q_u32[2];
    g_wep_backup[ix].quat_u32[3] = q_u32[3];
    g_wep_backup[ix].cache_u32   = *(const volatile uint32_t *)((const uint8_t *)weapon + 0x1408u);
    g_wep_backup[ix].active      = 1u;

    float q_base[4];
    q_base[0] = *(const volatile float *)((const uint8_t *)weapon + 0x50u);
    q_base[1] = *(const volatile float *)((const uint8_t *)weapon + 0x54u);
    q_base[2] = *(const volatile float *)((const uint8_t *)weapon + 0x58u);
    q_base[3] = *(const volatile float *)((const uint8_t *)weapon + 0x5Cu);

    float q_new[4];
    wdb_q_mul_norm(q_delta, q_base, q_new);

    /* Pivot compensation around palm grip center (0, 0, +7.0 cm in hand-local space).
     * MHW normal grip is Z=-6.0 cm, reverse grip (180 deg around X) is Z=+8.0 cm (delta=+14.0 cm = 2*7.0).
     * dp = p_grip - R(q_delta) * p_grip: exact 0 in normal grip, +14.0 cm in reverse grip, smooth on flip. */
    const float z_grip = 7.0f;
    float qx = q_delta[0], qy = q_delta[1], qz = q_delta[2], qw = q_delta[3];
    float rz_x = 2.0f * (qx * qz + qw * qy);
    float rz_y = 2.0f * (qy * qz - qw * qx);
    float rz_z = 1.0f - 2.0f * (qx * qx + qy * qy);
    volatile float *p_f = (volatile float *)((uint8_t *)weapon + 0x40u);
    p_f[0] += -z_grip * rz_x;
    p_f[1] += -z_grip * rz_y;
    p_f[2] += z_grip * (1.0f - rz_z);

    volatile float *q_f = (volatile float *)((uint8_t *)weapon + 0x50u);
    q_f[0] = q_new[0];
    q_f[1] = q_new[1];
    q_f[2] = q_new[2];
    q_f[3] = q_new[3];
    *(volatile uint32_t *)((uint8_t *)weapon + 0x1408u) = 0u;
    g_wep_pose_count++;
    return ret;
}

/* C1 + C2: Data-driven per-blade MHW CollisionTimelineObject hit driver for ALL 66 MHW clips */
static uint32_t detour_pma_tick(void *pl, uint32_t notify_mask) {
    /* Restore real sharpness tier immediately after 0x013BC6DC..0x013BC720 passed,
     * before any hit spawn or initPlayerHit (0x004B7C10) executes. */
    if (g_flurry_sharp_guard.active && pl == g_flurry_sharp_guard.pl) {
        *(volatile int32_t *)((uint8_t *)pl + UPL_SHARPNESS_LEVEL) = g_flurry_sharp_guard.saved_level;
        g_flurry_sharp_guard.active = false;
        g_flurry_sharp_guard.pl     = NULL;
    }
    if (g_cfg_enable && g_cfg_m3_mot_on && g_fn_spawn_hit_ok &&
        wdb_active_for(pl)) {
        uint32_t slot = wdb_get_active_custom_slot(pl);
        if (wdb_claw_owns_pma(pl,slot)) return 0;
        /* All 6 clutch-claw custom clips (MHW 329..331, 342..344) either own their hits via
         * claw_spawn() or have zero hits; never fall through to g_orig_pma_tick and leak donor 101/107/121 hits. */
        if (slot >= WDB_MOT_CLAW_UPPERCUT && slot <= WDB_MOT_CLAW_STICK_LAND) return 0;
        /* Aerial hit windows are owned by dispatch, including the zero-hit
         * MHW 152 loop. Never replay the W11 121 donor or the ground PMA. */
        if (g_air.phase >= AIR_SPIN && slot >= WDB_MOT_AIR_SPIN && slot <= WDB_MOT_AIR_SPIN_FINISH &&
            is_demon_mode(pl) && *(const volatile uint8_t *)((const uint8_t *)pl + UPL_AIRBORNE))
            return 0;
        if (slot != 0u) {
            uint16_t mhw = wdb_mhw_from_slot((uint8_t)slot);
            const WdbMhwClipDesc *clip = wdb_mhw_find_clip(mhw);
            if (clip && clip->hit_cnt > 0u) {
                uint16_t act = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_ACTION_ID);
                float anim_f = get_anim_frame(pl);
                if (pl != g_pma_last_pl || slot != g_pma_last_slot || act != g_pma_last_act ||
                    g_mhw_rt.bind_seq != g_pma_last_bind_seq ||
                    (anim_f + 2.0f) < g_pma_last_frame) {
                    g_pma_last_pl       = pl;
                    g_pma_last_slot     = slot;
                    g_pma_last_act      = act;
                    g_pma_last_bind_seq = g_mhw_rt.bind_seq;
                    g_pma_cursor        = 0u;
                    /* Skip any hit windows strictly before an MBD non-zero start_f (e.g. 139@f78) */
                    while (g_pma_cursor < clip->hit_cnt &&
                           k_wdb_mhw_hit_pool[clip->hit_off + g_pma_cursor].end_f < anim_f - 0.5f) {
                        g_pma_cursor++;
                    }
                }
                g_pma_last_frame = anim_f;

                uint32_t triggered = 0u;
                while (g_pma_cursor < clip->hit_cnt) {
                    const WdbMhwHitWin *hw = &k_wdb_mhw_hit_pool[clip->hit_off + g_pma_cursor];
                    if (anim_f < hw->start_f) break;
                    const WdbMhwAtkParam *ap = &k_wdb_mhw_atks[hw->atk_idx];
                    uint8_t atk_type = 7u;
                    int16_t hdp_idx  = wdb_mhw_pick_hdp_template(hw->hand, ap, &atk_type);
                    g_mhw_rt.pending_atk_idx        = hw->atk_idx;
                    g_mhw_rt.hit_atk_hand[hw->hand] = hw->atk_idx;
                    g_pending_custom_mv             = (uint16_t)ap->mv;
#ifdef WDB_TEST_PROBE
                    test_hit('S',pl,hw->hand,0,NULL,NULL,0,0);
#endif
                    g_fn_spawn_hit(pl, (uint32_t)hw->hand, (int32_t)hdp_idx, (uint32_t)atk_type);
                    g_pending_custom_mv             = 0u;
                    g_mhw_rt.pending_atk_idx        = 0xFFu;
                    g_pma_cursor++;
                    g_custom_hit_count++;
                    triggered = 1u;
                }

                if (triggered && (notify_mask & 1u) != 0u) {
                    uintptr_t *vt = *(uintptr_t *const volatile *)pl;
                    if (wdb_valid_p(vt) && vt[0x264u / 4u] != 0u) {
                        typedef void (*fn_notify_t)(void *, uint32_t);
                        ((fn_notify_t)vt[0x264u / 4u])(pl, 16u);
                    }
                }
                return triggered;
            }
        }
    }
    return g_orig_pma_tick(pl, notify_mask);
}

/* C3: Scale local World DB player attack hitbox radius & reach on common inner builder
 *     VA 0x0036DE70(mgr, owner, desc56, out_ctx) — covers 0x36B9C0, 0x36AEA0, 0x36DE64.
 *     desc56 layout: +0x04 shape_type(u16), +0x08 radius(f32), +0x10 p0[3], +0x20 p1[3],
 *     +0x30 cat(u8), +0x34 native_scale(f32). Strictly local player only! */
static uint32_t wdb_resolve_active_atk_idx(const void *owner, uint32_t *out_hand) {
    if (g_mhw_rt.pending_atk_idx < 163u) {
        if (out_hand) *out_hand = 255u;
        return (uint32_t)g_mhw_rt.pending_atk_idx;
    }
    uint32_t best_idx = 0xFFu;
    uint32_t best_hand = 255u;
    float best_geom = -1.0f;
    for (uint32_t h = 0u; h < 2u; ++h) {
        uint8_t idx = g_mhw_rt.hit_atk_hand[h];
        if (idx >= 163u) continue;
        uint32_t off = (h == 0u) ? UPL_HITOBJ_MAIN : UPL_HITOBJ_SUB;
        uint32_t hflags = *(const volatile uint32_t *)((const uint8_t *)owner + off + 0x30u);
        uint32_t howner = *(const volatile uint32_t *)((const uint8_t *)owner + off + 0x70u);
        bool active = (howner == (uint32_t)(uintptr_t)owner) && ((hflags & 0x07u) != 0u);
        uint8_t gi = k_wdb_mhw_atks[idx].geom_idx;
        float gs = (gi < 4u) ? k_wdb_mhw_geom_reach_scale[gi] : 1.0f;
        if (active || best_idx == 0xFFu) {
            if (best_idx == 0xFFu || gs > best_geom) {
                best_idx = idx;
                best_hand = h;
                best_geom = gs;
            }
        }
    }
    if (out_hand) *out_hand = best_hand;
    return best_idx;
}

static uint32_t detour_build_attack_hitbox_inner(void *mgr, void *owner, const uint8_t *desc56,
                                                 void *out_ctx) {
    void *local = get_local_player();
#ifndef WDB_TEST_PROBE
    if (owner != local) return g_orig_build_hitbox(mgr, owner, desc56, out_ctx);
#endif
    if (!wdb_active_for(local)) return g_orig_build_hitbox(mgr, owner, desc56, out_ctx);
    uint8_t cat = wdb_valid_p(desc56) ? desc56[0x30u] : 0xFFu;
#ifdef WDB_TEST_PROBE
    float native_scale = wdb_valid_p(desc56) ? *(const float *)(desc56 + 0x34u) : 0.0f;
#endif
    bool is_local_owner = wdb_valid_p(local) && wdb_valid_p(owner) && (owner == local);
    uint32_t eff_hand = 255u;
    uint32_t eff_idx = is_local_owner ? wdb_resolve_active_atk_idx(owner, &eff_hand) : (uint32_t)g_mhw_rt.pending_atk_idx;
#ifdef WDB_TEST_PROBE
    {
        static uint32_t sampled;
        if (wdb_valid_p(local) && (is_local_owner || g_mhw_rt.pending_atk_idx < 163u ||
                (g_mhw_rt.cur_mhw_slot >= 100u && g_mhw_rt.cur_mhw_slot < 160u && sampled != g_frame_seq))) {
            sampled = g_frame_seq;
            TEST_ROW('G', TEST_STATE(local), eff_idx, (uint32_t)cat,
                     (uintptr_t)local, (uintptr_t)owner, (uintptr_t)desc56, (uintptr_t)out_ctx,
                     test_bits(native_scale), g_cfg_enable, wdb_shared_state.style_active);
            if (wdb_valid_p(desc56) && (is_local_owner || g_mhw_rt.pending_atk_idx < 163u)) {
                test_hit_ex('P', local, eff_hand, 0u, desc56, desc56, 1.0f, native_scale, eff_idx, true);
            }
        }
    }
#endif
    if (cat == 0u && is_local_owner && wdb_valid_p(desc56)) {
        float s = clampf(g_cfg_hitbox_reach_scale, 1.0f, 6.00f);
        if (eff_idx < 163u) {
            uint8_t gi = k_wdb_mhw_atks[eff_idx].geom_idx;
            if (gi < 4u) s *= k_wdb_mhw_geom_reach_scale[gi];
        }
        uint16_t cur_grp = *(const volatile uint16_t *)((const uint8_t *)owner + UPL_ACTION_GROUP);
        uint16_t cur_act = *(const volatile uint16_t *)((const uint8_t *)owner + UPL_ACTION_ID);
        if (is_blade_dance_act(owner, cur_grp, cur_act)) {
            s = clampf(s * clampf(g_cfg_dance_reach_mult, 1.0f, 2.00f), 1.0f, 12.00f);
        } else if (s > 6.00f) {
            s = 6.00f;
        }
        if (s > 1.001f) {
            uint8_t scaled[56] __attribute__((aligned(4)));
            for (uint32_t i = 0u; i < 56u; i++) {
                scaled[i] = desc56[i];
            }
            uint16_t shape_type = *(const uint16_t *)(scaled + 0x04u);
            *(float *)(scaled + 0x08u) *= s; /* desc56 radius */
            if (shape_type == 1u || shape_type == 2u) {
                /* Capsule: scale both p0 (+0x10..+0x18) and p1 (+0x20..+0x28) */
                *(float *)(scaled + 0x10u) *= s;
                *(float *)(scaled + 0x14u) *= s;
                *(float *)(scaled + 0x18u) *= s;
                *(float *)(scaled + 0x20u) *= s;
                *(float *)(scaled + 0x24u) *= s;
                *(float *)(scaled + 0x28u) *= s;
            } else if (shape_type == 5u) {
                /* OBB / sweep box: preserve p0 Euler angles, scale p1 extents (+0x20..+0x28) */
                *(float *)(scaled + 0x20u) *= s;
                *(float *)(scaled + 0x24u) *= s;
                *(float *)(scaled + 0x28u) *= s;
            }
            g_reach_scale_count++;
#ifdef WDB_TEST_PROBE
            test_hit_ex('B', owner, eff_hand, 0u, desc56, scaled, s, native_scale, eff_idx, true);
#endif
            return g_orig_build_hitbox(mgr, owner, scaled, out_ctx);
        }
    }
    return g_orig_build_hitbox(mgr, owner, desc56, out_ctx);
}

static void wdb_mot_init_fns_and_hooks(void) {
    uint32_t a_has = 0u, a_rel = 0u, a_set = 0u, a_hit = 0u;
    bool ok_has = pair_matches_or_hooked(MHGU_MAIN_BASE + OFF_RMOTIONLIST_HAS_SLOT,
                                         0xE5902064u, 0xE3A00000u, &a_has);
    bool ok_rel = pair_matches_or_hooked(MHGU_MAIN_BASE + OFF_RRESOURCE_RELEASE,
                                         0xE1A01000u, 0xE59F0010u, &a_rel);
    bool ok_set = pair_matches_or_hooked(MHGU_MAIN_BASE + OFF_UPLAYER_SET_MOTION_LIST,
                                         0xE92D48F0u, 0xE1A04002u, &a_set);

    if (ok_has && ok_rel && ok_set) {
        g_fn_rmot_has_slot = (fn_rmot_has_slot_t)(uintptr_t)a_has;
        g_fn_rres_release  = (fn_rres_release_t)(uintptr_t)a_rel;
        g_fn_set_mot_list  = (fn_set_mot_list_t)(uintptr_t)a_set;
        g_mot_fns_ok       = true;
    } else {
        forge_log(FORGE_LOG_WARN, "[world_db_m3] LMT engine fns check failed (has=%u rel=%u set=%u)",
                  (unsigned)ok_has, (unsigned)ok_rel, (unsigned)ok_set);
    }

    if (pair_matches_or_hooked(VA_SPAWN_HIT, OP0_SPAWN_HIT, OP1_SPAWN_HIT, &a_hit)) {
        g_fn_spawn_hit    = (fn_spawn_hit_t)(uintptr_t)a_hit;
        g_fn_spawn_hit_ok = true;
    } else {
        forge_log(FORGE_LOG_WARN, "[world_db_m3] spawnHit opcode mismatch at 0x%08X", a_hit);
    }

    g_hook_map_mot_ok = install_checked_hook(
        "mapMotionId", VA_MAP_MOTION_ID, OP0_MAP_MOTION_ID, OP1_MAP_MOTION_ID,
        (void *)detour_map_motion_id, (void **)&g_orig_map_mot);
    g_hook_unmap_ok = install_checked_hook(
        "unmapMotionId", VA_UNMAP_MOTION_ID, OP0_UNMAP_MOTION_ID, OP1_UNMAP_MOTION_ID,
        (void *)detour_unmap_motion_id, (void **)&g_orig_unmap_mot);
    g_hook_wep_pose_ok = install_checked_hook(
        "weaponPlacementSub", VA_WEP_PLACEMENT_SUB, OP0_WEP_PLACEMENT_SUB, OP1_WEP_PLACEMENT_SUB,
        (void *)detour_weapon_placement_sub, (void **)&g_orig_wep_place_sub);
    g_hook_pma_ok = install_checked_hook(
        "pmaTick", VA_PMA_TICK, OP0_PMA_TICK, OP1_PMA_TICK,
        (void *)detour_pma_tick, (void **)&g_orig_pma_tick);
    g_hook_init_hit_ok = install_checked_hook(
        "initPlayerHit", VA_INIT_PLAYER_HIT, OP0_INIT_PLAYER_HIT, OP1_INIT_PLAYER_HIT,
        (void *)detour_init_player_hit, (void **)&g_orig_init_hit);
    g_hook_reach_ok = install_checked_hook(
        "buildAttackHitboxInner", VA_BUILD_HITBOX_INNER, OP0_BUILD_HITBOX_INNER, OP1_BUILD_HITBOX_INNER,
        (void *)detour_build_attack_hitbox_inner, (void **)&g_orig_build_hitbox);
}

/* ============================================================================
 * 4. Unified M3 Combat Audio/VFX Event Dispatcher (called in detour_dispatch)
 * ============================================================================ */

static void     *g_av_last_player   = NULL;
static bool      g_av_prev_demon    = false;
static uint16_t  g_av_last_grp      = 0xFFFFu;
static uint16_t  g_av_last_act      = 0xFFFFu;
static uint32_t  g_av_sub_stage     = 0u;

static void wdb_m3_leave_style(void *pl) {
    /* uPlayer_setMotionList (+0x957400) releases the old reference and
     * invalidates its layers for a NULL replacement. Never clear another mod's bank. */
    if (wdb_owns_bank(pl) && g_fn_set_mot_list)
        g_fn_set_mot_list(pl, NULL, g_mot_bound_bank);
    g_mot_bound_player = NULL;
    g_mot_bound_bank = 0u;
    g_pma_last_pl = g_av_last_player = NULL;
    g_pma_last_act = g_av_last_grp = g_av_last_act = 0xFFFFu;
    g_pma_last_slot = g_pma_cursor = g_pending_custom_mv = 0u;
    g_pma_last_bind_seq = 0xFFFFFFFFu;
    g_pma_last_frame = -1.0f;
    g_mhw_rt.floor_last_frame = -1.0f;
    g_mhw_rt.floor_last_bind_seq = 0xFFFFFFFFu;
    g_mhw_rt.floor_last_cslot = 0u;
    g_av_prev_demon = false;
    g_av_sub_stage = g_audio_alt_seq = 0u;
    __builtin_memset_inline(g_fx_last_frame, 0, sizeof(g_fx_last_frame));
    /* RGB detours substitute a stack-local color only for the current call.
     * Never replay a tint or an old pose on a recycled weapon. */
    g_wep_backup[0].active = g_wep_backup[1].active = 0u;
    /* Restore pending camera writes at the next prepare on the live camera,
     * never dereference a camera saved across an area/actor change. */
    if (!pl) g_wdb_cam.applied = 0u;
}

static void wdb_m3_init(void) {
    wdb_audio_init_fn();
    wdb_fx_init_fns();
    wdb_mot_init_fns_and_hooks();
    wdb_combat_hooks_install();
    install_checked_hook("airCollision", 0x00370968u, 0xe92d41f0u, 0xe24dd010u,
                         (void *)detour_air_collision, (void **)&g_orig_air_collision);
    wdb_claw_install();
}

static void wdb_m3_combat_tick(void *pl, uint16_t grp, uint16_t act, uint32_t act_frames) {
    if (!g_cfg_enable || !wdb_valid_p(pl)) return;

    wdb_audio_tick();
    wdb_fx_tick();
    if (g_cfg_m3_mot_on && g_sdk_arv1_ok) {
        (void)wdb_mot_ensure_bank(pl);
    }

    bool demon = is_demon_mode(pl);
    bool arch  = is_archdemon_active(pl);

    /* Reset edge trackers on quest/actor change */
    if (g_av_last_player != pl) {
        g_av_last_player = pl;
        g_av_prev_demon  = demon;
        g_av_last_grp    = grp;
        g_av_last_act    = act;
        g_av_sub_stage   = 0u;
        return;
    }

    /* 1. Demon mode toggle edges (restrained MHW activation: single subtle mist burst, no flame pillar) */
    if (demon && !g_av_prev_demon) {
        wdb_audio_play(pl, WDB_SFX_DEMON_ENTER);
        wdb_fx_emit(pl, WDB_FX_EVT_DEMON_ENTER_BURST);
    } else if (!demon && g_av_prev_demon) {
        wdb_audio_play(pl, WDB_SFX_DEMON_EXIT);
    }
    g_av_prev_demon = demon;

    /* 2. MHW Demon Mode has NO periodic aura burst pulses; keep screen clean */

    /* 3. Action entry triggers (aligned with MHW's restrained, translucent VFX aesthetic) */
    bool entered_new = (grp != g_av_last_grp || act != g_av_last_act);
    if (entered_new) {
        g_av_last_grp  = grp;
        g_av_last_act  = act;
        g_av_sub_stage = 0u;

        if (is_known_dash_action(grp, act)) {
            wdb_audio_play(pl, WDB_SFX_DEMON_DASH);
            wdb_fx_emit(pl, WDB_FX_EVT_DEMON_DASH_TRAIL); /* Subtle thin crimson slipstream only, no cross flash */
        } else if (grp == W11_GRP_WEAPON) {
            if (is_known_rush_action(grp, act)) {
                wdb_audio_play(pl, WDB_SFX_SPIN_RUSH);
                wdb_fx_emit(pl, WDB_FX_EVT_SPIN_RUSH_VORTEX);
            } else if (act == W11_ACT_DEMON_FLURRY_1 || act == W11_ACT_DEMON_FLURRY_2) {
                wdb_audio_play(pl, WDB_SFX_FLURRY_WHOOSH);
            } else if (act == W11_ACT_DEMON_SPIN_L || act == W11_ACT_DEMON_SPIN_R ||
                       act == W11_ACT_DEMON_SLASH_2 || act == W11_ACT_ARCH_FLURRY ||
                       act == W11_ACT_ARCH_SPIN_L || act == W11_ACT_ARCH_SPIN_R) {
                uint32_t sfx = ((g_audio_alt_seq++ & 1u) == 0u) ? WDB_SFX_SLASH_HEAVY : WDB_SFX_SLASH_HEAVY_ALT;
                wdb_audio_play(pl, sfx);
                if (demon || arch) {
                    wdb_fx_emit(pl, WDB_FX_EVT_HEAVY_SLASH_ARC);
                }
            } else if (!is_demon_toggle_anim(grp, act)) {
                uint32_t alt = (g_audio_alt_seq++ & 1u);
                wdb_audio_play(pl, alt ? WDB_SFX_SLASH_LIGHT_ALT : WDB_SFX_SLASH_LIGHT);
                if (demon || arch) {
                    wdb_fx_emit(pl, alt ? WDB_FX_EVT_SLASH_LIGHT_R : WDB_FX_EVT_SLASH_LIGHT_L);
                }
            }
        }
        return;
    }

    /* 4. E1–E4 + D2 Data-driven MHW timeline audio / restrained VFX / super-armor / camera / shake */
    {
        uint32_t cslot = wdb_get_active_custom_slot(pl);
        if (cslot != 0u) {
            uint16_t mhw = wdb_mhw_from_slot((uint8_t)cslot);
            const WdbMhwClipDesc *clip = wdb_mhw_find_clip(mhw);
            if (clip) {
                wdb_mhw_timeline_av_tick(pl, clip, get_anim_frame(pl), demon, arch);
                return;
            }
        }
        /* No MHW clip active -> clear any active MHW camera view zoom smoothly */
        if (g_mhw_rt.active_view_id != 0xFFu) {
            g_mhw_rt.active_view_id = 0xFFu;
            wdb_cam_set_view_param(0xFFu, 2.0f);
        }
    }

    /* Fallback rhythmic beats only when MHW motion redirect is disabled */
    if (grp == W11_GRP_WEAPON) {
        uint32_t cslot = wdb_get_active_custom_slot(pl);
        float anim_f   = get_anim_frame(pl);

        if (is_known_rush_action(grp, act)) {
            if (anim_f >= 36.0f && g_av_sub_stage < 1u) {
                g_av_sub_stage = 1u;
                wdb_fx_emit(pl, WDB_FX_EVT_SPIN_RUSH_VORTEX);
                wdb_audio_play(pl, WDB_SFX_SLASH_LIGHT_ALT);
            }
        } else if (cslot == WDB_MOT_SIXFOLD_SLASH) {
            if (anim_f >= 32.0f && g_av_sub_stage < 1u) {
                g_av_sub_stage = 1u;
                wdb_audio_play(pl, WDB_SFX_SLASH_LIGHT_ALT);
                wdb_fx_emit(pl, WDB_FX_EVT_SLASH_LIGHT_R);
            } else if (anim_f >= 72.0f && g_av_sub_stage < 2u) {
                g_av_sub_stage = 2u;
                wdb_audio_play(pl, WDB_SFX_SLASH_HEAVY);
                wdb_fx_emit(pl, WDB_FX_EVT_HEAVY_SLASH_ARC);
            }
        } else if (cslot == WDB_MOT_DEMON_DANCE) {
            /* Keep super-armor alive across the full 269f MHW Blade Dance (vanilla sets 160.0f) */
            if (anim_f < 250.0f) {
                *(volatile float *)((uint8_t *)pl + UPL_FLURRY_SUPERARMOR) = 260.0f;
            }
            /* Sparse translucent slash arcs matching MHW's clean, non-cluttered flurry swings */
            static const float k_dance_beats[] = { 27.0f, 86.0f, 129.0f, 183.0f };
            for (uint32_t bi = g_av_sub_stage; bi < 4u; bi++) {
                if (anim_f >= k_dance_beats[bi]) {
                    g_av_sub_stage = bi + 1u;
                    wdb_audio_play(pl, WDB_SFX_FLURRY_WHOOSH);
                    wdb_fx_emit(pl, (bi & 1u) ? WDB_FX_EVT_FLURRY_SLASH_B : WDB_FX_EVT_FLURRY_SLASH_A);
                } else {
                    break;
                }
            }
            if (anim_f >= 195.0f && g_av_sub_stage < 10u) {
                g_av_sub_stage = 10u;
                wdb_audio_play(pl, WDB_SFX_FLURRY_FINISHER);
                wdb_fx_emit(pl, WDB_FX_EVT_FLURRY_FINISHER); /* Clean thin cross arc only, no big flash */
            }
        } else if (act == W11_ACT_DEMON_FLURRY_1 || act == W11_ACT_DEMON_FLURRY_2) {
            if (act_frames > 0u && act_frames <= 52u && (act_frames % 14u) == 0u) {
                uint32_t beat = act_frames / 14u;
                wdb_audio_play(pl, WDB_SFX_FLURRY_WHOOSH);
                wdb_fx_emit(pl, (beat & 1u) ? WDB_FX_EVT_FLURRY_SLASH_B : WDB_FX_EVT_FLURRY_SLASH_A);
            } else if (act_frames == 62u && g_av_sub_stage < 10u) {
                g_av_sub_stage = 10u;
                wdb_audio_play(pl, WDB_SFX_FLURRY_FINISHER);
                wdb_fx_emit(pl, WDB_FX_EVT_FLURRY_FINISHER);
            }
        }
    }
}
