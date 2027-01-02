/* Iceborne Dual Blades Clutch Claw Uppercut. Motion frames use the LMT's 60 Hz
 * timebase. Dispatch advances the move once per logic update. */
#define CLAW_FIELD(p, off, type) (*(volatile type *)((uint8_t *)(p) + (off)))
#define CLAW_U8(p, off) CLAW_FIELD(p, off, uint8_t)
#define CLAW_U16(p, off) CLAW_FIELD(p, off, uint16_t)
#define CLAW_U32(p, off) CLAW_FIELD(p, off, uint32_t)
#define CLAW_F32(p, off) CLAW_FIELD(p, off, float)
#define CLAW_GAME_FP __attribute__((pcs("aapcs-vfp")))

typedef enum { CLAW_IDLE, CLAW_LINK, CLAW_SHOT, CLAW_PULL, CLAW_CLING, CLAW_FINISH, CLAW_FLIP, CLAW_FALL, CLAW_LAND } ClawPhase;
typedef struct {
    void *enemy, *work;
    uint16_t id;
    uint8_t area, zone;
} ClawPart;
typedef struct {
    void *enemy;
    AirVec point;
    uint16_t bone_a, bone_b;
    uint8_t zone;
} ClawContact;
typedef struct {
    ClawPhase phase;
    uint8_t slot, area, next_hit, owned_hits, cancel;
    uint16_t age, carrier, bone;
    ClawPart target;
    AirVec anchor;
    float ground_y, last_frame;
    uint64_t cling_deadline;
} WdbClaw;
typedef struct {
    ClawPart part;
    uint64_t expires;
    uint64_t marked_at;
    uint16_t bone;
    uint16_t _pad;
    AirVec   anchor;
    uint32_t next_fx_frame;
    uint8_t  burst_pending;
    uint8_t  warn_toggle;
} ClawMark;

static WdbClaw g_claw;
static ClawContact g_claw_contact;
static ClawMark g_claw_marks[16];
static uint32_t g_claw_lock, g_claw_quest;
static void *g_claw_spawning;
static void claw_recover(void *pl);
typedef uint64_t (*ClawClockFn)(void);
static ClawClockFn g_claw_ticks, g_claw_frequency;
typedef uint32_t (*ClawHpFn)(void *, int32_t, uint32_t);
typedef uint32_t (*ClawIncomingFn)(void *);
typedef float (CLAW_GAME_FP *ClawMeleeFn)(void *, void *, const uint8_t *, uint8_t *, float, float, void *, uint32_t);
typedef uint32_t (*WdbAct38Fn)(void *, uint32_t);
typedef void (*WdbPosLock1Fn)(void *);
typedef uint32_t (*WdbPosLock4RetFn)(void *, uint32_t, uint32_t, uint32_t);
typedef void (*WdbPosLock4Fn)(void *, void *, uint32_t, uint32_t);
static ClawHpFn g_orig_claw_hp;
static ClawIncomingFn g_orig_claw_evade, g_orig_claw_reaction;
static ClawMeleeFn g_orig_claw_melee;
static WdbAct38Fn g_orig_act38;
static WdbPosLock1Fn g_orig_pos_lock0, g_orig_pos_lock2;
static WdbPosLock4RetFn g_orig_pos_lock1;
static WdbPosLock4Fn g_orig_pos_lock3;
static fn_change_action_t g_orig_trace_chgact;
static uint32_t g_trace_act38_calls;

static void detour_trace_chgact(void *pl, uint32_t grp, uint32_t act, uint32_t flags) {
    if (pl && pl == (void *)g_active_hunter.player &&
        (g_air.phase >= AIR_SPIN || g_claw.phase != CLAW_IDLE)) {
        uint32_t lr = (uint32_t)(uintptr_t)__builtin_return_address(0);
        AirVec p = air_read(pl, AIR_POS);
        forge_log(FORGE_LOG_INFO,
                  "[WDB_TRACE][CHGACT] lr=0x%08X grp=%u->%u act=0x%X->0x%X flg=0x%X air_ph=%u claw_ph=%u airb=%u ap=%u pos=(%.0f,%.0f,%.0f) vy=%.2f",
                  lr, (unsigned)CLAW_U16(pl,UPL_ACTION_GROUP), (unsigned)grp,
                  (unsigned)CLAW_U16(pl,UPL_ACTION_ID), (unsigned)act, (unsigned)flags,
                  (unsigned)g_air.phase, (unsigned)g_claw.phase,
                  (unsigned)CLAW_U8(pl,UPL_AIRBORNE), (unsigned)CLAW_U8(pl,UPL_ACT_PHASE),
                  p.x, p.y, p.z, CLAW_F32(pl,AIR_VEL+4));
    }
    g_orig_trace_chgact(pl, grp, act, flags);
}

static bool wdb_pos_lock_active(const void *pl) {
    if (!pl || pl != (const void *)g_active_hunter.player) return false;
    if (g_air.phase == AIR_APPROACH || g_air.phase == AIR_RIDE) return true;
    if (g_claw.phase == CLAW_PULL || g_claw.phase == CLAW_CLING || g_claw.phase == CLAW_FINISH) return true;
    return false;
}

static bool wdb_claw_fall_guard_active(const void *pl) {
    if (!pl || pl != (const void *)g_active_hunter.player) return false;
    return g_claw.phase == CLAW_FLIP || g_claw.phase == CLAW_FALL;
}

static uint32_t detour_act38(void *pl, uint32_t arg1) {
    if (wdb_claw_fall_guard_active(pl)) {
        /* Preserve native gravity (0x00739F4C) and landing check (0x004A84D8 -> 0x10A)
         * during CLAW_FLIP / CLAW_FALL, while clearing pl[0x4b6] bit 2 so 0x013BE0DC
         * isMotionEnd() never overrides MHW[342]/MHW[343] with vanilla 5026 (phase 3). */
        CLAW_U8(pl, 0x4b6) &= (uint8_t)~4u;
        if (CLAW_U8(pl, UPL_ACT_PHASE) == 3u) CLAW_U8(pl, UPL_ACT_PHASE) = 2u;
        uint32_t ret = g_orig_act38(pl, arg1);
        if (CLAW_U16(pl, UPL_ACTION_GROUP) == W11_GRP_WEAPON &&
            CLAW_U16(pl, UPL_ACTION_ID) == AIR_SPIN_ACT) {
            CLAW_U8(pl, 0x4b6) &= (uint8_t)~4u;
            if (CLAW_U8(pl, UPL_ACT_PHASE) == 3u) CLAW_U8(pl, UPL_ACT_PHASE) = 2u;
        }
        return ret;
    }
    if (!wdb_pos_lock_active(pl)) return g_orig_act38(pl, arg1);
    ++g_trace_act38_calls;
    if (g_trace_act38_calls == 1u || (g_trace_act38_calls & 15u) == 0u) {
        AirVec p = air_read(pl, AIR_POS);
        forge_log(FORGE_LOG_INFO,
                  "[WDB_TRACE][ACT38] cnt=%u air_ph=%u claw_ph=%u ap=%u airb=%u b4b6=0x%02X pos=(%.0f,%.0f,%.0f) vy=%.2f",
                  g_trace_act38_calls, (unsigned)g_air.phase, (unsigned)g_claw.phase,
                  (unsigned)CLAW_U8(pl,UPL_ACT_PHASE), (unsigned)CLAW_U8(pl,UPL_AIRBORNE),
                  (unsigned)CLAW_U8(pl,0x4b6), p.x, p.y, p.z, CLAW_F32(pl,AIR_VEL+4));
    }
    /* Exact HBD v1.4.1 Hook 7 (0x013bde84) anti-fall & position-lock guard:
     * Keep VEL.y > 0 so 0x013be0b4 skips landing check 0x004a84d8, clear pl[0x4b6] bit 2
     * so 0x013be0dc isMotionEnd() never enters phase 3, and restore pos after 0x00739f4c. */
    AirVec saved_pos = air_read(pl, AIR_POS);
    air_write(pl, AIR_ACC, (AirVec){0.0f, 0.0f, 0.0f});
    air_write(pl, AIR_VEL, (AirVec){0.0f, 1.0f, 0.0f});
    CLAW_U8(pl, 0x4b6) &= (uint8_t)~4u;
    CLAW_U8(pl, UPL_AIRBORNE) = 2;
    CLAW_U8(pl, UPL_ACT_PHASE) = 2;
    uint32_t ret = g_orig_act38(pl, arg1);
    air_write(pl, AIR_POS, saved_pos);
    air_write(pl, AIR_ACC, (AirVec){0.0f, 0.0f, 0.0f});
    air_write(pl, AIR_VEL, (AirVec){0.0f, 1.0f, 0.0f});
    CLAW_U8(pl, 0x4b6) &= (uint8_t)~4u;
    CLAW_U8(pl, UPL_AIRBORNE) = 2;
    CLAW_U8(pl, UPL_ACT_PHASE) = 2;
    return ret;
}

static void detour_pos_lock0(void *a0) {
    void *pl = (void *)g_active_hunter.player;
    bool lock = wdb_pos_lock_active(pl);
    uint32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0;
    if (lock) {
        s0 = CLAW_U32(pl, 0x3c); s1 = CLAW_U32(pl, 0x40);
        s2 = CLAW_U32(pl, 0x44); s3 = CLAW_U32(pl, 0x48);
    }
    g_orig_pos_lock0(a0);
    if (lock) {
        CLAW_U32(pl, 0x3c) = s0; CLAW_U32(pl, 0x40) = s1;
        CLAW_U32(pl, 0x44) = s2; CLAW_U32(pl, 0x48) = s3;
    }
}

static uint32_t detour_pos_lock1(void *a0, uint32_t a1, uint32_t a2, uint32_t a3) {
    void *pl = (void *)g_active_hunter.player;
    bool lock = wdb_pos_lock_active(pl);
    uint32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0;
    if (lock) {
        s0 = CLAW_U32(pl, 0x3c); s1 = CLAW_U32(pl, 0x40);
        s2 = CLAW_U32(pl, 0x44); s3 = CLAW_U32(pl, 0x48);
    }
    uint32_t ret = g_orig_pos_lock1(a0, a1, a2, a3);
    if (lock) {
        CLAW_U32(pl, 0x3c) = s0; CLAW_U32(pl, 0x40) = s1;
        CLAW_U32(pl, 0x44) = s2; CLAW_U32(pl, 0x48) = s3;
    }
    return ret;
}

static void detour_pos_lock2(void *a0) {
    void *pl = (void *)g_active_hunter.player;
    bool lock = wdb_pos_lock_active(pl);
    uint32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0;
    if (lock) {
        s0 = CLAW_U32(pl, 0x3c); s1 = CLAW_U32(pl, 0x40);
        s2 = CLAW_U32(pl, 0x44); s3 = CLAW_U32(pl, 0x48);
    }
    g_orig_pos_lock2(a0);
    if (lock) {
        CLAW_U32(pl, 0x3c) = s0; CLAW_U32(pl, 0x40) = s1;
        CLAW_U32(pl, 0x44) = s2; CLAW_U32(pl, 0x48) = s3;
    }
}

static void detour_pos_lock3(void *a0, void *a1, uint32_t a2, uint32_t a3) {
    void *pl = (void *)g_active_hunter.player;
    bool lock = wdb_pos_lock_active(pl);
    uint32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0;
    if (lock) {
        s0 = CLAW_U32(pl, 0x3c); s1 = CLAW_U32(pl, 0x40);
        s2 = CLAW_U32(pl, 0x44); s3 = CLAW_U32(pl, 0x48);
    }
    g_orig_pos_lock3(a0, a1, a2, a3);
    if (lock) {
        CLAW_U32(pl, 0x3c) = s0; CLAW_U32(pl, 0x40) = s1;
        CLAW_U32(pl, 0x44) = s2; CLAW_U32(pl, 0x48) = s3;
    }
}

/* Collision and meat evaluation may run on a worker. Own the mailbox and
 * mark snapshots only while copying data, with no game calls under the lock. */
static void claw_lock(void) {
    while (__atomic_exchange_n(&g_claw_lock,1u,__ATOMIC_ACQUIRE)) {}
}

static void claw_unlock(void) {
    __atomic_store_n(&g_claw_lock,0u,__ATOMIC_RELEASE);
}

static uint32_t claw_quest(void) {
    void *q = (void *)CLAW_U32(g_main_text, OFF_LOCAL_SLOT_MGR);
    if (!valid_ptr((uintptr_t)q)) return 0;
    /* Native in-quest predicate main+3f8634 (0x005F8634) on sQuest (main+0x0188CA48). */
    uint32_t state = CLAW_U32(q, 0x1c) - 5u;
    if (!(state <= 3u && ((0xbu >> state) & 1u))) return 0;
    uint32_t qid = CLAW_U32(q, 0xe0);
    return qid ? qid : 1u;
}

static bool claw_context(const void *pl) {
    return g_cfg_world_moveset_on && g_cfg_m3_mot_on && wdb_active_for(pl) &&
           is_demon_mode(pl) && is_weapon_drawn(pl) && CLAW_FIELD(pl,UPL_HP,int16_t) > 0 &&
           (CLAW_U32(pl,UPL_WEAPON_FLAGS)&1u) && !(CLAW_U8(pl,UPL_ACTION_FORCED)&4u);
}

static bool claw_same_area(const void *pl) {
    return CLAW_U8(pl,AIR_AREA) == g_claw.area;
}

static bool wdb_claw_invincible(const void *pl) {
    return g_claw.phase == CLAW_FINISH && claw_context(pl) && claw_same_area(pl) &&
           CLAW_U16(pl,UPL_ACTION_GROUP) == W11_GRP_WEAPON &&
           CLAW_U16(pl,UPL_ACTION_ID) == g_claw.carrier;
}

static uint32_t detour_claw_hp(void *pl, int32_t delta, uint32_t kind) {
    /* main+2a451c applies a signed HP delta and returns whether HP hit zero. */
    if (delta < 0 && wdb_claw_invincible(pl)) return 0;
    return g_orig_claw_hp(pl,delta,kind);
}

static uint32_t detour_claw_evade(void *pl) {
    /* Native invincibility gate checks uPlayer+274a and the evade timer. */
    return wdb_claw_invincible(pl) ? 1u : g_orig_claw_evade(pl);
}

static uint32_t detour_claw_reaction(void *pl) {
    if (!wdb_claw_invincible(pl)) return g_orig_claw_reaction(pl);
    /* Drop a queued hit packet so it cannot be replayed as the player detaches. */
    CLAW_U8(pl,0x31e0) = 0;
    return 0;
}

static bool claw_target_live(void *enemy, uint8_t area, ClawPart *out) {
    void *mgr = forge_singleton_getInstanceByName("sEnemy");
    if (!valid_ptr((uintptr_t)mgr) || !valid_ptr((uintptr_t)enemy)) return false;
    unsigned i = 0;
    while (i < 10 && CLAW_U32(mgr,0x1c+4*i) != (uintptr_t)enemy) ++i;
    if (i == 10 || !(CLAW_U32(enemy,0xc)&7u) || CLAW_U8(enemy,0xb5f7) ||
        CLAW_U8(enemy,AIR_AREA) != area) return false;
    uint16_t id = CLAW_U16(enemy,0xb5f0);
    void *work = (void *)CLAW_U32(enemy,0x1428);
    if ((id&0x1000u) || !valid_ptr((uintptr_t)work) || CLAW_FIELD(work,0x370,int32_t) <= 0) return false;
    *out = (ClawPart){.enemy=enemy,.work=work,.id=id,.area=area};
    return true;
}

static bool claw_catch_hit(const void *pl, const void *hit) {
    if (g_claw.phase != CLAW_SHOT || !pl ||
        (hit != (const uint8_t *)pl+UPL_HITOBJ_MAIN && hit != (const uint8_t *)pl+UPL_HITOBJ_SUB) ||
        !claw_context(pl) || !claw_same_area(pl) || !g_claw.owned_hits ||
        wdb_get_active_custom_slot(pl) != WDB_MOT_CLAW_UPPERCUT ||
        CLAW_U8(hit,0x6d) != 1u || CLAW_U8(hit,0x6e) ||
        CLAW_U32(hit,CLAW_U8(hit,0x10) ? 0x70 : 0xc) != (uintptr_t)pl) return false;
    float f = get_anim_frame(pl);
    return f >= 14.0f && f < 70.0f;
}

static void claw_capture(void *em, uintptr_t part, void *pos) {
    if (!valid_ptr(part) || !valid_ptr((uintptr_t)pos) || CLAW_U8(part,6) >= 15u) return;
    ClawContact contact = {.enemy=em,.point=air_read(pos,0),.bone_a=CLAW_U16(part,0),
                           .bone_b=CLAW_U16(part,2),.zone=CLAW_U8(part,6)};
    claw_lock();
    if (g_claw.phase == CLAW_SHOT && !g_claw_contact.enemy) g_claw_contact = contact;
    claw_unlock();
}

/* Hurtpart +0/+2 are logical bone IDs (fn_id), NOT raw joints[] indices!
 * Verified against MHGU 1.4.0 0x0073AAD8 and reference IG 0xDB4C:
 *   idx = ((const uint8_t *)*(uintptr_t *)(enemy + 0x498))[bone_id];
 *   matrix = joints + idx * 0xa0 + 0x10; */
static uint16_t claw_resolve_joint_idx(void *enemy, uint16_t bone_id) {
    if (bone_id == 255u || bone_id == 0xffffu) return 0xffffu;
    if (bone_id > 254u) return 0xfffeu;
    unsigned n = CLAW_U32(enemy, AIR_JOINT_COUNT);
    uintptr_t map = CLAW_U32(enemy, 0x498);
    if (n > 256u || !valid_ptr(map) || (map & 3u)) return 0xfffeu;
    uint8_t idx = CLAW_U8((void *)map, bone_id);
    if (idx == 0xffu || idx >= n) return 0xfffeu;
    return idx;
}

static void *claw_bone_by_idx(void *enemy, uint16_t joint_idx) {
    if (joint_idx == 0xffffu) {
        typedef void *(*RootMatrixFn)(void *);
        uintptr_t vt = CLAW_U32(enemy, 0);
        if (!valid_ptr(vt)) return NULL;
        RootMatrixFn root = (RootMatrixFn)CLAW_U32(vt, 0x54);
        return root ? root(enemy) : NULL;
    }
    unsigned n = CLAW_U32(enemy, AIR_JOINT_COUNT);
    uintptr_t joints = CLAW_U32(enemy, AIR_JOINTS);
    if (n > 256u || !valid_ptr(joints) || joint_idx >= n) return NULL;
    return (void *)(joints + joint_idx * AIR_JOINT_SIZE + 0x10);
}

static float claw_dot(AirVec a, AirVec b) {
    return a.x*b.x+a.y*b.y+a.z*b.z;
}

static bool claw_anchor(void *pl, const ClawContact *hit) {
    ClawPart target;
    if (!claw_target_live(hit->enemy,g_claw.area,&target) ||
        !(air_length(air_sub(hit->point,air_read(pl,AIR_POS))) < 700.0f)) return false;
    uint16_t idx_a = claw_resolve_joint_idx(hit->enemy, hit->bone_a);
    uint16_t idx_b = claw_resolve_joint_idx(hit->enemy, hit->bone_b);
    void *a = (idx_a != 0xfffeu) ? claw_bone_by_idx(hit->enemy, idx_a) : NULL;
    void *b = (idx_b != 0xfffeu) ? claw_bone_by_idx(hit->enemy, idx_b) : NULL;
    uint16_t joint_idx = idx_a;
    if (b && (!a || air_length(air_sub(hit->point,air_read(b,48))) <
                     air_length(air_sub(hit->point,air_read(a,48))))) {
        a = b;
        joint_idx = idx_b;
    }
    if (!a) return false;
    AirVec offset = air_sub(hit->point,air_read(a,48));
    if (!(air_length(offset) < 800.0f)) return false;
    AirVec x = air_read(a,0), y = air_read(a,16), z = air_read(a,32);
    float xx = claw_dot(x,x), yy = claw_dot(y,y), zz = claw_dot(z,z);
    if (!(xx > 0.0001f && yy > 0.0001f && zz > 0.0001f)) return false;
    g_claw.anchor = (AirVec){claw_dot(offset,x)/xx,claw_dot(offset,y)/yy,claw_dot(offset,z)/zz};
    target.zone = hit->zone;
    g_claw.target = target;
    g_claw.bone = joint_idx;
    g_claw.ground_y = CLAW_F32(pl,AIR_POS+4);
    return true;
}

static bool claw_proximity_fallback(void *pl, ClawContact *out) {
    void *mgr = forge_singleton_getInstanceByName("sEnemy");
    if (!valid_ptr((uintptr_t)mgr)) return false;
    AirVec ppos = air_read(pl, AIR_POS);
    AirVec fwd = air_axis(pl);
    ppos.y += 95.0f; /* Uppercut chest/blade reach height */
    float best_dist = 480.0f;
    bool found = false;
    for (unsigned i = 0; i < 10u; ++i) {
        void *em = (void *)CLAW_U32(mgr, 0x1c + 4u * i);
        ClawPart part;
        if (!claw_target_live(em, g_claw.area, &part)) continue;
        unsigned n = CLAW_U32(em, AIR_JOINT_COUNT);
        uintptr_t joints = CLAW_U32(em, AIR_JOINTS);
        uintptr_t map = CLAW_U32(em, 0x498);
        if (n > 0u && n <= 256u && valid_ptr(joints) && valid_ptr(map) && !(map & 3u)) {
            for (unsigned fn = 0; fn < 255u; ++fn) {
                uint8_t idx = CLAW_U8((void *)map, fn);
                if (idx == 0xffu || idx >= n) continue;
                AirVec bp = air_read((void *)(joints + idx * AIR_JOINT_SIZE + 0x10), 48);
                AirVec rel = air_sub(bp, ppos);
                float d = air_length(rel);
                if (d < best_dist && air_project(rel, fwd) >= -80.0f) {
                    best_dist = d;
                    *out = (ClawContact){.enemy=em, .point=bp, .bone_a=(uint16_t)fn, .bone_b=(uint16_t)fn, .zone=0};
                    found = true;
                }
            }
        }
    }
    return found;
}

static bool claw_follow(void *pl, bool pull, bool *arrived) {
    ClawPart target;
    if (!claw_target_live(g_claw.target.enemy,g_claw.area,&target) ||
        target.work != g_claw.target.work || target.id != g_claw.target.id) return false;
    void *matrix = claw_bone_by_idx(target.enemy,g_claw.bone);
    if (!matrix) return false;
    AirVec point = air_read(matrix,48);
    point = air_step(point,air_read(matrix,0),g_claw.anchor.x);
    point = air_step(point,air_read(matrix,16),g_claw.anchor.y);
    point = air_step(point,air_read(matrix,32),g_claw.anchor.z);
    AirVec outward = air_sub(point,air_read(target.enemy,AIR_POS));
    outward.y = 0;
    /* MHW[342] folds its +100.0 rootY baseline into pelvis Y (f=0 pelvis.Y = 54.7),
     * so subtracting 100.0 aligns the blades onto the caught surface point.
     * For MHW[330] (pull), pelvis.Y starts at 64.9 -> subtract 65.0. */
    point.y -= pull ? 65.0f : 100.0f;
    if (point.y < g_claw.ground_y) point.y = g_claw.ground_y;
    AirVec pos = air_read(pl,AIR_POS), delta = air_sub(point,pos);
    float gap = air_length(delta);
    if (!(gap < (pull ? 900.0f : 650.0f))) return false;
    *arrived = gap <= 140.0f;
    if (!*arrived && pull) point = air_step(pos,delta,85.0f/gap);
    air_write(pl,AIR_POS,point);
    /* Action 0x38 phase 2 skips native ground snap/landing check when VEL.y > 0. */
    air_write(pl,AIR_VEL,(AirVec){0.0f, 1.0f, 0.0f});
    air_write(pl,AIR_ACC,(AirVec){0});
    CLAW_U8(pl,0x4b6) &= (uint8_t)~4u;
    CLAW_U8(pl,UPL_AIRBORNE) = 2;
    CLAW_U8(pl,UPL_ACT_PHASE) = 2;
    air_face(pl,(AirVec){-outward.x,0,-outward.z});
    return true;
}

static void claw_mark(void) {
    if (!g_claw_quest || !g_claw_ticks || !g_claw_frequency) return;
    uint64_t now = g_claw_ticks(), frequency = g_claw_frequency();
    if (!frequency) return;
    ClawPart part = g_claw.target;
    uint16_t bone = g_claw.bone;
    AirVec anchor = g_claw.anchor;
    claw_lock();
    unsigned dest = 0;
    for (unsigned i=0; i<16; ++i) {
        ClawMark *m = &g_claw_marks[i];
        if (m->part.enemy == part.enemy && m->part.zone == part.zone) {
            dest = i;
            break;
        }
        if (m->expires < g_claw_marks[dest].expires) dest = i;
    }
    g_claw_marks[dest].part = part;
    g_claw_marks[dest].expires = now + 180u * frequency;
    g_claw_marks[dest].marked_at = now;
    g_claw_marks[dest].bone = bone;
    g_claw_marks[dest].anchor = anchor;
    g_claw_marks[dest].next_fx_frame = 0u;
    g_claw_marks[dest].burst_pending = 1u;
    g_claw_marks[dest].warn_toggle = 0u;
    claw_unlock();
}

static bool claw_marked(void *em, uint32_t zone) {
    if (!g_claw_quest || zone >= 15u || !valid_ptr((uintptr_t)em) || !g_claw_ticks) return false;
    uint64_t now = g_claw_ticks();
    void *work = (void *)CLAW_U32(em,0x1428);
    uint16_t id = CLAW_U16(em,0xb5f0);
    bool found = false;
    claw_lock();
    for (unsigned i=0; i<16; ++i) {
        const ClawMark *m = &g_claw_marks[i];
        const ClawPart *p = &m->part;
        if (p->enemy == em && p->work == work && p->id == id &&
            p->zone == zone && now < m->expires) {
            found = true;
            break;
        }
    }
    claw_unlock();
    return found;
}

static float claw_soften_hz(float raw_hz) {
    return (raw_hz > 0.0f) ? clampf(raw_hz * 0.75f + 25.0f, 45.0f, 100.0f) : 0.0f;
}

#define MHGU_TENDERIZE_SVC_NAME  "mhgu::TenderizeServiceV1"
#define MHGU_TENDERIZE_SVC_MAGIC 0x544E4431u /* 'TND1' */

typedef struct MhguTenderizeServiceV1 {
    uint32_t version;
    uint32_t (*query_zone)(void *monster, uint32_t zone, void *actor,
                           uint8_t raw_hz, uint8_t *out_hz);
} MhguTenderizeServiceV1;

static uint32_t wdb_claw_query_zone(void *monster, uint32_t zone, void *actor,
                                    uint8_t raw_hz, uint8_t *out_hz) {
    if (!monster || zone >= 15u || !wdb_active_for(actor) || !claw_marked(monster, zone))
        return 0u;
    if (out_hz) {
        *out_hz = (raw_hz > 0u) ? (uint8_t)claw_soften_hz((float)raw_hz) : 0u;
    }
    return 1u;
}

static MhguPublished g_tenderize_pub;
static bool g_tenderize_published = false;
static const MhguTenderizeServiceV1 g_tenderize_svc = {
    .version = 1u,
    .query_zone = wdb_claw_query_zone
};

static void wdb_claw_publish_service(void) {
    if (g_tenderize_published) return;
    if (!sdk_on_game_thread()) {
        forge_log(FORGE_LOG_WARN, "[world_db] Not on game thread; skip TenderizeServiceV1 publish");
        return;
    }
    if (sdk_publish_service(&g_tenderize_pub, MHGU_TENDERIZE_SVC_NAME,
                            MHGU_TENDERIZE_SVC_MAGIC, &g_tenderize_svc)) {
        g_tenderize_published = true;
        forge_log(FORGE_LOG_INFO, "[world_db] Published %s (magic=0x%08X)",
                  MHGU_TENDERIZE_SVC_NAME, MHGU_TENDERIZE_SVC_MAGIC);
    }
}

static CLAW_GAME_FP float detour_claw_melee(void *mgr, void *em, const uint8_t *row, uint8_t *choice,
                                            float cut, float blunt, void *actor, uint32_t zone) {
    float raw = g_orig_claw_melee(mgr,em,row,choice,cut,blunt,actor,zone);
    if (!wdb_active_for(actor) || !row || !choice || !claw_marked(em,zone)) return raw;

    /* 36dc6c loads raw byte percentages, applies the native -15 condition and
     * per-part multiplier, then returns max(cut*slash, blunt*impact)/10000.
     * The actor-conditioned calls to 4ad1c8 are no-ops in MHGU 1.4.0.
     * Work in percent before weighting so 45 becomes 58.75, even on mixed hits. */
    void *work = (void *)CLAW_U32(em,0x1428);
    float penalty = CLAW_F32(work,0x5db4) > 0.0f ? 15.0f : 0.0f;
    float slash = clampf(row[0]-penalty,0.0f,255.0f);
    float impact = clampf(row[1]-penalty,0.0f,255.0f);
    if (CLAW_U8(em,0xb720)) {
        typedef float (CLAW_GAME_FP *PartFactorFn)(void *, uint32_t);
        uintptr_t vt = CLAW_U32(em,0);
        PartFactorFn factor = (PartFactorFn)CLAW_U32(vt,0x18c);
        float m = factor(em,zone);
        slash = clampf(slash*m,0.0f,10000.0f);
        impact = clampf(impact*m,0.0f,10000.0f);
    }
    float s_hz = claw_soften_hz(slash);
    float i_hz = claw_soften_hz(impact);
    slash  = s_hz * (cut * 0.0001f);
    impact = i_hz * (blunt * 0.0001f);
    *choice = slash < impact;
    return *choice ? impact : slash;
}

static void claw_clear_hits(void *pl) {
    if (pl) for (unsigned hand=0; hand<2; ++hand) {
        if (g_claw.owned_hits&(1u<<hand))
            CLAW_U8(pl,(hand ? UPL_HITOBJ_SUB : UPL_HITOBJ_MAIN)+5) = 0;
    }
    g_claw.owned_hits = 0;
}

static void claw_reset(void *pl) {
    claw_clear_hits(pl);
    if (g_claw.phase != CLAW_IDLE) {
        g_mhw_rt.cur_fsm_id = 0;
        g_mhw_rt.cur_mhw_slot = 0;
        g_mhw_rt.pending_mhw_slot = 0;
    }
    claw_lock();
    __builtin_memset_inline(&g_claw,0,sizeof(g_claw));
    __builtin_memset_inline(&g_claw_contact,0,sizeof(g_claw_contact));
    claw_unlock();
    g_claw_spawning = NULL;
}

typedef struct {
    AirVec pos;
} TenderVisPt;

static TenderVisPt g_tender_vis[6];
static uint32_t    g_tender_vis_cnt;

static void wdb_claw_leave(void *pl) {
    if (pl && g_claw.phase) claw_recover(pl);
    else claw_reset(pl);
    claw_lock();
    __builtin_memset_inline(g_claw_marks,0,sizeof(g_claw_marks));
    g_tender_vis_cnt = 0u;
    g_claw_quest = 0;
    claw_unlock();
}

static void wdb_claw_update_tender_vfx(void *pl) {
    if (!g_cfg_tender_fx_on || !g_claw_quest ||
        !g_claw_ticks || !g_claw_frequency || !valid_ptr((uintptr_t)pl)) {
        claw_lock();
        g_tender_vis_cnt = 0u;
        claw_unlock();
        return;
    }
    uint64_t now = g_claw_ticks();

    ClawMark snap[16];
    claw_lock();
    for (unsigned i = 0; i < 16u; ++i) snap[i] = g_claw_marks[i];
    claw_unlock();

    uint8_t pl_area = CLAW_U8(pl, AIR_AREA);
    unsigned live_idx[16];
    unsigned live_cnt = 0;
    for (unsigned i = 0; i < 16u; ++i) {
        if (!snap[i].part.enemy || now >= snap[i].expires) continue;
        ClawPart cur;
        if (!claw_target_live(snap[i].part.enemy, pl_area, &cur) ||
            cur.work != snap[i].part.work || cur.id != snap[i].part.id) {
            continue;
        }
        live_idx[live_cnt++] = i;
    }

    for (unsigned a = 0; a < live_cnt; ++a) {
        for (unsigned b = a + 1u; b < live_cnt; ++b) {
            if (snap[live_idx[b]].marked_at > snap[live_idx[a]].marked_at) {
                unsigned tmp = live_idx[a];
                live_idx[a] = live_idx[b];
                live_idx[b] = tmp;
            }
        }
    }

    TenderVisPt out_pts[6];
    unsigned out_cnt = 0;
    for (unsigned k = 0; k < live_cnt && out_cnt < 6u; ++k) {
        const ClawMark *m = &snap[live_idx[k]];
        void *matrix = claw_bone_by_idx(m->part.enemy, m->bone);
        if (!matrix) continue;
        AirVec pt = air_read(matrix, 48);
        pt = air_step(pt, air_read(matrix, 0),  m->anchor.x);
        pt = air_step(pt, air_read(matrix, 16), m->anchor.y);
        pt = air_step(pt, air_read(matrix, 32), m->anchor.z);
        out_pts[out_cnt++].pos = pt;
    }

    claw_lock();
    for (unsigned i = 0; i < out_cnt; ++i) g_tender_vis[i] = out_pts[i];
    g_tender_vis_cnt = out_cnt;
    claw_unlock();
}

/* Option A: Static, understated semi-transparent white 3-slash claw scar projected onto
 * each tenderized monster bone anchor (zero particles, zero smoke, zero flicker). */
static void wdb_claw_draw_tender_scars(void) {
    if (!g_cfg_tender_fx_on || !g_wdb_proj_cam.valid) return;
    if ((g_frame_seq - g_wdb_proj_cam.frame) > 10u) return;

    TenderVisPt pts[6];
    uint32_t cnt = 0;
    claw_lock();
    cnt = g_tender_vis_cnt;
    if (cnt > 6u) cnt = 6u;
    for (uint32_t i = 0; i < cnt; ++i) pts[i] = g_tender_vis[i];
    claw_unlock();
    if (!cnt) return;

    ImGuiIO_Guest *io = igGetIO_Nil();
    ImDrawList *dl = igGetBackgroundDrawList_Nil();
    if (!io || !dl) return;
    float sw = io->DisplaySize.x;
    float sh = io->DisplaySize.y;
    if (sw < 320.0f || sh < 200.0f) return;

    float ex = g_wdb_proj_cam.eye[0], ey = g_wdb_proj_cam.eye[1], ez = g_wdb_proj_cam.eye[2];
    float fx = g_wdb_proj_cam.tgt[0] - ex;
    float fy = g_wdb_proj_cam.tgt[1] - ey;
    float fz = g_wdb_proj_cam.tgt[2] - ez;
    float fd2 = fx * fx + fy * fy + fz * fz;
    if (fd2 < 1.0f) return;
    float inv_fd = wdb_q_inv_sqrt(fd2);
    fx *= inv_fd; fy *= inv_fd; fz *= inv_fd;

    /* Right = normalize(cross(fwd, (0,1,0))) = (-fz, 0, fx) */
    float rx = -fz, ry = 0.0f, rz = fx;
    float rd2 = rx * rx + rz * rz;
    if (rd2 < 1e-5f) return;
    float inv_rd = wdb_q_inv_sqrt(rd2);
    rx *= inv_rd; rz *= inv_rd;

    /* Up = cross(right, fwd) */
    float ux = ry * fz - rz * fy;
    float uy = rz * fx - rx * fz;
    float uz = rx * fy - ry * fx;

    float fov = clampf(g_wdb_proj_cam.fov_deg, 25.0f, 95.0f);
    float hr = fov * (3.14159265f / 360.0f);
    float hr2 = hr * hr;
    float tan_half = hr * (1.0f + hr2 * (0.3333333f + hr2 * 0.1333333f));
    float aspect = sw / sh;
    float scale_mult = clampf(g_cfg_tender_fx_scale, 0.50f, 1.80f);

    /* -24 deg diagonal claw scar basis */
    const float cs = 0.913545f;
    const float sn = -0.406737f;
    const float off_frac[3] = { -0.34f, 0.0f, 0.34f };
    const float len_frac[3] = {  0.76f, 1.00f, 0.72f };

    for (uint32_t i = 0; i < cnt; ++i) {
        float dx = pts[i].pos.x - ex;
        float dy = pts[i].pos.y - ey;
        float dz = pts[i].pos.z - ez;
        float depth = dx * fx + dy * fy + dz * fz;
        if (depth < 35.0f || depth > 7000.0f) continue;

        float x_cam = dx * rx + dy * ry + dz * rz;
        float y_cam = dx * ux + dy * uy + dz * uz;
        float ndc_x = x_cam / (depth * tan_half * aspect);
        float ndc_y = y_cam / (depth * tan_half);
        if (ndc_x < -1.10f || ndc_x > 1.10f || ndc_y < -1.10f || ndc_y > 1.10f) continue;

        float sx = (ndc_x * 0.5f + 0.5f) * sw;
        float sy = (0.5f - ndc_y * 0.5f) * sh;
        float r = clampf((16500.0f / depth) * scale_mult, 9.0f, 36.0f);

        /* Subtle soft pale scuff behind the 3 claw scars */
        ImDrawList_AddCircleFilled(dl, (ImVec2){sx, sy}, r * 0.80f, IM_COL32(255, 255, 255, 22), 16);

        float hw = clampf(r * 0.072f, 1.05f, 2.20f);
        for (int s = 0; s < 3; ++s) {
            float oy = off_frac[s] * r;
            float hl = len_frac[s] * r;
            /* Scar center shifted along perpendicular (-sn, cs) */
            float cx = sx - sn * oy;
            float cy = sy + cs * oy;
            /* Tapered diamond endpoints along (cs, sn) and mid-thickness along (-sn, cs) */
            float lx = cs * hl, ly = sn * hl;
            float tx_o = -sn * (hw + 0.75f), ty_o = cs * (hw + 0.75f);
            ImDrawList_AddQuadFilled(
                dl,
                (ImVec2){cx - lx, cy - ly},
                (ImVec2){cx + tx_o, cy + ty_o},
                (ImVec2){cx + lx, cy + ly},
                (ImVec2){cx - tx_o, cy - ty_o},
                IM_COL32(12, 16, 22, 46)
            );
            float tx = -sn * hw, ty = cs * hw;
            ImDrawList_AddQuadFilled(
                dl,
                (ImVec2){cx - lx, cy - ly},
                (ImVec2){cx + tx, cy + ty},
                (ImVec2){cx + lx, cy + ly},
                (ImVec2){cx - tx, cy - ty},
                IM_COL32(248, 250, 255, 148)
            );
        }
    }
}

static void wdb_claw_watchdog(void *pl) {
    if (g_claw_quest && (!g_cfg_world_moveset_on || !g_cfg_m3_mot_on ||
        (CLAW_U32(pl,UPL_WEAPON_FLAGS)&1u) == 0 || claw_quest() != g_claw_quest))
        wdb_claw_leave(pl);
    else if (g_claw.phase && (!claw_context(pl) || !claw_same_area(pl)))
        claw_recover(pl);
    wdb_claw_update_tender_vfx(pl);
}

static bool claw_enter(void *pl, ClawPhase phase, uint8_t fsm, uint16_t grp, uint16_t act) {
    if (phase == CLAW_PULL || phase == CLAW_FINISH) {
        /* Use airborne carrier AIR_SPIN_ACT (0x38, phase=2) + direct air_bind() so MHGU's
         * ground-action terrain snapper never pulls the hunter back to floor Y, and the
         * clip binds immediately without waiting for phase 0 setMotion.
         * CRITICAL: Immediately set AIR_VEL.y > 0 and AIR_ACC = 0 so 0x013BE0AC does not
         * run native landing check 0x004A84D8 on frame 1 before claw_follow runs! */
        uint8_t slot = (phase == CLAW_PULL) ? (uint8_t)WDB_MOT_CLAW_FINISH : (uint8_t)WDB_MOT_CLAW_STICK_ATK;
        if (!dispatch_world_action(pl, W11_GRP_WEAPON, AIR_SPIN_ACT, 0, 0)) return false;
        if (!air_bind(pl, slot)) return false;
        air_write(pl, AIR_VEL, (AirVec){0.0f, 1.0f, 0.0f});
        air_write(pl, AIR_ACC, (AirVec){0});
        CLAW_U8(pl, 0x4b6) &= (uint8_t)~4u;
        CLAW_U8(pl, UPL_AIRBORNE) = 2;
        CLAW_U8(pl, UPL_ACT_PHASE) = 2;
        claw_clear_hits(pl);
        g_claw.carrier = AIR_SPIN_ACT;
        g_claw.slot = slot;
        g_claw.age = g_claw.next_hit = g_claw.cancel = 0;
        g_claw.last_frame = 0.0f;
        g_claw.phase = phase;
        g_trace_act38_calls = 0u;
        bool arrived = false;
        bool fol = claw_follow(pl, phase == CLAW_PULL, &arrived);
        AirVec p = air_read(pl, AIR_POS);
        forge_log(FORGE_LOG_INFO,
                  "[WDB_TRACE][CLAW_ENTER] ph=%u (air) slot=%u fol=%u arr=%u ap=%u airb=%u cslot=%u pos=(%.0f,%.0f,%.0f)",
                  (unsigned)phase, (unsigned)slot, (unsigned)fol, (unsigned)arrived,
                  (unsigned)CLAW_U8(pl,UPL_ACT_PHASE), (unsigned)CLAW_U8(pl,UPL_AIRBORNE),
                  (unsigned)wdb_get_active_custom_slot(pl), p.x, p.y, p.z);
        return true;
    } else if (!wdb_mhw_dispatch_fsm_node(pl,fsm,grp,act,true,false)) {
        forge_log(FORGE_LOG_INFO, "[WDB_TRACE][CLAW_ENTER_FAIL] ph=%u fsm=%u grp=%u act=0x%X", (unsigned)phase, (unsigned)fsm, (unsigned)grp, (unsigned)act);
        return false;
    }
    claw_clear_hits(pl);
    g_claw.carrier = CLAW_U16(pl,UPL_ACTION_ID);
    g_claw.slot = wdb_slot_from_mhw(g_mhw_rt.cur_mhw_slot);
    g_claw.age = g_claw.next_hit = g_claw.cancel = 0;
    g_claw.last_frame = 0.0f;
    g_claw.phase = phase;
    forge_log(FORGE_LOG_INFO,
              "[WDB_TRACE][CLAW_ENTER] ph=%u fsm=%u carrier=0x%X slot=%u cslot=%u airb=%u",
              (unsigned)phase, (unsigned)fsm, (unsigned)g_claw.carrier, (unsigned)g_claw.slot,
              (unsigned)wdb_get_active_custom_slot(pl), (unsigned)CLAW_U8(pl,UPL_AIRBORNE));
    return true;
}

static void claw_spawn(void *pl, unsigned hand, unsigned mv) {
    unsigned off = hand ? UPL_HITOBJ_SUB : UPL_HITOBJ_MAIN;
    uint8_t *hit = (uint8_t *)pl+off;
    g_claw_spawning = hit;
    g_fn_spawn_hit(pl,hand,104-(int)hand,8);
    g_claw_spawning = NULL;
    float scale = clampf(g_cfg_mv_scale,0.5f,3.0f);
    /* The hit initializer skips its normal MV rewrite for our owned spawn. */
    CLAW_U16(hit,HITOBJ_OFF_MV) = (uint16_t)((float)mv*scale+0.5f);
    CLAW_F32(hit,0x5c) = 0.0f;
    CLAW_F32(hit,0x60) = 6.0f;
    CLAW_U8(hit,5) = 1;
    g_claw.owned_hits |= (uint8_t)(1u<<hand);
    ++g_custom_hit_count;
}

static bool wdb_claw_owns_pma(const void *pl, uint32_t slot) {
    return g_claw.phase && claw_context(pl) && claw_same_area(pl) &&
           CLAW_U16(pl,UPL_ACTION_GROUP) == W11_GRP_WEAPON &&
           CLAW_U16(pl,UPL_ACTION_ID) == g_claw.carrier &&
           (g_claw.phase == CLAW_FALL || g_claw.phase == CLAW_FLIP || slot == g_claw.slot);
}

static void claw_recover(void *pl) {
    bool carrier = (CLAW_U32(pl,UPL_WEAPON_FLAGS)&1u) && CLAW_FIELD(pl,UPL_HP,int16_t)>0 &&
                   !(CLAW_U8(pl,UPL_ACTION_FORCED)&4u) &&
                   CLAW_U16(pl,UPL_ACTION_GROUP) == W11_GRP_WEAPON &&
                   CLAW_U16(pl,UPL_ACTION_ID) == g_claw.carrier &&
                   wdb_get_active_custom_slot(pl) == g_claw.slot;
    claw_reset(pl);
    if (carrier && !CLAW_U8(pl,UPL_AIRBORNE))
        dispatch_world_action(pl,W11_GRP_COMMON,W11_ACT_COMMON_IDLE,0,0);
}

static bool wdb_claw_command(void *pl, uint16_t grp, uint16_t act) {
    if (g_claw.phase) {
        if (!claw_context(pl) || !claw_same_area(pl)) {
            claw_recover(pl);
            return false;
        }
        /* MHW[329] whiff recovery cancel (exact PlMotionInput: mFlag=768 @ 70f, free-move 769 @ 140f).
         * Never call claw_reset()+return false while still on carrier 0x16/0x17: always dispatch
         * the target action (or COMMON_IDLE) explicitly before releasing g_claw. */
        if (g_claw.phase == CLAW_SHOT && wdb_get_active_custom_slot(pl) == WDB_MOT_CLAW_UPPERCUT) {
            float f = get_anim_frame(pl);
            uint16_t trig = CLAW_U16(pl,UPL_PAD_TRIG);
            uint16_t demon_mask = (g_cfg_control_scheme == 1) ? UPL_BTN_ZR : get_weapon_r_mask();
            if (f >= 70.0f) {
                uint8_t cancel = 0;
                if ((trig & (UPL_BTN_A|UPL_BTN_X)) == (UPL_BTN_A|UPL_BTN_X)) cancel = 16;
                else if ((trig & (UPL_BTN_A|UPL_BTN_X)) == UPL_BTN_A)        cancel = 13;
                else if ((trig & (UPL_BTN_A|UPL_BTN_X)) == UPL_BTN_X)        cancel = 34;
                else if (trig & UPL_BTN_B)                                   cancel = 35;
                else if (trig & demon_mask)                                  cancel = 53;
                if (cancel) {
                    claw_reset(pl);
                    if (wdb_mhw_dispatch_fsm_node(pl,cancel,grp,act,true,false)) return true;
                    dispatch_world_action(pl,W11_GRP_COMMON,W11_ACT_COMMON_IDLE,0,0);
                    return true;
                }
            }
            if (f >= 140.0f) {
                claw_recover(pl);
                return true;
            }
        }
        /* While clinging on monster (CLAW_CLING), capture X press (both Switch X=0x0020
         * and Xbox X / Switch Y=0x0010) to trigger MHW[342] finisher, or B to drop off. */
        if (g_claw.phase == CLAW_CLING) {
            uint16_t trig = CLAW_U16(pl,UPL_PAD_TRIG);
            if (trig & (UPL_BTN_X | UPL_BTN_Y)) g_claw.cancel = 1;
            else if (trig & UPL_BTN_B) g_claw.cancel = 2;
            clear_cmd_latch(pl);
            return true;
        }
        /* MHW[344] landing recovery cancel (exact PlMotionInput: buffer @ 7f, action/dodge @ 27f, free-move @ 35f).
         * Never call claw_reset()+return false while still on carrier 0x16: vanilla 0x16 may reject
         * the cancel, leaving the player stranded in 0x16 with g_claw.phase==0 (stall + donor 101 2-hit leak). */
        if (g_claw.phase == CLAW_LAND && wdb_get_active_custom_slot(pl) == WDB_MOT_CLAW_STICK_LAND) {
            float f = get_anim_frame(pl);
            uint16_t trig = CLAW_U16(pl,UPL_PAD_TRIG);
            uint16_t demon_mask = (g_cfg_control_scheme == 1) ? UPL_BTN_ZR : get_weapon_r_mask();
            if (f >= 7.0f) {
                if ((trig & (UPL_BTN_A|UPL_BTN_X)) == (UPL_BTN_A|UPL_BTN_X)) g_claw.cancel = 16;
                else if ((trig & (UPL_BTN_A|UPL_BTN_X)) == UPL_BTN_A)        g_claw.cancel = 13;
                else if ((trig & (UPL_BTN_A|UPL_BTN_X)) == UPL_BTN_X)        g_claw.cancel = 34;
                else if (trig & UPL_BTN_B)                                   g_claw.cancel = 35;
                else if (trig & demon_mask)                                  g_claw.cancel = 53;
            }
            if (f >= 27.0f && g_claw.cancel) {
                uint8_t cancel = g_claw.cancel;
                claw_reset(pl);
                if (wdb_mhw_dispatch_fsm_node(pl,cancel,grp,act,true,false)) return true;
                dispatch_world_action(pl,W11_GRP_COMMON,W11_ACT_COMMON_IDLE,0,0);
                return true;
            }
            if (f >= 35.0f && CLAW_U16(pl,UPL_STICK_MAG) >= 0x32u) {
                claw_recover(pl);
                return true;
            }
        }
        clear_cmd_latch(pl);
        return true;
    }
    uint16_t zl_mask = get_weapon_zl_mask();
    uint16_t diag_trig = CLAW_U16(pl,UPL_PAD_TRIG);
    uint16_t diag_held = CLAW_U16(pl,UPL_PAD_HELD);
    uint32_t diag_cslot = wdb_get_active_custom_slot(pl);
    uint16_t diag_mhw = wdb_mhw_from_slot((uint8_t)diag_cslot);
    uint8_t  diag_fsm = wdb_mhw_fsm_id_from_slot(diag_mhw);
    if (g_cfg_log_transitions && is_demon_mode(pl) && (((diag_trig & (zl_mask | UPL_BTN_ZR)) != 0u) ||
        ((diag_fsm == 8u || diag_fsm == 9u) && diag_trig != 0u))) {
        static uint32_t s_diag_claw_seq = 0u;
        if (g_frame_seq - s_diag_claw_seq >= 6u) {
            s_diag_claw_seq = g_frame_seq;
            forge_log(FORGE_LOG_INFO,
                      "[world_db_diag] claw_try: held=0x%04X trig=0x%04X zl=0x%04X grp=%u act=0x%X ph=%u cslot=%u mhw=%u fsm=%u q=%u ctx=%u cmd=%u clk=%u%u",
                      (unsigned)diag_held, (unsigned)diag_trig, (unsigned)zl_mask, (unsigned)grp, (unsigned)act,
                      (unsigned)CLAW_U8(pl,UPL_ACT_PHASE), (unsigned)diag_cslot, (unsigned)diag_mhw,
                      (unsigned)diag_fsm, (unsigned)claw_quest(), (unsigned)claw_context(pl),
                      (unsigned)wdb_combat_context_allowed(pl,grp),
                      (unsigned)(g_claw_ticks != NULL), (unsigned)(g_claw_frequency != NULL));
        }
    }
    if (!(CLAW_U16(pl,UPL_PAD_TRIG)&zl_mask) || grp != W11_GRP_WEAPON ||
        !g_orig_air_collision || !g_orig_claw_hp || !g_orig_claw_evade || !g_orig_claw_reaction ||
        !g_orig_claw_melee || !g_claw_ticks || !g_claw_frequency || !g_fn_spawn_hit_ok ||
        !g_hook_pma_ok || !g_hook_init_hit_ok || !claw_context(pl) ||
        !wdb_combat_context_allowed(pl,grp) || CLAW_U8(pl,UPL_ACT_PHASE) == 0) return false;
    uint8_t fsm = diag_fsm;
    if (fsm != 8u && fsm != 9u) return false;
    uint32_t quest = claw_quest();
    if (!quest) return false;
    if (g_claw_quest && g_claw_quest != quest) wdb_claw_leave(pl);
    bool entered = claw_enter(pl,CLAW_LINK,fsm==8u ? 74u : 75u,grp,act);
    if (g_cfg_log_transitions) {
        forge_log(FORGE_LOG_INFO, "[world_db_diag] claw_enter: ok=%u fsm=%u q=%u",
                  (unsigned)entered, (unsigned)fsm, (unsigned)quest);
    }
    if (!entered) return false;
    g_claw_quest = quest;
    g_claw.area = CLAW_U8(pl,AIR_AREA);
    return true;
}

static void claw_land(void *pl, bool fall) {
    claw_clear_hits(pl);
    uint16_t grp = CLAW_U16(pl,UPL_ACTION_GROUP), act = CLAW_U16(pl,UPL_ACTION_ID);
    if (fall) {
        /* Stay on airborne carrier AIR_SPIN_ACT (0x38, phase=2) instead of AIR_EXIT_ACT (0x22)
         * so phase 0 never overwrites MHW[343] with vanilla 5153/5026 and detour_act38 keeps
         * isMotionEnd() blocked all the way until landing. */
        bool on_air_carrier = (grp == W11_GRP_WEAPON && act == AIR_SPIN_ACT) ||
                              dispatch_world_action(pl, W11_GRP_WEAPON, AIR_SPIN_ACT, 0, 0);
        if (on_air_carrier && air_bind_blend(pl, WDB_MOT_CLAW_STICK_FALL, 8.0f)) {
            g_claw.phase = CLAW_FALL;
            g_claw.carrier = AIR_SPIN_ACT;
            g_claw.slot = WDB_MOT_CLAW_STICK_FALL;
            g_claw.age = 0;
            CLAW_U8(pl, 0x4b6) &= (uint8_t)~4u;
            CLAW_U8(pl, UPL_AIRBORNE) = 2;
            CLAW_U8(pl, UPL_ACT_PHASE) = 2;
            AirVec fwd = air_axis(pl);
            air_write(pl, AIR_VEL, (AirVec){-3.5f*fwd.x, 3.0f, -3.5f*fwd.z});
            air_write(pl, AIR_ACC, (AirVec){0.0f, -0.35f, 0.0f});
            return;
        }
    }
    if (!claw_enter(pl,CLAW_LAND,78,grp,act)) {
        claw_recover(pl);
    }
}

static bool wdb_claw_dispatch(void *pl) {
    if (!g_claw.phase) return false;
    if (!claw_context(pl) || !claw_same_area(pl)) {
        claw_recover(pl);
        return false;
    }
    unsigned age = ++g_claw.age;
    uint16_t grp = CLAW_U16(pl,UPL_ACTION_GROUP), act = CLAW_U16(pl,UPL_ACTION_ID);
    if (g_claw.phase == CLAW_FALL) {
        if (!CLAW_U8(pl,UPL_AIRBORNE)) {
            claw_land(pl,false);
        } else if (grp != W11_GRP_WEAPON || act != g_claw.carrier) {
            if (grp == W11_GRP_COMMON && act == 0x10Au) claw_land(pl,false);
            else claw_reset(pl);
        } else if (age >= 1800u) {
            claw_reset(pl);
        } else {
            CLAW_U8(pl, 0x4b6) &= (uint8_t)~4u;
            if (CLAW_U8(pl, UPL_ACT_PHASE) == 3u) CLAW_U8(pl, UPL_ACT_PHASE) = 2u;
            if (wdb_get_active_custom_slot(pl) != WDB_MOT_CLAW_STICK_FALL) {
                air_bind_blend(pl, WDB_MOT_CLAW_STICK_FALL, 6.0f);
            }
        }
        return true;
    }
    if (g_claw.phase == CLAW_FLIP) {
        if (!CLAW_U8(pl,UPL_AIRBORNE)) {
            claw_land(pl,false);
            return true;
        }
        if (grp != W11_GRP_WEAPON || act != g_claw.carrier) {
            if (grp == W11_GRP_COMMON && act == 0x10Au) claw_land(pl,false);
            else claw_reset(pl);
            return true;
        }
        CLAW_U8(pl, 0x4b6) &= (uint8_t)~4u;
        if (CLAW_U8(pl, UPL_ACT_PHASE) == 3u) CLAW_U8(pl, UPL_ACT_PHASE) = 2u;
        float f = get_anim_frame(pl);
        g_claw.last_frame = f;
        if (f >= 126.5f || age >= 600u) {
            /* Let MHW[342] finish its full backflip + natural upright recovery (at f=126.5,
             * pose delta vs MHW[343][0] is ~2 deg) before blending into MHW[343].
             * High age ceiling (600 ticks) prevents 144/240 FPS from cutting f<126.5 early. */
            if (air_bind_blend(pl, WDB_MOT_CLAW_STICK_FALL, 3.0f)) {
                g_claw.phase = CLAW_FALL;
                g_claw.slot = WDB_MOT_CLAW_STICK_FALL;
                g_claw.age = 0;
                AirVec p = air_read(pl, AIR_POS);
                forge_log(FORGE_LOG_INFO,
                          "[WDB_TRACE][CLAW_FLIP_FALL] f=%.1f age=%u pos=(%.0f,%.0f,%.0f) vy=%.2f",
                          f, age, p.x, p.y, p.z, CLAW_F32(pl, AIR_VEL+4));
            } else {
                claw_land(pl,true);
            }
        }
        return true;
    }
    /* MHW[332/333] (CLAW_LINK) is only 31f long; if g_orig_dispatch just finished it into
     * COMMON_IDLE on the same tick, immediately bridge into CLAW_SHOT instead of aborting! */
    if (g_claw.phase == CLAW_LINK && (grp != W11_GRP_WEAPON || act != g_claw.carrier)) {
        if (!CLAW_U8(pl,UPL_AIRBORNE) && claw_enter(pl,CLAW_SHOT,69,grp,act)) return true;
        claw_reset(pl);
        return false;
    }
    bool allow_air = (g_claw.phase == CLAW_PULL || g_claw.phase == CLAW_CLING || g_claw.phase == CLAW_FINISH);
    if (grp != W11_GRP_WEAPON || act != g_claw.carrier || (!allow_air && CLAW_U8(pl,UPL_AIRBORNE))) {
        forge_log(FORGE_LOG_INFO,
                  "[WDB_TRACE][CLAW_ABORT] reason=carrier_mismatch ph=%u age=%u grp=%u act=0x%X want=0x%X airb=%u allow_air=%u",
                  (unsigned)g_claw.phase, age, (unsigned)grp, (unsigned)act, (unsigned)g_claw.carrier,
                  (unsigned)CLAW_U8(pl,UPL_AIRBORNE), (unsigned)allow_air);
        claw_reset(pl);
        return false;
    }
    if (wdb_get_active_custom_slot(pl) != g_claw.slot) {
        if (age >= 4u) {
            forge_log(FORGE_LOG_INFO,
                      "[WDB_TRACE][CLAW_ABORT] reason=cslot_mismatch ph=%u age=%u got=%u want=%u",
                      (unsigned)g_claw.phase, age, (unsigned)wdb_get_active_custom_slot(pl), (unsigned)g_claw.slot);
            claw_recover(pl);
        }
        return true;
    }
    float f = get_anim_frame(pl);
    g_claw.last_frame = f;
    switch (g_claw.phase) {
    case CLAW_LINK:
        /* Transition at f >= 25 (6f before 31f clip end) so native carrier never drops to IDLE. */
        if ((f >= 25.0f || age >= 180u) && !claw_enter(pl,CLAW_SHOT,69,grp,act)) claw_recover(pl);
        break;
    case CLAW_SHOT: {
        ClawContact hit;
        claw_lock();
        hit = g_claw_contact;
        g_claw_contact.enemy = NULL;
        claw_unlock();
        bool from_fb = false;
        if (!hit.enemy && f >= 45.0f && f < 68.0f) {
            from_fb = claw_proximity_fallback(pl, &hit);
        }
        if (hit.enemy) {
            bool anc = claw_anchor(pl,&hit);
            forge_log(FORGE_LOG_INFO,
                      "[WDB_TRACE][CLAW_SHOT_HIT] f=%.1f age=%u fb=%u anc=%u em=%p ba=%u bb=%u z=%u pt=(%.0f,%.0f,%.0f)",
                      f, age, (unsigned)from_fb, (unsigned)anc, hit.enemy, (unsigned)hit.bone_a,
                      (unsigned)hit.bone_b, (unsigned)hit.zone, hit.point.x, hit.point.y, hit.point.z);
            if (anc) {
                claw_clear_hits(pl);
                if (!claw_enter(pl,CLAW_PULL,69,grp,act)) {
                    forge_log(FORGE_LOG_INFO, "[WDB_TRACE][CLAW_SHOT_HIT] pull_enter_fail!");
                    g_claw.phase = CLAW_PULL;
                    g_claw.age = 0;
                }
                break;
            }
        }
        if (f >= 150.0f || age >= 600u) {
            forge_log(FORGE_LOG_INFO, "[WDB_TRACE][CLAW_SHOT_WHIFF] f=%.1f age=%u", f, age);
            /* MHW[329] already contains its own whiff recovery; never play landing on whiff. */
            claw_recover(pl);
        } else if (f >= 70.0f) {
            claw_clear_hits(pl);
        } else if (f >= 14.0f && (!g_claw.owned_hits || (age & 3u) == 0u)) {
            claw_spawn(pl,0,0);
        }
        break;
    }
    case CLAW_PULL: {
        bool arrived = false;
        bool fol = claw_follow(pl,true,&arrived);
        if (!fol) {
            forge_log(FORGE_LOG_INFO, "[WDB_TRACE][CLAW_PULL_EXIT] age=%u fol=0 -> land", age);
            claw_land(pl,true);
        } else if (arrived || age >= 12u) {
            g_claw.phase = CLAW_CLING;
            g_claw.age = 0;
            g_claw.cancel = 0;
            if (g_claw_ticks && g_claw_frequency) {
                uint64_t freq = g_claw_frequency();
                g_claw.cling_deadline = freq ? (g_claw_ticks() + 3u * freq) : 0u;
            } else {
                g_claw.cling_deadline = 0u;
            }
            forge_log(FORGE_LOG_INFO, "[WDB_TRACE][CLAW_CLING_START] age=%u arr=%u bone=%u", age, (unsigned)arrived, (unsigned)g_claw.bone);
        }
        break;
    }
    case CLAW_CLING: {
        bool arrived = false;
        if (!claw_follow(pl,false,&arrived)) {
            forge_log(FORGE_LOG_INFO, "[WDB_TRACE][CLAW_CLING_EXIT] reason=follow_fail age=%u", age);
            claw_land(pl,true);
            break;
        }
        uint16_t trig = CLAW_U16(pl,UPL_PAD_TRIG);
        uint16_t held = CLAW_U16(pl,UPL_PAD_HELD);
        bool hw_x_trig = forge_input_isPressed(FORGE_BTN_X) || forge_input_isPressed(FORGE_BTN_Y);
        bool hw_x_down = (age >= 8u) && (forge_input_isDown(FORGE_BTN_X) || forge_input_isDown(FORGE_BTN_Y));
        bool hw_b_trig = forge_input_isPressed(FORGE_BTN_B);
        if (trig != 0u || hw_x_trig || hw_b_trig) {
            forge_log(FORGE_LOG_INFO, "[WDB_TRACE][CLAW_CLING_BTN] age=%u trig=0x%04X held=0x%04X hwX=%u hwB=%u",
                      age, (unsigned)trig, (unsigned)held, (unsigned)hw_x_trig, (unsigned)hw_b_trig);
        }
        if (g_claw.cancel == 1u || (trig & (UPL_BTN_X | UPL_BTN_Y)) ||
            (age >= 8u && (held & (UPL_BTN_X | UPL_BTN_Y))) || hw_x_trig || hw_x_down) {
            forge_log(FORGE_LOG_INFO, "[WDB_TRACE][CLAW_CLING_X] age=%u trig=0x%04X hwX=%u hwDown=%u -> CLAW_FINISH",
                      age, (unsigned)trig, (unsigned)hw_x_trig, (unsigned)hw_x_down);
            if (!claw_enter(pl,CLAW_FINISH,69,grp,act)) claw_land(pl,true);
        } else if (g_claw.cancel == 2u || (trig & UPL_BTN_B) || hw_b_trig ||
                   (g_claw.cling_deadline && g_claw_ticks && g_claw_ticks() >= g_claw.cling_deadline) ||
                   (!g_claw.cling_deadline && age >= 180u)) {
            forge_log(FORGE_LOG_INFO, "[WDB_TRACE][CLAW_CLING_EXIT] reason=%s age=%u",
                      (g_claw.cancel == 2u || (trig & UPL_BTN_B) || hw_b_trig) ? "B" : "timeout", age);
            claw_land(pl,true);
        }
        break;
    }
    case CLAW_FINISH: {
        /* Exact MHW[342] (COMBO_CLAW_EM_STICK_ATTACK, fc=129) CollisionTimelineObject hits
         * from w02_00_lmt_events_227.json + wp02_col_exact_163.json (COL 242/243 = MV 23).
         * At f >= 55 (mActionPhaseSub=1, mFlag1=0), detach and keep playing MHW[342] f55..128
         * (authentic high backward aerial flip) with real gravity until landing or MHW[343]. */
        static const struct { uint8_t frame, hand, mv; } hits[] = {
            {20,0,23}, {29,1,23}, {36,0,23}, {37,1,23}, {40,0,23}, {47,1,23}
        };
        bool arrived;
        if (age >= 900u || !claw_follow(pl,false,&arrived)) {
            claw_land(pl,true);
        } else if (f >= 55.0f && g_claw.next_hit == sizeof(hits)/sizeof(hits[0])) {
            claw_mark();
            claw_clear_hits(pl);
            AirVec fwd = air_axis(pl);
            air_write(pl,AIR_VEL,(AirVec){-5.5f*fwd.x, 5.5f, -5.5f*fwd.z});
            air_write(pl,AIR_ACC,(AirVec){0.0f, -0.35f, 0.0f});
            CLAW_U8(pl,UPL_AIRBORNE) = 2;
            CLAW_U8(pl,UPL_ACT_PHASE) = 2;
            g_claw.phase = CLAW_FLIP;
            g_claw.age = 0;
        } else if (g_claw.next_hit < sizeof(hits)/sizeof(hits[0]) && f >= hits[g_claw.next_hit].frame) {
            unsigned i = g_claw.next_hit++;
            claw_clear_hits(pl);
            claw_spawn(pl,hits[i].hand,hits[i].mv);
        }
        break;
    }
    case CLAW_LAND:
        if (f >= 58.0f || age >= 360u) claw_recover(pl);
        break;
    default:
        break;
    }
    return true;
}

static void wdb_claw_install(void) {
    uint32_t addr;
    if (pair_matches_or_hooked(0x00a3ec90u,0xe92d4800u,0xe24dd008u,&addr))
        g_claw_ticks = (ClawClockFn)(uintptr_t)addr;
    if (pair_matches_or_hooked(0x00a3eca8u,0xe59f0028u,0xe79f0000u,&addr))
        g_claw_frequency = (ClawClockFn)(uintptr_t)addr;
    forge_log(FORGE_LOG_INFO, "[world_db_diag] claw_init: ticks=%u freq=%u",
              (unsigned)(g_claw_ticks != NULL), (unsigned)(g_claw_frequency != NULL));
    install_checked_hook("clawHp",0x004a451cu,0xe92d48f0u,0xe1a05002u,
                         (void *)detour_claw_hp,(void **)&g_orig_claw_hp);
    install_checked_hook("clawEvade",0x004a680cu,0xe1a01000u,0xe302074au,
                         (void *)detour_claw_evade,(void **)&g_orig_claw_evade);
    install_checked_hook("clawReaction",0x004ee508u,0xe92d4ff0u,0xe28db01cu,
                         (void *)detour_claw_reaction,(void **)&g_orig_claw_reaction);
    install_checked_hook("clawMelee",0x0036dc6cu,0xe92d4830u,0xed2d8b0au,
                         (void *)detour_claw_melee,(void **)&g_orig_claw_melee);
    /* Exact HBD v1.4.1 anti-fall & collision-pushout locks (Hooks 7..11). */
    install_checked_hook("act38Lock",0x013bde84u,0xe92d48f0u,0xed2d8b0au,
                         (void *)detour_act38,(void **)&g_orig_act38);
    install_checked_hook("posLock0",0x00a98ac0u,0xe92d4830u,0xe28db008u,
                         (void *)detour_pos_lock0,(void **)&g_orig_pos_lock0);
    install_checked_hook("posLock1",0x00d8909cu,0xe92d4bf0u,0xe28db018u,
                         (void *)detour_pos_lock1,(void **)&g_orig_pos_lock1);
    install_checked_hook("posLock2",0x00d8af04u,0xe92d4ff0u,0xe28db01cu,
                         (void *)detour_pos_lock2,(void **)&g_orig_pos_lock2);
    install_checked_hook("posLock3",0x00218a48u,0xe92d4ff0u,0xe28db01cu,
                         (void *)detour_pos_lock3,(void **)&g_orig_pos_lock3);
    install_checked_hook("traceChgAct",0x004831e0u,0xe92d4800u,0xe3a0cc25u,
                         (void *)detour_trace_chgact,(void **)&g_orig_trace_chgact);
    wdb_claw_publish_service();
}

#undef CLAW_GAME_FP
#undef CLAW_FIELD
#undef CLAW_U8
#undef CLAW_U16
#undef CLAW_U32
#undef CLAW_F32
