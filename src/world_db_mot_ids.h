#pragma once
/*
 * ============================================================================
 * MHGU World-Style Dual Blades — 0-mhgu-sdk Asset/Playback ABI & Motion IDs
 *
 * All service names, 32-bit magics, struct layouts, and engine offsets below
 * are empirically verified against:
 *   - 0-mhgu-sdk/romfs/nativeNX/plugins/mhgu-sdk.nro
 *   - 1-frontier-weapons/romfs/nativeNX/plugins/dual_blades_extreme.nro
 *
 * Full disassembly evidence: docs/MHGU_SDK_ASSET_ABI.md
 * Asset build script:        tools/retarget_mhw_w02_lmt.py
 * Packed asset container:    romfs/nativeNX/arc/forge/world_db_mot.arc
 * ============================================================================
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --------------------------------------------------------------------------
 * 1. Verified 0-mhgu-sdk Asset & Playback Service Names / Magics
 *
 * IMPORTANT: ResourceArchiveV1's real magic in mhgu-sdk.nro (@0x1a2ff4) and
 * dual_blades_extreme.nro (@0x1a974) is "ARV1" (0x31565241), NOT "RAV1".
 * -------------------------------------------------------------------------- */
#define SDK_SVC_RESOURCE_ARCHIVE   "mhgu::ResourceArchiveV1"
#define SDK_MAGIC_ARV1             0x31565241u /* "ARV1" (verified @0x1a2ff4) */

#define SDK_SVC_STYLE_PRELOAD      "mhgu::StylePreloadV1"
#define SDK_MAGIC_SPL1             0x314C5053u /* "SPL1" (verified @0x1a31bc) */

#define SDK_SVC_STYLE_PLAYBACK     "mhgu::StylePlaybackV1"
#define SDK_MAGIC_SPB1             0x31425053u /* "SPB1" (verified @0x1a3214) */

/* --------------------------------------------------------------------------
 * 2. Verified 0-mhgu-sdk C ABI Structs (ARM32 EABI, all strings/descs MUST
 *    have static/permanent storage duration)
 * -------------------------------------------------------------------------- */

/* Passed to MhguResourceArchiveV1::register_archive (24 bytes, DBE @0x18d50) */
typedef struct MhguResourceArchiveDescV1 {
    const char *namespace_prefix;     /* +0x00: single segment, NO '\\', e.g. "world_db" */
    uint32_t    namespace_prefix_len; /* +0x04: byte len INCLUDING NUL (>= 2) */
    const char *primary_arc;          /* +0x08: ARC path w/o ".arc", backslash sep */
    uint32_t    primary_arc_len;      /* +0x0C: byte len INCLUDING NUL */
    const char *fallback_arc;         /* +0x10: optional 2nd ARC (may be NULL) */
    uint32_t    fallback_arc_len;     /* +0x14: byte len INCLUDING NUL (0 if NULL) */
} MhguResourceArchiveDescV1;

/* Service table at mhgu-sdk.nro @0x1d47f4 (4 bytes) */
typedef struct MhguResourceArchiveV1 {
    uint32_t (*register_archive)(const MhguResourceArchiveDescV1 *desc); /* +0x00 */
} MhguResourceArchiveV1;

/* Callback invoked by 0-mhgu-sdk (@0x1522a4) on quest/player load */
typedef void (*MhguStylePreloadFn)(void *uplayer);

/* Service table at mhgu-sdk.nro @0x1cab44 (4 bytes) */
typedef struct MhguStylePreloadV1 {
    uint32_t (*bind)(uint32_t style_id, MhguStylePreloadFn fn); /* +0x00 */
} MhguStylePreloadV1;

/* Optional peer/stance sync callbacks for SPB1 (DBE @0x31714) */
typedef struct MhguStylePlaybackPeerV1 {
    uint8_t (*query_state)(void *uplayer);                /* +0x00 */
    void    (*apply_state)(void *uplayer, uint8_t state); /* +0x04 */
} MhguStylePlaybackPeerV1;

/* Passed to MhguStylePlaybackV1::bind (12 bytes, DBE @0x3171c) */
typedef struct MhguStylePlaybackDescV1 {
    void (*on_action)(void *uplayer, uint8_t action_id);  /* +0x00: called when style action_mask bit set */
    void (*on_frame)(void *uplayer);                      /* +0x04: optional per-frame tick (may be NULL) */
    const MhguStylePlaybackPeerV1 *peer_sync;             /* +0x08: optional peer sync (may be NULL) */
} MhguStylePlaybackDescV1;

/* Service table at mhgu-sdk.nro @0x1cb400 (4 bytes) */
typedef struct MhguStylePlaybackV1 {
    uint32_t (*bind)(uint32_t style_id, const MhguStylePlaybackDescV1 *desc); /* +0x00 */
} MhguStylePlaybackV1;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(MhguResourceArchiveDescV1) == 24u, "ARV1 desc must be 24 bytes");
_Static_assert(sizeof(MhguResourceArchiveV1) == 4u, "ARV1 table must be 4 bytes");
_Static_assert(sizeof(MhguStylePreloadV1) == 4u, "SPL1 table must be 4 bytes");
_Static_assert(sizeof(MhguStylePlaybackDescV1) == 12u, "SPB1 desc must be 12 bytes");
_Static_assert(sizeof(MhguStylePlaybackV1) == 4u, "SPB1 table must be 4 bytes");
#endif

/* --------------------------------------------------------------------------
 * 3. Verified MHGU 1.4.0 Engine LMT Loader & Player Bank Offsets
 *    (relative to main_text, verified from dual_blades_extreme.nro @0x16e44..0x17260)
 * -------------------------------------------------------------------------- */
#define OFF_SRESOURCE_MGR            0x02126A64u /* void** -> sResourceMgr (vtable[0x30] = loadResource) */
#define OFF_RMOTIONLIST_DTI          0x02125210u /* void*  -> rMotionList DTI */
#define OFF_RMOTIONLIST_HAS_SLOT     0x00B49E54u /* u32(void *lmt_res, u32 slot_id) */
#define OFF_RRESOURCE_RELEASE        0x00887660u /* void(void *res) */
#define OFF_UPLAYER_SET_MOTION_LIST  0x00957400u /* void(void *uplayer, void *lmt_res, u32 bank) */

#define RRES_READY_FLAG_OFF          0x0050u     /* uint8_t: bit 0 = resource ready */
#define UPL_LMT_BANK_BASE            0x0F04u     /* void* lmt_banks[16] on uPlayer */
#define UPL_LMT_CUSTOM_BANK_MIN      8u          /* +0x0F24 */
#define UPL_LMT_CUSTOM_BANK_MAX      15u         /* +0x0F40 */

static inline uint16_t wdb_make_motion_id(uint32_t bank, uint32_t slot) {
    return (uint16_t)(((bank & 0xFFu) << 8) | (slot & 0xFFu));
}

/* --------------------------------------------------------------------------
 * 4. World Dual Blades ARC & LMT Path Constants
 * -------------------------------------------------------------------------- */
#define WDB_ARC_NAMESPACE            "world_db"
#define WDB_ARC_PATH                 "arc\\forge\\world_db_mot"
#define WDB_LMT_PATH                 "player\\mot\\world_db\\0"
#define WDB_LMT_TYPE_HASH            0x76820D81u
#define WDB_LMT_SLOT_COUNT           80u

#define WDB_ARV1_DESC_INIT { \
    WDB_ARC_NAMESPACE, (uint32_t)sizeof(WDB_ARC_NAMESPACE), \
    WDB_ARC_PATH,      (uint32_t)sizeof(WDB_ARC_PATH), \
    NULL,              0u \
}

/* --------------------------------------------------------------------------
 * 5. Retargeted MHW w02_00.lmt -> MHGU LMT67 Motion Slot Catalog
 *    AUTO-GENERATED by tools/retarget_mhw_w02_lmt.py (72 clips)
 * -------------------------------------------------------------------------- */
typedef enum WdbMotSlot {
    WDB_MOT_NONE                  = 0,
    WDB_MOT_DEMON_RUN_LOOP        =  1, /* MHW[ 29]  59f lp= 0 root=(+0.0,+526.2)cm */
    WDB_MOT_DEMON_DASH_FWD        =  2, /* MHW[ 20]  37f lp=-1 root=(+3.0,+215.4)cm */
    WDB_MOT_DEMON_DASH_LEFT       =  3, /* MHW[ 21]  37f lp=-1 root=(+200.2,+10.1)cm */
    WDB_MOT_DEMON_DASH_RIGHT      =  4, /* MHW[ 22]  37f lp=-1 root=(-197.3,+1.8)cm */
    WDB_MOT_DEMON_FLURRY_RUSH     =  5, /* MHW[121] 129f lp=-1 root=(-1.8,+424.0)cm */
    WDB_MOT_ARCHDEMON_FLURRY_RUSH =  6, /* MHW[118] 129f lp=-1 root=(-1.8,+407.8)cm */
    WDB_MOT_DEMON_DANCE           =  7, /* MHW[111] 269f lp=-1 root=(-5.4,+122.9)cm */
    WDB_MOT_DEMON_IDLE_LOOP       =  8, /* MHW[301] 123f lp= 0 root=(+0.0,+0.0)cm */
    WDB_MOT_DEMON_ENTER           =  9, /* MHW[ 18]  70f lp=-1 root=(+2.6,+3.2)cm */
    WDB_MOT_DEMON_EXIT            = 10, /* MHW[ 23]  51f lp=-1 root=(-0.1,-0.8)cm */
    WDB_MOT_DEMON_FANGS           = 11, /* MHW[123]  70f lp=-1 root=(+1.4,-4.0)cm */
    WDB_MOT_TWOFOLD_SLASH         = 12, /* MHW[114]  74f lp=-1 root=(-2.1,+10.3)cm */
    WDB_MOT_SIXFOLD_SLASH         = 13, /* MHW[129] 163f lp=-1 root=(-10.8,+17.3)cm */
    WDB_MOT_DOUBLE_SLASH          = 14, /* MHW[101]  59f lp=-1 root=(-1.5,+85.9)cm */
    WDB_MOT_DOUBLE_RETURN         = 15, /* MHW[102]  89f lp=-1 root=(+11.8,+201.3)cm */
    WDB_MOT_CIRCLE_SLASH          = 16, /* MHW[103] 125f lp=-1 root=(-16.6,-4.5)cm */
    WDB_MOT_LUNGING_STRIKE        = 17, /* MHW[104] 101f lp=-1 root=(-4.8,+316.4)cm */
    WDB_MOT_L_SPIN_SLASH          = 18, /* MHW[106]  77f lp=-1 root=(+80.2,+24.6)cm */
    WDB_MOT_R_SPIN_SLASH          = 19, /* MHW[107]  73f lp=-1 root=(-79.9,+24.4)cm */
    WDB_MOT_L_DOUBLE_ROUND        = 20, /* MHW[108] 127f lp=-1 root=(+99.7,+127.1)cm */
    WDB_MOT_R_DOUBLE_ROUND        = 21, /* MHW[109] 127f lp=-1 root=(-93.1,+127.6)cm */
    WDB_MOT_RISING_SLASH          = 22, /* MHW[110]  65f lp=-1 root=(-16.6,+38.9)cm */
    WDB_MOT_DEMON_FLURRY_1        = 23, /* MHW[119]  47f lp=-1 root=(-6.0,-4.1)cm */
    WDB_MOT_LINK_120              = 24, /* MHW[120]  17f lp=-1 root=(+11.1,+110.0)cm */
    WDB_MOT_RISING_SLASH_ALT      = 25, /* MHW[122]  66f lp=-1 root=(-6.3,-0.4)cm */
    WDB_MOT_DEMON_LEVER_R         = 26, /* MHW[124]  65f lp=-1 root=(-148.9,-12.9)cm */
    WDB_MOT_DEMON_UPPER           = 27, /* MHW[125]  75f lp=-1 root=(-1.9,+74.3)cm */
    WDB_MOT_SWEEP_LEVER_R         = 28, /* MHW[126]  99f lp=-1 root=(+6.7,+362.3)cm */
    WDB_MOT_SWEEP_LEVER_L         = 29, /* MHW[127]  99f lp=-1 root=(-1.1,+367.3)cm */
    WDB_MOT_SWEEP_LEVER_B         = 30, /* MHW[128]  96f lp=-1 root=(-9.7,+278.3)cm */
    WDB_MOT_DEMON_LEVER_L         = 31, /* MHW[130]  64f lp=-1 root=(+124.9,+48.0)cm */
    WDB_MOT_DEMON_FLURRY_FIN      = 32, /* MHW[139] 183f lp=-1 root=(-1.5,+11.9)cm */
    WDB_MOT_DEMON_L_SPIN          = 33, /* MHW[145]  77f lp=-1 root=(+0.0,+0.0)cm */
    WDB_MOT_DEMON_L_DOUBLE        = 34, /* MHW[146] 127f lp=-1 root=(+0.0,+0.0)cm */
    WDB_MOT_DEMON_R_DOUBLE        = 35, /* MHW[147] 127f lp=-1 root=(-0.0,+0.5)cm */
    WDB_MOT_DEMON_R_SPIN          = 36, /* MHW[148]  73f lp=-1 root=(+0.1,+0.0)cm */
    WDB_MOT_LINK_R_SPIN           = 37, /* MHW[332]  31f lp=-1 root=(+11.1,+57.8)cm */
    WDB_MOT_LINK_L_SPIN           = 38, /* MHW[333]  31f lp=-1 root=(-8.8,+77.9)cm */
    WDB_MOT_DEMON_ENTER_AIR       = 39, /* MHW[ 24]  47f lp=-1 root=(+1.5,-3.7)cm */
    WDB_MOT_DEMON_EXIT_COMBO      = 40, /* MHW[ 46]  32f lp=-1 root=(+0.0,+0.0)cm */
    WDB_MOT_DEMON_EXIT_EXHAUST    = 41, /* MHW[ 47]  32f lp=-1 root=(+2.8,-5.7)cm */
    WDB_MOT_DEMON_DASH_BACK       = 42, /* MHW[ 39]  61f lp=-1 root=(+14.2,-215.6)cm */
    WDB_MOT_DODGE_FWD             = 43, /* MHW[ 11]  75f lp=-1 root=(-7.6,+546.9)cm */
    WDB_MOT_DODGE_LEFT            = 44, /* MHW[ 12]  49f lp=-1 root=(+369.2,+2.0)cm */
    WDB_MOT_DODGE_RIGHT           = 45, /* MHW[ 13]  49f lp=-1 root=(-366.0,+10.6)cm */
    WDB_MOT_BOUNCE_2              = 46, /* MHW[ 28]  57f lp=-1 root=(+1.5,+58.1)cm */
    WDB_MOT_WP_ON_STAND           = 47, /* MHW[  2]  29f lp=-1 root=(-0.3,+57.9)cm */
    WDB_MOT_WP_OFF                = 48, /* MHW[  3]  49f lp=-1 root=(+13.9,+66.9)cm */
    WDB_MOT_WP_OFF_WALK           = 49, /* MHW[  9]  52f lp=-1 root=(+0.0,+274.1)cm */
    WDB_MOT_JUMP_SLASH            = 50, /* MHW[150]  67f lp=-1 root=(+1.8,-17.6)cm */
    WDB_MOT_JUMP_SLASH_LAND       = 51, /* MHW[149]  49f lp=-1 root=(-12.7,+32.3)cm */
    WDB_MOT_AIR_SPIN              = 52, /* MHW[151]  43f lp=-1 root=(+16.7,+0.0)cm */
    WDB_MOT_AIR_SPIN_V            = 53, /* MHW[152]  35f lp=-1 root=(-13.3,-2.0)cm */
    WDB_MOT_AIR_SPIN_FINISH       = 54, /* MHW[153]  65f lp=-1 root=(+3.9,-8.3)cm */
    WDB_MOT_AIR_SPIN_LAND         = 55, /* MHW[154] 111f lp=-1 root=(+5.4,+277.5)cm */
    WDB_MOT_DEMON_AIR_LAND        = 56, /* MHW[159]  58f lp=-1 root=(+9.0,+60.8)cm */
    WDB_MOT_AIR_JUMP_IDLE         = 57, /* MHW[ 59] 117f lp=-1 root=(+7.3,-580.6)cm */
    WDB_MOT_NORMAL_IDLE           = 58, /* MHW[  1] 201f lp= 0 root=(+0.0,+0.0)cm */
    WDB_MOT_NORMAL_WALK           = 59, /* MHW[  4]  47f lp= 0 root=(+0.0,+353.6)cm */
    WDB_MOT_NORMAL_WALK_END       = 60, /* MHW[  5]  47f lp=-1 root=(-0.0,+220.7)cm */
    WDB_MOT_DEMON_WALK_END        = 61, /* MHW[ 30]  40f lp=-1 root=(+1.2,+204.7)cm */
    WDB_MOT_DEMON_TURN_L          = 62, /* MHW[ 31]  40f lp=-1 root=(-214.0,+5.2)cm */
    WDB_MOT_DEMON_TURN_R          = 63, /* MHW[ 32]  40f lp=-1 root=(+224.7,+0.3)cm */
    WDB_MOT_DEMON_DASH_TO_RUN     = 64, /* MHW[ 33]  43f lp=-1 root=(+9.9,+67.8)cm */
    WDB_MOT_DODGE_TO_MOVE         = 65, /* MHW[ 14]  38f lp=-1 root=(-5.1,+50.7)cm */
    WDB_MOT_DEMON_IDLE_FAST       = 66, /* MHW[ 26]  31f lp= 0 root=(+0.0,+0.0)cm */
    WDB_MOT_CLAW_UPPERCUT         = 67, /* MHW[329] 159f lp=-1 root=(-0.0,+152.6)cm */
    WDB_MOT_CLAW_FINISH           = 68, /* MHW[330] 167f lp=80 root=(+0.0,+99.6)cm */
    WDB_MOT_CLAW_LAND             = 69, /* MHW[331]  86f lp=-1 root=(+0.0,+0.0)cm */
    WDB_MOT_CLAW_STICK_ATK        = 70, /* MHW[342] 129f lp=-1 root=(+0.0,+0.0)cm */
    WDB_MOT_CLAW_STICK_FALL       = 71, /* MHW[343]  51f lp= 0 root=(+0.0,+0.0)cm */
    WDB_MOT_CLAW_STICK_LAND       = 72, /* MHW[344]  61f lp=-1 root=(-9.4,-39.0)cm */
    WDB_MOT_COUNT                 = 73
} WdbMotSlot;

typedef struct WdbMotMeta {
    uint8_t  slot;
    uint16_t mhw_src_slot;
    uint16_t w11_event_donor;
    uint16_t frame_count;
    int16_t  loop_frame;
    float    root_dx;
    float    root_dz;
    float    hip_y0;
    float    hip_y_end;
} WdbMotMeta;

static const WdbMotMeta k_wdb_mot_meta[WDB_MOT_COUNT] __attribute__((unused)) = {
    { WDB_MOT_NONE, 0u, 0u, 0u, -1, 0.0f, 0.0f, 0.0f, 0.0f },
    { WDB_MOT_DEMON_RUN_LOOP, 29u, 4u, 59u, 0, 0.0f, 526.2f, 75.9f, 75.9f },
    { WDB_MOT_DEMON_DASH_FWD, 20u, 20u, 37u, -1, 3.0f, 215.4f, 61.1f, 77.4f },
    { WDB_MOT_DEMON_DASH_LEFT, 21u, 21u, 37u, -1, 200.2f, 10.1f, 59.2f, 77.4f },
    { WDB_MOT_DEMON_DASH_RIGHT, 22u, 22u, 37u, -1, -197.3f, 1.8f, 54.0f, 77.4f },
    { WDB_MOT_DEMON_FLURRY_RUSH, 121u, 121u, 129u, -1, -1.8f, 424.0f, 85.4f, 77.4f },
    { WDB_MOT_ARCHDEMON_FLURRY_RUSH, 118u, 121u, 129u, -1, -1.8f, 407.8f, 85.4f, 88.5f },
    { WDB_MOT_DEMON_DANCE, 111u, 111u, 269u, -1, -5.4f, 122.9f, 77.4f, 77.4f },
    { WDB_MOT_DEMON_IDLE_LOOP, 301u, 26u, 123u, 0, 0.0f, 0.0f, 74.3f, 74.3f },
    { WDB_MOT_DEMON_ENTER, 18u, 18u, 70u, -1, 2.6f, 3.2f, 89.2f, 77.4f },
    { WDB_MOT_DEMON_EXIT, 23u, 19u, 51u, -1, -0.1f, -0.8f, 90.5f, 89.4f },
    { WDB_MOT_DEMON_FANGS, 123u, 118u, 70u, -1, 1.4f, -4.0f, 77.3f, 77.4f },
    { WDB_MOT_TWOFOLD_SLASH, 114u, 118u, 74u, -1, -2.1f, 10.3f, 67.0f, 77.4f },
    { WDB_MOT_SIXFOLD_SLASH, 129u, 114u, 163u, -1, -10.8f, 17.3f, 64.9f, 77.3f },
    { WDB_MOT_DOUBLE_SLASH, 101u, 101u, 59u, -1, -1.5f, 85.9f, 89.6f, 89.3f },
    { WDB_MOT_DOUBLE_RETURN, 102u, 102u, 89u, -1, 11.8f, 201.3f, 51.8f, 88.7f },
    { WDB_MOT_CIRCLE_SLASH, 103u, 103u, 125u, -1, -16.6f, -4.5f, 84.7f, 88.3f },
    { WDB_MOT_LUNGING_STRIKE, 104u, 104u, 101u, -1, -4.8f, 316.4f, 69.6f, 89.4f },
    { WDB_MOT_L_SPIN_SLASH, 106u, 106u, 77u, -1, 80.2f, 24.6f, 89.0f, 89.3f },
    { WDB_MOT_R_SPIN_SLASH, 107u, 107u, 73u, -1, -79.9f, 24.4f, 89.0f, 90.6f },
    { WDB_MOT_L_DOUBLE_ROUND, 108u, 108u, 127u, -1, 99.7f, 127.1f, 114.6f, 77.4f },
    { WDB_MOT_R_DOUBLE_ROUND, 109u, 109u, 127u, -1, -93.1f, 127.6f, 114.7f, 77.4f },
    { WDB_MOT_RISING_SLASH, 110u, 110u, 65u, -1, -16.6f, 38.9f, 65.2f, 90.3f },
    { WDB_MOT_DEMON_FLURRY_1, 119u, 118u, 47u, -1, -6.0f, -4.1f, 96.4f, 84.2f },
    { WDB_MOT_LINK_120, 120u, 118u, 17u, -1, 11.1f, 110.0f, 63.6f, 59.5f },
    { WDB_MOT_RISING_SLASH_ALT, 122u, 110u, 66u, -1, -6.3f, -0.4f, 56.4f, 77.4f },
    { WDB_MOT_DEMON_LEVER_R, 124u, 118u, 65u, -1, -148.9f, -12.9f, 63.0f, 77.4f },
    { WDB_MOT_DEMON_UPPER, 125u, 110u, 75u, -1, -1.9f, 74.3f, 62.6f, 77.4f },
    { WDB_MOT_SWEEP_LEVER_R, 126u, 104u, 99u, -1, 6.7f, 362.3f, 89.1f, 89.3f },
    { WDB_MOT_SWEEP_LEVER_L, 127u, 104u, 99u, -1, -1.1f, 367.3f, 89.1f, 89.3f },
    { WDB_MOT_SWEEP_LEVER_B, 128u, 104u, 96u, -1, -9.7f, 278.3f, 74.6f, 89.3f },
    { WDB_MOT_DEMON_LEVER_L, 130u, 118u, 64u, -1, 124.9f, 48.0f, 64.3f, 77.4f },
    { WDB_MOT_DEMON_FLURRY_FIN, 139u, 111u, 183u, -1, -1.5f, 11.9f, 88.8f, 88.6f },
    { WDB_MOT_DEMON_L_SPIN, 145u, 106u, 77u, -1, 0.0f, 0.0f, 89.0f, 89.3f },
    { WDB_MOT_DEMON_L_DOUBLE, 146u, 108u, 127u, -1, 0.0f, 0.0f, 114.6f, 77.4f },
    { WDB_MOT_DEMON_R_DOUBLE, 147u, 109u, 127u, -1, -0.0f, 0.5f, 114.7f, 77.4f },
    { WDB_MOT_DEMON_R_SPIN, 148u, 107u, 73u, -1, 0.1f, 0.0f, 89.0f, 90.6f },
    { WDB_MOT_LINK_R_SPIN, 332u, 107u, 31u, -1, 11.1f, 57.8f, 66.0f, 113.4f },
    { WDB_MOT_LINK_L_SPIN, 333u, 106u, 31u, -1, -8.8f, 77.9f, 65.0f, 113.4f },
    { WDB_MOT_DEMON_ENTER_AIR, 24u, 18u, 47u, -1, 1.5f, -3.7f, 84.6f, 87.2f },
    { WDB_MOT_DEMON_EXIT_COMBO, 46u, 19u, 32u, -1, 0.0f, 0.0f, 0.0f, 0.0f },
    { WDB_MOT_DEMON_EXIT_EXHAUST, 47u, 19u, 32u, -1, 2.8f, -5.7f, 77.4f, 89.2f },
    { WDB_MOT_DEMON_DASH_BACK, 39u, 20u, 61u, -1, 14.2f, -215.6f, 78.4f, 77.4f },
    { WDB_MOT_DODGE_FWD, 11u, 20u, 75u, -1, -7.6f, 546.9f, 82.1f, 89.3f },
    { WDB_MOT_DODGE_LEFT, 12u, 21u, 49u, -1, 369.2f, 2.0f, 60.3f, 77.1f },
    { WDB_MOT_DODGE_RIGHT, 13u, 22u, 49u, -1, -366.0f, 10.6f, 60.9f, 79.0f },
    { WDB_MOT_BOUNCE_2, 28u, 28u, 57u, -1, 1.5f, 58.1f, 94.2f, 77.4f },
    { WDB_MOT_WP_ON_STAND, 2u, 2u, 29u, -1, -0.3f, 57.9f, 101.3f, 89.4f },
    { WDB_MOT_WP_OFF, 3u, 3u, 49u, -1, 13.9f, 66.9f, 88.2f, 101.8f },
    { WDB_MOT_WP_OFF_WALK, 9u, 3u, 52u, -1, 0.0f, 274.1f, 90.2f, 90.3f },
    { WDB_MOT_JUMP_SLASH, 150u, 101u, 67u, -1, 1.8f, -17.6f, 103.4f, 87.3f },
    { WDB_MOT_JUMP_SLASH_LAND, 149u, 101u, 49u, -1, -12.7f, 32.3f, 87.7f, 88.4f },
    { WDB_MOT_AIR_SPIN, 151u, 121u, 43u, -1, 16.7f, 0.0f, 51.6f, 92.9f },
    { WDB_MOT_AIR_SPIN_V, 152u, 121u, 35u, -1, -13.3f, -2.0f, 91.2f, 87.3f },
    { WDB_MOT_AIR_SPIN_FINISH, 153u, 121u, 65u, -1, 3.9f, -8.3f, 73.8f, 86.0f },
    { WDB_MOT_AIR_SPIN_LAND, 154u, 121u, 111u, -1, 5.4f, 277.5f, 61.6f, 89.4f },
    { WDB_MOT_DEMON_AIR_LAND, 159u, 121u, 58u, -1, 9.0f, 60.8f, 94.2f, 89.3f },
    { WDB_MOT_AIR_JUMP_IDLE, 59u, 20u, 117u, -1, 7.3f, -580.6f, 87.2f, 89.3f },
    { WDB_MOT_NORMAL_IDLE, 1u, 26u, 201u, 0, 0.0f, 0.0f, 89.3f, 89.3f },
    { WDB_MOT_NORMAL_WALK, 4u, 4u, 47u, 0, 0.0f, 353.6f, 90.8f, 90.8f },
    { WDB_MOT_NORMAL_WALK_END, 5u, 4u, 47u, -1, -0.0f, 220.7f, 89.3f, 90.4f },
    { WDB_MOT_DEMON_WALK_END, 30u, 4u, 40u, -1, 1.2f, 204.7f, 77.4f, 76.4f },
    { WDB_MOT_DEMON_TURN_L, 31u, 4u, 40u, -1, -214.0f, 5.2f, 77.4f, 76.4f },
    { WDB_MOT_DEMON_TURN_R, 32u, 4u, 40u, -1, 224.7f, 0.3f, 77.4f, 75.7f },
    { WDB_MOT_DEMON_DASH_TO_RUN, 33u, 4u, 43u, -1, 9.9f, 67.8f, 68.0f, 77.4f },
    { WDB_MOT_DODGE_TO_MOVE, 14u, 4u, 38u, -1, -5.1f, 50.7f, 90.6f, 89.3f },
    { WDB_MOT_DEMON_IDLE_FAST, 26u, 26u, 31u, 0, 0.0f, 0.0f, 87.3f, 87.3f },
    { WDB_MOT_CLAW_UPPERCUT, 329u, 107u, 159u, -1, -0.0f, 152.6f, 77.4f, 77.4f },
    { WDB_MOT_CLAW_FINISH, 330u, 121u, 167u, 80, 0.0f, 99.6f, 64.9f, 0.2f },
    { WDB_MOT_CLAW_LAND, 331u, 101u, 86u, -1, 0.0f, 0.0f, 104.1f, 69.3f },
    { WDB_MOT_CLAW_STICK_ATK, 342u, 121u, 129u, -1, 0.0f, 0.0f, 54.7f, 199.6f },
    { WDB_MOT_CLAW_STICK_FALL, 343u, 121u, 51u, 0, 0.0f, 0.0f, 199.6f, 199.6f },
    { WDB_MOT_CLAW_STICK_LAND, 344u, 101u, 61u, -1, -9.4f, -39.0f, 86.5f, 77.4f },
};

/* O(1)-like lookup from MHW w02_00.lmt slot (0..383) to local WdbMotSlot (0 if absent) */
static inline uint8_t wdb_slot_from_mhw(uint16_t mhw_slot) {
    switch (mhw_slot) {
        case 29u: return (uint8_t)WDB_MOT_DEMON_RUN_LOOP;
        case 20u: return (uint8_t)WDB_MOT_DEMON_DASH_FWD;
        case 21u: return (uint8_t)WDB_MOT_DEMON_DASH_LEFT;
        case 22u: return (uint8_t)WDB_MOT_DEMON_DASH_RIGHT;
        case 121u: return (uint8_t)WDB_MOT_DEMON_FLURRY_RUSH;
        case 118u: return (uint8_t)WDB_MOT_ARCHDEMON_FLURRY_RUSH;
        case 111u: return (uint8_t)WDB_MOT_DEMON_DANCE;
        case 301u: return (uint8_t)WDB_MOT_DEMON_IDLE_LOOP;
        case 18u: return (uint8_t)WDB_MOT_DEMON_ENTER;
        case 23u: return (uint8_t)WDB_MOT_DEMON_EXIT;
        case 123u: return (uint8_t)WDB_MOT_DEMON_FANGS;
        case 114u: return (uint8_t)WDB_MOT_TWOFOLD_SLASH;
        case 129u: return (uint8_t)WDB_MOT_SIXFOLD_SLASH;
        case 101u: return (uint8_t)WDB_MOT_DOUBLE_SLASH;
        case 102u: return (uint8_t)WDB_MOT_DOUBLE_RETURN;
        case 103u: return (uint8_t)WDB_MOT_CIRCLE_SLASH;
        case 104u: return (uint8_t)WDB_MOT_LUNGING_STRIKE;
        case 106u: return (uint8_t)WDB_MOT_L_SPIN_SLASH;
        case 107u: return (uint8_t)WDB_MOT_R_SPIN_SLASH;
        case 108u: return (uint8_t)WDB_MOT_L_DOUBLE_ROUND;
        case 109u: return (uint8_t)WDB_MOT_R_DOUBLE_ROUND;
        case 110u: return (uint8_t)WDB_MOT_RISING_SLASH;
        case 119u: return (uint8_t)WDB_MOT_DEMON_FLURRY_1;
        case 120u: return (uint8_t)WDB_MOT_LINK_120;
        case 122u: return (uint8_t)WDB_MOT_RISING_SLASH_ALT;
        case 124u: return (uint8_t)WDB_MOT_DEMON_LEVER_R;
        case 125u: return (uint8_t)WDB_MOT_DEMON_UPPER;
        case 126u: return (uint8_t)WDB_MOT_SWEEP_LEVER_R;
        case 127u: return (uint8_t)WDB_MOT_SWEEP_LEVER_L;
        case 128u: return (uint8_t)WDB_MOT_SWEEP_LEVER_B;
        case 130u: return (uint8_t)WDB_MOT_DEMON_LEVER_L;
        case 139u: return (uint8_t)WDB_MOT_DEMON_FLURRY_FIN;
        case 145u: return (uint8_t)WDB_MOT_DEMON_L_SPIN;
        case 146u: return (uint8_t)WDB_MOT_DEMON_L_DOUBLE;
        case 147u: return (uint8_t)WDB_MOT_DEMON_R_DOUBLE;
        case 148u: return (uint8_t)WDB_MOT_DEMON_R_SPIN;
        case 332u: return (uint8_t)WDB_MOT_LINK_R_SPIN;
        case 333u: return (uint8_t)WDB_MOT_LINK_L_SPIN;
        case 24u: return (uint8_t)WDB_MOT_DEMON_ENTER_AIR;
        case 46u: return (uint8_t)WDB_MOT_DEMON_EXIT_COMBO;
        case 47u: return (uint8_t)WDB_MOT_DEMON_EXIT_EXHAUST;
        case 39u: return (uint8_t)WDB_MOT_DEMON_DASH_BACK;
        case 11u: return (uint8_t)WDB_MOT_DODGE_FWD;
        case 12u: return (uint8_t)WDB_MOT_DODGE_LEFT;
        case 13u: return (uint8_t)WDB_MOT_DODGE_RIGHT;
        case 28u: return (uint8_t)WDB_MOT_BOUNCE_2;
        case 2u: return (uint8_t)WDB_MOT_WP_ON_STAND;
        case 3u: return (uint8_t)WDB_MOT_WP_OFF;
        case 9u: return (uint8_t)WDB_MOT_WP_OFF_WALK;
        case 150u: return (uint8_t)WDB_MOT_JUMP_SLASH;
        case 149u: return (uint8_t)WDB_MOT_JUMP_SLASH_LAND;
        case 151u: return (uint8_t)WDB_MOT_AIR_SPIN;
        case 152u: return (uint8_t)WDB_MOT_AIR_SPIN_V;
        case 153u: return (uint8_t)WDB_MOT_AIR_SPIN_FINISH;
        case 154u: return (uint8_t)WDB_MOT_AIR_SPIN_LAND;
        case 159u: return (uint8_t)WDB_MOT_DEMON_AIR_LAND;
        case 59u: return (uint8_t)WDB_MOT_AIR_JUMP_IDLE;
        case 1u: return (uint8_t)WDB_MOT_NORMAL_IDLE;
        case 4u: return (uint8_t)WDB_MOT_NORMAL_WALK;
        case 5u: return (uint8_t)WDB_MOT_NORMAL_WALK_END;
        case 30u: return (uint8_t)WDB_MOT_DEMON_WALK_END;
        case 31u: return (uint8_t)WDB_MOT_DEMON_TURN_L;
        case 32u: return (uint8_t)WDB_MOT_DEMON_TURN_R;
        case 33u: return (uint8_t)WDB_MOT_DEMON_DASH_TO_RUN;
        case 14u: return (uint8_t)WDB_MOT_DODGE_TO_MOVE;
        case 26u: return (uint8_t)WDB_MOT_DEMON_IDLE_FAST;
        case 329u: return (uint8_t)WDB_MOT_CLAW_UPPERCUT;
        case 330u: return (uint8_t)WDB_MOT_CLAW_FINISH;
        case 331u: return (uint8_t)WDB_MOT_CLAW_LAND;
        case 342u: return (uint8_t)WDB_MOT_CLAW_STICK_ATK;
        case 343u: return (uint8_t)WDB_MOT_CLAW_STICK_FALL;
        case 344u: return (uint8_t)WDB_MOT_CLAW_STICK_LAND;
        default: return (uint8_t)WDB_MOT_NONE;
    }
}

static inline uint16_t wdb_mhw_from_slot(uint8_t slot) {
    if (slot == 0u || slot >= (uint8_t)WDB_MOT_COUNT) return 0u;
    return k_wdb_mot_meta[slot].mhw_src_slot;
}

#ifdef __cplusplus
}
#endif
