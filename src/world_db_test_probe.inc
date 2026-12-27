/* Only included with -DWDB_TEST_PROBE. No game writes. Format shared with
 * tools/wdb_e2e_test.py. Hex words preserve binary32 values including -0.
 * Recomp truncates forge_log at about 510 bytes, so group whole rows only. */
extern double igGetTime(void);
static uint32_t test_ms, test_seq, test_last_update, test_used;
static char test_batch[488];
static struct {
    uint32_t valid, held, trig, combo, consumed_before, now, a, al, ar, fsm, slot, bind;
} test_input;

#define TEST_GET(p,o,t) (*(const volatile t *)((const uint8_t *)(p) + (o)))
#define TEST_U(p,o) TEST_GET(p,o,uint32_t)
#define TEST_H(p,o) TEST_GET(p,o,uint16_t)
static uint32_t test_bits(float f) {
    union { float f; uint32_t u; } v = { .f = f };
    return v.u;
}
static void test_flush(void) {
    if (!test_used) return;
    test_batch[test_used] = 0;
    /* Recomp's individual %s arguments are capped at 255 bytes. */
    if (test_used > 244) {
        char first[245];
        for (unsigned i=0; i<244; ++i) first[i]=test_batch[i];
        first[244]=0;
        forge_log(FORGE_LOG_INFO, "[WDBTEST] %s%s", first, test_batch+244);
    } else forge_log(FORGE_LOG_INFO, "[WDBTEST] %s", test_batch);
    test_used = 0;
}
static void test_row(char type, const uint32_t *words, unsigned count) {
    char line[480];
    unsigned n = 0;
    line[n++] = type;
    for (unsigned i = 0; i < count; ++i) {
        uint32_t x = words[i];
        line[n++] = ',';
        unsigned shift = 28;
        while (shift && !(x >> shift)) shift -= 4;
        for (;;) {
            line[n++] = "0123456789abcdef"[(x >> shift) & 15u];
            if (!shift) break;
            shift -= 4;
        }
    }
    if (test_used + n + 1 >= sizeof(test_batch)) test_flush();
    if (test_used) test_batch[test_used++] = '|';
    for (unsigned i = 0; i < n; ++i) test_batch[test_used++] = line[i];
}
#define TEST_ROW(t,...) do { const uint32_t w[] = {test_seq,test_ms,g_frame_seq,__VA_ARGS__};     _Static_assert(sizeof(w)/4 <= 53, "probe row exceeds buffer");     test_row(t,w,sizeof(w)/4); } while (0)
#define TEST_POS(p) TEST_U(p,0x40), TEST_U(p,0x44), TEST_U(p,0x48)
#define TEST_STOP(p) TEST_U(p,0x27ac), TEST_U(p,0x27b0)
#define TEST_STATE(p) TEST_H(p,UPL_ACTION_GROUP),TEST_H(p,UPL_ACTION_ID),     g_mhw_rt.cur_fsm_id,g_mhw_rt.cur_mhw_slot,g_mhw_rt.bind_seq,     TEST_U(p,UPL_ANIM_FRAME),TEST_U(p,UPL_ANIM_TOTAL)
static uint32_t test_bound(void *p) {
    uint32_t cs = wdb_get_active_custom_slot(p);
    return cs ? wdb_mhw_from_slot((uint8_t)cs) : 0;
}
static void test_dispatch(void *p, float target, uint32_t before, uint32_t after, uint32_t initial) {
    TEST_ROW('F', TEST_U(p,UPL_SIM_DELTA), TEST_STATE(p), test_bits(target),before,after,
        test_input.valid ? test_input.held : TEST_H(p,UPL_PAD_HELD),
        test_input.valid ? test_input.trig : TEST_H(p,UPL_PAD_TRIG),
        test_input.valid ? test_input.combo : TEST_U(p,UPL_COMBO_STATE),
        g_a_consumed_press, test_input.valid && test_input.now,
        g_mhw_rt.buf_a,g_mhw_rt.buf_al,g_mhw_rt.buf_ar,is_demon_mode(p),
        is_archdemon_active(p),TEST_U(p,UPL_DEMON_GAUGE), TEST_POS(p),TEST_H(p,UPL_MODEL_YAW),
        TEST_STOP(p),test_input.valid,test_input.consumed_before,test_input.a,test_input.al,
        test_input.ar,test_input.fsm,test_input.slot,test_input.bind,test_bound(p),initial,
        TEST_U(p,UPL_MOTION_SPEED), is_weapon_drawn(p),TEST_H(p,UPL_STICK_MAG),TEST_U(p,UPL_STAMINA));
    test_input.valid = 0;
}
/* Recomp quickhunt.c enemy list. Do not retain guest pointers. Sample
 * targets periodically, and include updates skipped by player dispatch. */
static bool test_ptr(uintptr_t x) { return x >= 0x100000u && x < 0xefff0000u && !(x & 3u); }
static void test_update(void *p) {
    static uint32_t prior;
    if (prior==test_seq || TEST_U(p,0x27ac) || TEST_U(p,0x27b0) || !(g_frame_seq%12)) {
        TEST_ROW('U',TEST_STATE(p),test_bound(p),TEST_STOP(p),TEST_POS(p),TEST_H(p,UPL_MODEL_YAW),
                 TEST_U(p,UPL_MOTION_SPEED),TEST_U(p,UPL_SIM_DELTA));
    }
    prior=test_seq;
    if (!(g_frame_seq%12)) {
        uintptr_t mgr = TEST_U((uintptr_t)mhgu_addr(g_main_text,0x1a51fe0u),0);
        if (test_ptr(mgr)) for (unsigned i=0; i<10; ++i) {
            uintptr_t m = TEST_U(mgr,0x1c+4*i);
            if (!test_ptr(m)) continue;
            uintptr_t w = TEST_U(m,0x1428);
            if (test_ptr(w) && TEST_H(w,0x1b6)<10000)
                TEST_ROW('M',i,TEST_H(m,0xb5f0),TEST_POS(w),TEST_POS(m),TEST_H(m,UPL_MODEL_YAW));
        }
    }
    if (g_frame_seq-test_last_update >= 4) { test_flush(); test_last_update=g_frame_seq; }
}
static void test_hit_ex(char type, void *p, unsigned hand, unsigned flags,
                        const uint8_t *raw, const uint8_t *scaled, float scale, float native,
                        uint32_t idx, bool is_desc56) {
    uint32_t gi = idx < 163 ? k_wdb_mhw_atks[idx].geom_idx : 255;
    uint16_t grp = TEST_H(p,UPL_ACTION_GROUP), act = TEST_H(p,UPL_ACTION_ID);
#define TEST_DESC44(d) (d)?TEST_U(d,16):0,(d)?TEST_U(d,20):0,(d)?TEST_U(d,24):0,(d)?TEST_U(d,28):0,(d)?TEST_U(d,32):0,(d)?TEST_U(d,36):0,(d)?TEST_U(d,40):0
#define TEST_DESC56(d) (d)?TEST_U(d,8):0,(d)?TEST_U(d,16):0,(d)?TEST_U(d,20):0,(d)?TEST_U(d,24):0,(d)?TEST_U(d,32):0,(d)?TEST_U(d,36):0,(d)?TEST_U(d,40):0
    if (is_desc56) {
        TEST_ROW(type, TEST_STATE(p),test_bound(p),idx,gi,hand,hand<2?g_mhw_rt.hit_atk_hand[hand]:255,
            flags, TEST_POS(p),TEST_H(p,UPL_MODEL_YAW), TEST_STOP(p), is_blade_dance_act(p,grp,act),
            raw?TEST_H(raw,4):0,test_bits(scale),test_bits(native),TEST_DESC56(raw),TEST_DESC56(scaled));
    } else {
        TEST_ROW(type, TEST_STATE(p),test_bound(p),idx,gi,hand,hand<2?g_mhw_rt.hit_atk_hand[hand]:255,
            flags, TEST_POS(p),TEST_H(p,UPL_MODEL_YAW), TEST_STOP(p), is_blade_dance_act(p,grp,act),
            raw?TEST_H(raw,4):0,test_bits(scale),test_bits(native),TEST_DESC44(raw),TEST_DESC44(scaled));
    }
#undef TEST_DESC44
#undef TEST_DESC56
}
static void test_hit(char type, void *p, unsigned hand, unsigned flags,
                     const uint8_t *raw, const uint8_t *scaled, float scale, float native) {
    test_hit_ex(type,p,hand,flags,raw,scaled,scale,native,g_mhw_rt.pending_atk_idx,false);
}
