/*
 * ============================================================================
 * MHGU World-Style Dual Blades — MHW Data-Driven FSM, Speed Curve, Input VM,
 * LinkMotion Bridge & AttackAdjustAngle Turning Engine (B1, B3, B4, B5, B6, D5)
 *
 * Included by src/world_db_m1.c after world_db_mhw_data.h & helper declarations.
 * Single ownership of all MHW combat runtime state (g_mhw_rt).
 * ============================================================================
 */

/* MHW Runtime Combat State (single owner; zeroed cleanly on D5 non-combat reset) */
typedef struct WdbMhwRuntime {
    uint16_t cur_mhw_slot;         /* Active MHW w02_00.lmt slot (0 = none/native) */
    uint16_t prev_mhw_slot;        /* Previous MHW slot for w02_00.mbd lookup */
    uint16_t pending_mhw_slot;     /* Requested MHW slot for next mapMotionId bind */
    uint16_t pending_grp;          /* Expected carrier action group for pending_mhw_slot */
    uint16_t pending_act;          /* Expected carrier action ID for pending_mhw_slot */
    uint16_t _pad_p;
    uint32_t pending_seq;          /* g_frame_seq when pending_mhw_slot was armed */
    uint8_t  cur_fsm_id;           /* Current wp02_action.fsm node ID (0 = 待機2) */
    uint8_t  link_next_fsm;        /* Deferred target FSM node when playing LinkMotion (120) */
    uint8_t  used_air_demon;       /* Single-use guard for 鬼人化(空中) until landed */
    uint8_t  last_area;            /* Area-change reset guard (uPlayer + 0x0013) */
    uint8_t  hit_atk_hand[2];      /* Last active wp02.col atk_idx per blade (0=L, 1=R), 0xFF=none */
    uint8_t  pending_atk_idx;      /* Currently spawning atk_idx passed into initPlayerHit */
    uint8_t  mbd_applied_gen;      /* Reserved */
    uint32_t bind_seq;             /* Incremented on every new MHW clip bind */
    float    last_anim_f;          /* Previous logic frame's LMT anim_f */
    float    floor_last_frame;     /* Last scaled LMT anim_f in detour_update_floor */
    uint32_t floor_last_bind_seq;  /* bind_seq of last floor scaling tick */
    uint32_t floor_last_cslot;     /* cslot of last floor scaling tick */
    uint32_t sfx_cursor;           /* E1: next index into clip's k_wdb_mhw_sfx_pool */
    uint32_t vfx_cursor;           /* E2: next index into clip's k_wdb_mhw_vfx_pool */
    uint32_t last_vis_flags;       /* E2: edge tracker for PlMotionVisual.mFlag */
    uint8_t  last_tl_shake_idx;    /* E3: edge tracker for timeline mCameraShakeIndex */
    uint8_t  active_view_id;       /* E4: active wp02_setting.cms view_param index (0xFF=none) */
    uint16_t _pad0;
    /* B3: Two-stage input buffer (captured on even BUF bit or 30Hz 2f grace, executed on odd EXE bit) */
    uint8_t  buf_x;
    uint8_t  buf_xl;
    uint8_t  buf_xr;
    uint8_t  buf_a;
    uint8_t  buf_al;
    uint8_t  buf_ar;
    uint8_t  buf_xa;
    uint8_t  buf_evade;
    uint8_t  buf_demon;
    uint8_t  buf_sheathe;
    uint8_t  rs_need_fresh_a;      /* Stage-1 roundslash requires a fresh A press after entry */
    uint8_t  rs_fresh_a_seen;      /* Set when physical pad_trig A edge arrives during stage-1 */
    /* Diagnostics */
    uint32_t fsm_step_count;
    uint32_t link_bridge_count;
    uint32_t mbd_blend_count;
    uint32_t hitstop_override_count;
    uint32_t floor_trans_count;
    uint32_t shake_fire_count;
} WdbMhwRuntime;

static WdbMhwRuntime g_mhw_rt = {
    0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0xFFu, 0u, 0xFFu,
    { 0xFFu, 0xFFu }, 0xFFu, 0u, 0u, -1.0f, -1.0f, 0xFFFFFFFFu, 0u,
    0u, 0u, 0u, 0xFFu, 0xFFu, 0u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
    0u, 0u, 0u, 0u, 0u, 0u
};

/* Configurable options g_cfg_dir_type / g_cfg_world_* are declared in world_db_m1.c */

/* Forward declarations resolved by combat_hooks / m3_runtime / m1 */
static void wdb_cam_trigger_shake(uint8_t shake_idx);
static void wdb_cam_set_view_param(uint8_t view_id, float cam_spring);
static void wdb_cam_reset_all(void);

/* Clear all buffered B3 inputs */
static void wdb_mhw_clear_buf(void) {
    g_mhw_rt.buf_x       = 0u;
    g_mhw_rt.buf_xl      = 0u;
    g_mhw_rt.buf_xr      = 0u;
    g_mhw_rt.buf_a       = 0u;
    g_mhw_rt.buf_al      = 0u;
    g_mhw_rt.buf_ar      = 0u;
    g_mhw_rt.buf_xa      = 0u;
    g_mhw_rt.buf_evade   = 0u;
    g_mhw_rt.buf_demon   = 0u;
    g_mhw_rt.buf_sheathe = 0u;
}

/* D5: Full non-combat / area-change / cart / mount / art state isolation reset */
static void wdb_mhw_reset_runtime(void *pl) {
    g_mhw_rt.cur_mhw_slot      = 0u;
    g_mhw_rt.prev_mhw_slot     = 0u;
    g_mhw_rt.pending_mhw_slot  = 0u;
    g_mhw_rt.pending_grp       = 0u;
    g_mhw_rt.pending_act       = 0u;
    g_mhw_rt.pending_seq       = 0u;
    g_mhw_rt.cur_fsm_id        = 0u;
    g_mhw_rt.link_next_fsm     = 0xFFu;
    g_mhw_rt.used_air_demon    = 0u;
    g_mhw_rt.hit_atk_hand[0]   = 0xFFu;
    g_mhw_rt.hit_atk_hand[1]   = 0xFFu;
    g_mhw_rt.pending_atk_idx   = 0xFFu;
    g_mhw_rt.mbd_applied_gen     = 0u;
    g_mhw_rt.last_anim_f         = -1.0f;
    g_mhw_rt.floor_last_frame    = -1.0f;
    g_mhw_rt.floor_last_bind_seq = 0xFFFFFFFFu;
    g_mhw_rt.floor_last_cslot    = 0u;
    g_mhw_rt.sfx_cursor        = 0u;
    g_mhw_rt.vfx_cursor        = 0u;
    g_mhw_rt.last_vis_flags    = 0u;
    g_mhw_rt.last_tl_shake_idx = 0xFFu;
    g_mhw_rt.active_view_id    = 0xFFu;
    g_mhw_rt.rs_need_fresh_a   = 0u;
    g_mhw_rt.rs_fresh_a_seen   = 0u;
    wdb_mhw_clear_buf();
    wdb_cam_reset_all();
    g_turn_state.active = false;
    g_wdb_demon_x_stage = 0u;
    restore_motion_speed_if_needed(pl);
}

/* Map an active MHW w02_00.lmt slot back to its canonical wp02_action.fsm node ID */
static uint8_t wdb_mhw_fsm_id_from_slot(uint16_t mhw_slot) {
    switch (mhw_slot) {
        case 101u: return 1u;  /* 二段斬り */
        case 102u: return 3u;  /* 二段斬り返し */
        case 103u: return 2u;  /* 車輪斬り */
        case 104u: return 10u; /* 斬り払い */
        case 106u: return 7u;  /* 左回転斬り */
        case 107u: return 6u;  /* 右回転斬り */
        case 108u: case 146u: return 9u;  /* 左二回転斬り */
        case 109u: case 147u: return 8u;  /* 右二回転斬り */
        case 110u: case 122u: return 11u; /* 斬り上げ */
        case 111u: return 16u; /* 乱舞 */
        case 114u: return 15u; /* 鬼人攻撃2 */
        case 118u: case 121u: return 13u; /* 鬼人突進連斬 */
        case 119u: return 14u; /* 鬼人連斬 */
        case 120u: return 32u; /* LinkMotion 120 */
        case 123u: return 31u; /* 鬼人攻撃1 */
        case 124u: return 40u; /* 鬼人攻撃レバーR */
        case 125u: return 34u; /* 鬼人斬り上げ */
        case 126u: case 127u: case 128u: return 54u; /* 斬り払い（レバー） */
        case 129u: return 39u; /* 鬼人攻撃3 (六連斬) */
        case 130u: return 37u; /* 鬼人攻撃レバーL */
        case 139u: return 12u; /* 鬼人連斬フィニッシュ */
        case 145u: return 60u; /* 鬼人左回転斬り */
        case 148u: return 61u; /* 鬼人右回転斬り */
        case 149u: return 29u; /* ジャンプ斬り着地 */
        case 150u: return 5u;  /* 空抜(ジャンプ斬り) */
        case 151u: return 20u; /* 空中回転乱舞 */
        case 152u: return 63u; /* 空中回転乱舞(縦) */
        case 153u: return 21u; /* 回転乱舞フィニッシュ */
        case 154u: return 28u; /* 空中乱舞(フィニッシュ)着地 */
        case 159u: return 30u; /* 鬼人空中乱舞着地 */
        case 18u:  return 22u; /* 鬼人化 */
        case 23u: case 47u: return 23u; /* 鬼人化解除 */
        case 24u:  return 4u;  /* 鬼人化(空中) */
        case 46u:  return 53u; /* 鬼人化解除(コンボ) */
        case 20u: case 21u: case 22u: case 39u: return 35u; /* 鬼人回避 */
        case 11u:  return 17u; /* 回避F */
        case 12u:  return 18u; /* 回避L */
        case 13u:  return 19u; /* 回避R */
        case 28u:  return 62u; /* 弾かれ2 */
        case 329u: case 330u: case 342u: case 343u: return 69u; /* Clutch claw attack and attached subphases */
        case 331u: case 344u: return 78u; /* Landing */
        case 332u: return 74u; /* Right spin bridge */
        case 333u: return 75u; /* Left spin bridge */
        case 59u:  return 24u; /* ジャンプ中(抜刀中) */
        default:   return 0u;  /* 待機2 */
    }
}

/* Identify active MHW clip descriptor for the player right now */
static const WdbMhwClipDesc *wdb_mhw_get_active_clip(const void *pl) {
    uint32_t cslot = wdb_get_active_custom_slot(pl);
    if (cslot != 0u) {
        uint16_t mhw = wdb_mhw_from_slot((uint8_t)cslot);
        if (mhw != 0u) {
            return wdb_mhw_find_clip(mhw);
        }
    }
    if (g_mhw_rt.cur_mhw_slot != 0u) {
        return wdb_mhw_find_clip(g_mhw_rt.cur_mhw_slot);
    }
    return NULL;
}

/* B1: Exact MHW dynamic per-frame speed curve evaluator (replaces fixed-speed guesses) */
static float wdb_mhw_compute_speed(const void *pl, uint16_t grp, uint16_t act) {
    if (grp != W11_GRP_WEAPON && !is_known_dash_action(grp, act) && !is_known_roll_action(grp, act)) {
        return 1.00f;
    }
    const WdbMhwClipDesc *clip = wdb_mhw_get_active_clip(pl);
    float base = 1.00f;
    if (clip) {
        float anim_f = get_anim_frame(pl);
        base = wdb_mhw_eval_speed(clip, anim_f);
    }
    /* Keep Hunter Arts & unknown native actions strictly at 1.00x */
    float mult = clampf(g_cfg_motion_speed_mult, 0.80f, 1.30f);
    return clampf(base * mult, 0.50f, 4.50f);
}

/* B5: Compute relative stick angle vs player facing (Type 1 = camera-world yaw, Type 2 = character-local)
 * Returns true if stick is tilted; out_rel_deg in [-180, +180] (+ = left, - = right). */
static bool wdb_mhw_get_stick_rel_deg(void *pl, float *out_rel_deg) {
    uint16_t stick_mag = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_STICK_MAG);
    if (stick_mag < 0x32u) {
        if (out_rel_deg) *out_rel_deg = 0.0f;
        return false;
    }
    if (g_cfg_dir_type == 1 || !g_fn_get_stick_yaw) {
        /* Type 2 (character-oriented): read raw left-stick X/Y directly if available, fallback to world yaw */
        if (g_fn_get_stick_yaw) {
            uint16_t target_yaw = (uint16_t)(g_fn_get_stick_yaw(pl) & 0xFFFFu);
            uint16_t cur_yaw    = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_MODEL_YAW);
            int32_t diff = (int32_t)(int16_t)(target_yaw - cur_yaw);
            if (out_rel_deg) *out_rel_deg = ((float)diff) * (360.0f / 65536.0f);
            return true;
        }
        if (out_rel_deg) *out_rel_deg = 0.0f;
        return true;
    }
    /* Type 1 (MHW default camera-oriented): compare camera-relative stick world yaw to player model yaw */
    uint16_t target_yaw = (uint16_t)(g_fn_get_stick_yaw(pl) & 0xFFFFu);
    uint16_t cur_yaw    = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_MODEL_YAW);
    int32_t diff = (int32_t)(int16_t)(target_yaw - cur_yaw);
    if (out_rel_deg) *out_rel_deg = ((float)diff) * (360.0f / 65536.0f);
    return true;
}

/* Choose MHGU carrier (grp, act) & exact MHW slot for any target wp02_action.fsm node */
static bool wdb_mhw_resolve_fsm_target(void *pl, uint8_t fsm_id, uint16_t cur_grp, uint16_t cur_act,
                                       bool demon, bool arch,
                                       uint16_t *out_grp, uint16_t *out_act, uint16_t *out_mhw_slot) {
    const WdbMhwFsmNode *nd = wdb_mhw_find_fsm_node(fsm_id);

    /* Alternate carrier action when chaining consecutive attacks so MHGU always runs phase-0 motion bind */
    uint16_t alt_x = (cur_grp == W11_GRP_WEAPON && cur_act == W11_ACT_DEMON_SLASH_1)
                     ? W11_ACT_DEMON_SLASH_2 : W11_ACT_DEMON_SLASH_1;
    uint16_t alt_n = (cur_grp == W11_GRP_WEAPON && cur_act == W11_ACT_NORM_SLASH_1)
                     ? W11_ACT_NORM_SLASH_2 : W11_ACT_NORM_SLASH_1;
    uint16_t alt_a = (cur_grp == W11_GRP_WEAPON && cur_act == W11_ACT_ARCH_SLASH_1)
                     ? W11_ACT_ARCH_SLASH_2 : W11_ACT_ARCH_SLASH_1;

    /* Iceborne's node numbers are outside the generated base-World table.
     * Only the claw controller routes these nodes. */
    uint16_t claw_slot = 0u;
    switch (fsm_id) {
        case 69u: claw_slot = 329u; break;
        case 74u: claw_slot = 332u; break;
        case 75u: claw_slot = 333u; break;
        case 78u: claw_slot = 344u; break;
    }
    if (claw_slot) {
        if (!demon || !wdb_active_for(pl)) return false;
        *out_grp = W11_GRP_WEAPON; *out_act = alt_x; *out_mhw_slot = claw_slot;
        return true;
    }
    if (!nd) return false;

    switch (fsm_id) {
        case 1u:  /* 二段斬り (101) */
            *out_grp = W11_GRP_WEAPON; *out_act = arch ? W11_ACT_ARCH_SLASH_1 : W11_ACT_NORM_SLASH_1; *out_mhw_slot = 101u; return true;
        case 3u:  /* 二段斬り返し (102) */
            *out_grp = W11_GRP_WEAPON; *out_act = arch ? W11_ACT_ARCH_SLASH_2 : W11_ACT_NORM_SLASH_2; *out_mhw_slot = 102u; return true;
        case 2u:  /* 車輪斬り (103) */
            *out_grp = W11_GRP_WEAPON; *out_act = arch ? W11_ACT_ARCH_SLASH_3 : W11_ACT_NORM_SLASH_3; *out_mhw_slot = 103u; return true;
        case 10u: /* 斬り払い (104) */
            *out_grp = W11_GRP_WEAPON; *out_act = W11_ACT_NORM_LUNGE; *out_mhw_slot = 104u; return true;
        case 54u: /* 斬り払い（レバー: 126/127/128 or 104） */
        {
            float rel = 0.0f;
            bool tilted = wdb_mhw_get_stick_rel_deg(pl, &rel);
            *out_grp = W11_GRP_WEAPON;
            *out_act = (cur_grp == W11_GRP_WEAPON && cur_act == W11_ACT_NORM_LUNGE) ? W11_ACT_NORM_LUNGE_ALT : W11_ACT_NORM_LUNGE;
            if (!tilted) { *out_mhw_slot = 104u; }
            else if (rel > 120.0f || rel < -120.0f) { *out_mhw_slot = 128u; }
            else if (rel > 35.0f) { *out_mhw_slot = 127u; }
            else if (rel < -35.0f) { *out_mhw_slot = 126u; }
            else { *out_mhw_slot = 104u; }
            return true;
        }
        case 6u:  /* 右回転斬り (107: safe single-segment carrier, never auto-jumps to 5109) */
            *out_grp = W11_GRP_WEAPON;
            *out_act = demon ? alt_x : (arch ? alt_a : alt_n);
            *out_mhw_slot = 107u; return true;
        case 7u:  /* 左回転斬り (106: safe single-segment carrier, never auto-jumps to 5108) */
            *out_grp = W11_GRP_WEAPON;
            *out_act = demon ? alt_x : (arch ? alt_a : alt_n);
            *out_mhw_slot = 106u; return true;
        case 8u:  /* 右二回転斬り (109: real root motion & full hits/inputs; safe single-segment carrier) */
            *out_grp = W11_GRP_WEAPON;
            *out_act = demon ? alt_x : (arch ? alt_a : alt_n);
            *out_mhw_slot = 109u; return true;
        case 9u:  /* 左二回転斬り (108: real root motion & full hits/inputs; safe single-segment carrier) */
            *out_grp = W11_GRP_WEAPON;
            *out_act = demon ? alt_x : (arch ? alt_a : alt_n);
            *out_mhw_slot = 108u; return true;
        case 60u: /* 鬼人左回転斬り (use 106: safe single-segment carrier, zero-root 145 avoided) */
            *out_grp = W11_GRP_WEAPON;
            *out_act = demon ? alt_x : (arch ? alt_a : alt_n);
            *out_mhw_slot = 106u; return true;
        case 61u: /* 鬼人右回転斬り (use 107: safe single-segment carrier, empty 148 avoided) */
            *out_grp = W11_GRP_WEAPON;
            *out_act = demon ? alt_x : (arch ? alt_a : alt_n);
            *out_mhw_slot = 107u; return true;
        case 11u: /* 斬り上げ (110 normal / 122 arch) */
            *out_grp = W11_GRP_WEAPON; *out_act = W11_ACT_EVADE_RISING; *out_mhw_slot = arch ? 122u : 110u; return true;
        case 34u: /* 鬼人斬り上げ (125) */
            *out_grp = W11_GRP_WEAPON; *out_act = W11_ACT_EVADE_RISING; *out_mhw_slot = 125u; return true;
        case 13u: /* 鬼人突進連斬 (121 demon / 118 arch) */
            *out_grp = W11_GRP_WEAPON;
            *out_act = (cur_grp == W11_GRP_WEAPON) ? W11_ACT_SPIN_RUSH_COMBO : W11_ACT_SPIN_RUSH_STAND;
            *out_mhw_slot = demon ? 121u : 118u; return true;
        case 14u: /* 鬼人連斬 (119: 47f 2-hit opener, auto-continues into 139@f78) */
            *out_grp = W11_GRP_WEAPON; *out_act = W11_ACT_ARCH_FLURRY; *out_mhw_slot = 119u; return true;
        case 12u: /* 鬼人連斬フィニッシュ (139: f78..183 5-hit finisher, use non-0x1B carrier to avoid double gauge cost) */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_a; *out_mhw_slot = 139u; return true;
        case 31u: /* 鬼人攻撃1 (123) */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_x; *out_mhw_slot = 123u; return true;
        case 15u: /* 鬼人攻撃2 (114) */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_x; *out_mhw_slot = 114u; return true;
        case 39u: /* 鬼人攻撃3 六連斬 (129) */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_x; *out_mhw_slot = 129u; return true;
        case 37u: /* 鬼人攻撃レバーL (130) */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_x; *out_mhw_slot = 130u; return true;
        case 40u: /* 鬼人攻撃レバーR (124) */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_x; *out_mhw_slot = 124u; return true;
        case 16u: /* 鬼人乱舞 (111) */
            *out_grp = W11_GRP_WEAPON; *out_act = W11_ACT_DEMON_FLURRY_1; *out_mhw_slot = 111u; return true;
        case 22u: /* 鬼人化 (18) */
            *out_grp = W11_GRP_WEAPON; *out_act = W11_ACT_DEMON_ENTER_3; *out_mhw_slot = 18u; return true;
        case 23u: /* 鬼人化解除 (23) */
            *out_grp = W11_GRP_WEAPON; *out_act = W11_ACT_DEMON_EXIT; *out_mhw_slot = 23u; return true;
        case 53u: /* 鬼人化解除(コンボ) -> use full-body 23 (all upper+lower bones); NEVER use upper-only 46 (hipY=0) or lower-only 47 (upper bones 1..12 identity T-pose)! */
            *out_grp = W11_GRP_WEAPON; *out_act = W11_ACT_DEMON_EXIT; *out_mhw_slot = 23u; return true;
        case 4u:  /* 鬼人化(空中) (24) */
            *out_grp = W11_GRP_WEAPON; *out_act = W11_ACT_DEMON_ENTER_3; *out_mhw_slot = 24u; return true;
        case 35u: /* 鬼人回避 (20/21/22/39) */
        {
            float rel = 0.0f;
            bool tilted = wdb_mhw_get_stick_rel_deg(pl, &rel);
            *out_grp = W11_GRP_COMMON;
            if (!tilted || (rel >= -45.0f && rel <= 45.0f)) {
                *out_act = W11_ACT_DEMON_DASH_F; *out_mhw_slot = 20u;
            } else if (rel > 45.0f && rel < 135.0f) {
                *out_act = W11_ACT_DEMON_DASH_L; *out_mhw_slot = 21u;
            } else if (rel < -45.0f && rel > -135.0f) {
                *out_act = W11_ACT_DEMON_DASH_R; *out_mhw_slot = 22u;
            } else {
                /* Back-stick Demon Dash: turn toward stick & perform crisp 37f MHW[20] Demon Dash */
                *out_act = W11_ACT_DEMON_DASH_F; *out_mhw_slot = 20u;
            }
            return true;
        }
        case 17u: /* 回避F (11) */
            *out_grp = W11_GRP_COMMON; *out_act = W11_ACT_ROLL_F; *out_mhw_slot = 11u; return true;
        case 18u: /* 回避L (12) */
            *out_grp = W11_GRP_COMMON; *out_act = W11_ACT_ROLL_L; *out_mhw_slot = 12u; return true;
        case 19u: /* 回避R (13) */
            *out_grp = W11_GRP_COMMON; *out_act = W11_ACT_ROLL_R; *out_mhw_slot = 13u; return true;
        case 33u: /* 回避B -> roll F carrier + MHW 11 */
            *out_grp = W11_GRP_COMMON; *out_act = W11_ACT_ROLL_F; *out_mhw_slot = 11u; return true;
        /* LinkMotion transition bridge (120: Archdemon Flurry I -> Finisher) */
        case 32u: /* LinkMotion 120 */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_a; *out_mhw_slot = 120u; return true;
        /* E5 Option 1: Stable standard aerial spinning blade dance & landings */
        case 5u:  /* ジャンプ斬り (150) */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_n; *out_mhw_slot = 150u; return true;
        case 20u: /* 空中回転乱舞 (151) */
            *out_grp = W11_GRP_WEAPON; *out_act = W11_ACT_SPIN_RUSH_COMBO; *out_mhw_slot = 151u; return true;
        case 63u: /* 空中回転乱舞(縦) (152) */
            *out_grp = W11_GRP_WEAPON; *out_act = W11_ACT_SPIN_RUSH_COMBO; *out_mhw_slot = 152u; return true;
        case 21u: /* 回転乱舞フィニッシュ (153) */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_x; *out_mhw_slot = 153u; return true;
        case 29u: /* ジャンプ斬り着地 (149) */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_n; *out_mhw_slot = 149u; return true;
        case 28u: case 55u: /* 空中乱舞(フィニッシュ)着地 (154) */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_a; *out_mhw_slot = 154u; return true;
        case 30u: case 59u: /* 鬼人空中乱舞(フィニッシュ)着地 (159) */
            *out_grp = W11_GRP_WEAPON; *out_act = alt_x; *out_mhw_slot = 159u; return true;
        default:
            if (nd->primary_slot != 0u) {
                *out_grp = W11_GRP_WEAPON;
                *out_act = demon ? alt_x : alt_n;
                *out_mhw_slot = nd->primary_slot;
                return true;
            }
            return false;
    }
}

/* Dispatch a resolved MHW slot through MHGU change_action + pending MBD bind. */
static bool wdb_mhw_dispatch_clip(void *pl, uint8_t target_fsm_id, uint16_t grp, uint16_t act,
                                  uint16_t mhw_slot, bool demon) {
    const WdbMhwFsmNode *nd = wdb_mhw_find_fsm_node(target_fsm_id);
    uint16_t prev_mhw = g_mhw_rt.cur_mhw_slot;
    uint16_t old_pending = g_mhw_rt.pending_mhw_slot;
    uint16_t old_pgrp    = g_mhw_rt.pending_grp;
    uint16_t old_pact    = g_mhw_rt.pending_act;
    uint32_t old_pseq    = g_mhw_rt.pending_seq;
    uint8_t  old_stage   = g_wdb_demon_x_stage;

    g_mhw_rt.pending_mhw_slot = mhw_slot;
    g_mhw_rt.pending_grp      = grp;
    g_mhw_rt.pending_act      = act;
    g_mhw_rt.pending_seq      = g_frame_seq;
    /* Keep legacy stage variable in sync for HUD/diagnostics */
    if (mhw_slot == 123u)      g_wdb_demon_x_stage = 1u;
    else if (mhw_slot == 114u) g_wdb_demon_x_stage = 2u;
    else if (mhw_slot == 129u) g_wdb_demon_x_stage = 3u;
    else                       g_wdb_demon_x_stage = 0u;

    bool link = (nd && nd->is_link) || target_fsm_id == 74u || target_fsm_id == 75u;
    uint32_t cd = link ? 2u : 4u;
    if (mhw_slot == 111u) cd = 8u;

    if (dispatch_world_action(pl, grp, act, 0u, cd)) {
        g_mhw_rt.prev_mhw_slot       = prev_mhw;
        g_mhw_rt.cur_mhw_slot        = mhw_slot;
        g_mhw_rt.cur_fsm_id          = target_fsm_id;
        g_mhw_rt.mbd_applied_gen     = 0u;
        g_mhw_rt.bind_seq++;
        g_mhw_rt.last_anim_f         = -1.0f;
        g_mhw_rt.floor_last_frame    = -1.0f;
        g_mhw_rt.floor_last_bind_seq = 0xFFFFFFFFu;
        /* Forward / Back-stick Demon Dash (MHW[20]): snap model & target yaw to tilted stick */
        if (target_fsm_id == 35u && mhw_slot == 20u && g_fn_get_stick_yaw) {
            uint16_t stick_mag = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_STICK_MAG);
            if (stick_mag >= 0x32u) {
                uint16_t dash_yaw = (uint16_t)(g_fn_get_stick_yaw(pl) & 0xFFFFu);
                *(volatile uint32_t *)((uint8_t *)pl + UPL_MODEL_YAW)  = (uint32_t)dash_yaw;
                *(volatile uint32_t *)((uint8_t *)pl + UPL_TARGET_YAW) = (uint32_t)dash_yaw;
            }
        }
        g_mhw_rt.sfx_cursor        = 0u;
        g_mhw_rt.vfx_cursor        = 0u;
        g_mhw_rt.last_vis_flags    = 0u;
        g_mhw_rt.last_tl_shake_idx = 0xFFu;
        g_mhw_rt.hit_atk_hand[0]   = 0xFFu;
        g_mhw_rt.hit_atk_hand[1]   = 0xFFu;
        g_mhw_rt.fsm_step_count++;

        if (link) {
            /* LinkMotion node: remember its single unconditional/state target for seamless bridge */
            g_mhw_rt.link_next_fsm = 0xFFu;
            g_mhw_rt.link_bridge_count++;
        } else {
            g_mhw_rt.link_next_fsm = 0xFFu;
        }
        if (mhw_slot == 24u) {
            g_mhw_rt.used_air_demon = 1u;
        }
        if (mhw_slot == 46u || mhw_slot == 23u || mhw_slot == 47u) {
            /* Combo/standing exit demon: ensure engine Demon bit drops cleanly */
            if (demon) {
                g_toggle_stam_grace = 12u;
                trigger_quick_demon_toggle(pl, false);
            }
        }
        if (target_fsm_id == 6u || target_fsm_id == 7u ||
            target_fsm_id == 60u || target_fsm_id == 61u) {
            g_mhw_rt.rs_need_fresh_a = 1u;
            g_mhw_rt.rs_fresh_a_seen = 0u;
        } else {
            g_mhw_rt.rs_need_fresh_a = 0u;
            g_mhw_rt.rs_fresh_a_seen = 0u;
        }
        g_a_consumed_press = true;
        g_input_buf.btn_a  = 0;
        wdb_mhw_clear_buf();
        return true;
    }

    g_mhw_rt.pending_mhw_slot = old_pending;
    g_mhw_rt.pending_grp      = old_pgrp;
    g_mhw_rt.pending_act      = old_pact;
    g_mhw_rt.pending_seq      = old_pseq;
    g_wdb_demon_x_stage       = old_stage;
    return false;
}

static bool wdb_mhw_dispatch_fsm_node(void *pl, uint8_t target_fsm_id, uint16_t cur_grp, uint16_t cur_act,
                                      bool demon, bool arch) {
    uint16_t grp = 0u, act = 0u, mhw_slot = 0u;
    return wdb_mhw_resolve_fsm_target(pl,target_fsm_id,cur_grp,cur_act,demon,arch,&grp,&act,&mhw_slot) &&
           wdb_mhw_dispatch_clip(pl,target_fsm_id,grp,act,mhw_slot,demon);
}

/* B3: Capture raw physical button pulses into MHW two-stage input buffer (gated by even BUF bits) */
static void wdb_mhw_capture_inputs(void *pl, const WdbMhwTlKey *tl, bool free_state,
                                   bool x_now, bool a_now, bool xa_now, bool b_now, bool r_now) {
    /* Decay active buffer timers (max 12 logic frames = 400ms cap, matching MHW buffer window) */
    if (g_mhw_rt.buf_x       > 0u) g_mhw_rt.buf_x--;
    if (g_mhw_rt.buf_xl      > 0u) g_mhw_rt.buf_xl--;
    if (g_mhw_rt.buf_xr      > 0u) g_mhw_rt.buf_xr--;
    if (g_mhw_rt.buf_a       > 0u) g_mhw_rt.buf_a--;
    if (g_mhw_rt.buf_al      > 0u) g_mhw_rt.buf_al--;
    if (g_mhw_rt.buf_ar      > 0u) g_mhw_rt.buf_ar--;
    if (g_mhw_rt.buf_xa      > 0u) g_mhw_rt.buf_xa--;
    if (g_mhw_rt.buf_evade   > 0u) g_mhw_rt.buf_evade--;
    if (g_mhw_rt.buf_demon   > 0u) g_mhw_rt.buf_demon--;
    if (g_mhw_rt.buf_sheathe > 0u) g_mhw_rt.buf_sheathe--;

    uint32_t inp0 = tl ? tl->inp0 : 0u;
    uint32_t inp1 = tl ? tl->inp1 : 0u;
    uint32_t inp5 = tl ? tl->inp5 : 0u;

    /* Determine relative stick half for directional X/A inputs (B5) */
    float rel_deg = 0.0f;
    bool tilted = wdb_mhw_get_stick_rel_deg(pl, &rel_deg);
    bool stick_l = tilted && (rel_deg > 35.0f && rel_deg < 165.0f);
    bool stick_r = tilted && (rel_deg < -35.0f && rel_deg > -165.0f);

    /* Authentic MHW buffer capture: when even BUF bit is open (or free state), latch up to 12 frames;
     * when BUF bit is NOT yet open, allow tiny 2-frame 30Hz cadence grace only (prevents 30Hz drops
     * without prematurely queuing inputs 1 second before cancel windows!). */
    const uint8_t k_open_ttl  = 12u;
    const uint8_t k_grace_ttl = 2u;

    if (xa_now) {
        uint8_t ttl = (free_state || (inp1 & (WDB_INP1_XA_BUF | WDB_INP1_XA_EXE))) ? k_open_ttl : k_grace_ttl;
        g_mhw_rt.buf_xa = ttl;
        g_mhw_rt.buf_x = g_mhw_rt.buf_xl = g_mhw_rt.buf_xr = 0u;
        g_mhw_rt.buf_a = g_mhw_rt.buf_al = g_mhw_rt.buf_ar = 0u;
    } else {
        if (x_now) {
            bool x_ok  = free_state || ((inp0 & (WDB_INP0_X_BUF | WDB_INP0_X_EXE)) != 0u) ||
                         ((inp5 & (WDB_INP5_FLURRY_X_BUF | WDB_INP5_FLURRY_X_EXE)) != 0u);
            bool xl_ok = ((inp0 & (WDB_INP0_XL_BUF | WDB_INP0_XL_EXE)) != 0u);
            bool xr_ok = ((inp0 & (WDB_INP0_XR_BUF | WDB_INP0_XR_EXE)) != 0u);
            g_mhw_rt.buf_x  = x_ok ? k_open_ttl : k_grace_ttl;
            g_mhw_rt.buf_xl = (stick_l && xl_ok) ? k_open_ttl : 0u;
            g_mhw_rt.buf_xr = (stick_r && xr_ok) ? k_open_ttl : 0u;
            g_mhw_rt.buf_a = g_mhw_rt.buf_al = g_mhw_rt.buf_ar = 0u;
        }
        if (a_now) {
            bool a_ok  = free_state || ((inp0 & (WDB_INP0_A_BUF | WDB_INP0_A_EXE)) != 0u);
            bool al_ok = ((inp1 & (WDB_INP1_AL_BUF | WDB_INP1_AL_EXE)) != 0u);
            bool ar_ok = ((inp1 & (WDB_INP1_AR_BUF | WDB_INP1_AR_EXE)) != 0u);
            g_mhw_rt.buf_a  = a_ok ? k_open_ttl : k_grace_ttl;
            g_mhw_rt.buf_al = (stick_l && al_ok) ? k_open_ttl : 0u;
            g_mhw_rt.buf_ar = (stick_r && ar_ok) ? k_open_ttl : 0u;
            g_mhw_rt.buf_x = g_mhw_rt.buf_xl = g_mhw_rt.buf_xr = 0u;
        }
    }
    if (b_now) {
        bool ev_ok = free_state || ((inp0 & (WDB_INP0_EVADE_BUF | WDB_INP0_EVADE_EXE)) != 0u);
        g_mhw_rt.buf_evade = ev_ok ? k_open_ttl : k_grace_ttl;
        g_mhw_rt.buf_x = g_mhw_rt.buf_a = 0u;
    }
    if (r_now) {
        bool r_ok = free_state || ((inp1 & (WDB_INP1_R_BUF | WDB_INP1_R_EXE)) != 0u);
        g_mhw_rt.buf_demon = r_ok ? k_open_ttl : k_grace_ttl;
    }
}

/* B4 + B3: Execute full data-driven wp02_action.fsm step for any active MHW clip.
 * Sets *out_owned = true whenever the MHW FSM is the authoritative owner of this state
 * so legacy try_world_moveset_pre NEVER fights it on the same frame! */
static bool wdb_mhw_try_fsm_step(void *pl, uint16_t grp, uint16_t act,
                                 uint16_t pad_held, bool combo_pending, bool *out_owned) {
    if (out_owned) *out_owned = false;
    if (!g_cfg_world_moveset_on || !g_cfg_m3_mot_on || !g_fn_change_action) return false;

    bool drawn = is_weapon_drawn(pl);
    if (!drawn) {
        /* Never interfere with sheathed crouch, crawl, gather, or sheathed idle/roll! */
        return false;
    }

    const WdbMhwClipDesc *clip = wdb_mhw_get_active_clip(pl);
    bool demon   = is_demon_mode(pl);
    bool arch    = is_archdemon_active(pl);
    uint8_t air  = *(const volatile uint8_t *)((const uint8_t *)pl + UPL_AIRBORNE);
    uint8_t phase = *(const volatile uint8_t *)((const uint8_t *)pl + UPL_ACT_PHASE);
    int32_t gauge = *(const volatile int32_t *)((const uint8_t *)pl + UPL_DEMON_GAUGE);
    float stam   = *(const volatile float *)((const uint8_t *)pl + UPL_STAMINA);
    uint16_t stick_m = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_STICK_MAG);
    float anim_f = get_anim_frame(pl);

    /* Aerial actions have their own contact-driven controller. */
    if (air != 0u) return false;
    g_mhw_rt.used_air_demon = 0u;

    /* Check if currently playing a MHW custom slot */
    uint32_t active_cslot = wdb_get_active_custom_slot(pl);
    uint16_t active_mhw   = (active_cslot != 0u) ? wdb_mhw_from_slot((uint8_t)active_cslot) : 0u;
    bool in_dash = is_known_dash_action(grp, act);
    bool in_roll = is_known_roll_action(grp, act);
    bool in_idle_move = !in_dash && !in_roll && is_ground_idle_move(grp, act, g_dbg_cmd_tbl);

    /* Sync FSM node ID with active MHW clip */
    uint8_t cur_fsm = 0u;
    if (active_mhw != 0u && !in_idle_move) {
        if (active_mhw == g_mhw_rt.cur_mhw_slot && g_mhw_rt.cur_fsm_id != 0u) {
            cur_fsm = g_mhw_rt.cur_fsm_id;
        } else {
            cur_fsm = wdb_mhw_fsm_id_from_slot(active_mhw);
            g_mhw_rt.cur_mhw_slot = active_mhw;
            g_mhw_rt.cur_fsm_id   = cur_fsm;
        }
        clip = wdb_mhw_find_clip(active_mhw);
    } else if (in_idle_move) {
        cur_fsm = 0u; /* 待機2 */
        g_mhw_rt.cur_fsm_id = 0u;
        clip = NULL;
    } else {
        return false; /* Native/unmapped action (e.g. Hunter Arts): fall back cleanly */
    }

    /* Claim sole ownership of this drawn MHW state so legacy router will NOT double-fire */
    if (out_owned) *out_owned = true;
    if (g_cancel_cooldown > 0u) return false;
    /* CRITICAL: On phase 0 of a newly entered action, UPL_ANIM_FRAME still holds the OLD clip's frame! */
    if (!in_idle_move && phase == 0u) return false;

    /* Evaluate exact MHW timeline at (anim_f - optional user cancel offset) */
    float eval_f = anim_f - (float)g_cfg_cancel_frame_offset;
    if (eval_f < 0.0f) eval_f = 0.0f;
    const WdbMhwTlKey *tl = clip ? wdb_mhw_eval_tl(clip, eval_f) : NULL;
    const WdbMhwTlKey *tl_raw = clip ? wdb_mhw_eval_tl(clip, anim_f) : NULL;

    uint32_t inp0 = tl ? tl->inp0 : 0u;
    uint32_t inp1 = tl ? tl->inp1 : 0u;
    uint32_t inp5 = tl ? tl->inp5 : 0u;
    bool in_free_tail = !in_idle_move && tl_raw && ((tl_raw->inp0 & WDB_INP0_FREE_MOVE) != 0u);
    bool free_state = in_idle_move || in_free_tail ||
                      (tl_raw && ((tl_raw->inp6 & WDB_INP6_DRAWN_FREE) != 0u));

    /* 1. Authentic MHW Archdemon Demon Flurry (WP_02::KIJIN_CHAIN) seamless 2-part continuation:
     *    Slot 119 (0..47f, 2 hits 9+9, zero PlMotionInput) automatically continues into
     *    Slot 139 (MBD prev=119 -> start_f=78..183f, 5 hits 7+7+3+17+17 = 69 total MV, 3.54 deg match). */
    const WdbMhwFsmNode *cur_nd = wdb_mhw_find_fsm_node(cur_fsm);
    bool act_end = (clip != NULL) && (anim_f >= (float)clip->frame_count - 2.5f);
    if (cur_fsm == 14u && active_mhw == 119u && clip != NULL &&
        anim_f >= (float)clip->frame_count - 3.5f) {
        return wdb_mhw_dispatch_fsm_node(pl, 12u, grp, act, demon, arch);
    }
    if (cur_nd && cur_nd->is_link && act_end) {
        uint64_t lprops = (1ull << WDB_PROP_ACT_END) | (1ull << WDB_PROP_DRAWN);
        if (demon) lprops |= (1ull << WDB_PROP_DEMON);
        else       lprops |= (1ull << WDB_PROP_NOT_DEMON);
        if (arch)  lprops |= (1ull << WDB_PROP_ARCHDEMON);
        int32_t next_id = wdb_mhw_fsm_select(cur_fsm, lprops);
        if (next_id >= 0 && next_id != (int32_t)cur_fsm) {
            return wdb_mhw_dispatch_fsm_node(pl, (uint8_t)next_id, grp, act, demon, arch);
        }
    }

    /* 2. Authentic MHW Free-Move Return (PlMotionInput.mFlag bit 0: WDB_INP0_FREE_MOVE) */
    if (in_free_tail && stick_m >= 0x32u &&
        g_mhw_rt.buf_x == 0u && g_mhw_rt.buf_a == 0u &&
        g_mhw_rt.buf_xa == 0u && g_mhw_rt.buf_evade == 0u && g_mhw_rt.buf_demon == 0u) {
        if (dispatch_world_action(pl, W11_GRP_MOVE, W11_ACT_MOVE_WALK_RUN, 0u, 2u)) {
            g_mhw_rt.prev_mhw_slot = active_mhw;
            g_mhw_rt.cur_mhw_slot  = demon ? 29u : 4u;
            g_mhw_rt.cur_fsm_id    = 0u;
            return true;
        }
    }

    /* 3. Build 26-bit MHW FSM Property Mask strictly gated by odd EXE permission bits */
    bool allow_single_a = !combo_pending && ((pad_held & UPL_BTN_X) == 0u);
    bool allow_single_x = !combo_pending && ((pad_held & UPL_BTN_A) == 0u);

    float rel_deg = 0.0f;
    bool tilted = wdb_mhw_get_stick_rel_deg(pl, &rel_deg);
    /* MHW レバー左半分 / レバー右半分 is a FULL half-plane partition (neutral defaults Right!) */
    bool half_l = tilted && (rel_deg > 0.0f);
    bool half_r = !half_l;
    /* Side-specific △+← / △+→ (for Demon X2 -> Lever L/R) keeps a +/-45 deg forward cone for Sixfold */
    bool side_l = tilted && (rel_deg > 45.0f && rel_deg < 155.0f);
    bool side_r = tilted && (rel_deg < -45.0f && rel_deg > -155.0f);

    uint64_t props = 0ull;
    if (drawn) props |= (1ull << WDB_PROP_DRAWN);
    else       props |= (1ull << WDB_PROP_SHEATHED);
    if (demon) props |= (1ull << WDB_PROP_DEMON);
    else       props |= (1ull << WDB_PROP_NOT_DEMON);
    if (arch && gauge > 0) props |= (1ull << WDB_PROP_ARCHDEMON);
    if (act_end) props |= (1ull << WDB_PROP_ACT_END);
    props |= (1ull << WDB_PROP_LANDED);
    if (stam < 5.0f) props |= (1ull << WDB_PROP_STAMINA_OUT);
    if (g_mhw_rt.used_air_demon == 0u) props |= (1ull << WDB_PROP_NOT_PREV_AIR_DEMON);
    if (half_l) props |= (1ull << WDB_PROP_STICK_LEFT);
    if (half_r) props |= (1ull << WDB_PROP_STICK_RIGHT);

    /* Gate every command property by exact MHW PlMotionInput odd EXE bit! */
    if (g_mhw_rt.buf_evade > 0u && g_cfg_world_dash_cancel && stam >= 100.0f &&
        (free_state || ((inp0 & WDB_INP0_EVADE_EXE) != 0u))) {
        props |= (1ull << WDB_PROP_EVADE);
    }
    if (g_mhw_rt.buf_demon > 0u && g_toggle_cooldown == 0u &&
        (free_state || ((inp1 & WDB_INP1_R_EXE) != 0u))) {
        props |= (1ull << WDB_PROP_R);
    }
    if (g_mhw_rt.buf_xa > 0u && (demon || (arch && gauge > 0)) &&
        (free_state || ((inp1 & WDB_INP1_XA_EXE) != 0u))) {
        props |= (1ull << WDB_PROP_XA);
    }
    if (allow_single_x && (g_mhw_rt.buf_x > 0u || g_mhw_rt.buf_xl > 0u || g_mhw_rt.buf_xr > 0u)) {
        if (free_state || ((inp0 & WDB_INP0_X_EXE) != 0u) || ((inp5 & WDB_INP5_FLURRY_X_EXE) != 0u)) {
            props |= (1ull << WDB_PROP_X);
            if (!tilted) props |= (1ull << WDB_PROP_X_NEUTRAL);
        }
        if ((g_mhw_rt.buf_xl > 0u || side_l) && ((inp0 & WDB_INP0_XL_EXE) != 0u)) {
            props |= (1ull << WDB_PROP_X_LEFT);
        }
        if ((g_mhw_rt.buf_xr > 0u || side_r) && ((inp0 & WDB_INP0_XR_EXE) != 0u)) {
            props |= (1ull << WDB_PROP_X_RIGHT);
        }
    }
    bool in_rs1 = (cur_fsm == 6u || cur_fsm == 7u || cur_fsm == 60u || cur_fsm == 61u);
    if (allow_single_a && (g_mhw_rt.buf_a > 0u || g_mhw_rt.buf_al > 0u || g_mhw_rt.buf_ar > 0u)) {
        if (in_rs1) {
            /* Strictly require fresh A press after stage-1 entry AND exact MHW A_EXE bit (f >= 39.0) */
            if (g_mhw_rt.rs_fresh_a_seen != 0u && ((inp0 & WDB_INP0_A_EXE) != 0u)) {
                props |= (1ull << WDB_PROP_A);
            }
        } else if (free_state || ((inp0 & WDB_INP0_A_EXE) != 0u) ||
            ((inp1 & (WDB_INP1_AL_EXE | WDB_INP1_AR_EXE)) != 0u)) {
            props |= (1ull << WDB_PROP_A);
        }
    }

    /* Priority 1: R Demon Toggle during recovery (instant or combo-exit 47) */
    if ((props & (1ull << WDB_PROP_R)) != 0ull) {
        if (in_idle_move) {
            if (g_cfg_control_scheme == 1) {
                g_toggle_cooldown   = 12u;
                g_toggle_stam_grace = 12u;
                return wdb_mhw_dispatch_fsm_node(pl, demon ? 23u : 22u, grp, act, demon, arch);
            }
            /* GU R scheme in idle: let vanilla R fire, mapMotionId redirects to MHW[18/23] */
            return false;
        }
        if (g_cfg_quick_demon_toggle && !is_demon_toggle_anim(grp, act)) {
            if (!demon) {
                int32_t r_dst = wdb_mhw_fsm_select(cur_fsm, props);
                uint8_t enter_node = (r_dst == 4) ? 4u : 22u;
                if (wdb_mhw_dispatch_fsm_node(pl, enter_node, grp, act, demon, arch)) {
                    g_toggle_cooldown   = 12u;
                    g_toggle_stam_grace = 12u;
                    return true;
                }
                return false;
            }
            g_toggle_cooldown   = 12u;
            g_toggle_stam_grace = 12u;
            {
                int32_t r_dst = wdb_mhw_fsm_select(cur_fsm, props);
                if (r_dst == 53) {
                    return wdb_mhw_dispatch_fsm_node(pl, 53u, grp, act, demon, arch);
                }
            }
            trigger_quick_demon_toggle(pl, false);
            wdb_mhw_clear_buf();
            clear_cmd_latch(pl);
            return true;
        }
    }

    /* Priority 2: Evade / Demon Dash Cancel (strictly at WDB_INP0_EVADE_EXE) */
    if ((props & (1ull << WDB_PROP_EVADE)) != 0ull && !in_idle_move) {
        uint8_t ev_node = (demon || arch) ? 35u : 17u;
        if (!demon && !arch && tilted) {
            if (rel_deg > 45.0f && rel_deg < 135.0f)       ev_node = 18u;
            else if (rel_deg < -45.0f && rel_deg > -135.0f) ev_node = 19u;
        }
        if (wdb_mhw_dispatch_fsm_node(pl, ev_node, grp, act, demon, arch)) {
            wdb_shared_state.dash_cancel_count++;
            return true;
        }
    }

    /* Priority 3: Query exact compiled wp02_action.fsm graph */
    int32_t next_fsm = -1;
    /* Strict 2-stage Roundslash follow-up across Normal / Demon / Archdemon */
    if (in_rs1 && ((props & (1ull << WDB_PROP_A)) != 0ull)) {
        next_fsm = (cur_fsm == 6u || cur_fsm == 61u) ? 8 : 9;
    } else {
        next_fsm = wdb_mhw_fsm_select(cur_fsm, props);
    }
    /* Once FREE_MOVE has opened (e.g. Sixfold f145, Circle Slash f110, Blade Dance f265, Dash f22),
     * allow any standing FSM 0 opener if cur_fsm has no direct combo edge for the pressed button! */
    if ((next_fsm < 0 || next_fsm == (int32_t)cur_fsm || next_fsm == 0) && in_free_tail && cur_fsm != 0u) {
        next_fsm = wdb_mhw_fsm_select(0u, props);
    }
    if (next_fsm >= 0 && next_fsm != (int32_t)cur_fsm && next_fsm != 0) {
        /* Guard Archdemon Demon Flurry (14/12) when gauge == 0 */
        if ((next_fsm == 14 || next_fsm == 12) && (!arch || gauge <= 0)) {
            return false;
        }
        if (next_fsm == 13 && !g_cfg_world_rush_cancel) {
            return false;
        }
        if (wdb_mhw_dispatch_fsm_node(pl, (uint8_t)next_fsm, grp, act, demon, arch)) {
            if (next_fsm == 13) wdb_shared_state.rush_cancel_count++;
            return true;
        }
    }

    return false;
}

/* Shield active MHW clips from MHGU vanilla plcmd cutting recovery before authentic MHW freeMove frame */
static bool wdb_mhw_should_shield_vanilla_cmd(const void *pl, uint16_t grp, uint16_t act) {
    if (!g_cfg_world_moveset_on || !g_cfg_m3_mot_on) return false;
    uint32_t cslot = wdb_get_active_custom_slot(pl);
    if (cslot == 0u) return false;
    if (grp != W11_GRP_WEAPON && !is_known_dash_action(grp, act) && !is_known_roll_action(grp, act)) {
        return false;
    }
    uint16_t mhw = wdb_mhw_from_slot((uint8_t)cslot);
    const WdbMhwClipDesc *clip = wdb_mhw_find_clip(mhw);
    if (!clip) return false;
    float anim_f = get_anim_frame(pl);
    const WdbMhwTlKey *tl = wdb_mhw_eval_tl(clip, anim_f);
    if (!tl) return false;
    /* Shield until MHW PlMotionInput.mFlag bit 0 (FREE_MOVE) or mFlag6 bit 11 (DRAWN_FREE) opens */
    if (((tl->inp0 & WDB_INP0_FREE_MOVE) == 0u) && ((tl->inp6 & WDB_INP6_DRAWN_FREE) == 0u)) {
        return true;
    }
    return false;
}

/* Identify Demon / Archdemon A-combo Roundslash & Double Roundslash (excludes Normal mode).
 * Matches both MHW retargeted clips (106/107/108/109/145/146/147/148, which run on safe
 * single-segment carriers) and native Demon/Archdemon spin action IDs. */
static bool wdb_is_demon_roundslash_clip(void *pl, uint16_t grp, uint16_t act, const WdbMhwClipDesc *clip) {
    if (grp != W11_GRP_WEAPON) return false;
    if (!is_demon_mode(pl) && !is_archdemon_active(pl)) return false;
    if (clip) {
        uint16_t m = clip->mhw_slot;
        if (m == 106u || m == 107u || m == 108u || m == 109u ||
            m == 145u || m == 146u || m == 147u || m == 148u) {
            return true;
        }
    }
    return (act == W11_ACT_DEMON_SPIN_L || act == W11_ACT_DEMON_SPIN_R ||
            act == W11_ACT_ARCH_SPIN_L  || act == W11_ACT_ARCH_SPIN_R);
}

/* B6: MHW AttackAdjustAngle (20 structs from wp02_param.w02p) + per-frame mTurnSpeed steering */
static void wdb_mhw_apply_turning_pre(void *pl, uint16_t grp, uint16_t act) {
    if (grp != W11_GRP_WEAPON) {
        g_turn_state.active = false;
        return;
    }
    const WdbMhwClipDesc *clip = wdb_mhw_get_active_clip(pl);
    bool demon_roundslash = wdb_is_demon_roundslash_clip(pl, grp, act, clip);
    uint8_t phase = *(const volatile uint8_t *)((const uint8_t *)pl + UPL_ACT_PHASE);
    volatile uint32_t *p_model_yaw  = (volatile uint32_t *)((uint8_t *)pl + UPL_MODEL_YAW);
    volatile uint32_t *p_target_yaw = (volatile uint32_t *)((uint8_t *)pl + UPL_TARGET_YAW);
    uint16_t cur_yaw = (uint16_t)(*p_model_yaw & 0xFFFFu);

    static uint32_t s_last_turn_bind = 0xFFFFFFFFu;
    bool new_attack = !g_turn_state.active ||
                      g_turn_state.grp != grp ||
                      g_turn_state.act != act ||
                      s_last_turn_bind != g_mhw_rt.bind_seq ||
                      (phase == 0u && g_turn_state.last_phase != 0u);

    if (new_attack) {
        s_last_turn_bind = g_mhw_rt.bind_seq;
        bool roundslash = demon_roundslash;
        bool is_rush    = is_known_rush_action(grp, act);
        g_turn_state.active        = true;
        g_turn_state.grp           = grp;
        g_turn_state.act           = act;
        g_turn_state.last_phase    = phase;
        g_turn_state.is_roundslash = roundslash;
        g_turn_state.origin_yaw    = cur_yaw;
        g_turn_state.delta_yaw     = 0;
        g_turn_state.cur_yaw       = cur_yaw;
        g_turn_state.locked_yaw    = cur_yaw;
        g_turn_state.duration      = 0.0f;
        g_turn_state.age           = 0.0f;

        if (!roundslash && g_cfg_world_turning_on && g_fn_get_stick_yaw) {
            uint16_t stick_mag = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_STICK_MAG);
            if (stick_mag >= 0x32u) {
                float max_deg_f = is_rush ? 180.0f
                                          : (float)(is_blade_dance_act(pl, grp, act)
                                                    ? g_cfg_turn_heavy_max_deg
                                                    : g_cfg_turn_normal_max_deg);
                float dur_s = is_rush ? 0.0f : (is_blade_dance_act(pl, grp, act) ? 0.12f : 0.08f);
                /* Pull exact AttackAdjustAngle limit from wp02_param.w02p when clip carries an index;
                 * for Flurry Rush (小陀螺), keep full 360-degree startup selection before locking. */
                if (!is_rush && clip && clip->adj_angle_idx >= 0 && clip->adj_angle_idx < 20) {
                    const WdbMhwAdjustAngle *aa = &k_wdb_mhw_adjust_angles[clip->adj_angle_idx];
                    if (aa->f0 > 1.0f && aa->f0 <= 180.0f) max_deg_f = aa->f0;
                    if (aa->f3 > 0.01f && aa->f3 <= 0.50f) dur_s = aa->f3;
                }
                int32_t max_u16 = (int32_t)(max_deg_f * (65536.0f / 360.0f));
                if (max_u16 > 32767) max_u16 = 32767;
                uint16_t target_yaw = (uint16_t)(g_fn_get_stick_yaw(pl) & 0xFFFFu);
                int32_t diff = (int32_t)(int16_t)(target_yaw - cur_yaw);
                if (diff > max_u16)  diff = max_u16;
                if (diff < -max_u16) diff = -max_u16;
                if (diff != 0) {
                    g_turn_state.delta_yaw  = diff;
                    g_turn_state.locked_yaw = (uint16_t)(cur_yaw + (uint16_t)diff);
                    g_turn_state.duration   = dur_s;
                    g_turn_state.age        = 0.0f;
                    if (dur_s <= 0.0f) wdb_shared_state.turn_adjust_count++;
                }
            }
        }
    } else {
        g_turn_state.last_phase = phase;
        if (demon_roundslash) g_turn_state.is_roundslash = true;
    }

    /* Check per-frame MHW mTurnSpeed (allows continuous mid-attack steering ONLY when LMT permits;
     * Flurry Rush (小陀螺) locks its startup 360-deg direction and never turns mid-spin). */
    float tl_turn_dps = 0.0f;
    if (clip && !is_known_rush_action(grp, act)) {
        const WdbMhwTlKey *tl = wdb_mhw_eval_tl(clip, get_anim_frame(pl));
        if (tl && tl->turn_speed > 0.5f) tl_turn_dps = tl->turn_speed;
    }

    if (g_turn_state.is_roundslash || tl_turn_dps > 0.5f) {
        if (!g_cfg_world_turning_on || !g_fn_get_stick_yaw) return;
        uint16_t stick_mag = *(const volatile uint16_t *)((const uint8_t *)pl + UPL_STICK_MAG);
        if (stick_mag < 0x32u) {
            g_turn_state.cur_yaw    = cur_yaw;
            g_turn_state.locked_yaw = cur_yaw;
            return;
        }
        uint16_t target_yaw = (uint16_t)(g_fn_get_stick_yaw(pl) & 0xFFFFu);
        int32_t diff = (int32_t)(int16_t)(target_yaw - cur_yaw);
        if (diff == 0) {
            g_turn_state.cur_yaw    = cur_yaw;
            g_turn_state.locked_yaw = cur_yaw;
            return;
        }
        float sim_d = *(const volatile float *)((const uint8_t *)pl + UPL_SIM_DELTA);
        float dt = (sim_d > 0.0f && sim_d < 10.0f) ? (sim_d / 60.0f) : (1.0f / 30.0f);
        float step_deg = (tl_turn_dps > 0.5f) ? (tl_turn_dps * dt) : (float)g_cfg_turn_spin_deg;
        if (g_turn_state.is_roundslash && step_deg < (float)g_cfg_turn_spin_deg) {
            step_deg = (float)g_cfg_turn_spin_deg;
        }
        int32_t max_step = (int32_t)(step_deg * (65536.0f / 360.0f));
        if (max_step < 1) max_step = 1;
        if (max_step > 32767) max_step = 32767;
        int32_t step = diff;
        if (step > max_step)  step = max_step;
        if (step < -max_step) step = -max_step;
        uint16_t next_yaw = (uint16_t)(cur_yaw + (uint16_t)step);
        *p_model_yaw  = (uint32_t)next_yaw;
        *p_target_yaw = (uint32_t)next_yaw;
        g_turn_state.cur_yaw    = next_yaw;
        g_turn_state.locked_yaw = next_yaw;
        wdb_shared_state.turn_adjust_count++;
        return;
    }

    /* Non-roundslash attack: advance startup ease-out curve t*(2-t), then lock hard */
    uint16_t desired_yaw = g_turn_state.locked_yaw;
    if (g_turn_state.duration > 0.0f) {
        float sim_d = *(const volatile float *)((const uint8_t *)pl + UPL_SIM_DELTA);
        float dt = (sim_d > 0.0f && sim_d < 10.0f) ? (sim_d / 60.0f) : (1.0f / 30.0f);
        g_turn_state.age += dt;
        float t = g_turn_state.age / g_turn_state.duration;
        if (t >= 1.0f) {
            t = 1.0f;
            g_turn_state.duration = 0.0f;
        }
        float weight = t * (2.0f - t);
        desired_yaw = (uint16_t)(g_turn_state.origin_yaw + (int32_t)((float)g_turn_state.delta_yaw * weight));
        wdb_shared_state.turn_adjust_count++;
    }
    g_turn_state.cur_yaw = desired_yaw;
    *p_model_yaw  = (uint32_t)desired_yaw;
    *p_target_yaw = (uint32_t)desired_yaw;
}
