/* World DB Heavenly Blade Dance. MHGU 1.4.0 offsets from the HBD 1.4.1
 * update (0x5428..5738), joint sampler (0x3318), spawn (0x37c8) and exit
 * (0x2ad4). Only dispatch advances the ride, never render or a second dispatch. */
#define AIR_FIELD(p, off, type) (*(volatile type *)((uint8_t *)(p) + (off)))
#define AIR_U8(p, off) AIR_FIELD(p, off, uint8_t)
#define AIR_U16(p, off) AIR_FIELD(p, off, uint16_t)
#define AIR_U32(p, off) AIR_FIELD(p, off, uint32_t)
#define AIR_F32(p, off) AIR_FIELD(p, off, float)
enum {
    AIR_POS = 0x40, AIR_ROT = 0x50, AIR_VEL = 0x1010, AIR_ACC = 0x1020,
    AIR_AREA = 0x13, AIR_SPIN_ACT = 0x38, AIR_EXIT_ACT = 0x22,
    AIR_JOINT_COUNT = 0x490, AIR_JOINTS = 0x494, AIR_JOINT_SIZE = 0xa0,
    AIR_MAX_JOINTS = 128, AIR_BINS = 12
};
typedef struct { float x, y, z; } AirVec;
typedef enum { AIR_IDLE, AIR_JUMP, AIR_SPIN, AIR_APPROACH, AIR_RIDE, AIR_FINISH, AIR_DONE } AirPhase;
typedef struct {
    AirPhase phase;
    uint8_t area, hand, owned_hit, count;
    uint16_t age, ticks, cooldown, enemy_id;
    void *enemy, *work, *joints;
    uint8_t path[AIR_BINS];
    float distance, start, stop, gravity;
    AirVec direction;
} WdbAir;
static WdbAir g_air;
static uintptr_t g_air_contact;
static void *g_air_spawning;
typedef uint32_t (*AirCollisionFn)(void *, void *, void *, void *, uint32_t, uint32_t, uint32_t, uint32_t);
static AirCollisionFn g_orig_air_collision;
static bool claw_catch_hit(const void *pl, const void *hit);
static void claw_capture(void *em, uintptr_t part, void *pos);

static AirVec air_read(void *p, unsigned off) {
    return (AirVec){AIR_F32(p,off), AIR_F32(p,off+4), AIR_F32(p,off+8)};
}
static void air_write(void *p, unsigned off, AirVec a) {
    AIR_F32(p,off) = a.x;
    AIR_F32(p,off+4) = a.y;
    AIR_F32(p,off+8) = a.z;
}
static AirVec air_sub(AirVec a, AirVec b) {
    return (AirVec){a.x-b.x, a.y-b.y, a.z-b.z};
}
static AirVec air_step(AirVec a, AirVec d, float t) {
    return (AirVec){a.x+d.x*t, a.y+d.y*t, a.z+d.z*t};
}
static float air_length(AirVec d) {
    float square = d.x*d.x + d.y*d.y + d.z*d.z, length;
    __asm__("vsqrt.f32 %0, %1" : "=t"(length) : "t"(square));
    return length;
}
static float air_project(AirVec d, AirVec axis) {
    return d.x*axis.x + d.z*axis.z;
}
static AirVec air_axis(void *em) {
    AirVec q = air_read(em, AIR_ROT);
    float w = AIR_F32(em, AIR_ROT+12);
    AirVec d = {2*(q.x*q.z+q.y*w), 0, 1-2*(q.x*q.x+q.y*q.y)};
    float len = air_length(d);
    if (!(len > 0.01f && len < 2)) return (AirVec){0,0,1};
    return (AirVec){d.x/len,0,d.z/len};
}

/* Heading about Y, approximated to <0.3 degrees without libm. */
static void air_face(void *pl, AirVec d) {
    float x = __builtin_fabsf(d.x), z = __builtin_fabsf(d.z);
    if (!(x+z > 0.01f)) return;
    float r = x < z ? x/z : z/x;
    float yaw = r*(8192.0f + 2848.0f*(1-r));
    if (x > z) yaw = 16384-yaw;
    if (d.z < 0) yaw = 32768-yaw;
    uint16_t a = (uint16_t)(int32_t)(d.x < 0 ? -yaw : yaw);
    AIR_U16(pl,UPL_MODEL_YAW) = a;
    AIR_U16(pl,UPL_TARGET_YAW) = a;
    air_write(pl,AIR_ROT,(AirVec){0,wdb_sin_u16(a >> 1),0});
    AIR_F32(pl,AIR_ROT+12) = wdb_cos_u16(a >> 1);
}

static bool air_allowed(void *pl) {
    return g_cfg_world_moveset_on && g_cfg_m3_mot_on && g_orig_air_collision &&
           g_hook_pma_ok && g_hook_init_hit_ok && g_fn_spawn_hit_ok &&
           g_orig_play_layer && g_fn_change_action && wdb_active_for(pl) &&
           is_demon_mode(pl) && is_weapon_drawn(pl) && AIR_U8(pl,UPL_AIRBORNE) &&
           AIR_FIELD(pl,UPL_HP,int16_t) > 0 && (AIR_U32(pl,UPL_WEAPON_FLAGS)&1) &&
           !(AIR_U8(pl,UPL_ACTION_FORCED)&4) &&
           (AIR_U16(pl,UPL_ACTION_GROUP) == W11_GRP_WEAPON ||
            AIR_U16(pl,UPL_ACTION_GROUP) == W11_GRP_COMMON ||
            AIR_U16(pl,UPL_ACTION_GROUP) == W11_GRP_MOVE);
}

static bool air_attack(uint16_t act) {
    /* Aerial w11 action set (HBD @0x5bf0/5cac + Guild-base Demon aerial 0x23..0x25).
     * Never accept a ground rush hit. */
    switch (act) {
    case 0x1f: case 0x20: case 0x21: case 0x22: case 0x23: case 0x24:
    case 0x25: case 0x26: case 0x2c: case 0x38: case 0x39: case 0x3e:
    case 0x42: case 0x43: return true;
    default: return false;
    }
}

/* main+170968 routes melee to main+176ad0 and supplies the 44-byte hurtpart
 * as stack argument 3. main+169d44 records the actual victim at hit+B0/B4. */
static uint32_t detour_air_collision(void *mgr, void *hit, void *em, void *pos,
                                     uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    void *pl = (void *)g_active_hunter.player;
    bool catch_hit = claw_catch_hit(pl,hit);
    uint8_t type = catch_hit ? AIR_U8(hit,0x3a) : 0;
    if (catch_hit) AIR_U8(hit,0x3a) = 0x42; /* Native contact-only sampler. */
    uint32_t result = g_orig_air_collision(mgr,hit,em,pos,a,b,c,d);
    if (catch_hit) {
        AIR_U8(hit,0x3a) = type;
        if (valid_ptr((uintptr_t)em) && AIR_U32(hit,0xb0) == (uintptr_t)em && AIR_U8(hit,0xb4) == 1)
            claw_capture(em,c,pos);
        return result;
    }
    if (pl && (hit == (uint8_t *)pl+UPL_HITOBJ_MAIN || hit == (uint8_t *)pl+UPL_HITOBJ_SUB) &&
        AIR_U8(pl,UPL_AIRBORNE) && wdb_active_for(pl) && g_air.phase <= AIR_SPIN) {
        static uint32_t s_diag_air_col = 0u;
        if (g_frame_seq - s_diag_air_col >= 4u) {
            s_diag_air_col = g_frame_seq;
            forge_log(FORGE_LOG_INFO,
                      "[WDB_TRACE][AIR_COL] allow=%u grp=%u act=0x%X aatk=%u em=%p hb0=%p hb4=%u h6d=%u h6e=%u own_ok=%u",
                      (unsigned)air_allowed(pl), (unsigned)AIR_U16(pl,UPL_ACTION_GROUP),
                      (unsigned)AIR_U16(pl,UPL_ACTION_ID), (unsigned)air_attack(AIR_U16(pl,UPL_ACTION_ID)),
                      em, (void *)(uintptr_t)AIR_U32(hit,0xb0), (unsigned)AIR_U8(hit,0xb4),
                      (unsigned)AIR_U8(hit,0x6d), (unsigned)AIR_U8(hit,0x6e),
                      (unsigned)(AIR_U32(hit,AIR_U8(hit,0x10) ? 0x70 : 0xc) == (uintptr_t)pl));
        }
    }
    if (!pl || (hit != (uint8_t *)pl+UPL_HITOBJ_MAIN && hit != (uint8_t *)pl+UPL_HITOBJ_SUB) ||
        !air_allowed(pl) || AIR_U16(pl,UPL_ACTION_GROUP) != W11_GRP_WEAPON ||
        !air_attack(AIR_U16(pl,UPL_ACTION_ID)) || !valid_ptr((uintptr_t)em) ||
        AIR_U32(hit,0xb0) != (uintptr_t)em || AIR_U8(hit,0xb4) != 1 ||
        AIR_U8(hit,0x6d) != 1 || AIR_U8(hit,0x6e) ||
        AIR_U32(hit,AIR_U8(hit,0x10) ? 0x70 : 0xc) != (uintptr_t)pl) return result;
    /* Only one pointer is transferred. Relaxed atomics use ARMv7 LDREX/STREX,
     * which are supported by the Forge interpreter. */
    uintptr_t empty = 0;
    __atomic_compare_exchange_n(&g_air_contact, &empty, (uintptr_t)em, false,
                                __ATOMIC_RELAXED, __ATOMIC_RELAXED);
    return result;
}

static bool air_target(void *em, bool initial) {
    uint8_t *mgr = forge_singleton_getInstanceByName("sEnemy");
    if (!valid_ptr((uintptr_t)mgr) || !valid_ptr((uintptr_t)em)) return false;
    unsigned i = 0;
    while (i < 10 && AIR_U32(mgr,0x1c+i*4) != (uintptr_t)em) ++i;
    if (i == 10 || !(AIR_U32(em,0xc)&7) || AIR_U8(em,0xb5f7)) return false;
    uint16_t id = AIR_U16(em,0xb5f0);
    void *work = (void *)AIR_U32(em,0x1428);
    if ((id&0x1000) || !valid_ptr((uintptr_t)work) || AIR_FIELD(work,0x370,int32_t) <= 0) return false;
    if (initial) {
        g_air.enemy_id = id;
        g_air.enemy = em;
        g_air.work = work;
    }
    return g_air.enemy_id == id && g_air.work == work;
}

static AirVec air_joint(unsigned i) {
    return air_read(g_air.joints, AIR_JOINT_SIZE*i+0x40);
}

/* Choose a dorsal joint in each occupied longitudinal band, rejecting limbs,
 * wings and outliers. Keep IDs fixed while resampling world transforms. */
static bool air_path(void *pl, void *em) {
    AirVec root = air_read(em,AIR_POS), axis = air_axis(em);
    AirVec rel = air_sub(air_read(pl,AIR_POS),root);
    if (!(air_length(rel) < 4500)) return false;
    bool from_head = air_project(rel,axis) >= 0;
    g_air.start = from_head ? 320 : -420;
    g_air.stop = from_head ? -420 : 320;
    unsigned n = AIR_U32(em,AIR_JOINT_COUNT);
    g_air.joints = (void *)AIR_U32(em,AIR_JOINTS);
    if (n < 2 || n > 256 || !valid_ptr((uintptr_t)g_air.joints)) return true;
    if (n > AIR_MAX_JOINTS) n = AIR_MAX_JOINTS;
    /* Pass 0: strict dorsal filter for normal/large monsters (rejects wings & outliers).
     * Pass 1: widened fallback ONLY when Pass 0 finds <3 bins (e.g. Gammoth / giant wide monsters). */
    static const struct { float y_max, lat_max, r_max; } k_passes[2] = {
        { 850.0f,  120.0f, 1700.0f },
        { 1500.0f, 320.0f, 2800.0f }
    };
    for (unsigned pass = 0; pass < 2u; ++pass) {
        float y_cap = k_passes[pass].y_max;
        float lat_cap = k_passes[pass].lat_max;
        float r_cap = k_passes[pass].r_max;
        float lo = 0, hi = 0;
        bool has_any = false;
        float longitudinal[AIR_MAX_JOINTS], score[AIR_MAX_JOINTS];
        for (unsigned i=0; i<n; ++i) {
            AirVec p = air_sub(air_joint(i),root);
            float lateral = __builtin_fabsf(p.x*axis.z-p.z*axis.x);
            score[i] = -10000;
            if (!(p.y > 25 && p.y < y_cap && lateral < lat_cap && air_length(p) < r_cap)) continue;
            score[i] = p.y-2*lateral;
            float along = air_project(p,axis);
            longitudinal[i] = along;
            if (!has_any || along < lo) lo = along;
            if (!has_any || along > hi) hi = along;
            has_any = true;
        }
        if (!has_any || hi-lo < 240) continue;
        float best[AIR_BINS];
        uint8_t index[AIR_BINS];
        for (unsigned i=0; i<AIR_BINS; ++i) best[i] = -10000;
        for (unsigned i=0; i<n; ++i) {
            if (score[i] <= -10000) continue;
            unsigned bin = (unsigned)((longitudinal[i]-lo)*(AIR_BINS-0.01f)/(hi-lo));
            if (bin < AIR_BINS && score[i] > best[bin]) {
                best[bin] = score[i];
                index[bin] = (uint8_t)i;
            }
        }
        g_air.count = 0;
        for (unsigned i=0; i<AIR_BINS; ++i) {
            unsigned j = from_head ? AIR_BINS-1-i : i;
            if (best[j] > -10000) g_air.path[g_air.count++] = index[j];
        }
        if (g_air.count >= 3) return true;
        g_air.count = 0;
    }
    return true;
}

/* Arc length is recomputed from the current pose, so a moving or turning
 * monster carries the hunter. Fall back to straight spine axis if a single
 * frame's posed joints glitch instead of dropping the hunter mid-ride. */
static bool air_sample(float distance, AirVec *point, AirVec *dir, float *total) {
    void *em = g_air.enemy;
    AirVec root = air_read(em,AIR_POS);
    if (g_air.count) {
        unsigned n = AIR_U32(em,AIR_JOINT_COUNT);
        if (n > 256 || AIR_U32(em,AIR_JOINTS) != (uintptr_t)g_air.joints) return false;
        float length = 0;
        AirVec prev = {0};
        bool ok = true;
        for (unsigned i=0; i<g_air.count; ++i) {
            if (g_air.path[i] >= n) { ok = false; break; }
            AirVec p = air_joint(g_air.path[i]);
            if (!(air_length(air_sub(p,root)) < 4500)) { ok = false; break; }
            p.y += 36;
            if (i) {
                AirVec delta = air_sub(p,prev);
                float len = air_length(delta);
                if (!(len > 0.1f && len < 1800)) { ok = false; break; }
                if (distance >= length) {
                    *dir = (AirVec){delta.x/len, delta.y/len, delta.z/len};
                    *point = air_step(prev,*dir,clampf(distance-length,0,len));
                }
                length += len;
            }
            prev = p;
        }
        if (ok && length >= 120 && length <= 10000) {
            *total = length;
            return true;
        }
    }
    AirVec axis = air_axis(em);
    *total = __builtin_fabsf(g_air.stop-g_air.start);
    *dir = g_air.start < g_air.stop ? axis : (AirVec){-axis.x,0,-axis.z};
    *point = air_step(air_step(root,axis,g_air.start),*dir,clampf(distance,0,*total));
    point->y += 185;
    return true;
}

static void air_clear_hit(void *pl) {
    if (pl && g_air.owned_hit) {
        unsigned off = g_air.owned_hit == 1 ? UPL_HITOBJ_MAIN : UPL_HITOBJ_SUB;
        if (AIR_U32(pl,off+0x70) == (uintptr_t)pl && AIR_F32(pl,off+0x5c) == 0)
            AIR_U8(pl,off+5) = 0;
    }
    g_air.owned_hit = 0;
}

/* The caller already validated player generation, or supplied NULL on despawn. */
static void wdb_air_reset(void *pl) {
    if (g_air.phase >= AIR_SPIN && g_air.phase <= AIR_FINISH) {
        if (pl) {
            AirVec p = air_read(pl, AIR_POS);
            forge_log(FORGE_LOG_INFO,
                      "[WDB_TRACE][AIR_RESET] ph=%u grp=%u act=0x%X act_ph=%u airb=%u dem=%u frc=0x%X cslot=%u f=%.1f pos=(%.0f,%.0f,%.0f) vy=%.2f",
                      (unsigned)g_air.phase, (unsigned)AIR_U16(pl,UPL_ACTION_GROUP), (unsigned)AIR_U16(pl,UPL_ACTION_ID),
                      (unsigned)AIR_U8(pl,UPL_ACT_PHASE), (unsigned)AIR_U8(pl,UPL_AIRBORNE), (unsigned)is_demon_mode(pl),
                      (unsigned)AIR_U8(pl,UPL_ACTION_FORCED), (unsigned)wdb_get_active_custom_slot(pl),
                      get_anim_frame(pl), p.x, p.y, p.z, AIR_F32(pl,AIR_VEL+4));
        } else {
            forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_RESET] ph=%u pl=NULL", (unsigned)g_air.phase);
        }
    }
    air_clear_hit(pl);
    if (pl && (g_air.phase == AIR_APPROACH || g_air.phase == AIR_RIDE) &&
        AIR_U8(pl,UPL_AIRBORNE) && AIR_U8(pl,AIR_AREA) == g_air.area &&
        AIR_F32(pl,AIR_ACC+4) == 0 && AIR_FIELD(pl,UPL_HP,int16_t) > 0)
        AIR_F32(pl,AIR_ACC+4) = g_air.gravity;
    if (g_air.phase >= AIR_SPIN && g_air.phase <= AIR_FINISH) {
        g_mhw_rt.cur_fsm_id = 0;
        g_mhw_rt.prev_mhw_slot = g_mhw_rt.cur_mhw_slot = 0;
    }
    __builtin_memset_inline(&g_air,0,sizeof(g_air));
    __atomic_store_n(&g_air_contact,0,__ATOMIC_RELAXED);
    g_air_spawning = NULL;
}

static void air_done(void *pl) {
    wdb_air_reset(pl);
    g_air.area = AIR_U8(pl,AIR_AREA);
    g_air.phase = AIR_DONE; /* require a new takeoff */
}

static void wdb_air_watchdog(void *pl) {
    if (g_air.phase != AIR_IDLE &&
        (!air_allowed(pl) || AIR_U8(pl,AIR_AREA) != g_air.area))
        wdb_air_reset(pl);
}

static void air_takeoff(void *pl) {
    clear_input_buf();
    g_a_consumed_press = g_x_consumed_press = false;
    wdb_mhw_reset_runtime(pl);
    g_mhw_rt.last_area = g_air.area = AIR_U8(pl,AIR_AREA);
    g_air.phase = AIR_JUMP;
}

static bool wdb_air_command(void *pl, uint16_t grp) {
    wdb_air_watchdog(pl);
    if (!AIR_U8(pl,UPL_AIRBORNE)) {
        __atomic_store_n(&g_air_contact,0,__ATOMIC_RELAXED);
        return false;
    }
    if (!air_allowed(pl)) return false;
    if (g_air.phase == AIR_IDLE) air_takeoff(pl);
    /* Native airborne inputs own ordinary jumps. No button confirms a hit. */
    if (grp != W11_GRP_WEAPON || g_air.phase == AIR_JUMP || g_air.phase == AIR_DONE)
        g_orig_exec_command(pl);
    else if (g_air.phase == AIR_APPROACH || g_air.phase == AIR_RIDE)
        clear_cmd_latch(pl);
    return true;
}

static bool air_bind_blend(void *pl, uint8_t slot, float blend) {
    if (!wdb_mot_ensure_bank(pl) || !g_fn_rmot_has_slot(g_mot_lmt_res,slot)) return false;
    /* setMotion accepts decimal bank*1000+slot, then vt[BC] packs it. */
    g_orig_play_layer(pl,0,g_mot_bound_bank*1000u+slot,0x81,blend,0,1);
    if (wdb_get_active_custom_slot(pl) != slot) return false;
    g_mhw_rt.prev_mhw_slot = g_mhw_rt.cur_mhw_slot;
    g_mhw_rt.cur_mhw_slot = wdb_mhw_from_slot(slot);
    g_mhw_rt.cur_fsm_id = wdb_mhw_fsm_id_from_slot(g_mhw_rt.cur_mhw_slot);
    ++g_mhw_rt.bind_seq;
    return true;
}

static bool air_bind(void *pl, uint8_t slot) {
    return air_bind_blend(pl, slot, 2.0f);
}

static bool air_carrier(void *pl, uint8_t slot) {
    if (!wdb_mot_ensure_bank(pl) || !g_fn_rmot_has_slot(g_mot_lmt_res,slot)) return false;
    if (AIR_U16(pl,UPL_ACTION_GROUP) != W11_GRP_WEAPON ||
        AIR_U16(pl,UPL_ACTION_ID) != AIR_SPIN_ACT) {
        if (!dispatch_world_action(pl,W11_GRP_WEAPON,AIR_SPIN_ACT,0,0)) return false;
    }
    /* main+11be08c is phase 2: PMA + native landing check. Skip the vault
     * wind-up and second launch impulse (phase 0/1) on an existing jump. */
    if (!air_bind(pl,slot)) return false;
    AIR_U8(pl,UPL_ACT_PHASE) = 2;
    return true;
}

static void air_spawn(void *pl, unsigned mv) {
    unsigned hand = g_air.hand;
    uint8_t *hit = (uint8_t *)pl + (hand ? UPL_HITOBJ_SUB : UPL_HITOBJ_MAIN);
    uint8_t *other = (uint8_t *)pl + (hand ? UPL_HITOBJ_MAIN : UPL_HITOBJ_SUB);
    uint32_t flags = AIR_U32(pl,0x1c), a = AIR_U32(pl,0x4f4), b = AIR_U32(pl,0x4fc);
    AIR_U32(pl,0x1c) = AIR_U32(pl,0x4f4) = AIR_U32(pl,0x4fc) = 0;
    g_air_spawning = hit;
    g_fn_spawn_hit(pl,hand,104-(int)hand,8);
    g_air_spawning = NULL;
    AIR_U32(pl,0x1c) = flags;
    AIR_U32(pl,0x4f4) = a;
    AIR_U32(pl,0x4fc) = b;
    /* Final per-contact MV, never passed through the ground MV multiplier.
     * main+177db8..177e04 uses bit 31 and +A4 for explicit mount buildup. */
    AIR_U16(hit,HITOBJ_OFF_MV) = (uint16_t)mv;
    AIR_U32(hit,0x40) |= 0x80000000u;
    AIR_U8(hit,0xa4) = 1;
    AIR_F32(hit,0x5c) = 0;
    AIR_F32(hit,0x60) = hand ? 4 : 5;
    AIR_U8(hit,5) = 1;
    AIR_U8(other,5) = 0;
    g_air.owned_hit = (uint8_t)(hand+1);
    g_air.hand ^= 1;
    g_air.cooldown = hand ? 4 : 6;
    ++g_custom_hit_count;
}

static bool air_begin(void *pl, void *em) {
    if (!air_target(em,true)) {
        forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_BEGIN_FAIL] reason=target em=%p", em);
        return false;
    }
    if (!air_path(pl,em)) {
        forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_BEGIN_FAIL] reason=path em=%p", em);
        return false;
    }
    AirVec p, direction;
    float length;
    AirVec plp = air_read(pl,AIR_POS);
    if (!air_sample(0,&p,&direction,&length)) {
        forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_BEGIN_FAIL] reason=sample cnt=%u", (unsigned)g_air.count);
        return false;
    }
    float d0 = air_length(air_sub(p,plp));
    if (!(d0 < 2600)) {
        forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_BEGIN_FAIL] reason=dist d0=%.1f", d0);
        return false;
    }
    float gravity = AIR_F32(pl,AIR_ACC+4);
    if (!air_carrier(pl,WDB_MOT_AIR_SPIN_V)) {
        forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_BEGIN_FAIL] reason=carrier grp=%u act=0x%X cslot=%u",
                  (unsigned)AIR_U16(pl,UPL_ACTION_GROUP), (unsigned)AIR_U16(pl,UPL_ACTION_ID),
                  (unsigned)wdb_get_active_custom_slot(pl));
        return false;
    }
    g_air.gravity = gravity < 0 && gravity > -10 ? gravity : -0.3f;
    g_air.phase = AIR_APPROACH;
    g_air.ticks = g_air.cooldown = 0;
    air_write(pl, AIR_VEL, (AirVec){0.0f, 1.0f, 0.0f});
    air_write(pl, AIR_ACC, (AirVec){0.0f, 0.0f, 0.0f});
    AIR_U8(pl, 0x4b6) &= (uint8_t)~4u;
    AIR_U8(pl, UPL_AIRBORNE) = 2;
    AIR_U8(pl, UPL_ACT_PHASE) = 2;
    AIR_U8(pl,UPL_HITOBJ_MAIN+5) = AIR_U8(pl,UPL_HITOBJ_SUB+5) = 0;
    g_air.owned_hit = 0;
    forge_log(FORGE_LOG_INFO,
              "[WDB_TRACE][AIR_BEGIN] OK em=%p cnt=%u len=%.0f d0=%.0f pl=(%.0f,%.0f,%.0f) pt=(%.0f,%.0f,%.0f) cslot=%u",
              em, (unsigned)g_air.count, length, d0, plp.x, plp.y, plp.z, p.x, p.y, p.z,
              (unsigned)wdb_get_active_custom_slot(pl));
    return true;
}

static void air_finish(void *pl) {
    air_clear_hit(pl);
    AirVec d = g_air.direction;
    d.y = 0;
    float horizontal = air_length(d);
    if (horizontal > 0.01f) {
        d.x /= horizontal;
        d.z /= horizontal;
    }
    g_air.phase = AIR_FINISH;
    g_air.ticks = 0;
    AIR_U16(pl,UPL_TARGET_YAW) = AIR_U16(pl,UPL_MODEL_YAW);
    air_write(pl,AIR_VEL,(AirVec){5*d.x,-3,5*d.z});
    air_write(pl,AIR_ACC,(AirVec){0,-0.3f,0});
    if (!dispatch_world_action(pl,W11_GRP_WEAPON,AIR_EXIT_ACT,0,0))
        air_done(pl);
}

static void air_move(void *pl) {
    AirVec point, dir;
    float total;
    if (!air_target(g_air.enemy,false) || !air_sample(g_air.distance,&point,&dir,&total)) {
        forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_MOVE_ABORT] reason=target_or_sample ph=%u dist=%.0f", (unsigned)g_air.phase, g_air.distance);
        air_done(pl);
        return;
    }
    AirVec pos = air_read(pl,AIR_POS);
    AirVec delta = air_sub(point,pos);
    float step = air_length(delta);
    if (!(step < (g_air.phase == AIR_APPROACH ? 2600.0f : 900.0f))) {
        forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_MOVE_ABORT] reason=step_oob ph=%u step=%.0f pl=(%.0f,%.0f,%.0f) pt=(%.0f,%.0f,%.0f)",
                  (unsigned)g_air.phase, step, pos.x, pos.y, pos.z, point.x, point.y, point.z);
        air_done(pl);
        return;
    }
    if (g_air.phase == AIR_APPROACH) {
        if (++g_air.ticks > 64) {
            forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_MOVE_ABORT] reason=approach_timeout step=%.0f", step);
            air_done(pl);
            return;
        }
        /* Approach briskly (75 cm/f) and enter AIR_RIDE as soon as within 150 cm
         * of the spine start (or after 16 frames max) so monster head oscillation
         * or body-radius offset can never stall AIR_APPROACH into timeout. */
        if (step > 150.0f && g_air.ticks < 16u) {
            point = air_step(pos,delta,75.0f/step);
        } else {
            g_air.phase = AIR_RIDE;
            g_air.ticks = 0;
            forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_MOVE] ENTER_RIDE step=%.0f total=%.0f cnt=%u pt=(%.0f,%.0f,%.0f)",
                      step, total, (unsigned)g_air.count, point.x, point.y, point.z);
        }
    }
    if (AIR_F32(pl,UPL_CUR_MOTION_FRAME) >= 31.0f || AIR_U8(pl,UPL_ACT_PHASE) == 3 ||
        wdb_get_active_custom_slot(pl) != WDB_MOT_AIR_SPIN_V) {
        if (!air_carrier(pl,WDB_MOT_AIR_SPIN_V)) {
            forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_MOVE_ABORT] reason=rebind_fail cslot=%u", (unsigned)wdb_get_active_custom_slot(pl));
            air_done(pl);
            return;
        }
    }
    air_write(pl,AIR_POS,point);
    /* Action 0x38 phase 2 (0x013BE0AC) skips native landing check 0x4a84d8 only when VEL.y > 0. */
    air_write(pl,AIR_VEL,(AirVec){0.0f, 1.0f, 0.0f});
    air_write(pl,AIR_ACC,(AirVec){0});
    AIR_U8(pl,0x4b6) &= (uint8_t)~4u;
    AIR_U8(pl,UPL_AIRBORNE) = 2;
    AIR_U8(pl,UPL_ACT_PHASE) = 2;
    air_face(pl,dir);
    g_air.direction = dir;
    if ((g_air.ticks & 3u) == 1u) {
        forge_log(FORGE_LOG_INFO,
                  "[WDB_TRACE][AIR_MOVE] ph=%u t=%u grp=%u act=0x%X ap=%u f=%.1f dist=%.0f/%.0f step=%.0f pt=(%.0f,%.0f,%.0f) b4b6=0x%02X",
                  (unsigned)g_air.phase, (unsigned)g_air.ticks, (unsigned)AIR_U16(pl,UPL_ACTION_GROUP),
                  (unsigned)AIR_U16(pl,UPL_ACTION_ID), (unsigned)AIR_U8(pl,UPL_ACT_PHASE),
                  AIR_F32(pl,UPL_CUR_MOTION_FRAME), g_air.distance, total, step,
                  point.x, point.y, point.z, (unsigned)AIR_U8(pl,0x4b6));
    }
    if (g_air.phase != AIR_RIDE) return;
    /* Exact HBD v1.4.1 (0x1D54..0x1E38) speed calibrated for 60Hz dispatch:
     * HBD v1.4.1 runs at 30Hz (20.1..26.2 cm/30Hz-frame; straight 17.3 cm/30Hz-frame).
     * Halving per-tick step to 10.05..13.10 cm/60Hz-tick (straight 8.65) matches
     * HBD v1.4.1's real-time spine ride speed 1:1. */
    float ride_speed;
    unsigned max_ride;
    if (g_air.count) {
        float t = clampf((total - 550.0f) / 900.0f, 0.0f, 1.0f);
        ride_speed = 10.05f + t * 3.05f;
        max_ride = (unsigned)(total / ride_speed) + 32u;
        if (max_ride < 96u) max_ride = 96u;
        if (max_ride > 560u) max_ride = 560u;
    } else {
        ride_speed = 8.65f;
        max_ride = (unsigned)(total / ride_speed) + 32u;
        if (max_ride < 56u) max_ride = 56u;
        if (max_ride > 180u) max_ride = 180u;
    }
    if (++g_air.ticks > max_ride) {
        forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_MOVE_ABORT] reason=ride_timeout t=%u max=%u", (unsigned)g_air.ticks, max_ride);
        air_done(pl);
        return;
    }
    if (g_air.distance >= total) {
        forge_log(FORGE_LOG_INFO, "[WDB_TRACE][AIR_MOVE] REACHED_END dist=%.0f total=%.0f -> air_finish", g_air.distance, total);
        air_finish(pl);
        return;
    }
    if (g_air.cooldown) --g_air.cooldown;
    if (!g_air.cooldown) air_spawn(pl,5);
    g_air.distance += ride_speed;
}

static void wdb_air_dispatch(void *pl, bool rush) {
    void *contact = (void *)__atomic_exchange_n(&g_air_contact,0,__ATOMIC_RELAXED);
    if (!air_allowed(pl) || (g_air.phase && g_air.area != AIR_U8(pl,AIR_AREA))) {
        wdb_air_reset(pl);
        return;
    }
    if (g_air.phase == AIR_DONE) return;
    uint16_t grp = AIR_U16(pl,UPL_ACTION_GROUP), act = AIR_U16(pl,UPL_ACTION_ID);
    {
        static uint32_t s_diag_air_disp = 0u;
        if (g_cfg_log_transitions && (contact || rush || g_air.phase == AIR_IDLE) && (g_frame_seq - s_diag_air_disp >= 8u)) {
            s_diag_air_disp = g_frame_seq;
            forge_log(FORGE_LOG_INFO,
                      "[world_db_diag] air_disp: ph=%u grp=%u act=0x%X aatk=%u rush=%u contact=%p cslot=%u",
                      (unsigned)g_air.phase, (unsigned)grp, (unsigned)act, (unsigned)air_attack(act),
                      (unsigned)rush, contact, (unsigned)wdb_get_active_custom_slot(pl));
        }
    }
    if (g_air.phase == AIR_IDLE) air_takeoff(pl);
    if (++g_air.age > 800) { air_done(pl); return; }
    if (g_air.phase == AIR_JUMP && rush && !contact) {
        if (!air_carrier(pl,WDB_MOT_AIR_SPIN)) { air_done(pl); return; }
        g_air.phase = AIR_SPIN;
        g_air.ticks = 0;
        return;
    }
    if (g_air.phase == AIR_FINISH) {
        if (grp != W11_GRP_WEAPON || act != AIR_EXIT_ACT ||
            !air_target(g_air.enemy,false) || ++g_air.ticks > 32) {
            air_done(pl);
            return;
        }
        /* Bind after the native finisher initializes, with normal falling physics. */
        if (g_air.ticks == 1 && !air_bind(pl,WDB_MOT_AIR_SPIN_FINISH)) {
            air_done(pl);
            return;
        }
        if (g_air.ticks == 7 || g_air.ticks == 9) air_spawn(pl,12);
        return;
    }
    if (g_air.phase != AIR_JUMP && (grp != W11_GRP_WEAPON || act != AIR_SPIN_ACT)) {
        forge_log(FORGE_LOG_INFO,
                  "[WDB_TRACE][AIR_DISP_ABORT] reason=grp_act_changed ph=%u grp=%u act=0x%X ap=%u airb=%u cslot=%u",
                  (unsigned)g_air.phase, (unsigned)grp, (unsigned)act,
                  (unsigned)AIR_U8(pl,UPL_ACT_PHASE), (unsigned)AIR_U8(pl,UPL_AIRBORNE),
                  (unsigned)wdb_get_active_custom_slot(pl));
        air_done(pl);
        return;
    }
    if ((g_air.phase == AIR_JUMP || g_air.phase == AIR_SPIN) &&
        contact && grp == W11_GRP_WEAPON && air_attack(act)) {
        if (!air_begin(pl,contact)) { air_done(pl); return; }
    }
    if (g_air.phase == AIR_SPIN) {
        if (++g_air.ticks > 22) { air_done(pl); return; }
        if (g_air.ticks == 5 || g_air.ticks == 9 || g_air.ticks == 12 || g_air.ticks == 18)
            air_spawn(pl,10);
    } else if (g_air.phase == AIR_APPROACH || g_air.phase == AIR_RIDE) {
        air_move(pl);
    }
}

#undef AIR_FIELD
#undef AIR_U8
#undef AIR_U16
#undef AIR_U32
#undef AIR_F32
