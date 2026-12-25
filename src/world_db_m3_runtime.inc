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

#define VA_BUILD_HITBOX         0x0036B9C0u /* aapcs-vfp u32(r0, owner, desc44, out_ctx, cat_sp0, scale_s0) */
#define OP0_BUILD_HITBOX        0xE92D4C10u
#define OP1_BUILD_HITBOX        0xE28DB008u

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
        if (owner && owner == get_local_player() && wdb_shared_state.style_active) {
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
        if (owner && owner == get_local_player() && wdb_shared_state.style_active) {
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
    g_mot_bound_player = NULL;
    g_mot_bound_bank   = 0u;
    wdb_mot_try_load_lmt();
    if (wdb_valid_p(uplayer)) {
        (void)wdb_mot_ensure_bank(uplayer);
    }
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

static uint32_t wdb_pick_retargeted_slot(void *pl, uint32_t dec_motion) {
    bool demon = is_demon_mode(pl);
    bool arch  = is_archdemon_active(pl);

    switch (dec_motion) {
    case W11_DEC_MOT_RUN:
        return demon ? (uint32_t)WDB_MOT_DEMON_RUN_LOOP : 0u;
    case W11_DEC_MOT_DEMON_IDLE:
        return demon ? (uint32_t)WDB_MOT_DEMON_IDLE_LOOP : 0u;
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

static uint32_t wdb_slot_to_vanilla_dec(uint32_t slot) {
    switch (slot) {
    case WDB_MOT_DEMON_RUN_LOOP:        return W11_DEC_MOT_RUN;
    case WDB_MOT_DEMON_DASH_FWD:        return W11_DEC_MOT_DASH_F;
    case WDB_MOT_DEMON_DASH_LEFT:       return W11_DEC_MOT_DASH_L;
    case WDB_MOT_DEMON_DASH_RIGHT:      return W11_DEC_MOT_DASH_R;
    case WDB_MOT_DEMON_FLURRY_RUSH:     return W11_DEC_MOT_SPIN_RUSH;
    case WDB_MOT_ARCHDEMON_FLURRY_RUSH: return W11_DEC_MOT_SPIN_RUSH;
    case WDB_MOT_DEMON_DANCE:           return W11_DEC_MOT_DANCE;
    case WDB_MOT_DEMON_IDLE_LOOP:       return W11_DEC_MOT_DEMON_IDLE;
    case WDB_MOT_DEMON_ENTER:           return W11_DEC_MOT_DEMON_ON;
    case WDB_MOT_DEMON_EXIT:            return W11_DEC_MOT_DEMON_OFF;
    case WDB_MOT_DEMON_FANGS:           return W11_DEC_MOT_DEMON_X1;
    case WDB_MOT_TWOFOLD_SLASH:         return W11_DEC_MOT_DEMON_X2;
    case WDB_MOT_SIXFOLD_SLASH:         return W11_DEC_MOT_DEMON_X2;
    default:                            return 0u;
    }
}

static uint32_t wdb_get_active_custom_slot(const void *pl) {
    if (!wdb_valid_p(pl) || g_mot_bound_bank < UPL_LMT_CUSTOM_BANK_MIN) return 0u;
    uint16_t packed = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_CUR_MOTION_ID);
    if (((uint32_t)(packed >> 8) & 0x0Fu) != g_mot_bound_bank) return 0u;
    uint32_t slot = (uint32_t)(packed & 0xFFu);
    return (slot < (uint32_t)WDB_MOT_COUNT) ? slot : 0u;
}

static uint32_t detour_map_motion_id(void *pl, uint32_t dec_motion) {
    if (g_cfg_enable && g_cfg_m3_mot_on &&
        dec_motion >= 5000u && dec_motion < 5256u &&
        wdb_valid_p(pl) && pl == get_local_player() &&
        wdb_shared_state.style_active) {
        uint32_t slot = wdb_pick_retargeted_slot(pl, dec_motion);
        if (slot != 0u && wdb_mot_ensure_bank(pl) && g_fn_rmot_has_slot(g_mot_lmt_res, slot)) {
            g_mot_remap_count++;
            return (uint32_t)wdb_make_motion_id(g_mot_bound_bank, slot);
        }
    }
    return g_orig_map_mot(pl, dec_motion);
}

static uint32_t detour_unmap_motion_id(void *pl, uint32_t packed_motion) {
    if (g_mot_bound_bank >= UPL_LMT_CUSTOM_BANK_MIN &&
        wdb_valid_p(pl) && pl == g_mot_bound_player &&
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
typedef uint32_t (*fn_build_hitbox_t)(void *unused_mgr, void *owner, const uint8_t *desc44,
                                      void *out_ctx, uint32_t cat_sp0, float scale_s0)
    __attribute__((pcs("aapcs-vfp")));

typedef struct WdbWeaponBackup {
    uint8_t  active;
    uint32_t object;
    uint32_t owner;
    uint32_t quat_u32[4];
    uint32_t cache_u32;
} WdbWeaponBackup;

static WdbWeaponBackup    g_wep_backup[2];
static fn_wep_place_sub_t g_orig_wep_place_sub = NULL;
static bool               g_hook_wep_pose_ok   = false;
static uint32_t           g_wep_pose_count     = 0u;

static fn_pma_tick_t      g_orig_pma_tick      = NULL;
static fn_spawn_hit_t     g_fn_spawn_hit       = NULL;
static bool               g_hook_pma_ok        = false;
static bool               g_fn_spawn_hit_ok    = false;
static uint32_t           g_custom_hit_count   = 0u;

static void              *g_pma_last_pl        = NULL;
static uint32_t           g_pma_last_slot      = 0u;
static uint16_t           g_pma_last_act       = 0xFFFFu;
static uint32_t           g_pma_cursor         = 0u;
static float              g_pma_last_frame     = -1.0f;

static fn_build_hitbox_t  g_orig_build_hitbox  = NULL;
static bool               g_hook_reach_ok      = false;
static uint32_t           g_reach_scale_count  = 0u;

/* Exact MHW ch[0] hit frames mapped to verified MHGU w11 HDP indices & L/R collider slots */
typedef struct WdbCustomHitEvent {
    float    frame;
    uint8_t  slot_idx; /* collider slot 0 or 1 */
    int16_t  hdp_idx;  /* pl_we11_hitdata index (carries MV, dur, hts_grp L=0/R=1) */
    uint8_t  atk_type; /* 7=slash, 8=heavy/finisher */
} WdbCustomHitEvent;

/* MHW[123] Demon Fangs (70f): ch[0] f13..20 R (1 hit, MV 10) */
static const WdbCustomHitEvent k_wdb_hits_fangs[] = {
    {  13.0f, 0u,   4, 7u }
};

/* MHW[114] Twofold Demon Slash (74f): ch[0] f10..14 R + f18..23 L (2 hits, MV 10+13) */
static const WdbCustomHitEvent k_wdb_hits_twofold[] = {
    {  10.0f, 0u,   4, 7u },
    {  18.0f, 1u,   5, 7u }
};

/* MHW[129] Sixfold Demon Slash (163f): ch[0] 6 hits (L, R, R, L, L+R finisher; MV 8+4+8+4+12+12) */
static const WdbCustomHitEvent k_wdb_hits_sixfold[] = {
    {   8.0f, 0u,  32, 7u },
    {  15.0f, 1u,  31, 7u },
    {  32.0f, 0u,  34, 7u },
    {  39.0f, 1u,  33, 7u },
    {  75.0f, 0u,  35, 8u },
    {  75.0f, 1u,  36, 8u }
};

/* MHW[111] New Demon Blade Dance (269f): all 11 ch[0] waves (17 hits, f27..f204, total MV=120) */
static const WdbCustomHitEvent k_wdb_hits_dance[] = {
    {  27.0f, 0u,   5, 7u }, /* Wave 1 (f27..33 L+R cross opener) */
    {  27.0f, 1u,   6, 7u },
    {  68.0f, 0u,  22, 7u }, /* Wave 2 (f68..77 L+R) */
    {  68.0f, 1u,  23, 7u },
    {  86.0f, 0u,  22, 7u }, /* Wave 3 (f86..95 L+R) */
    {  86.0f, 1u,  23, 7u },
    { 109.0f, 0u,  23, 7u }, /* Wave 4 (f109..116 R) */
    { 122.0f, 1u,  22, 7u }, /* Wave 5 (f122..127 L) */
    { 129.0f, 0u,  23, 7u }, /* Wave 6 (f129..134 R) */
    { 134.0f, 1u,  22, 7u }, /* Wave 7 (f134..140 L+R) */
    { 134.0f, 0u,  23, 7u },
    { 143.0f, 1u,  22, 7u }, /* Wave 8 (f143..148 L) */
    { 152.0f, 0u, 113, 7u }, /* Wave 9 (f152..160 R) */
    { 183.0f, 0u,  32, 7u }, /* Wave 10 (f183..195 L->R) */
    { 186.0f, 1u,  34, 7u },
    { 195.0f, 0u,  13, 8u }, /* Wave 11 (f195..212 L+R heavy finisher) */
    { 204.0f, 1u,  14, 8u }
};

/* Hook: Restore native weapon quat before 0x3078B8, then apply exact MHW bone 30/47 grip delta */
static uint32_t detour_weapon_placement_sub(void *weapon, uint32_t owner, uint32_t role, uint32_t flags) {
    uint32_t ix = (role == 17u) ? 1u : 0u;
    if ((role == 16u || role == 17u) && g_wep_backup[ix].active &&
        g_wep_backup[ix].object == (uint32_t)(uintptr_t)weapon &&
        g_wep_backup[ix].owner == owner) {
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
    if (!wdb_valid_p(pl) || pl != get_local_player() || !wdb_shared_state.style_active) {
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

    volatile uint32_t *q_u32 = (volatile uint32_t *)((uint8_t *)weapon + 0x50u);
    g_wep_backup[ix].object      = (uint32_t)(uintptr_t)weapon;
    g_wep_backup[ix].owner       = owner;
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

    volatile float *q_f = (volatile float *)((uint8_t *)weapon + 0x50u);
    q_f[0] = q_new[0];
    q_f[1] = q_new[1];
    q_f[2] = q_new[2];
    q_f[3] = q_new[3];
    *(volatile uint32_t *)((uint8_t *)weapon + 0x1408u) = 0u;
    g_wep_pose_count++;
    return ret;
}

/* Hook: Drive exact MHW hit frames on custom MHW attack motions (X1/X2/X3 & 269f Blade Dance) */
static uint32_t detour_pma_tick(void *pl, uint32_t notify_mask) {
    if (g_cfg_enable && g_cfg_m3_mot_on && g_fn_spawn_hit_ok &&
        wdb_valid_p(pl) && pl == get_local_player() && wdb_shared_state.style_active) {
        uint32_t slot = wdb_get_active_custom_slot(pl);
        const WdbCustomHitEvent *tbl = NULL;
        uint32_t count = 0u;
        if (slot == WDB_MOT_DEMON_FANGS) {
            tbl   = k_wdb_hits_fangs;
            count = (uint32_t)(sizeof(k_wdb_hits_fangs) / sizeof(k_wdb_hits_fangs[0]));
        } else if (slot == WDB_MOT_TWOFOLD_SLASH) {
            tbl   = k_wdb_hits_twofold;
            count = (uint32_t)(sizeof(k_wdb_hits_twofold) / sizeof(k_wdb_hits_twofold[0]));
        } else if (slot == WDB_MOT_SIXFOLD_SLASH) {
            tbl   = k_wdb_hits_sixfold;
            count = (uint32_t)(sizeof(k_wdb_hits_sixfold) / sizeof(k_wdb_hits_sixfold[0]));
        } else if (slot == WDB_MOT_DEMON_DANCE) {
            tbl   = k_wdb_hits_dance;
            count = (uint32_t)(sizeof(k_wdb_hits_dance) / sizeof(k_wdb_hits_dance[0]));
        }

        if (tbl && count > 0u) {
            uint16_t act = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_ACTION_ID);
            float anim_f = get_anim_frame(pl);
            if (pl != g_pma_last_pl || slot != g_pma_last_slot || act != g_pma_last_act ||
                (anim_f + 2.0f) < g_pma_last_frame) {
                g_pma_last_pl    = pl;
                g_pma_last_slot  = slot;
                g_pma_last_act   = act;
                g_pma_cursor     = 0u;
            }
            g_pma_last_frame = anim_f;

            uint32_t triggered = 0u;
            while (g_pma_cursor < count && anim_f >= tbl[g_pma_cursor].frame) {
                const WdbCustomHitEvent *ev = &tbl[g_pma_cursor];
                g_fn_spawn_hit(pl, (uint32_t)ev->slot_idx, (int32_t)ev->hdp_idx, (uint32_t)ev->atk_type);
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
    return g_orig_pma_tick(pl, notify_mask);
}

/* Hook: Scale local World DB player attack hitbox radius & reach (p0/p1) by g_cfg_hitbox_reach_scale */
__attribute__((pcs("aapcs-vfp")))
static uint32_t detour_build_attack_hitbox(void *unused_mgr, void *owner, const uint8_t *desc44,
                                           void *out_ctx, uint32_t cat_sp0, float scale_s0) {
    if (g_cfg_enable && g_cfg_hitbox_reach_scale > 1.001f &&
        (cat_sp0 & 0xFFu) == 1u &&
        wdb_valid_p(owner) && owner == get_local_player() &&
        wdb_shared_state.style_active && wdb_valid_p(desc44)) {
        uint8_t scaled[44] __attribute__((aligned(4)));
        for (uint32_t i = 0u; i < 44u; i++) {
            scaled[i] = desc44[i];
        }
        float s = clampf(g_cfg_hitbox_reach_scale, 1.0f, 1.60f);
        uint16_t shape_type = *(const uint16_t *)(scaled + 0x04u);
        *(float *)(scaled + 0x10u) *= s; /* radius */
        if (shape_type == 1u || shape_type == 2u) {
            /* Capsule: scale both p0 (+0x14..+0x1C) and p1 (+0x20..+0x28) */
            *(float *)(scaled + 0x14u) *= s;
            *(float *)(scaled + 0x18u) *= s;
            *(float *)(scaled + 0x1Cu) *= s;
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
        return g_orig_build_hitbox(unused_mgr, owner, scaled, out_ctx, cat_sp0, scale_s0);
    }
    return g_orig_build_hitbox(unused_mgr, owner, desc44, out_ctx, cat_sp0, scale_s0);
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
    g_hook_reach_ok = install_checked_hook(
        "buildAttackHitbox", VA_BUILD_HITBOX, OP0_BUILD_HITBOX, OP1_BUILD_HITBOX,
        (void *)detour_build_attack_hitbox, (void **)&g_orig_build_hitbox);
}

/* ============================================================================
 * 4. Unified M3 Combat Audio/VFX Event Dispatcher (called in detour_dispatch)
 * ============================================================================ */

static void     *g_av_last_player   = NULL;
static bool      g_av_prev_demon    = false;
static uint16_t  g_av_last_grp      = 0xFFFFu;
static uint16_t  g_av_last_act      = 0xFFFFu;
static uint32_t  g_av_aura_cd       = 0u;
static uint32_t  g_av_sub_stage     = 0u;

static void wdb_m3_init(void) {
    wdb_audio_init_fn();
    wdb_fx_init_fns();
    wdb_mot_init_fns_and_hooks();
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
        g_av_aura_cd     = 0u;
        g_av_sub_stage   = 0u;
        return;
    }

    /* 1. Demon mode toggle edges (works for both vanilla and quick-toggle) */
    if (demon && !g_av_prev_demon) {
        wdb_audio_play(pl, WDB_SFX_DEMON_ENTER);
        wdb_fx_emit(pl, WDB_FX_EVT_DEMON_ENTER_BURST);
        wdb_fx_emit(pl, WDB_FX_EVT_DEMON_ENTER_FLAME);
        g_av_aura_cd = 24u;
    } else if (!demon && g_av_prev_demon) {
        wdb_audio_play(pl, WDB_SFX_DEMON_EXIT);
    }
    g_av_prev_demon = demon;

    /* 2. Periodic Demon Red-Black Aura Pulse while weapon is drawn */
    if (demon && is_weapon_drawn(pl)) {
        if (g_av_aura_cd == 0u) {
            wdb_fx_emit(pl, WDB_FX_EVT_DEMON_AURA_PULSE);
            g_av_aura_cd = 24u;
        } else {
            g_av_aura_cd--;
        }
    } else {
        g_av_aura_cd = 0u;
    }

    /* 3. Action entry triggers */
    bool entered_new = (grp != g_av_last_grp || act != g_av_last_act);
    if (entered_new) {
        g_av_last_grp  = grp;
        g_av_last_act  = act;
        g_av_sub_stage = 0u;

        if (is_known_dash_action(grp, act)) {
            wdb_audio_play(pl, WDB_SFX_DEMON_DASH);
            wdb_fx_emit(pl, WDB_FX_EVT_DEMON_DASH_FLASH);
            wdb_fx_emit(pl, WDB_FX_EVT_DEMON_DASH_TRAIL);
        } else if (grp == W11_GRP_WEAPON) {
            if (is_known_rush_action(grp, act)) {
                wdb_audio_play(pl, WDB_SFX_SPIN_RUSH);
                wdb_fx_emit(pl, WDB_FX_EVT_SPIN_RUSH_VORTEX);
                wdb_fx_emit(pl, WDB_FX_EVT_SPIN_RUSH_SPARKS);
            } else if (act == W11_ACT_DEMON_FLURRY_1 || act == W11_ACT_DEMON_FLURRY_2) {
                wdb_audio_play(pl, WDB_SFX_FLURRY_WHOOSH);
                wdb_fx_emit(pl, WDB_FX_EVT_FLURRY_SLASH_A);
            } else if (act == W11_ACT_DEMON_SPIN_L || act == W11_ACT_DEMON_SPIN_R ||
                       act == W11_ACT_DEMON_SLASH_2 || act == W11_ACT_ARCH_FLURRY ||
                       act == W11_ACT_ARCH_SPIN_L || act == W11_ACT_ARCH_SPIN_R) {
                uint32_t sfx = ((g_audio_alt_seq++ & 1u) == 0u) ? WDB_SFX_SLASH_HEAVY : WDB_SFX_SLASH_HEAVY_ALT;
                wdb_audio_play(pl, sfx);
                if (demon || arch) {
                    wdb_fx_emit(pl, WDB_FX_EVT_HEAVY_SLASH_ARC);
                    wdb_fx_emit(pl, WDB_FX_EVT_SLASH_CROSS_RING);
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

    /* 4. Mid-action rhythmic beats & 269f Blade Dance super-armor / finisher sync */
    if (grp == W11_GRP_WEAPON) {
        uint32_t cslot = wdb_get_active_custom_slot(pl);
        float anim_f   = get_anim_frame(pl);

        if (is_known_rush_action(grp, act)) {
            if (act_frames == 10u && g_av_sub_stage < 1u) {
                g_av_sub_stage = 1u;
                wdb_fx_emit(pl, WDB_FX_EVT_SPIN_RUSH_SPARKS);
            } else if (act_frames == 22u && g_av_sub_stage < 2u) {
                g_av_sub_stage = 2u;
                wdb_fx_emit(pl, WDB_FX_EVT_SPIN_RUSH_VORTEX);
                wdb_audio_play(pl, WDB_SFX_SLASH_LIGHT_ALT);
            }
        } else if (cslot == WDB_MOT_SIXFOLD_SLASH) {
            if (anim_f >= 32.0f && g_av_sub_stage < 1u) {
                g_av_sub_stage = 1u;
                wdb_audio_play(pl, WDB_SFX_SLASH_LIGHT_ALT);
                wdb_fx_emit(pl, WDB_FX_EVT_SLASH_LIGHT_R);
            } else if (anim_f >= 75.0f && g_av_sub_stage < 2u) {
                g_av_sub_stage = 2u;
                wdb_audio_play(pl, WDB_SFX_SLASH_HEAVY);
                wdb_fx_emit(pl, WDB_FX_EVT_HEAVY_SLASH_ARC);
                wdb_fx_emit(pl, WDB_FX_EVT_SLASH_CROSS_RING);
            }
        } else if (cslot == WDB_MOT_DEMON_DANCE) {
            /* Keep super-armor alive across the full 269f MHW Blade Dance (vanilla sets 160.0f) */
            if (anim_f < 250.0f) {
                *(volatile float *)((uint8_t *)pl + UPL_FLURRY_SUPERARMOR) = 260.0f;
            }
            static const float k_dance_beats[] = { 27.0f, 68.0f, 86.0f, 109.0f, 122.0f, 134.0f, 152.0f, 183.0f };
            for (uint32_t bi = g_av_sub_stage; bi < 8u; bi++) {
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
                wdb_fx_emit(pl, WDB_FX_EVT_FLURRY_FINISHER);
                wdb_fx_emit(pl, WDB_FX_EVT_HEAVY_FINISHER_FLASH);
            }
        } else if (act == W11_ACT_DEMON_FLURRY_1 || act == W11_ACT_DEMON_FLURRY_2) {
            if (act_frames > 0u && act_frames <= 54u && (act_frames % 8u) == 0u) {
                uint32_t beat = act_frames / 8u;
                wdb_audio_play(pl, WDB_SFX_FLURRY_WHOOSH);
                wdb_fx_emit(pl, (beat & 1u) ? WDB_FX_EVT_FLURRY_SLASH_B : WDB_FX_EVT_FLURRY_SLASH_A);
            } else if (act_frames == 62u && g_av_sub_stage < 10u) {
                g_av_sub_stage = 10u;
                wdb_audio_play(pl, WDB_SFX_FLURRY_FINISHER);
                wdb_fx_emit(pl, WDB_FX_EVT_FLURRY_FINISHER);
                wdb_fx_emit(pl, WDB_FX_EVT_HEAVY_FINISHER_FLASH);
            }
        }
    }
}
