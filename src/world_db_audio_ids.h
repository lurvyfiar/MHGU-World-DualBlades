#pragma once
#include <stdint.h>

/*
 * ============================================================================
 * MHGU World-Style Dual Blades — Native Audio Bank & Engine Interface
 *
 * Asset package:
 *   romfs/nativeNX/arc/forge/world_db_audio.arc  (ARC\0 v17, 12 resources)
 *   - 10x rSoundSourceADPCM (0x79C47B59): sound\se\pl\world_db\w00 .. w09
 *   -  1x rSoundBank SBKRv4 (0x15D782FB): sound\se\pl\world_db\snd_world_db
 *   -  1x rSoundRequest SRQRv5 (0x1BCC4966): sound\se\pl\world_db\snd_world_db
 *
 * Address convention (MHGU 1.4.0 Switch / MHGURecomp):
 *   - OFF_AUDIO_* : offset relative to main_text (forge_mem_getMainTextAddr())
 *   - VA_AUDIO_*  : MHGU_MAIN_BASE (0x00200000) + OFF_AUDIO_*
 *                   for use with mhgu_addr(g_main_text, VA_AUDIO_*)
 *   - OP0_* / OP1_* : first two ARM32 instructions verified against main_image.bin
 * ============================================================================
 */

/* Archive & resource paths */
#define WORLD_DB_AUDIO_ARC_PATH         "arc/forge/world_db_audio"
#define WORLD_DB_AUDIO_SRQR_PATH        "sound/se/pl/world_db/snd_world_db"
#define WORLD_DB_AUDIO_SRQR_PATH_BS     "sound\\se\\pl\\world_db\\snd_world_db"
#define WORLD_DB_AUDIO_SBKR_PATH        "sound/se/pl/world_db/snd_world_db"

/* Verified entry counts inside world_db_audio.arc */
#define WORLD_DB_AUDIO_WAVE_COUNT       10u
#define WORLD_DB_AUDIO_RESOURCE_COUNT   12u /* 10 ADPCM + 1 SBKR + 1 SRQR */
#define WORLD_DB_AUDIO_REQUEST_COUNT    10u /* word(srqr_obj, 0x68) == 10 */
#define WORLD_DB_AUDIO_CATEGORY_ID      1u

/*
 * Dual Blades combat event Request IDs (0-based, passed to PLAY_SE / QUEUE_HIT).
 * In SRQR v5, record[i].reqId == i (0..9) and record[i].key == i + 1 (1..10),
 * matching SBKR category 1 rootKey/keyMin/keyMax == bank_slot (1..10).
 */
typedef enum WorldDbAudioReqId {
    WDB_SFX_DEMON_ENTER     = 0u, /* bank_slot  1: wp02_sou_epvsp/00_73050746.wav */
    WDB_SFX_DEMON_EXIT      = 1u, /* bank_slot  2: wp02_sou_epvsp/04_787932027.wav */
    WDB_SFX_DEMON_DASH      = 2u, /* bank_slot  3: wp_sou_cmn/09_943698772.wav */
    WDB_SFX_SLASH_LIGHT     = 3u, /* bank_slot  4: wp_sou_001/01_22882109.wav */
    WDB_SFX_SLASH_HEAVY     = 4u, /* bank_slot  5: wp_sou_004/00_56629598.wav */
    WDB_SFX_SPIN_RUSH       = 5u, /* bank_slot  6: wp_sou_cmn/02_233694314.wav */
    WDB_SFX_FLURRY_WHOOSH   = 6u, /* bank_slot  7: wp_sou_003/07_772787118.wav */
    WDB_SFX_SLASH_LIGHT_ALT = 7u, /* bank_slot  8: wp_sou_002/00_115790858.wav (optional L/R alt) */
    WDB_SFX_SLASH_HEAVY_ALT = 8u, /* bank_slot  9: wp_sou_002/04_341633211.wav (optional heavy alt) */
    WDB_SFX_FLURRY_FINISHER = 9u, /* bank_slot 10: wp02_02_sou_epvsp/01_391246975.wav (optional finisher) */
    WDB_SFX_COUNT           = 10u
} WorldDbAudioReqId;

/* Explicit 1-based SBKR bank slot constants (bank_slot = req_id + 1) */
#define WDB_SFX_SLOT_DEMON_ENTER        1u
#define WDB_SFX_SLOT_DEMON_EXIT         2u
#define WDB_SFX_SLOT_DEMON_DASH         3u
#define WDB_SFX_SLOT_SLASH_LIGHT        4u
#define WDB_SFX_SLOT_SLASH_HEAVY        5u
#define WDB_SFX_SLOT_SPIN_RUSH          6u
#define WDB_SFX_SLOT_FLURRY_WHOOSH      7u
#define WDB_SFX_SLOT_SLASH_LIGHT_ALT    8u
#define WDB_SFX_SLOT_SLASH_HEAVY_ALT    9u
#define WDB_SFX_SLOT_FLURRY_FINISHER    10u

static inline uint32_t wdb_sfx_bank_slot(uint32_t req_id) {
    return req_id + 1u;
}

/* ============================================================================
 * Verified MHGU 1.4.0 Audio Engine Offsets (cross-checked on main_image.bin
 * and MHGU-WORLD-STYLE-LONG-SWORD world_audio.inc)
 * ============================================================================ */

/* Global singletons / DTI / vtables (main_text-relative; use g_main_text + OFF_*) */
#define OFF_AUDIO_SRESOURCE_PTR         0x02126A64u /* *(void **)(main_text + OFF) -> sResource* (vt[0x30/4] = create) */
#define OFF_AUDIO_RARCHIVE_DTI          0x02124DF0u /* (void *)(main_text + OFF)   -> rArchive MtDTI* */
#define OFF_AUDIO_RSOUNDREQUEST_VT      0x01794210u /* *(u32 *)obj == main_text + OFF -> rSoundRequest vtable */
#define OFF_AUDIO_SE_MANAGER_PTR        0x01896F5Cu /* *(void **)(main_text + OFF) -> sSound SE queue mgr (for PLAY_SE) */
#define OFF_AUDIO_SOUND_MGR_PTR         0x01896F38u /* *(void **)(main_text + OFF) -> sSound direct mgr (for QUEUE_HIT) */
#define OFF_AUDIO_VOICE_MGR_PTR         0x02126D8Cu /* *(void **)(main_text + OFF) -> active voice array mgr */

/* Corresponding MHGU_MAIN_BASE (0x00200000) virtual addresses */
#define VA_AUDIO_SRESOURCE_PTR          0x02326A64u
#define VA_AUDIO_RARCHIVE_DTI           0x02324DF0u
#define VA_AUDIO_RSOUNDREQUEST_VT       0x01994210u
#define VA_AUDIO_SE_MANAGER_PTR         0x01A96F5Cu
#define VA_AUDIO_SOUND_MGR_PTR          0x01A96F38u
#define VA_AUDIO_VOICE_MGR_PTR          0x02326D8Cu

/*
 * Engine audio functions (OFF = main_text offset, VA = OFF + 0x00200000).
 * First two ARM32 instructions verified directly against ref/main_image.bin:
 */

/* sSound::reqSePos(void *sm, u32 ch[12|13], void *srqr, u32 req_id, void *owner, const float *pos3, void *user) */
#define OFF_AUDIO_PLAY_SE               0x004EE980u
#define VA_AUDIO_PLAY_SE                0x006EE980u
#define OP0_AUDIO_PLAY_SE               0xE92D4070u /* push {r4-r6, lr} */
#define OP1_AUDIO_PLAY_SE               0xE3520000u /* cmp r2, #0 (srqr null guard) */

/* sSound::reqSeActor(void *sm, u32 ch[12|13], void *srqr, u32 req_id, void *owner, void *actor, int bone) */
#define OFF_AUDIO_PLAY_SE_ACTOR         0x004EEA18u
#define VA_AUDIO_PLAY_SE_ACTOR          0x006EEA18u
#define OP0_AUDIO_PLAY_SE_ACTOR         0xE92D4070u /* push {r4-r6, lr} */
#define OP1_AUDIO_PLAY_SE_ACTOR         0xE3520000u /* cmp r2, #0 */

/* sSound::queueDirect(void *mgr, void *srqr, u32 req_id, uintptr_t owner, const float *pos5, int, int, int, uintptr_t, uintptr_t, int) */
#define OFF_AUDIO_QUEUE_DIRECT          0x00BF07C4u
#define VA_AUDIO_QUEUE_DIRECT           0x00DF07C4u
#define OP0_AUDIO_QUEUE_DIRECT          0xE92D4FF0u /* push {r4-r11, lr} */
#define OP1_AUDIO_QUEUE_DIRECT          0xE24DD024u /* sub sp, sp, #0x24 */

/* Optional voice spatial / mix hooks (verified on main_image.bin, matching world_audio.inc) */
#define OFF_AUDIO_VOICE_POSITION        0x00BE28C4u
#define VA_AUDIO_VOICE_POSITION         0x00DE28C4u
#define OP0_AUDIO_VOICE_POSITION        0xE92D4FF0u
#define OP1_AUDIO_VOICE_POSITION        0xE28DB01Cu

#define OFF_AUDIO_IMPACT_MIX            0x00BE260Cu
#define VA_AUDIO_IMPACT_MIX             0x00DE260Cu
#define OP0_AUDIO_IMPACT_MIX            0xE92D4010u
#define OP1_AUDIO_IMPACT_MIX            0xED2D8B10u

/* Resource object field offsets (verified in world_audio.inc & rSoundRequest::load 0xb67ae4) */
#define WDB_RES_PATH_OFFSET             0x08u /* char[64] resource path inside rResource */
#define WDB_RES_STATE_FLAGS_OFFSET      0x50u /* uint8_t: bit0(0x01)=ready, bits4/6(0x50)=error */
#define WDB_ARC_OBJECTS_PTR_OFFSET      0x64u /* void **child_objects inside rArchive */
#define WDB_ARC_OBJECT_COUNT_OFFSET     0x68u /* uint32_t child_count inside rArchive */
#define WDB_SRQR_REQ_COUNT_OFFSET       0x68u /* uint32_t request_count inside rSoundRequest */
#define WDB_SRESOURCE_CREATE_VTSLOT     (0x30u / 4u) /* sResource::vt[12](mgr, dti, path, flags) */

/* Typedefs matching ARM32 softfp calling convention */
typedef void *(*wdb_fn_sresource_create_t)(void *sresource, void *dti, const char *path, uint32_t flags);
typedef void (*wdb_fn_play_se_t)(void *sm, uint32_t channel, void *srqr, uint32_t req_id,
                                 void *owner, const float *pos3, void *user);
typedef void (*wdb_fn_play_se_actor_t)(void *sm, uint32_t channel, void *srqr, uint32_t req_id,
                                       void *owner, void *actor, int bone);
typedef uintptr_t (*wdb_fn_queue_direct_t)(void *mgr, void *srqr, uint32_t req_id, uintptr_t owner,
                                           const float *pos5, int a5, int a6, int a7,
                                           uintptr_t a8, uintptr_t a9, int a10);
