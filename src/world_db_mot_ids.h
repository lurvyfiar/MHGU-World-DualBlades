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
#define WDB_LMT_SLOT_COUNT           16u

/* Ready-to-pass static ARV1 descriptor initializer */
#define WDB_ARV1_DESC_INIT {                 \
    WDB_ARC_NAMESPACE,                       \
    (uint32_t)sizeof(WDB_ARC_NAMESPACE),     \
    WDB_ARC_PATH,                            \
    (uint32_t)sizeof(WDB_ARC_PATH),          \
    NULL,                                    \
    0u                                       \
}

/* --------------------------------------------------------------------------
 * 5. Retargeted MHW w02_00.lmt -> MHGU LMT67 Motion Slot Catalog
 *    (Slot 0 reserved NULL; slots 1..13 populated in player\mot\world_db\0)
 * -------------------------------------------------------------------------- */
typedef enum WdbMotSlot {
    WDB_MOT_NONE                  = 0,
    WDB_MOT_DEMON_RUN_LOOP        = 1,  /* MHW[29]  59f lp=0  Naruto Run (dz=+526.2cm) */
    WDB_MOT_DEMON_DASH_FWD        = 2,  /* MHW[20]  37f lp=-1 Demon Dash Fwd (dz=+215.4cm) */
    WDB_MOT_DEMON_DASH_LEFT       = 3,  /* MHW[21]  37f lp=-1 Demon Dash Left (dx=+200.2cm) */
    WDB_MOT_DEMON_DASH_RIGHT      = 4,  /* MHW[22]  37f lp=-1 Demon Dash Right (dx=-197.3cm) */
    WDB_MOT_DEMON_FLURRY_RUSH     = 5,  /* MHW[121] 129f lp=-1 Demon Flurry Rush (dz=+424.0cm) */
    WDB_MOT_ARCHDEMON_FLURRY_RUSH = 6,  /* MHW[118] 129f lp=-1 Archdemon Flurry Rush (dz=+407.8cm) */
    WDB_MOT_DEMON_DANCE           = 7,  /* MHW[111] 269f lp=-1 New Blade Dance (dz=+122.9cm) */
    WDB_MOT_DEMON_IDLE_LOOP       = 8,  /* MHW[301] 123f lp=0  Crouched Demon Idle Loop */
    WDB_MOT_DEMON_ENTER           = 9,  /* MHW[18]  70f lp=-1 Enter Demon Mode */
    WDB_MOT_DEMON_EXIT            = 10, /* MHW[23]  51f lp=-1 Exit Demon Mode */
    WDB_MOT_DEMON_FANGS           = 11, /* MHW[123] 70f lp=-1 Demon Fangs / X1 (cancel@25, freeMove@60) */
    WDB_MOT_TWOFOLD_SLASH         = 12, /* MHW[114] 74f lp=-1 Twofold Demon Slash / X2 (cancel@28, freeMove@60) */
    WDB_MOT_SIXFOLD_SLASH         = 13, /* MHW[129] 163f lp=-1 Sixfold Demon Slash / X3 (cancel@94, freeMove@145) */
    WDB_MOT_COUNT                 = 14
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
    { WDB_MOT_NONE,                  0u,   0u,   0u,  -1,    0.00f,   0.00f,  0.00f,  0.00f },
    { WDB_MOT_DEMON_RUN_LOOP,        29u,  4u,   59u,  0,    0.00f, 526.20f, 75.86f, 75.86f },
    { WDB_MOT_DEMON_DASH_FWD,        20u,  20u,  37u, -1,    2.95f, 215.41f, 61.10f, 77.44f },
    { WDB_MOT_DEMON_DASH_LEFT,       21u,  21u,  37u, -1,  200.18f,  10.05f, 59.23f, 77.44f },
    { WDB_MOT_DEMON_DASH_RIGHT,      22u,  22u,  37u, -1, -197.32f,   1.77f, 53.99f, 77.44f },
    { WDB_MOT_DEMON_FLURRY_RUSH,     121u, 121u, 129u,-1,   -1.84f, 423.99f, 85.45f, 77.44f },
    { WDB_MOT_ARCHDEMON_FLURRY_RUSH, 118u, 121u, 129u,-1,   -1.77f, 407.76f, 85.45f, 88.55f },
    { WDB_MOT_DEMON_DANCE,           111u, 111u, 269u,-1,   -5.40f, 122.87f, 77.44f, 77.44f },
    { WDB_MOT_DEMON_IDLE_LOOP,       301u, 26u,  123u, 0,    0.00f,   0.00f, 74.28f, 74.28f },
    { WDB_MOT_DEMON_ENTER,           18u,  18u,  70u, -1,    2.57f,   3.15f, 89.25f, 77.43f },
    { WDB_MOT_DEMON_EXIT,            23u,  19u,  51u, -1,   -0.13f,  -0.77f, 90.51f, 89.42f },
    { WDB_MOT_DEMON_FANGS,           123u, 118u, 70u, -1,    0.00f,  -4.00f, 77.44f, 77.44f },
    { WDB_MOT_TWOFOLD_SLASH,         114u, 118u, 74u, -1,    0.00f,  10.20f, 77.44f, 77.44f },
    { WDB_MOT_SIXFOLD_SLASH,         129u, 114u, 163u,-1,    0.00f,  17.30f, 77.44f, 77.44f }
};

#ifdef __cplusplus
}
#endif
