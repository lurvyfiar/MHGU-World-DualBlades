#ifndef WORLD_DB_FX_IDS_H
#define WORLD_DB_FX_IDS_H

#include <stdint.h>

/*
 * ============================================================================
 * world_db_fx_ids.h — MHGU 1.4.0 Native Red-Black Demon VFX Contract
 *
 * Asset package built by:
 *   tools/build_world_db_fx.py
 * Deployed archive:
 *   romfs/nativeNX/arc/forge/world_db_fx.arc
 *
 * Address convention (STRICT — DO NOT MIX):
 *   - MHGU_MAIN_BASE = 0x00200000u (MHGURecomp static virtual address base)
 *   - All `WDB_FX_OFF_*` macros below are RELATIVE to `main_text`
 *     (i.e. `main_text = forge_mem_getMainTextAddr()`, `runtime = main_text + OFF`).
 *   - All `WDB_FX_VA_*` macros below are STATIC VAs (`MHGU_MAIN_BASE + OFF`).
 *   - Every function offset & opcode pair (`OP0`/`OP1`) and GOT pointer below
 *     was directly verified against `ref/main_image.bin` (file_off = main_text_off).
 * ============================================================================
 */

#ifndef WDB_FX_MAIN_BASE
#define WDB_FX_MAIN_BASE              0x00200000u
#endif

/* Private zero-conflict ARC & PEL identifiers */
#define WDB_FX_ARC_PATH               "arc/forge/world_db_fx"
#define WDB_FX_PEL_PATH               "effect/pel/pl/world_db_fx"
#define WDB_FX_ARC_ENTRY_COUNT        116u
#define WDB_FX_PEL_SECTION            2u /* sec2: world-space / runtime emit */

/* ----------------------------------------------------------------------------
 * Verified MHGU 1.4.0 Engine Resource & Effect Manager Offsets (main_text rel)
 * ---------------------------------------------------------------------------- */

/* sResourceMgr singleton ptr (verified GOT [mt 0x1839450] = 0x02126A64)
 * Usage: vt = *(uintptr_t **)mgr; loadArchive = vt[0x30/4];
 *        archive = loadArchive(mgr, main_text + WDB_FX_OFF_RARCHIVE_DTI, WDB_FX_ARC_PATH, 1u); */
#define WDB_FX_OFF_SRESOURCE_MGR      0x02126A64u
#define WDB_FX_VA_SRESOURCE_MGR       0x02326A64u
#define WDB_FX_SRESOURCE_VT_LOAD_OFF  0x30u

/* rArchive MtDTI descriptor (verified GOT [mt 0x1839464] = 0x02124DF0) */
#define WDB_FX_OFF_RARCHIVE_DTI       0x02124DF0u
#define WDB_FX_VA_RARCHIVE_DTI        0x02324DF0u

/* rArchive object runtime offsets (verified against world_simple_fx.inc) */
#define WDB_FX_RARC_OFF_FLAGS         0x50u /* uint8_t: bit0=ready, 0x50=failed */
#define WDB_FX_RARC_OFF_CHILDREN      0x64u /* void **child_objects */
#define WDB_FX_RARC_OFF_COUNT         0x68u /* uint32_t child_count (== WDB_FX_ARC_ENTRY_COUNT) */
#define WDB_FX_RRES_OFF_PATH          0x08u /* char[64] resource path */

/* rProofEffectList (PEL) vtable (verified main_image.bin: vt[0]=0x0032257C, vt[1]=0x003226AC) */
#define WDB_FX_OFF_RPEL_VTABLE        0x0175261Cu
#define WDB_FX_VA_RPEL_VTABLE         0x0195261Cu

/* cEffectMgr / sEffect singleton pointers (verified GOT [0x1838BE4]=0x018509E8, [0x18394B0]=0x0188A0D4) */
#define WDB_FX_OFF_SEFFECT_MGR        0x018509E8u
#define WDB_FX_VA_SEFFECT_MGR         0x01A509E8u
#define WDB_FX_OFF_SEFFECT_MGR_MIRROR 0x0188A0D4u
#define WDB_FX_VA_SEFFECT_MGR_MIRROR  0x01A8A0D4u
#define WDB_FX_SEFFECT_OFF_MAX_SLOTS  0x5Cu /* uint32_t handle_idx < *(u32*)(mgr + 0x5C) */

/* cEffectMgr vtable (verified main_image.bin: vt[0]=0x00041434, vt[1]=0x00041438) */
#define WDB_FX_OFF_CEFFECT_MGR_VTABLE 0x01731534u
#define WDB_FX_VA_CEFFECT_MGR_VTABLE  0x01931534u

/* cEffectMgr::registerPel(void *effect_mgr, void *rpel) -> void *pel_handle
 * Note: handle_slot = *(uint32_t *)((uint8_t *)pel_handle + 4); valid if < mgr[0x5C]. */
#define WDB_FX_OFF_REGISTER_PEL       0x003268D8u
#define WDB_FX_VA_REGISTER_PEL        0x005268D8u
#define WDB_FX_OP0_REGISTER_PEL       0xE92D48F0u /* push {r4, r5, r6, r7, r11, lr} */
#define WDB_FX_OP1_REGISTER_PEL       0xE1A05001u /* mov  r5, r1 */

/* cEffectCreateParam stack request init/fini (buffer size 0x110, 16-byte aligned) */
#define WDB_FX_OFF_REQ_INIT           0x00040B10u
#define WDB_FX_VA_REQ_INIT            0x00240B10u
#define WDB_FX_OP0_REQ_INIT           0xE92D4010u /* push {r4, lr} */
#define WDB_FX_OP1_REQ_INIT           0xE1A04000u /* mov  r4, r0 */

#define WDB_FX_OFF_REQ_FINI           0x00040B50u
#define WDB_FX_VA_REQ_FINI            0x00240B50u
#define WDB_FX_OP0_REQ_FINI           0xE92D4010u /* push {r4, lr} */
#define WDB_FX_OP1_REQ_FINI           0xE1A04000u /* mov  r4, r0 */

/* Global emitter fallback: EffectEmitGlobal(pel_handle, sec, uid, req, group) */
#define WDB_FX_OFF_EMIT_GLOBAL        0x00040978u
#define WDB_FX_VA_EMIT_GLOBAL         0x00240978u
#define WDB_FX_OP0_EMIT_GLOBAL        0xE92D4BF0u /* push {r4..r9, r11, lr} */
#define WDB_FX_OP1_EMIT_GLOBAL        0xE24DD008u /* sub  sp, sp, #8 */

/* Dual Blades uPlayer vtable & actor emit method:
 *   w11_vt[0x138/4] == main_text + 0x00282548
 *   Signature: uintptr_t (*)(void *player, void *pel_handle, uint32_t sec,
 *                            uint32_t uid, void *req, uint32_t group) */
#define WDB_FX_OFF_W11_VTABLE         0x0174F2B4u
#define WDB_FX_VA_W11_VTABLE          0x0194F2B4u
#define WDB_FX_PLAYER_VT_EMIT_OFF     0x138u
#define WDB_FX_OFF_PLAYER_EMIT        0x00282548u
#define WDB_FX_VA_PLAYER_EMIT         0x00482548u
#define WDB_FX_OP0_PLAYER_EMIT        0xE92D4010u /* push {r4, lr} */
#define WDB_FX_OP1_PLAYER_EMIT        0xE24DD008u /* sub  sp, sp, #8 */

/* cEffectCreateParam request buffer layout (0x110 bytes, aligned(16)) */
#define WDB_FX_REQ_BUF_SIZE           0x110u
#define WDB_FX_REQ_OFF_MODE           0x08u /* uint32_t: set to 2 */
#define WDB_FX_REQ_OFF_MASK           0x14u /* uint32_t: bit0=world pos, bit1=euler deg rot */
#define WDB_FX_REQ_MASK_POS           0x01u
#define WDB_FX_REQ_MASK_ROT           0x02u
#define WDB_FX_REQ_OFF_POS_X          0x20u /* float x */
#define WDB_FX_REQ_OFF_POS_Y          0x24u /* float y */
#define WDB_FX_REQ_OFF_POS_Z          0x28u /* float z */
#define WDB_FX_REQ_OFF_POS_PAD        0x2Cu /* uint32_t: set to 0 */
#define WDB_FX_REQ_OFF_ROT_X          0x30u /* float pitch_deg */
#define WDB_FX_REQ_OFF_ROT_Y          0x34u /* float yaw_deg = heading_u16 * (360.0f/65536.0f) */
#define WDB_FX_REQ_OFF_ROT_Z          0x38u /* float roll_deg */

/* uPlayer world position & effect group offsets */
#define WDB_FX_UPL_OFF_POS_X          0x0040u /* float */
#define WDB_FX_UPL_OFF_POS_Y          0x0044u /* float */
#define WDB_FX_UPL_OFF_POS_Z          0x0048u /* float */
#define WDB_FX_UPL_OFF_MODEL_YAW      0x0FECu /* uint16_t (0..65535 = 360 deg) */
#define WDB_FX_UPL_OFF_WEAPON_PTR     0x23A0u /* void* active weapon equipment */
#define WDB_FX_UPL_OFF_EFFECT_GROUP   0x3310u /* uint32_t passed as 6th arg to vt[0x138] */

/* ----------------------------------------------------------------------------
 * Verified Weapon Surface Glow Hooks (SetRGB1 / SetRGB2 — Empirically Scoped!)
 *
 * Disassembly proof from `ref/main_image.bin`:
 *   - `SetRGB1` (mt 0x0053AF7C / VA 0x0073AF7C): writes RGBA (0xAABBGGRR) as
 *     float3 RGB to MRL CBO slot 0x6C801214 + 0x10 (emissive/rim).
 *   - `SetRGB2` (mt 0x0053B0E4 / VA 0x0073B0E4): writes RGBA (0xAABBGGRR) to
 *     MRL CBO slot 0x7B2C216D.
 *   - Dual Blades weapon glow updater at mt 0x00313E64 (VA 0x00513E64) calls:
 *       * `bl SetRGB1` at mt 0x0031400C -> return LR VA 0x00514010 (part=2)
 *       * `bl SetRGB2` at mt 0x00314020 -> return LR VA 0x00514024 (part=2)
 *   - IMPORTANT EMPIRICAL LIMITATION (verified in helper mt 0x003141BC..0x00314644):
 *     `0x00313E64` only reaches `SetRGB1`/`SetRGB2` when `hunting_style == 5`
 *     (Valor Style Dual Blades: `0x00FF8000` Valor Blue, or `0x000000FF` Red
 *     during anim 0x13F7/0x1402). In Guild / World Style (`style != 5`),
 *     helper 0x003141BC returns only bit 2 (`0x04`), which enables weapon part 24
 *     via `0x003090CC` and skips `SetRGB1`/`SetRGB2`.
 *     Therefore, hooking SetRGB1/2 at LR 0x00514010/0x00514024 ONLY recolors
 *     Valor Style DB blade glow; Guild/World Style Demon VFX relies on the
 *     native `world_db_fx.arc` PEL/EFL emitters below.
 * ---------------------------------------------------------------------------- */

#define WDB_FX_OFF_SET_RGB1           0x0053AF7Cu
#define WDB_FX_VA_SET_RGB1            0x0073AF7Cu
#define WDB_FX_OP0_SET_RGB1           0xE92D4BF0u /* push {r4..r9, r11, lr} */
#define WDB_FX_OP1_SET_RGB1           0xE28DB018u /* add  r11, sp, #24 */

#define WDB_FX_OFF_SET_RGB2           0x0053B0E4u
#define WDB_FX_VA_SET_RGB2            0x0073B0E4u
#define WDB_FX_OP0_SET_RGB2           0xE92D4BF0u /* push {r4..r9, r11, lr} */
#define WDB_FX_OP1_SET_RGB2           0xE28DB018u /* add  r11, sp, #24 */

#define WDB_FX_OFF_W11_GLOW_UPDATE    0x00313E64u
#define WDB_FX_VA_W11_GLOW_UPDATE     0x00513E64u
#define WDB_FX_OP0_W11_GLOW_UPDATE    0xE92D4BF0u /* push {r4..r9, r11, lr} */
#define WDB_FX_OP1_W11_GLOW_UPDATE    0xED2D8B02u /* vpush {d8} */

#define WDB_FX_OFF_W11_GLOW_LR1       0x00314010u
#define WDB_FX_VA_W11_GLOW_LR1        0x00514010u /* LR after bl SetRGB1 in w11 glow */
#define WDB_FX_OFF_W11_GLOW_LR2       0x00314024u
#define WDB_FX_VA_W11_GLOW_LR2        0x00514024u /* LR after bl SetRGB2 in w11 glow */

#define WDB_FX_GLOW_PART_BLADE        2u
#define WDB_FX_GLOW_VANILLA_VALOR_RGB 0x00FF8000u /* 0x00BBGGRR: R=0, G=128, B=255 */
#define WDB_FX_GLOW_VANILLA_DEMON_RGB 0x000000FFu /* 0x00BBGGRR: R=255, G=0, B=0 */
#define WDB_FX_GLOW_WORLD_CRIMSON_RGB 0x004838C8u /* 0x00BBGGRR: soft MHW coral-crimson rim tint */

/* ----------------------------------------------------------------------------
 * Private PEL sec2 Unique IDs (`efl_uid`) in `effect/pel/pl/world_db_fx`
 * ---------------------------------------------------------------------------- */

#define WDB_FX_UID_DEMON_ENTER_BURST    0x3D00u /* Demon activation shockwave + dark-red mist */
#define WDB_FX_UID_DEMON_ENTER_FLAME    0x3D01u /* Demon activation crimson flame pillar */
#define WDB_FX_UID_DEMON_AURA_PULSE     0x3D02u /* Demon/Archdemon sustained aura pulse */
#define WDB_FX_UID_DEMON_DASH_TRAIL     0x3D03u /* Demon dash crimson slipstream + black-red mist */
#define WDB_FX_UID_DEMON_DASH_FLASH     0x3D04u /* Demon dash start red-black cross flash */
#define WDB_FX_UID_SPIN_RUSH_VORTEX     0x3D05u /* Spin Rush (小陀螺) red-black whirlwind */
#define WDB_FX_UID_SPIN_RUSH_SPARKS     0x3D06u /* Spin Rush (小陀螺) trailing crimson sparks */
#define WDB_FX_UID_SLASH_LIGHT_L        0x3D07u /* Demon light slash left crimson-black arc */
#define WDB_FX_UID_SLASH_LIGHT_R        0x3D08u /* Demon light slash right crimson-black arc */
#define WDB_FX_UID_SLASH_CROSS_RING     0x3D09u /* Demon roundslash / cross dark-red ring */
#define WDB_FX_UID_FLURRY_SLASH_A       0x3D0Au /* Blade Dance (乱舞) rapid crimson slash A */
#define WDB_FX_UID_FLURRY_SLASH_B       0x3D0Bu /* Blade Dance (乱舞) rapid crimson slash B */
#define WDB_FX_UID_FLURRY_FINISHER      0x3D0Cu /* Blade Dance (乱舞) finisher cross rend */
#define WDB_FX_UID_HEAVY_SLASH_ARC      0x3D0Du /* Heavy / Sixfold slash wide crimson-black arc */
#define WDB_FX_UID_HEAVY_FINISHER_FLASH 0x3D0Eu /* Heavy slash / finisher crimson impact flash */
#define WDB_FX_UID_TENDER_BURST_S       0x3D0Fu /* Tenderize completion amber-gold burst (compact) */
#define WDB_FX_UID_TENDER_BURST_M       0x3D10u /* Tenderize completion amber-gold burst (standard) */
#define WDB_FX_UID_TENDER_BURST_L       0x3D11u /* Tenderize completion amber-gold burst (large) */
#define WDB_FX_UID_TENDER_AURA_S        0x3D12u /* Tenderized part breathing mist + sparks (compact) */
#define WDB_FX_UID_TENDER_AURA_M        0x3D13u /* Tenderized part breathing mist + sparks (standard) */
#define WDB_FX_UID_TENDER_AURA_L        0x3D14u /* Tenderized part breathing mist + sparks (large) */
#define WDB_FX_UID_TENDER_WARN_S        0x3D15u /* Tenderized part <20s expiring blink (compact) */
#define WDB_FX_UID_TENDER_WARN_M        0x3D16u /* Tenderized part <20s expiring blink (standard) */
#define WDB_FX_UID_TENDER_WARN_L        0x3D17u /* Tenderized part <20s expiring blink (large) */
#define WDB_FX_UID_TENDER_FLASH_M       0x3D18u /* Tenderized part crisp white-gold fracture flash */

typedef enum WdbFxEventId {
    WDB_FX_EVT_DEMON_ENTER_BURST = 0,
    WDB_FX_EVT_DEMON_ENTER_FLAME,
    WDB_FX_EVT_DEMON_AURA_PULSE,
    WDB_FX_EVT_DEMON_DASH_TRAIL,
    WDB_FX_EVT_DEMON_DASH_FLASH,
    WDB_FX_EVT_SPIN_RUSH_VORTEX,
    WDB_FX_EVT_SPIN_RUSH_SPARKS,
    WDB_FX_EVT_SLASH_LIGHT_L,
    WDB_FX_EVT_SLASH_LIGHT_R,
    WDB_FX_EVT_SLASH_CROSS_RING,
    WDB_FX_EVT_FLURRY_SLASH_A,
    WDB_FX_EVT_FLURRY_SLASH_B,
    WDB_FX_EVT_FLURRY_FINISHER,
    WDB_FX_EVT_HEAVY_SLASH_ARC,
    WDB_FX_EVT_HEAVY_FINISHER_FLASH,
    WDB_FX_EVT_TENDER_BURST_S,
    WDB_FX_EVT_TENDER_BURST_M,
    WDB_FX_EVT_TENDER_BURST_L,
    WDB_FX_EVT_TENDER_AURA_S,
    WDB_FX_EVT_TENDER_AURA_M,
    WDB_FX_EVT_TENDER_AURA_L,
    WDB_FX_EVT_TENDER_WARN_S,
    WDB_FX_EVT_TENDER_WARN_M,
    WDB_FX_EVT_TENDER_WARN_L,
    WDB_FX_EVT_TENDER_FLASH_M,
    WDB_FX_EVT_COUNT
} WdbFxEventId;

typedef struct WdbFxEventSpec {
    uint16_t efl_uid;          /* PEL sec2 uniqueId */
    uint8_t  pel_section;      /* Always WDB_FX_PEL_SECTION (2) */
    uint8_t  use_yaw;          /* 1 = set request mask bit1 + player heading yaw */
    float    fwd_offset_cm;    /* Forward displacement along player yaw (cm) */
    float    height_offset_cm; /* Vertical offset from player root Y (cm) */
    float    side_offset_cm;   /* Lateral offset (+right / -left, cm) */
    float    pel_scale;        /* Baked PEL uniform scale reference */
    uint16_t cooldown_frames;  /* Recommended minimum 30fps logic-frame interval */
    uint16_t _pad;
} WdbFxEventSpec;

static const WdbFxEventSpec __attribute__((unused)) WDB_FX_EVENT_TABLE[WDB_FX_EVT_COUNT] = {
    /* WDB_FX_EVT_DEMON_ENTER_BURST (restrained close-body MHW activation mist + fine embers) */
    { WDB_FX_UID_DEMON_ENTER_BURST,    WDB_FX_PEL_SECTION, 0u,   0.0f,  95.0f,   0.0f, 0.42f, 12u, 0u },
    /* WDB_FX_EVT_DEMON_ENTER_FLAME (unused in MHW restrained profile) */
    { WDB_FX_UID_DEMON_ENTER_FLAME,    WDB_FX_PEL_SECTION, 0u,   0.0f,  85.0f,   0.0f, 0.35f, 12u, 0u },
    /* WDB_FX_EVT_DEMON_AURA_PULSE (disabled in MHW restrained profile) */
    { WDB_FX_UID_DEMON_AURA_PULSE,     WDB_FX_PEL_SECTION, 0u,   0.0f,  90.0f,   0.0f, 0.35f, 30u, 0u },
    /* WDB_FX_EVT_DEMON_DASH_TRAIL (slim translucent crimson slipstream lines) */
    { WDB_FX_UID_DEMON_DASH_TRAIL,     WDB_FX_PEL_SECTION, 1u, -18.0f,  90.0f,   0.0f, 0.48f,  6u, 0u },
    /* WDB_FX_EVT_DEMON_DASH_FLASH (unused in MHW restrained profile) */
    { WDB_FX_UID_DEMON_DASH_FLASH,     WDB_FX_PEL_SECTION, 1u,   0.0f,  95.0f,   0.0f, 0.25f, 10u, 0u },
    /* WDB_FX_EVT_SPIN_RUSH_VORTEX (subtle thin spin slipstream) */
    { WDB_FX_UID_SPIN_RUSH_VORTEX,     WDB_FX_PEL_SECTION, 1u,  30.0f,  90.0f,   0.0f, 0.45f, 10u, 0u },
    /* WDB_FX_EVT_SPIN_RUSH_SPARKS (unused in MHW restrained profile) */
    { WDB_FX_UID_SPIN_RUSH_SPARKS,     WDB_FX_PEL_SECTION, 1u,  20.0f,  85.0f,   0.0f, 0.35f, 10u, 0u },
    /* WDB_FX_EVT_SLASH_LIGHT_L (thin silver-rose translucent blade trail) */
    { WDB_FX_UID_SLASH_LIGHT_L,        WDB_FX_PEL_SECTION, 1u,  48.0f, 100.0f, -14.0f, 0.55f,  4u, 0u },
    /* WDB_FX_EVT_SLASH_LIGHT_R (thin silver-rose translucent blade trail) */
    { WDB_FX_UID_SLASH_LIGHT_R,        WDB_FX_PEL_SECTION, 1u,  48.0f, 100.0f,  14.0f, 0.55f,  4u, 0u },
    /* WDB_FX_EVT_SLASH_CROSS_RING (unused in MHW restrained profile) */
    { WDB_FX_UID_SLASH_CROSS_RING,     WDB_FX_PEL_SECTION, 1u,  40.0f,  95.0f,   0.0f, 0.45f,  8u, 0u },
    /* WDB_FX_EVT_FLURRY_SLASH_A (clean thin Blade Dance slash arc) */
    { WDB_FX_UID_FLURRY_SLASH_A,       WDB_FX_PEL_SECTION, 1u,  52.0f, 100.0f, -12.0f, 0.55f,  5u, 0u },
    /* WDB_FX_EVT_FLURRY_SLASH_B (clean thin Blade Dance slash arc) */
    { WDB_FX_UID_FLURRY_SLASH_B,       WDB_FX_PEL_SECTION, 1u,  52.0f, 100.0f,  12.0f, 0.55f,  5u, 0u },
    /* WDB_FX_EVT_FLURRY_FINISHER (clean cross slash arc, no oversized explosion) */
    { WDB_FX_UID_FLURRY_FINISHER,      WDB_FX_PEL_SECTION, 1u,  56.0f, 102.0f,   0.0f, 0.65f,  8u, 0u },
    /* WDB_FX_EVT_HEAVY_SLASH_ARC (clean Sixfold / Roundslash translucent arc) */
    { WDB_FX_UID_HEAVY_SLASH_ARC,      WDB_FX_PEL_SECTION, 1u,  56.0f, 100.0f,   0.0f, 0.60f,  6u, 0u },
    /* WDB_FX_EVT_HEAVY_FINISHER_FLASH (unused in MHW restrained profile) */
    { WDB_FX_UID_HEAVY_FINISHER_FLASH, WDB_FX_PEL_SECTION, 1u,  60.0f, 102.0f,   0.0f, 0.30f, 10u, 0u },
    /* Tenderized monster part amber-gold & white-gold VFX (world-space anchored) */
    { WDB_FX_UID_TENDER_BURST_S,       WDB_FX_PEL_SECTION, 0u,   0.0f,   0.0f,   0.0f, 0.62f,  1u, 0u },
    { WDB_FX_UID_TENDER_BURST_M,       WDB_FX_PEL_SECTION, 0u,   0.0f,   0.0f,   0.0f, 0.86f,  1u, 0u },
    { WDB_FX_UID_TENDER_BURST_L,       WDB_FX_PEL_SECTION, 0u,   0.0f,   0.0f,   0.0f, 1.18f,  1u, 0u },
    { WDB_FX_UID_TENDER_AURA_S,        WDB_FX_PEL_SECTION, 0u,   0.0f,   0.0f,   0.0f, 0.50f,  1u, 0u },
    { WDB_FX_UID_TENDER_AURA_M,        WDB_FX_PEL_SECTION, 0u,   0.0f,   0.0f,   0.0f, 0.72f,  1u, 0u },
    { WDB_FX_UID_TENDER_AURA_L,        WDB_FX_PEL_SECTION, 0u,   0.0f,   0.0f,   0.0f, 1.02f,  1u, 0u },
    { WDB_FX_UID_TENDER_WARN_S,        WDB_FX_PEL_SECTION, 0u,   0.0f,   0.0f,   0.0f, 0.56f,  1u, 0u },
    { WDB_FX_UID_TENDER_WARN_M,        WDB_FX_PEL_SECTION, 0u,   0.0f,   0.0f,   0.0f, 0.80f,  1u, 0u },
    { WDB_FX_UID_TENDER_WARN_L,        WDB_FX_PEL_SECTION, 0u,   0.0f,   0.0f,   0.0f, 1.10f,  1u, 0u },
    { WDB_FX_UID_TENDER_FLASH_M,       WDB_FX_PEL_SECTION, 0u,   0.0f,   0.0f,   0.0f, 0.68f,  1u, 0u },
};

static inline __attribute__((unused)) const WdbFxEventSpec *wdb_fx_get_spec(WdbFxEventId evt) {
    if ((unsigned)evt >= (unsigned)WDB_FX_EVT_COUNT) {
        return &WDB_FX_EVENT_TABLE[0];
    }
    return &WDB_FX_EVENT_TABLE[evt];
}

#endif /* WORLD_DB_FX_IDS_H */
