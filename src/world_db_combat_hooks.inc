/*
 * ============================================================================
 * MHGU World-Style Dual Blades — MHW Engine Hooks (B2, C1-C3, D2, E1-E4)
 *
 * Empirically verified MHGU 1.4.0 hooks (matching MHGU-WORLD-STYLE-LONG-SWORD):
 *   - vt[0xC4] (OFF 0x002A1D8C, aapcs-vfp): MBD blend & start frame binding (B2)
 *   - update_floor (OFF 0x002E846C):        mMotionTransRateZ/X root scaling (B2)
 *   - world_contact_stop (OFF 0x0016DB68):  Exact wp02.col Hitstop +0x27AC/B0 & shake (C2/E3)
 *   - camera_prepare (OFF 0x0001D18C) &
 *     camera_finish  (OFF 0x0001C4AC):      wp02_setting.cms FOV/offset & wp02_shake.csk (E3/E4)
 *
 * Included by src/world_db_m3_runtime.inc.
 * ============================================================================
 */

/* Verified MHGU 1.4.0 offsets relative to main_text (VA = MHGU_MAIN_BASE + OFF) */
#define OFF_WDB_SET_MOTION_SPEED 0x0053A0F8u /* uCharacter::setMotionSpeed(actor, speed_s0) */
#define OFF_WDB_SET_MOTION       0x0053A1DCu /* uCharacter::setMotion (target of w11_vt[0xC4] b-thunk, aapcs-vfp) */
#define OFF_WDB_PRE_FLOOR        0x002E9720u /* uPlayer pre-floor helper (sole caller 0x0049C204, immune to updateFloor mid-hooks) */
#define OFF_WDB_UPDATE_FLOOR     0x002E846Cu /* floor solver pre-collision */
#define OFF_WDB_CONTACT_STOP     0x0016DB68u /* hit contact hitstop writer (+0x27AC/+0x27B0) */
#define OFF_WDB_CAMERA_PREPARE   0x0001D18Cu /* uQuestCamera prepare pass */
#define OFF_WDB_CAMERA_FINISH    0x0001C4ACu /* uQuestCamera finish pass */

#define VA_WDB_SET_MOTION_SPEED  (MHGU_MAIN_BASE + OFF_WDB_SET_MOTION_SPEED)
#define OP0_WDB_SET_MOTION_SPEED 0xEEB50AC0u
#define OP1_WDB_SET_MOTION_SPEED 0xE300150Cu

#define VA_WDB_SET_MOTION        (MHGU_MAIN_BASE + OFF_WDB_SET_MOTION)
#define OP0_WDB_SET_MOTION       0xE92D4BF0u
#define OP1_WDB_SET_MOTION       0xE28DB018u

#define VA_WDB_PRE_FLOOR         (MHGU_MAIN_BASE + OFF_WDB_PRE_FLOOR)
#define OP0_WDB_PRE_FLOOR        0xE92D4830u
#define OP1_WDB_PRE_FLOOR        0xED2D8B0Au

#define VA_WDB_UPDATE_FLOOR      (MHGU_MAIN_BASE + OFF_WDB_UPDATE_FLOOR)
#define OP0_WDB_UPDATE_FLOOR     0xE92D4DF0u
#define OP1_WDB_UPDATE_FLOOR     0xE28DB018u

#define VA_WDB_CONTACT_STOP      (MHGU_MAIN_BASE + OFF_WDB_CONTACT_STOP)
#define OP0_WDB_CONTACT_STOP     0xE92D4830u
#define OP1_WDB_CONTACT_STOP     0xED2D8B02u

#define VA_WDB_CAMERA_PREPARE    (MHGU_MAIN_BASE + OFF_WDB_CAMERA_PREPARE)
#define OP0_WDB_CAMERA_PREPARE   0xE92D4010u
#define OP1_WDB_CAMERA_PREPARE   0xE1A04000u

#define VA_WDB_CAMERA_FINISH     (MHGU_MAIN_BASE + OFF_WDB_CAMERA_FINISH)
#define OP0_WDB_CAMERA_FINISH    0xE5901098u
#define OP1_WDB_CAMERA_FINISH    0xE3500000u

/* Verified uPlayer offsets for floor, hitstop & dual-blade attack objects */
#define UPL_AREA_ID              0x0013u /* uint8_t: current zone ID */
#define UPL_POS_X                0x0040u /* float */
#define UPL_POS_Y                0x0044u /* float */
#define UPL_POS_Z                0x0048u /* float */
#define UPL_BLEND_TIMER          0x04F4u /* float: active blend countdown */
#define UPL_PREV_POS_X           0x1000u /* float: native floor solver previous X */
#define UPL_PREV_POS_Z           0x1008u /* float: native floor solver previous Z */
#define UPL_BLEND_BASE_DUR       0x10F4u /* float: blend duration divisor (0x53A0F8) */
#define UPL_TRUE_HITSTOP_A       0x27ACu /* float: real hitstop timer A (60fps frames) */
#define UPL_TRUE_HITSTOP_B       0x27B0u /* float: real hitstop timer B (60fps frames) */
#define UPL_HITOBJ_MAIN          0x3020u /* Left / primary blade 0xB8 attack collider */
#define UPL_HITOBJ_SUB           0x30D8u /* Right / secondary blade 0xB8 attack collider */

/* Verified uQuestCamera offsets */
#define CAM_FOV                  0x003Cu /* float: FOV degrees (default 50.0f) */
#define CAM_EYE_X                0x0040u
#define CAM_EYE_Y                0x0044u
#define CAM_EYE_Z                0x0048u
#define CAM_TGT_X                0x0060u
#define CAM_TGT_Y                0x0064u
#define CAM_TGT_Z                0x0068u
#define CAM_OWNER_PL             0x085Cu /* uint32_t: uPlayer* */

typedef void      (*fn_wdb_set_motion_speed_t)(void *actor, float speed_s0)
    __attribute__((pcs("aapcs-vfp")));
typedef uintptr_t (*fn_wdb_play_layer_t)(void *pl, uint32_t layer, uint32_t motion_id,
                                         uint32_t flags, float blend, float start, float speed)
    __attribute__((pcs("aapcs-vfp")));
typedef void     (*fn_wdb_pre_floor_t)(void *pl);
typedef uint32_t (*fn_wdb_update_floor_t)(void *pl, uint32_t b, uint32_t c, uint32_t d);
typedef void     (*fn_wdb_contact_stop_t)(void *mgr, void *attack);
typedef void     (*fn_wdb_camera_fn_t)(void *camera);

static fn_wdb_set_motion_speed_t g_orig_set_motion_speed = NULL;
static fn_wdb_play_layer_t       g_orig_play_layer       = NULL;
static fn_wdb_pre_floor_t        g_orig_pre_floor        = NULL;
static fn_wdb_update_floor_t g_orig_update_floor  = NULL;
static fn_wdb_contact_stop_t g_orig_contact_stop  = NULL;
static fn_wdb_camera_fn_t    g_orig_cam_prepare   = NULL;
static fn_wdb_camera_fn_t    g_orig_cam_finish    = NULL;

static bool g_hook_play_layer_ok  = false;
static bool g_hook_floor_ok       = false;
static bool g_hook_contact_ok     = false;
static bool g_hook_cam_prep_ok    = false;
static bool g_hook_cam_fin_ok     = false;

/* Reuse wdb_sin_u16(uint16_t) already defined in world_db_m3_runtime.inc */

/* ============================================================================
 * 0. B1: Per-frame MHW Motion Speed Curve Hook on uCharacter::setMotionSpeed
 *    (VA 0x0073A0F8, aapcs-vfp: void(void *actor, float speed_s0))
 *    Preserves hitstop (speed_s0 <= 0.001f -> 0.0f) and uPlayer + 0x14B0.
 * ============================================================================ */
__attribute__((pcs("aapcs-vfp")))
static void detour_set_motion_speed(void *actor, float speed_s0) {
    if (g_cfg_enable && g_cfg_m3_mot_on &&
        wdb_active_for(actor) && speed_s0 > 0.001f) {
        uint16_t grp = *(const volatile uint16_t *)((const uint8_t *)actor + UPL_ACTION_GROUP);
        uint16_t act = *(const volatile uint16_t *)((const uint8_t *)actor + UPL_ACTION_ID);
        float target_speed = get_target_motion_speed(actor, grp, act);
        g_native_speed = speed_s0;
        speed_s0 *= target_speed;
        g_dbg_cur_speed = speed_s0;
        g_speed_override_active = speed_s0 != g_native_speed;
    }
    g_orig_set_motion_speed(actor, speed_s0);
}

/* ============================================================================
 * 1. B2: Single-Bind MBD Blend & Start-Frame Hook on uCharacter::setMotion
 *    (VA 0x0073A1DC, target of w11_vt[0xC4] 0x002A1D8C, aapcs-vfp)
 *    Adjusts (flags, blend, start, speed) IN-PLACE on the single native bind
 *    passing the ORIGINAL decimal motion_id (5xxx) so mapMotionId maps cleanly
 *    to Bank 8..15 ONCE with ZERO double-bind twitch and ZERO Bank-2 overwrite!
 * ============================================================================ */
__attribute__((pcs("aapcs-vfp")))
static uintptr_t detour_play_layer(void *pl, uint32_t layer, uint32_t motion_id,
                                   uint32_t flags, float blend, float start, float speed) {
    if (g_cfg_enable && g_cfg_world_mbd_on && g_cfg_m3_mot_on &&
        layer == 0u && motion_id >= 5000u && motion_id < 5256u &&
        wdb_active_for(pl)) {
        uint32_t slot = wdb_peek_retargeted_slot(pl, motion_id);
        if (slot != 0u) {
            uint16_t target_mhw = wdb_mhw_from_slot((uint8_t)slot);
            const WdbMhwClipDesc *clip = wdb_mhw_find_clip(target_mhw);
            if (clip) {
                /* When FSM dispatches a new action before Phase 0 setMotion runs, cur_mhw_slot has
                 * already advanced to target_mhw and prev_mhw_slot holds the true previous clip! */
                uint16_t prev_mhw = (g_mhw_rt.cur_mhw_slot == target_mhw)
                                    ? g_mhw_rt.prev_mhw_slot
                                    : g_mhw_rt.cur_mhw_slot;
                float prev_f = get_anim_frame(pl);
                float mbd_blend = 5.0f, mbd_start = 0.0f, mbd_spd = 1.0f;
                wdb_mhw_lookup_mbd(target_mhw, prev_mhw, prev_f, &mbd_blend, &mbd_start, &mbd_spd);

                /* Real MBD start_f is 0 on Default, non-zero only on specific combo links */
                if (start <= 0.01f && mbd_start > 0.0f && mbd_start < (float)clip->frame_count - 8.0f) {
                    start = mbd_start;
                }
                /* Verified MHGU 0x53A1DC quirk: positive blend adds +2f; flag 0x81 disables
                 * interpolation root drift (0x80) and keeps action frame clock ticking (0x01). */
                float eff_blend = (mbd_blend > 2.0f) ? clampf(mbd_blend - 2.0f, 0.0f, 10.0f) : 0.0f;
                if (eff_blend > 0.5f) {
                    flags |= 0x81u;
                    blend  = eff_blend;
                }
                float curve_spd = wdb_mhw_eval_speed(clip, start) * clampf(g_cfg_motion_speed_mult, 0.80f, 1.30f);
                speed = clampf(curve_spd * mbd_spd, 0.50f, 4.50f);
                g_mhw_rt.mbd_blend_count++;
            }
        }
    }
    return g_orig_play_layer(pl, layer, motion_id, flags, blend, start, speed);
}

/* ============================================================================
 * 2. B2: Dynamic mMotionTransRateZ/X Root-Motion Scaling
 *    Primary hook:  preFloor (OFF 0x002E9720, sole caller 0x0049C204 right before
 *                   updateFloor; immune to mid-function interpreter hooks in
 *                   updateFloor installed by de_serpents / mh4u_de).
 *    Fallback hook: updateFloor (OFF 0x002E846C); per-frame dedup guarantees
 *                   exact single-application even when both hooks fire.
 * ============================================================================ */
static void wdb_apply_motion_trans_scale(void *pl) {
    if (wdb_pos_lock_active(pl)) return;
    if (!g_cfg_enable || !g_cfg_m3_mot_on || !wdb_active_for(pl)) return;

    uint32_t cslot = wdb_get_active_custom_slot(pl);
    if (cslot == 0u) return;

    uint16_t mhw = wdb_mhw_from_slot((uint8_t)cslot);
    const WdbMhwClipDesc *clip = wdb_mhw_find_clip(mhw);
    bool is_demon_dash = (mhw == 20u || mhw == 21u || mhw == 22u || mhw == 39u);
    if (!clip || (!g_cfg_world_trans_on && !is_demon_dash)) return;

    float anim_f = get_anim_frame(pl);
    float min_f = is_demon_dash ? 0.0f : 0.5f;
    bool new_clip = (g_mhw_rt.floor_last_bind_seq != g_mhw_rt.bind_seq) ||
                    (g_mhw_rt.floor_last_cslot != cslot);
    if (anim_f < min_f || (!new_clip && anim_f == g_mhw_rt.floor_last_frame)) return;

    g_mhw_rt.floor_last_frame    = anim_f;
    g_mhw_rt.floor_last_bind_seq = g_mhw_rt.bind_seq;
    g_mhw_rt.floor_last_cslot    = cslot;

    float rz = 1.0f, rx = 1.0f;
    wdb_mhw_eval_trans(clip, anim_f, &rz, &rx);
    if (is_demon_dash) {
        /* Authentic MHW no-Evade-Extender baseline from k_wdb_mhw_trans_pool:
         *   MHW[20] fwd   = 2.00x (430.82 cm), MHW[21/22] side = 1.60x (~320 cm),
         *   MHW[39] back  = 2.20x (474.41 cm).
         * Scale ONLY the primary dash axis by user slider so off-axis drift stays 1.0x.
         * Native Evade Extender vel/acc is pre-divided in detour_w11_demon_dash to avoid
         * double-stacking. */
        float slider = clampf(g_cfg_dash_dist_scale, 0.60f, 3.00f);
        if (mhw == 20u || mhw == 39u) {
            rz *= slider;
            rx  = 1.0f;
        } else {
            rx *= slider;
            rz  = 1.0f;
        }
    }

    /* Only adjust when clip specifies non-1.0 translation scaling */
    if (rz < 0.99f || rz > 1.01f || rx < 0.99f || rx > 1.01f) {
        uint16_t yaw = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_MODEL_YAW);
        float fx = wdb_sin_u16(yaw);
        float fz = wdb_sin_u16((uint16_t)(yaw + 16384u));
        float sx = fz;
        float sz = -fx;

        float px = *(const volatile float *)((const uint8_t *)pl + UPL_POS_X);
        float pz = *(const volatile float *)((const uint8_t *)pl + UPL_POS_Z);
        float ox = *(const volatile float *)((const uint8_t *)pl + UPL_PREV_POS_X);
        float oz = *(const volatile float *)((const uint8_t *)pl + UPL_PREV_POS_Z);
        float dx = px - ox;
        float dz = pz - oz;

        /* Guard against teleport/spawn jumps (>150cm/tick) */
        if (dx * dx + dz * dz < 150.0f * 150.0f) {
            float fwd  = dx * fx + dz * fz;
            float side = dx * sx + dz * sz;
            float cf   = fwd  * (rz - 1.0f);
            float cs   = side * (rx - 1.0f);
            *(volatile float *)((uint8_t *)pl + UPL_POS_X) = px + cf * fx + cs * sx;
            *(volatile float *)((uint8_t *)pl + UPL_POS_Z) = pz + cf * fz + cs * sz;
            g_mhw_rt.floor_trans_count++;
        }
    }
}

static void detour_pre_floor(void *pl) {
    g_orig_pre_floor(pl);
    wdb_apply_motion_trans_scale(pl);
}

static uint32_t detour_update_floor(void *pl, uint32_t b, uint32_t c, uint32_t d) {
    if (wdb_pos_lock_active(pl)) {
        uint32_t s0 = *(const volatile uint32_t *)((const uint8_t *)pl + 0x3cu);
        uint32_t s1 = *(const volatile uint32_t *)((const uint8_t *)pl + 0x40u);
        uint32_t s2 = *(const volatile uint32_t *)((const uint8_t *)pl + 0x44u);
        uint32_t s3 = *(const volatile uint32_t *)((const uint8_t *)pl + 0x48u);
        uint32_t ret = g_orig_update_floor(pl, b, c, d);
        *(volatile uint32_t *)((uint8_t *)pl + 0x3cu) = s0;
        *(volatile uint32_t *)((uint8_t *)pl + 0x40u) = s1;
        *(volatile uint32_t *)((uint8_t *)pl + 0x44u) = s2;
        *(volatile uint32_t *)((uint8_t *)pl + 0x48u) = s3;
        return ret;
    }
    wdb_apply_motion_trans_scale(pl);
    return g_orig_update_floor(pl, b, c, d);
}

/* ============================================================================
 * 3. C2 / E3: Exact wp02.col Hitstop (uPlayer+0x27AC/B0), Gauge & Hit Shake
 * ============================================================================ */
static void detour_contact_stop(void *mgr, void *attack) {
    g_orig_contact_stop(mgr, attack);

    if (!wdb_valid_p(attack)) return;
    void *pl = get_local_player();
    if (!wdb_active_for(pl)) return;

    uint32_t owner_u32 = *(const volatile uint32_t *)((const uint8_t *)attack + 0x70u);
    if (owner_u32 != (uint32_t)(uintptr_t)pl) return;

    uintptr_t atk_addr = (uintptr_t)attack;
    uint32_t hand = 2u;
    if (atk_addr == (uintptr_t)pl + UPL_HITOBJ_MAIN) hand = 0u;
    else if (atk_addr == (uintptr_t)pl + UPL_HITOBJ_SUB) hand = 1u;
    else return;

    /* Must have registered actual contact (hit_obj + 0x30 bit 3) */
    uint32_t hflags = *(const volatile uint32_t *)((const uint8_t *)attack + 0x30u);
    if ((hflags & 0x08u) == 0u) return;

    uint8_t atk_idx = g_mhw_rt.hit_atk_hand[hand];
    if (atk_idx >= 163u) {
#ifdef WDB_TEST_PROBE
        test_hit('C',pl,hand,hflags,NULL,NULL,0,0);
#endif
        return;
    }
    const WdbMhwAtkParam *ap = &k_wdb_mhw_atks[atk_idx];

    /* C2: Exact Hitstop duration in 60fps frames written to REAL hitstop timers +0x27AC/+0x27B0 */
    if (g_cfg_world_hitstop_on && ap->hitstop_sec >= 0.0f) {
        volatile float *p_hs_a = (volatile float *)((uint8_t *)pl + UPL_TRUE_HITSTOP_A);
        volatile float *p_hs_b = (volatile float *)((uint8_t *)pl + UPL_TRUE_HITSTOP_B);
        float target_f = ap->hitstop_sec * 60.0f;
        if (*p_hs_a > 0.0f) {
            wdb_override_float(&g_hitstop_override[0], p_hs_a, target_f);
            wdb_override_float(&g_hitstop_override[1], p_hs_b, 0.0f);
            g_mhw_rt.hitstop_override_count++;
        } else if (*p_hs_b > 0.0f) {
            wdb_override_float(&g_hitstop_override[1], p_hs_b, target_f);
            g_mhw_rt.hitstop_override_count++;
        }
    }
#ifdef WDB_TEST_PROBE
    test_hit('C',pl,hand,hflags,NULL,NULL,0,0);
#endif

    /* E3: Trigger wp02.col hit camera shake curve (0..34) */
    if (g_cfg_world_shake_on && ap->shake_idx < WDB_MHW_SHAKE_COUNT) {
        wdb_cam_trigger_shake(ap->shake_idx);
    }

    /* C2: Exact wp02.col Demon gauge gain (ap->demon_gauge_add in 0..1 -> 0..100 scale) */
    if (g_cfg_demon_economy_on && is_demon_mode(pl) && ap->demon_gauge_add > 0.001f) {
        int32_t cur_g = *(const volatile int32_t *)((const uint8_t *)pl + UPL_DEMON_GAUGE);
        if (cur_g < DEMON_GAUGE_MAX) {
            /* Gentle exact-table top-up when MHW gauge gain exceeds vanilla low-hit tick */
            float mhw_add = ap->demon_gauge_add * 100.0f * clampf(g_cfg_gauge_gain_mult, 0.5f, 2.0f);
            int32_t bonus = (int32_t)(mhw_add * 0.35f);
            if (bonus > 0) {
                cur_g += bonus;
                if (cur_g > DEMON_GAUGE_MAX) cur_g = DEMON_GAUGE_MAX;
                *(volatile int32_t *)((uint8_t *)pl + UPL_DEMON_GAUGE) = cur_g;
            }
        }
    }
}

/* ============================================================================
 * 4. E3 (wp02_shake.csk) & E4 (wp02_setting.cms) Camera Prepare/Finish Hooks
 * ============================================================================ */
typedef struct WdbCameraState {
    void    *camera;
    uint8_t  applied;
    uint8_t  active_view;
    uint8_t  shake_active;
    uint8_t  _pad;
    float    raw_fov;
    float    written_fov;
    float    raw_eye[3];
    float    raw_tgt[3];
    float    written_eye[3];
    float    written_tgt[3];
    /* Smooth view interpolation */
    float    cur_fov_off;
    float    cur_dist_off;
    float    cur_y_off;
    float    tgt_fov_off;
    float    tgt_dist_off;
    float    tgt_y_off;
    float    lerp_rate;
    /* Shake state */
    float    shake_power_in;
    float    shake_power_out;
    float    shake_dur_start;
    float    shake_dur_total;
    float    shake_age;
    uint32_t shake_rng;
} WdbCameraState;

static WdbCameraState g_wdb_cam = {0};

typedef struct WdbProjCam {
    float    eye[3];
    float    tgt[3];
    float    fov_deg;
    uint32_t frame;
    uint8_t  valid;
} WdbProjCam;

static WdbProjCam g_wdb_proj_cam = {0};

static void wdb_cam_reset_all(void) {
    g_wdb_cam.active_view  = 0xFFu;
    g_wdb_cam.cur_fov_off  = 0.0f;
    g_wdb_cam.cur_dist_off = 0.0f;
    g_wdb_cam.cur_y_off    = 0.0f;
    g_wdb_cam.tgt_fov_off  = 0.0f;
    g_wdb_cam.tgt_dist_off = 0.0f;
    g_wdb_cam.tgt_y_off    = 0.0f;
    g_wdb_cam.shake_active = 0u;
    g_wdb_cam.shake_age    = 0.0f;
}

static void wdb_cam_trigger_shake(uint8_t shake_idx) {
    if (!g_cfg_world_shake_on || shake_idx >= WDB_MHW_SHAKE_COUNT) return;
    const WdbMhwShakeCurve *sc = &k_wdb_mhw_shakes[shake_idx];
    if (!sc->pos_on || sc->dur_total <= 0.01f) return;
    /* Higher power replaces weaker active shake */
    if (g_wdb_cam.shake_active && sc->power_in < g_wdb_cam.shake_power_in * 0.8f &&
        g_wdb_cam.shake_age < g_wdb_cam.shake_dur_start) {
        return;
    }
    g_wdb_cam.shake_active    = 1u;
    g_wdb_cam.shake_power_in  = sc->power_in;
    g_wdb_cam.shake_power_out = sc->power_out;
    g_wdb_cam.shake_dur_start = sc->dur_start;
    g_wdb_cam.shake_dur_total = sc->dur_total;
    g_wdb_cam.shake_age       = 0.0f;
    if (g_wdb_cam.shake_rng == 0u) g_wdb_cam.shake_rng = 0x12345678u;
    g_mhw_rt.shake_fire_count++;
}

static void wdb_cam_set_view_param(uint8_t view_id, float cam_spring) {
    if (!g_cfg_world_camera_on || view_id >= WDB_MHW_VIEW_COUNT) {
        g_wdb_cam.active_view  = 0xFFu;
        g_wdb_cam.tgt_fov_off  = 0.0f;
        g_wdb_cam.tgt_dist_off = 0.0f;
        g_wdb_cam.tgt_y_off    = 0.0f;
        g_wdb_cam.lerp_rate    = 6.0f;
        return;
    }
    const WdbMhwViewParam *vp = &k_wdb_mhw_views[view_id];
    g_wdb_cam.active_view  = view_id;
    /* MHW base FOV ~50 deg, base Z ~-380cm; apply restrained delta so GU wall tests stay clean */
    g_wdb_cam.tgt_fov_off  = clampf(vp->fov_deg - 50.0f, -8.0f, 14.0f);
    g_wdb_cam.tgt_dist_off = clampf((-vp->off_z - 380.0f) * 0.45f, -40.0f, 120.0f);
    g_wdb_cam.tgt_y_off    = clampf((vp->off_y - 100.0f) * 0.30f, -25.0f, 35.0f);
    float in_s = (vp->in_sec > 0.05f) ? vp->in_sec : 0.30f;
    g_wdb_cam.lerp_rate = (cam_spring > 0.2f) ? clampf(cam_spring * 3.0f, 2.0f, 12.0f) : (2.0f / in_s);
}

static void wdb_cam_restore(void *camera) {
    if (g_wdb_cam.camera == camera && g_wdb_cam.applied) {
        if (*(const volatile float *)((const uint8_t *)camera + CAM_FOV) == g_wdb_cam.written_fov) {
            *(volatile float *)((uint8_t *)camera + CAM_FOV) = g_wdb_cam.raw_fov;
        }
        for (uint32_t i = 0u; i < 3u; ++i) {
            volatile float *pe = (volatile float *)((uint8_t *)camera + CAM_EYE_X + i * 4u);
            volatile float *pt = (volatile float *)((uint8_t *)camera + CAM_TGT_X + i * 4u);
            if (*pe == g_wdb_cam.written_eye[i]) *pe = g_wdb_cam.raw_eye[i];
            if (*pt == g_wdb_cam.written_tgt[i]) *pt = g_wdb_cam.raw_tgt[i];
        }
        g_wdb_cam.applied = 0u;
    }
}

static void detour_cam_prepare(void *camera) {
    if (wdb_valid_p(camera)) {
        wdb_cam_restore(camera);
    }
    g_orig_cam_prepare(camera);
}

static void detour_cam_finish(void *camera) {
    g_orig_cam_finish(camera);

    if (!wdb_valid_p(camera)) {
        return;
    }
    void *pl = get_local_player();
    void *owner = (void *)(uintptr_t)(*(const volatile uint32_t *)((const uint8_t *)camera + CAM_OWNER_PL));
    if (owner != pl || !wdb_active_for(pl)) return;

    /* Snapshot active quest camera for 3D->2D world projections (e.g., tenderized claw scars) */
    g_wdb_proj_cam.eye[0]  = *(const volatile float *)((const uint8_t *)camera + CAM_EYE_X);
    g_wdb_proj_cam.eye[1]  = *(const volatile float *)((const uint8_t *)camera + CAM_EYE_Y);
    g_wdb_proj_cam.eye[2]  = *(const volatile float *)((const uint8_t *)camera + CAM_EYE_Z);
    g_wdb_proj_cam.tgt[0]  = *(const volatile float *)((const uint8_t *)camera + CAM_TGT_X);
    g_wdb_proj_cam.tgt[1]  = *(const volatile float *)((const uint8_t *)camera + CAM_TGT_Y);
    g_wdb_proj_cam.tgt[2]  = *(const volatile float *)((const uint8_t *)camera + CAM_TGT_Z);
    g_wdb_proj_cam.fov_deg = *(const volatile float *)((const uint8_t *)camera + CAM_FOV);
    g_wdb_proj_cam.frame   = g_frame_seq;
    g_wdb_proj_cam.valid   = 1u;

    if (!g_cfg_enable || (!g_cfg_world_camera_on && !g_cfg_world_shake_on)) {
        return;
    }

    float sim_d = *(const volatile float *)((const uint8_t *)pl + UPL_SIM_DELTA);
    float dt = (sim_d > 0.0f && sim_d < 10.0f) ? (sim_d / 60.0f) : (1.0f / 60.0f);

    /* Advance E4 smooth FOV/distance/height offsets */
    float alpha = clampf(dt * (g_wdb_cam.lerp_rate > 0.5f ? g_wdb_cam.lerp_rate : 5.0f), 0.02f, 0.35f);
    if (!g_cfg_world_camera_on) {
        g_wdb_cam.tgt_fov_off = g_wdb_cam.tgt_dist_off = g_wdb_cam.tgt_y_off = 0.0f;
    }
    g_wdb_cam.cur_fov_off  += (g_wdb_cam.tgt_fov_off  - g_wdb_cam.cur_fov_off)  * alpha;
    g_wdb_cam.cur_dist_off += (g_wdb_cam.tgt_dist_off - g_wdb_cam.cur_dist_off) * alpha;
    g_wdb_cam.cur_y_off    += (g_wdb_cam.tgt_y_off    - g_wdb_cam.cur_y_off)    * alpha;

    /* Advance E3 camera shake curve */
    float sx = 0.0f, sy = 0.0f;
    if (g_cfg_world_shake_on && g_wdb_cam.shake_active) {
        g_wdb_cam.shake_age += dt;
        if (g_wdb_cam.shake_age >= g_wdb_cam.shake_dur_total) {
            g_wdb_cam.shake_active = 0u;
        } else {
            float env = 1.0f - (g_wdb_cam.shake_age / g_wdb_cam.shake_dur_total);
            float amp = (g_wdb_cam.shake_age < g_wdb_cam.shake_dur_start)
                        ? g_wdb_cam.shake_power_in
                        : (g_wdb_cam.shake_power_out * env);
            /* Restrained cm scale in GU camera space */
            amp *= 0.85f * env;
            g_wdb_cam.shake_rng = g_wdb_cam.shake_rng * 1664525u + 1013904223u;
            float rx = ((float)((g_wdb_cam.shake_rng >> 16) & 0xFFu) / 127.5f) - 1.0f;
            float ry = ((float)((g_wdb_cam.shake_rng >> 8)  & 0xFFu) / 127.5f) - 1.0f;
            sx = rx * amp;
            sy = ry * amp;
        }
    }

    bool need_apply = (g_wdb_cam.cur_fov_off > 0.05f || g_wdb_cam.cur_fov_off < -0.05f ||
                       g_wdb_cam.cur_dist_off > 0.5f || g_wdb_cam.cur_dist_off < -0.5f ||
                       g_wdb_cam.cur_y_off > 0.5f    || g_wdb_cam.cur_y_off < -0.5f ||
                       g_wdb_cam.shake_active != 0u);
    if (!need_apply) return;

    float raw_fov = *(const volatile float *)((const uint8_t *)camera + CAM_FOV);
    float ex = *(const volatile float *)((const uint8_t *)camera + CAM_EYE_X);
    float ey = *(const volatile float *)((const uint8_t *)camera + CAM_EYE_Y);
    float ez = *(const volatile float *)((const uint8_t *)camera + CAM_EYE_Z);
    float tx = *(const volatile float *)((const uint8_t *)camera + CAM_TGT_X);
    float ty = *(const volatile float *)((const uint8_t *)camera + CAM_TGT_Y);
    float tz = *(const volatile float *)((const uint8_t *)camera + CAM_TGT_Z);

    float vx = ex - tx, vy = ey - ty, vz = ez - tz;
    float d2 = vx * vx + vy * vy + vz * vz;
    if (d2 < 320.0f * 320.0f) return; /* Do not push obstructed wall-clamped cameras */
    float inv_d = wdb_q_inv_sqrt(d2);

    g_wdb_cam.camera     = camera;
    g_wdb_cam.raw_fov    = raw_fov;
    g_wdb_cam.raw_eye[0] = ex; g_wdb_cam.raw_eye[1] = ey; g_wdb_cam.raw_eye[2] = ez;
    g_wdb_cam.raw_tgt[0] = tx; g_wdb_cam.raw_tgt[1] = ty; g_wdb_cam.raw_tgt[2] = tz;

    float new_fov = clampf(raw_fov + g_wdb_cam.cur_fov_off, 38.0f, 68.0f);
    float nx = ex + vx * inv_d * g_wdb_cam.cur_dist_off + sx;
    float ny = ey + g_wdb_cam.cur_y_off + sy;
    float nz = ez + vz * inv_d * g_wdb_cam.cur_dist_off;
    float ntx = tx + sx * 0.6f;
    float nty = ty + g_wdb_cam.cur_y_off * 0.4f + sy * 0.6f;
    float ntz = tz;

    g_wdb_cam.written_fov    = new_fov;
    g_wdb_cam.written_eye[0] = nx;  g_wdb_cam.written_eye[1] = ny;  g_wdb_cam.written_eye[2] = nz;
    g_wdb_cam.written_tgt[0] = ntx; g_wdb_cam.written_tgt[1] = nty; g_wdb_cam.written_tgt[2] = ntz;

    *(volatile float *)((uint8_t *)camera + CAM_FOV)   = new_fov;
    *(volatile float *)((uint8_t *)camera + CAM_EYE_X) = nx;
    *(volatile float *)((uint8_t *)camera + CAM_EYE_Y) = ny;
    *(volatile float *)((uint8_t *)camera + CAM_EYE_Z) = nz;
    *(volatile float *)((uint8_t *)camera + CAM_TGT_X) = ntx;
    *(volatile float *)((uint8_t *)camera + CAM_TGT_Y) = nty;
    *(volatile float *)((uint8_t *)camera + CAM_TGT_Z) = ntz;
    g_wdb_cam.applied = 1u;

    g_wdb_proj_cam.eye[0]  = nx;  g_wdb_proj_cam.eye[1]  = ny;  g_wdb_proj_cam.eye[2]  = nz;
    g_wdb_proj_cam.tgt[0]  = ntx; g_wdb_proj_cam.tgt[1]  = nty; g_wdb_proj_cam.tgt[2]  = ntz;
    g_wdb_proj_cam.fov_deg = new_fov;
}

/* ============================================================================
 * 5. C1 Helper: Select best matching MHGU w11 HDP template per MHW atk_param
 *    (Preserves dual-blade L/R element separation, mount property & heavy type)
 * ============================================================================ */
static int16_t wdb_mhw_pick_hdp_template(uint8_t hand, const WdbMhwAtkParam *ap, uint8_t *out_atk_type) {
    if (out_atk_type) {
        *out_atk_type = (ap->mv >= 16u || ap->hitstop_sec >= 0.12f) ? 8u : 7u;
    }
    /* Jumping Double Slash carries mount buildup -> use vanilla Jumping Double Slash #61/#62 */
    if (ap->mount_val > 1.0f) {
        return (hand == 0u) ? 61 : 62;
    }
    /* Heavy finishers -> vanilla Blade Dance finisher #13/#14 */
    if (ap->mv >= 16u) {
        return (hand == 0u) ? 13 : 14;
    }
    /* Rapid flurry ticks (lower elem_mul <= 0.70) -> vanilla rapid flurry #22/#23 */
    if (ap->elem_mul <= 0.72f) {
        return (hand == 0u) ? 22 : 23;
    }
    /* Standard Demon / normal blade slash -> vanilla L/R paired slash #4/#5 */
    return (hand == 0u) ? 4 : 5;
}

/* ============================================================================
 * 6. E1–E4 + D2 Timeline Audio / Restrained VFX / Super-Armor / Camera Tick
 * ============================================================================ */
static void wdb_mhw_timeline_av_tick(void *pl, const WdbMhwClipDesc *clip, float anim_f, bool demon, bool arch) {
    if (!clip) return;

    /* Reset per-clip cursors on loop/rewind, or fast-forward past pre-start MBD frames (e.g. 139@f78) */
    if (g_mhw_rt.last_anim_f < 0.0f && anim_f > 2.0f) {
        while (g_mhw_rt.sfx_cursor < clip->sfx_cnt &&
               k_wdb_mhw_sfx_pool[clip->sfx_off + g_mhw_rt.sfx_cursor].frame < anim_f - 1.5f) {
            g_mhw_rt.sfx_cursor++;
        }
        while (g_mhw_rt.vfx_cursor < clip->vfx_cnt &&
               k_wdb_mhw_vfx_pool[clip->vfx_off + g_mhw_rt.vfx_cursor].frame < anim_f - 1.5f) {
            g_mhw_rt.vfx_cursor++;
        }
    } else if ((anim_f + 2.0f) < g_mhw_rt.last_anim_f) {
        g_mhw_rt.sfx_cursor        = 0u;
        g_mhw_rt.vfx_cursor        = 0u;
        g_mhw_rt.last_vis_flags    = 0u;
        g_mhw_rt.last_tl_shake_idx = 0xFFu;
    }
    g_mhw_rt.last_anim_f = anim_f;

    /* E1: Exact nWwiseTimeline SFX beats (L/R blade, heavy, spin, demon on/off, draw) */
    if (g_cfg_m3_audio_on) {
        while (g_mhw_rt.sfx_cursor < clip->sfx_cnt) {
            const WdbMhwSfxKey *sk = &k_wdb_mhw_sfx_pool[clip->sfx_off + g_mhw_rt.sfx_cursor];
            if (anim_f < sk->frame) break;
            g_mhw_rt.sfx_cursor++;
            switch (sk->cat) {
                case WDB_MHW_SE_SLASH_R:      wdb_audio_play(pl, WDB_SFX_SLASH_LIGHT); break;
                case WDB_MHW_SE_SLASH_L:      wdb_audio_play(pl, WDB_SFX_SLASH_LIGHT_ALT); break;
                case WDB_MHW_SE_SLASH_HEAVY:  wdb_audio_play(pl, (g_audio_alt_seq++ & 1u) ? WDB_SFX_SLASH_HEAVY_ALT : WDB_SFX_SLASH_HEAVY); break;
                case WDB_MHW_SE_SPIN_WHOOSH:  wdb_audio_play(pl, WDB_SFX_FLURRY_WHOOSH); break;
                case WDB_MHW_SE_DEMON_ON:     wdb_audio_play(pl, WDB_SFX_DEMON_ENTER); break;
                case WDB_MHW_SE_DEMON_OFF:    wdb_audio_play(pl, WDB_SFX_DEMON_EXIT); break;
                case WDB_MHW_SE_DASH:         wdb_audio_play(pl, WDB_SFX_DEMON_DASH); break;
                default: break;
            }
        }
    }

    /* E2: Restrained EffectParameter1 triggers (only crisp blade arcs & thin dash trail) */
    if (g_cfg_m3_fx_on) {
        while (g_mhw_rt.vfx_cursor < clip->vfx_cnt) {
            const WdbMhwVfxKey *vk = &k_wdb_mhw_vfx_pool[clip->vfx_off + g_mhw_rt.vfx_cursor];
            if (anim_f < vk->frame) break;
            g_mhw_rt.vfx_cursor++;
            if (vk->work_no == 5510u) {
                wdb_fx_emit(pl, WDB_FX_EVT_DEMON_DASH_TRAIL);
            } else if (vk->work_no == 3190u && demon) {
                /* 3190 = Demon Enter ONLY (NEVER 3200, which fires on every Demon Dash!) */
                wdb_fx_emit(pl, WDB_FX_EVT_DEMON_ENTER_BURST);
            } else if ((vk->work_no == 5500u || vk->work_no == 5501u) && (demon || arch)) {
                wdb_fx_emit(pl, (vk->hand == 0u) ? WDB_FX_EVT_SLASH_LIGHT_L : WDB_FX_EVT_SLASH_LIGHT_R);
            }
        }
    }

    /* Timeline-driven D2 super-armor, E3 action camera shake, E4 view param */
    const WdbMhwTlKey *tl = wdb_mhw_eval_tl(clip, anim_f);
    if (!tl) return;

    /* D2: Super-armor from LMT mSuperArmorTime or Blade Dance full duration */
    if (tl->super_armor > 0.5f || (clip->mhw_slot == 111u && anim_f < 250.0f)) {
        float sa_f = (clip->mhw_slot == 111u) ? 260.0f : (tl->super_armor * 12.0f);
        volatile float *p_sa = (volatile float *)((uint8_t *)pl + UPL_FLURRY_SUPERARMOR);
        if (*p_sa < sa_f) wdb_override_float(&g_armor_override, p_sa, sa_f);
    }

    /* E3: Action-level weapon camera shake (mCameraShakePage==1 -> wp02_shake.csk) */
    if (tl->shake_page == 1u && tl->shake_idx < WDB_MHW_SHAKE_COUNT &&
        tl->shake_idx != g_mhw_rt.last_tl_shake_idx) {
        g_mhw_rt.last_tl_shake_idx = tl->shake_idx;
        wdb_cam_trigger_shake(tl->shake_idx);
    }

    /* E4: Action-level camera view zoom (mViewParamPage==1 -> wp02_setting.cms, e.g. Blade Dance id=6) */
    uint8_t want_view = (tl->view_param_page == 1u && tl->view_param_id < WDB_MHW_VIEW_COUNT)
                        ? tl->view_param_id : 0xFFu;
    if (want_view != g_mhw_rt.active_view_id) {
        g_mhw_rt.active_view_id = want_view;
        wdb_cam_set_view_param(want_view, tl->cam_spring);
    }
}

/* Install all 6 verified combat/motion/floor/camera hooks */
static void wdb_combat_hooks_install(void) {
    g_hook_set_spd_ok = install_checked_hook(
        "setMotionSpeed", VA_WDB_SET_MOTION_SPEED, OP0_WDB_SET_MOTION_SPEED, OP1_WDB_SET_MOTION_SPEED,
        (void *)detour_set_motion_speed, (void **)&g_orig_set_motion_speed);
    g_hook_play_layer_ok = install_checked_hook(
        "playLayer", VA_WDB_SET_MOTION, OP0_WDB_SET_MOTION, OP1_WDB_SET_MOTION,
        (void *)detour_play_layer, (void **)&g_orig_play_layer);
    bool pre_ok = install_checked_hook(
        "preFloor", VA_WDB_PRE_FLOOR, OP0_WDB_PRE_FLOOR, OP1_WDB_PRE_FLOOR,
        (void *)detour_pre_floor, (void **)&g_orig_pre_floor);
    bool upd_ok = install_checked_hook(
        "updateFloor", VA_WDB_UPDATE_FLOOR, OP0_WDB_UPDATE_FLOOR, OP1_WDB_UPDATE_FLOOR,
        (void *)detour_update_floor, (void **)&g_orig_update_floor);
    g_hook_floor_ok = pre_ok || upd_ok;
    g_hook_contact_ok = install_checked_hook(
        "contactStop", VA_WDB_CONTACT_STOP, OP0_WDB_CONTACT_STOP, OP1_WDB_CONTACT_STOP,
        (void *)detour_contact_stop, (void **)&g_orig_contact_stop);
    g_hook_cam_prep_ok = install_checked_hook(
        "cameraPrepare", VA_WDB_CAMERA_PREPARE, OP0_WDB_CAMERA_PREPARE, OP1_WDB_CAMERA_PREPARE,
        (void *)detour_cam_prepare, (void **)&g_orig_cam_prepare);
    g_hook_cam_fin_ok = install_checked_hook(
        "cameraFinish", VA_WDB_CAMERA_FINISH, OP0_WDB_CAMERA_FINISH, OP1_WDB_CAMERA_FINISH,
        (void *)detour_cam_finish, (void **)&g_orig_cam_finish);
}
