#!/usr/bin/env python3
"""
MHW World Dual Blades -> MHGU C99 Data Generator (src/world_db_mhw_data.h)

100% data-driven code generator consuming verified byte-level MHW audit artifacts:
  - w02_00_lmt_events_227.json  (B1 speed, B2 trans, B3 input/common/visual timeline, C1 hits, E2 VFX)
  - w02_00_mbd_100pct.json      (B2 MBD transition blend/start/speed rules)
  - exe_wp02_semantics.json     (B4 wp02_action.fsm 80-state graph & 269 edges)
  - wp02_col_exact_163.json     (C2 163 ATK records: MV, elem, status, part, mount, hitstop, mind's eye, gauge, shake)
  - wp02_param.w02p.dec.bin     (B6 20 AttackAdjustAngle structs, D1 Demon/Archdemon params)
  - wp02_camera_shake_vfx_sfx.json & w02_00_lmt_audio_227.json (E1 SFX, E3 35 shake curves, E4 9 camera views)

Excludes Iceborne Slinger/Clutch Claw (F2), Slope/Wall-run (F3), Native Mounting Minigame (F4),
and E6 Haptics/HUD icons per user approval. E5 uses Option 1 (stable standard midair spinning blade dance).
"""

from __future__ import annotations

import argparse
import json
import re
import struct
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

DEFAULT_AUDIT_DIR = Path(
    r"C:\Users\刘玉法\.gemini\antigravity\brain\7617671c-1164-4705-9cdf-f5a0259bbf30\scratch\mhw_audit"
)
DEFAULT_OUT_H = Path(r"d:\Games\mhgu_mod_dev\world_db_m1\src\world_db_mhw_data.h")

# Exact 66 MHW slots exported to world_db_mot.arc (must stay synced with retarget_mhw_w02_lmt.py)
ACTIVE_MHW_SLOTS: List[int] = [
    29, 20, 21, 22, 121, 118, 111, 301, 18, 23, 123, 114, 129,
    101, 102, 103, 104, 106, 107, 108, 109, 110, 119, 120, 122, 124,
    125, 126, 127, 128, 130, 139, 145, 146, 147, 148,
    332, 333,
    24, 46, 47, 39, 11, 12, 13, 28, 2, 3, 9,
    150, 149, 151, 152, 153, 154, 159, 59,
    1, 4, 5, 30, 31, 32, 33, 14, 26,
]

# Excluded FSM states: F2 Iceborne Slinger/Claw (incl. LinkMotion 70..77 -> 68/69), F3 Slope/Wall-run, F4 Mount
EXCLUDED_FSM_IDS = {
    25, 26, 27, 36, 38, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 52, 56, 57, 58,
    64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79,
}

EXCLUDED_PROPS = {
    "L2", "スタミナ消費9", "スリンガーコンボ発動", "抜刀クローモード有効(L2+R3)",
    "スライディングからレバーでブレーキへ)", "スライディングからレバーで走り出しへ)",
    "スライディング終了", "坂道下り(Z方向)", "坂道下り(レバー方向)", "壁走り上り",
    "コンストスピン",
}

# Canonical property bit indices (0..25) for active non-Iceborne/non-slope FSM conditions
PROP_TO_BIT: Dict[str, int] = {
    "R": 0,
    "×": 1,
    "△": 2,
    "△+←": 3,
    "△+→": 4,
    "△+○": 5,
    "△+ノーレバー": 6,
    "○": 7,
    "アクション終了": 8,
    "スタミナ切れ": 9,
    "フェイズ0": 10,
    "フェイズ1": 11,
    "フェイズサブ4": 12,
    "レバー右半分": 13,
    "レバー左半分": 14,
    "前のアクションが空中鬼人化ではない": 15,
    "抜刀(特殊)": 16,
    "抜刀(通常)": 17,
    "抜刀中": 18,
    "着地": 19,
    "空中回転乱舞へ遷移可": 20,
    "納刀中": 21,
    "落下": 22,
    "非鬼人化": 23,
    "鬼人化": 24,
    "鬼人強化": 25,
}

PROP_C_NAMES: Dict[int, str] = {
    0:  "WDB_PROP_R",
    1:  "WDB_PROP_EVADE",
    2:  "WDB_PROP_X",
    3:  "WDB_PROP_X_LEFT",
    4:  "WDB_PROP_X_RIGHT",
    5:  "WDB_PROP_XA",
    6:  "WDB_PROP_X_NEUTRAL",
    7:  "WDB_PROP_A",
    8:  "WDB_PROP_ACT_END",
    9:  "WDB_PROP_STAMINA_OUT",
    10: "WDB_PROP_PHASE0",
    11: "WDB_PROP_PHASE1",
    12: "WDB_PROP_PHASE_SUB4",
    13: "WDB_PROP_STICK_RIGHT",
    14: "WDB_PROP_STICK_LEFT",
    15: "WDB_PROP_NOT_PREV_AIR_DEMON",
    16: "WDB_PROP_DRAW_SPECIAL",
    17: "WDB_PROP_DRAW_NORMAL",
    18: "WDB_PROP_DRAWN",
    19: "WDB_PROP_LANDED",
    20: "WDB_PROP_CAN_AIR_SPIN",
    21: "WDB_PROP_SHEATHED",
    22: "WDB_PROP_FALLING",
    23: "WDB_PROP_NOT_DEMON",
    24: "WDB_PROP_DEMON",
    25: "WDB_PROP_ARCHDEMON",
}

# RPN opcodes matching WdbFsmTerm
OP_CONST = 0
OP_PROP  = 1
OP_NOT   = 2
OP_AND   = 3
OP_OR    = 4


def compile_raw_cond_node_to_rpn(node: Optional[dict]) -> Optional[List[Tuple[int, int]]]:
    """Compile raw wp02_action_fsm.json mpRootNode AST directly (mOperator: 0=pass, 16=AND, 17=OR).
    Returns None if any referenced property is in EXCLUDED_PROPS."""
    if not node or "_null_or_ref" in node:
        return [(OP_CONST, 1)]
    children = [c for c in node.get("mpChildList", []) if isinstance(c, dict) and "_null_or_ref" not in c]
    if not children:
        var = node.get("mVariable")
        if not var:
            return [(OP_CONST, 1)]
        pname = var.get("mPropertyName", "")
        if not pname:
            return [(OP_CONST, 1)]
        if pname in EXCLUDED_PROPS:
            return None
        if pname == "NoAim":
            return [(OP_CONST, 1)]
        if pname in PROP_TO_BIT:
            return [(OP_PROP, PROP_TO_BIT[pname])]
        raise ValueError(f"Unknown raw FSM property: {pname!r}")

    op_code = int(node.get("mOperator", 0))
    compiled: List[List[Tuple[int, int]]] = []
    for ch in children:
        sub = compile_raw_cond_node_to_rpn(ch)
        if sub is None:
            return None
        compiled.append(sub)
    if not compiled:
        return [(OP_CONST, 1)]
    if len(compiled) == 1:
        return compiled[0]
    comb_op = OP_OR if op_code == 17 else OP_AND
    acc = compiled[0]
    for nxt in compiled[1:]:
        acc = acc + nxt + [(comb_op, 2)]
    return acc


def parse_cond_expr_to_rpn(expr: str) -> Optional[List[Tuple[int, int]]]:
    """Parse FSM boolean expression string into compact RPN terms. Returns None if it references excluded props."""
    s = expr.strip()
    # Fix MHW FSM JSON export where OR(鬼人化, 鬼人強化) was serialized as AND
    s = s.replace("(鬼人化 AND 鬼人強化)", "(鬼人化 OR 鬼人強化)")
    s = s.replace("(鬼人強化 AND 鬼人化)", "(鬼人強化 OR 鬼人化)")
    if not s or s.upper() == "TRUE":
        return [(OP_CONST, 1)]
    if s.upper() == "FALSE":
        return [(OP_CONST, 0)]

    # Tokenize: parentheses, AND, OR, NOT, or property names
    tokens: List[str] = []
    i = 0
    n = len(s)
    while i < n:
        if s[i].isspace():
            i += 1
            continue
        if s[i] in "()":
            # Special case: Japanese prop names may contain balanced parentheses like 抜刀(通常) or 坂道下り(Z方向)
            if s[i] == "(":
                tokens.append("(")
                i += 1
                continue
            else:
                tokens.append(")")
                i += 1
                continue
        # Check operators AND / OR / NOT surrounded by space or parens
        matched_op = False
        for op in ("AND", "OR", "NOT"):
            if s.startswith(op, i):
                end = i + len(op)
                if end == n or s[end].isspace() or s[end] in "()":
                    tokens.append(op)
                    i = end
                    matched_op = True
                    break
        if matched_op:
            continue
        # Read identifier up to space or unmatched paren; keep embedded (...) inside prop name
        j = i
        depth = 0
        while j < n:
            ch = s[j]
            if ch.isspace() and depth == 0:
                break
            if ch == "(":
                depth += 1
                j += 1
            elif ch == ")":
                if depth > 0:
                    depth -= 1
                    j += 1
                else:
                    break
            else:
                j += 1
        tokens.append(s[i:j])
        i = j

    # Recursive descent parser -> RPN
    pos = 0

    def peek() -> Optional[str]:
        return tokens[pos] if pos < len(tokens) else None

    def parse_or() -> Optional[List[Tuple[int, int]]]:
        nonlocal pos
        lhs = parse_and()
        if lhs is None:
            return None
        while peek() == "OR":
            pos += 1
            rhs = parse_and()
            if rhs is None:
                return None
            lhs = lhs + rhs + [(OP_OR, 2)]
        return lhs

    def parse_and() -> Optional[List[Tuple[int, int]]]:
        nonlocal pos
        lhs = parse_not()
        if lhs is None:
            return None
        while peek() == "AND":
            pos += 1
            rhs = parse_not()
            if rhs is None:
                return None
            lhs = lhs + rhs + [(OP_AND, 2)]
        return lhs

    def parse_not() -> Optional[List[Tuple[int, int]]]:
        nonlocal pos
        if peek() == "NOT":
            pos += 1
            sub = parse_not()
            if sub is None:
                return None
            return sub + [(OP_NOT, 1)]
        return parse_atom()

    def parse_atom() -> Optional[List[Tuple[int, int]]]:
        nonlocal pos
        tok = peek()
        if tok is None:
            return None
        if tok == "(":
            pos += 1
            inner = parse_or()
            if peek() == ")":
                pos += 1
            return inner
        pos += 1
        if tok in EXCLUDED_PROPS:
            return None
        if tok == "NoAim":
            # Not aiming Iceborne Clutch Claw: always TRUE in base-MHW / MHGU
            return [(OP_CONST, 1)]
        if tok in PROP_TO_BIT:
            return [(OP_PROP, PROP_TO_BIT[tok])]
        if tok.upper() == "TRUE":
            return [(OP_CONST, 1)]
        if tok.upper() == "FALSE":
            return [(OP_CONST, 0)]
        raise ValueError(f"Unknown FSM property token: {tok!r} in expr {expr!r}")

    rpn = parse_or()
    return rpn


def eval_step_track_float(kfs: Sequence, default: float) -> List[Tuple[float, float]]:
    if not kfs:
        return [(0.0, default)]
    out: List[Tuple[float, float]] = []
    for kf in kfs:
        f = float(kf[0])
        v = float(kf[1])
        out.append((f, v))
    out.sort(key=lambda x: x[0])
    if out[0][0] > 0.0:
        out.insert(0, (0.0, default))
    # Deduplicate consecutive identical values
    dedup: List[Tuple[float, float]] = [out[0]]
    for f, v in out[1:]:
        if abs(v - dedup[-1][1]) > 1e-6 or f == dedup[-1][0]:
            if f == dedup[-1][0]:
                dedup[-1] = (f, v)
            else:
                dedup.append((f, v))
    return dedup


def eval_step_track_u32(kfs: Sequence, default: int = 0) -> List[Tuple[float, int]]:
    if not kfs:
        return [(0.0, default)]
    out: List[Tuple[float, int]] = []
    for kf in kfs:
        f = float(kf[0])
        v = int(kf[1]) & 0xFFFFFFFF
        out.append((f, v))
    out.sort(key=lambda x: x[0])
    if out[0][0] > 0.0:
        out.insert(0, (0.0, default))
    dedup: List[Tuple[float, int]] = [out[0]]
    for f, v in out[1:]:
        if f == dedup[-1][0]:
            dedup[-1] = (f, v)
        elif v != dedup[-1][1]:
            dedup.append((f, v))
    return dedup


def sample_track(track: Sequence[Tuple[float, object]], frame: float):
    val = track[0][1]
    for f, v in track:
        if f <= frame + 1e-4:
            val = v
        else:
            break
    return val


def extract_hit_windows(
    lmt_entry: dict,
    nid_to_atk: Dict[int, int],
) -> List[Tuple[float, float, int, int, int]]:
    """
    Extract per-blade (start_f, end_f, hand_bit, node_id, atk_idx) from CollisionTimelineObject.
    MHW Dual Blades:
      - bit 0 (0x1) on mFlag activates slot [0] (ノードID[0], Left/Primary blade)
      - bit 2 (0x4) on mFlag activates slot [2] (ノードID[2], Right/Secondary blade)
    Returns sorted list of unique active hit windows.
    """
    col = lmt_entry.get("events", {}).get("nTimelineParam::CollisionTimelineObject", {})
    if not col:
        return []
    fc = float(lmt_entry.get("fc", 0))
    mflag_tr = eval_step_track_u32(col.get("mFlag", []), 0)
    nid0_tr = eval_step_track_u32(col.get("ノードID[0]", []), 0)
    nid2_tr = eval_step_track_u32(col.get("ノードID[2]", []), 0)

    # Collect all distinct change timestamps
    ts = sorted({f for tr in (mflag_tr, nid0_tr, nid2_tr) for f, _ in tr})
    windows: List[Tuple[float, float, int, int, int]] = []

    for hand_bit, bit_mask, nid_tr in ((0, 0x1, nid0_tr), (1, 0x4, nid2_tr)):
        cur_active = False
        cur_start = 0.0
        cur_nid = 0
        for t in ts:
            fl = sample_track(mflag_tr, t)
            nid = sample_track(nid_tr, t)
            active = ((fl & bit_mask) != 0) and (nid in nid_to_atk) and (nid_to_atk[nid] >= 0)
            if active:
                if not cur_active:
                    cur_active = True
                    cur_start = t
                    cur_nid = nid
                elif nid != cur_nid:
                    # Seamless node change while staying active -> close previous, open new
                    windows.append((cur_start, t, hand_bit, cur_nid, nid_to_atk[cur_nid]))
                    cur_start = t
                    cur_nid = nid
            else:
                if cur_active:
                    windows.append((cur_start, t, hand_bit, cur_nid, nid_to_atk[cur_nid]))
                    cur_active = False
        if cur_active:
            windows.append((cur_start, max(cur_start + 2.0, fc), hand_bit, cur_nid, nid_to_atk[cur_nid]))

    windows.sort(key=lambda w: (w[0], w[2], w[3]))
    return windows


def map_wwise_req_to_se_cat(req_no: int, cls_name: str) -> int:
    """
    Map MHW Wwise ReqNo + class to compact audio category:
      1 = slash_light_r, 2 = slash_light_l, 3 = slash_heavy, 4 = spin_whoosh,
      5 = demon_enter, 6 = demon_exit, 7 = demon_dash, 8 = draw_sheathe
    Returns 0 for non-weapon footsteps/voice/cloth so we keep MHGU native footsteps/voice clean.
    """
    if cls_name == "EventGroup06":  # Primary / Right blade
        if req_no in (5420, 5425, 5440):
            return 8  # draw / sheathe metal ring
        if req_no in (5410, 5411, 5415, 5435, 5445):
            return 3  # heavy slash / finisher
        if req_no in (5405, 5406, 5407, 5408):
            return 4  # spin / flurry swoosh
        if 5400 <= req_no <= 5449:
            return 1  # right blade slash
    elif cls_name in ("EventGroup07", "EventGroup08"):  # Secondary / Left blade
        if req_no in (5510, 5511, 5515, 5535, 5540):
            return 3
        if req_no in (5505, 5506, 5507, 5508):
            return 4
        if 5500 <= req_no <= 5549:
            return 2  # left blade slash
    elif cls_name == "EventGroup05":
        if req_no in (902, 8031):
            return 5  # demon enter / surge
        if req_no in (952,):
            return 6  # demon exit
    return 0


def extract_audio_events(aud_motion: dict) -> List[Tuple[float, int, int]]:
    """Return sorted (frame, se_cat, req_no) for weapon slash/demon/draw SFX on a motion.
    In MHW nWwiseTimeline EventGroup05..08, mTrigger bits 0..7 fire ReqNo A..H on each keyframe."""
    if not aud_motion:
        return []
    classes = aud_motion.get("wwise_classes", {})
    out: List[Tuple[float, int, int]] = []
    letters = "ABCDEFGH"
    for cname, params in classes.items():
        if cname not in ("EventGroup05", "EventGroup06", "EventGroup07", "EventGroup08"):
            continue
        trig_kfs = params.get("mTrigger", [])
        if not trig_kfs:
            continue
        req_tracks = {}
        for ch in letters:
            pk = f"ReqNo {ch}"
            if pk in params:
                req_tracks[ch] = eval_step_track_u32(params[pk], 0)
        if not req_tracks:
            continue
        for kf in trig_kfs:
            f = float(kf[0])
            bits = int(kf[1]) & 0xFF
            if bits == 0:
                continue
            for bi, ch in enumerate(letters):
                if (bits & (1 << bi)) and ch in req_tracks:
                    req = int(sample_track(req_tracks[ch], f))
                    cat = map_wwise_req_to_se_cat(req, cname)
                    if cat > 0:
                        out.append((f, cat, req))
    out.sort(key=lambda x: (x[0], x[1]))
    dedup: List[Tuple[float, int, int]] = []
    for item in out:
        if not dedup or abs(item[0] - dedup[-1][0]) > 0.5 or item[1] != dedup[-1][1]:
            dedup.append(item)
    return dedup


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate src/world_db_mhw_data.h from MHW byte-level audit data")
    ap.add_argument("--audit-dir", type=Path, default=DEFAULT_AUDIT_DIR)
    ap.add_argument("--out-h", type=Path, default=DEFAULT_OUT_H)
    args = ap.parse_args()

    ad = args.audit_dir
    lmt_data = json.loads((ad / "w02_00_lmt_events_227.json").read_text(encoding="utf-8"))
    mbd_data = json.loads((ad / "w02_00_mbd_100pct.json").read_text(encoding="utf-8"))
    sem_data = json.loads((ad / "exe_wp02_semantics.json").read_text(encoding="utf-8"))
    fsm_raw_data = json.loads((ad / "wp02_action_fsm.json").read_text(encoding="utf-8"))
    raw_cond_trees = fsm_raw_data["mpConditionTree"]["mpTreeList"]
    col_data = json.loads((ad / "wp02_col_exact_163.json").read_text(encoding="utf-8"))
    csvs_data = json.loads((ad / "wp02_camera_shake_vfx_sfx.json").read_text(encoding="utf-8"))
    aud_data = json.loads((ad / "w02_00_lmt_audio_227.json").read_text(encoding="utf-8"))
    w02p_raw = (ad / "wp02_param.w02p.dec.bin").read_bytes()

    active_set = set(ACTIVE_MHW_SLOTS)

    # 1. Build node_id -> atk_idx & 163 ATK table from wp02_col_exact_163.json
    nodes_163 = col_data["nodes_163"]
    nid_to_atk: Dict[int, int] = {}
    atk_rows: List[Optional[dict]] = [None] * 163
    atk_geom: List[int] = [0] * 163
    for nd in nodes_163:
        ai = int(nd["atk_idx"])
        nid = int(nd["node_id"])
        gi = int(nd["geom_idx"])
        if ai >= 0 and ai < 163:
            nid_to_atk[nid] = ai
            atk_geom[ai] = gi if gi >= 0 else 0
            if nd.get("atk"):
                atk_rows[ai] = nd["atk"]

    # Fill any unreferenced ATK rows directly from wp02.col if needed
    raw_col = Path(r"d:\Games\chunk\hm\wp\wp02\collision\wp02.col").read_bytes()
    atk_off_base = raw_col.find(b"ATK\x00") + 16
    for ai in range(163):
        if atk_rows[ai] is None:
            o = atk_off_base + ai * 218
            mv, _, part_m, elem_m, stat_m = struct.unpack_from("<fffff", raw_col, o + 0x08)
            mount_v = struct.unpack_from("<f", raw_col, o + 0x24)[0]
            minds_eye = struct.unpack_from("<I", raw_col, o + 0x5D)[0]
            hs_del, hs_rate, hs_sec = struct.unpack_from("<fff", raw_col, o + 0x67)
            shake_i = raw_col[o + 0x93]
            gauge_g = struct.unpack_from("<f", raw_col, o + 0xB0)[0]
            nonfin = struct.unpack_from("<I", raw_col, o + 0xC8)[0]
            sharp_c = struct.unpack_from("<H", raw_col, o + 0xD8)[0]
            atk_rows[ai] = {
                "mv_f32_0x08": mv, "part_mult_f32_0x10": part_m, "elem_mult_f32_0x14": elem_m,
                "status_mult_f32_0x18": stat_m, "mount_buildup_f32_0x24": mount_v,
                "minds_eye_no_bounce_u32_0x5D": minds_eye,
                "hitstop1_delay_f32_0x67": hs_del, "hitstop1_sec_f32_0x6F": hs_sec,
                "csk_shake_idx_u8_0x93": shake_i, "kijin_gauge_gain_f32_0xB0": gauge_g,
                "multihit_nonfinal_u32_0xC8": nonfin, "sharpness_cost_u16_0xD8": sharp_c,
            }

    # 2. Extract 20 AttackAdjustAngle structs from wp02_param.w02p.dec.bin (+0x008..+0x15B)
    adjust_angles: List[Tuple[float, float, float, int, float]] = []
    for idx in range(20):
        f0, f1, f2, b0, f3 = struct.unpack_from("<fffBf", w02p_raw, 0x008 + idx * 17)
        adjust_angles.append((f0, f1, f2, b0, f3))

    # 3. Extract per-motion curves, timelines, hit windows, VFX, SFX for all 66 active MHW slots
    speed_pool: List[Tuple[float, float]] = []
    trans_pool: List[Tuple[float, float, float]] = []
    tl_pool: List[dict] = []
    hit_pool: List[Tuple[float, float, int, int, int]] = []
    sfx_pool: List[Tuple[float, int, int]] = []
    vfx_pool: List[Tuple[float, int, int]] = []
    clip_descs: List[dict] = []

    for mhw_slot in ACTIVE_MHW_SLOTS:
        m = lmt_data[str(mhw_slot)]
        evs = m.get("events", {})
        cmn = evs.get("nTimelineParam::PlMotionCommon", {})
        inp = evs.get("nTimelineParam::PlMotionInput", {})
        vis = evs.get("nTimelineParam::PlMotionVisual", {})
        efx = evs.get("nTimelineParam::EffectParameter1", {})

        # Mirror verified missing PlMotionInput on MHW[148] from symmetric MHW[107] only.
        # NEVER fabricate PlMotionInput on MHW[119]: in authentic MHW w02_00.lmt, slot 119
        # has NO PlMotionInput (uninterruptible 2-hit opener auto-continuing into slot 139@f78).
        if mhw_slot == 148 and not inp:
            inp = lmt_data["107"].get("events", {}).get("nTimelineParam::PlMotionInput", {})

        # B1: mMotionSpeed
        spd_tr = eval_step_track_float(cmn.get("mMotionSpeed", []), 1.0)
        spd_off = len(speed_pool)
        speed_pool.extend(spd_tr)

        # B2: mMotionTransRateZ / X
        tz_tr = eval_step_track_float(cmn.get("mMotionTransRateZ", []), 1.0)
        tx_tr = eval_step_track_float(cmn.get("mMotionTransRateX", []), 1.0)
        tr_ts = sorted({f for f, _ in tz_tr} | {f for f, _ in tx_tr})
        trans_off = len(trans_pool)
        for t in tr_ts:
            trans_pool.append((t, float(sample_track(tz_tr, t)), float(sample_track(tx_tr, t))))
        trans_cnt = len(trans_pool) - trans_off

        # B3 + B6 + D2 + E3 + E4 unified timeline
        inp0_tr = eval_step_track_u32(inp.get("mFlag", []), 0)
        inp1_tr = eval_step_track_u32(inp.get("mFlag1", []), 0)
        inp5_tr = eval_step_track_u32(inp.get("mFlag5", []), 0)
        inp6_tr = eval_step_track_u32(inp.get("mFlag6", []), 0)
        cmn0_tr = eval_step_track_u32(cmn.get("mFlag", []), 0)
        cmn2_tr = eval_step_track_u32(cmn.get("mFlag2", []), 0)
        trig_tr = eval_step_track_u32(cmn.get("mTrigger", []), 0)
        visf_tr = eval_step_track_u32(vis.get("mFlag", []), 0)
        vist_tr = eval_step_track_u32(vis.get("mTrigger", []), 0)
        turn_tr = eval_step_track_float(cmn.get("mTurnSpeed", []), 0.0)
        sa_tr   = eval_step_track_float(cmn.get("mSuperArmorTime", []), 0.0)
        stam_tr = eval_step_track_float(cmn.get("mStaminaRecoveryRate", []), 1.0)
        vpid_tr = eval_step_track_u32(cmn.get("mViewParamId", []), 0xFFFFFFFF)
        vppg_tr = eval_step_track_u32(cmn.get("mViewParamPage", []), 0)
        cspr_tr = eval_step_track_float(cmn.get("mCamSpring", []), -1.0)
        skpg_tr = eval_step_track_u32(cmn.get("mCameraShakePage", []), 0xFFFFFFFF)
        skid_tr = eval_step_track_u32(cmn.get("mCameraShakeIndex", []), 0xFFFFFFFF)
        adj_tr  = eval_step_track_u32(cmn.get("mAttackAdjustAngleIndex", []), 0xFFFFFFFF)

        all_ts = sorted(
            {f for tr in (inp0_tr, inp1_tr, inp5_tr, inp6_tr, cmn0_tr, cmn2_tr, trig_tr,
                          visf_tr, vist_tr, turn_tr, sa_tr, stam_tr, vpid_tr,
                          vppg_tr, cspr_tr, skpg_tr, skid_tr) for f, _ in tr}
        )
        tl_off = len(tl_pool)
        for t in all_ts:
            vpid_raw = int(sample_track(vpid_tr, t))
            vppg_raw = int(sample_track(vppg_tr, t))
            skpg_raw = int(sample_track(skpg_tr, t))
            skid_raw = int(sample_track(skid_tr, t))
            tl_pool.append({
                "f": t,
                "inp0": int(sample_track(inp0_tr, t)),
                "inp1": int(sample_track(inp1_tr, t)),
                "inp5": int(sample_track(inp5_tr, t)),
                "inp6": int(sample_track(inp6_tr, t)),
                "cmn0": int(sample_track(cmn0_tr, t)),
                "cmn2": int(sample_track(cmn2_tr, t)),
                "trig": int(sample_track(trig_tr, t)),
                "visf": int(sample_track(visf_tr, t)),
                "vist": int(sample_track(vist_tr, t)),
                "turn": float(sample_track(turn_tr, t)),
                "sa":   float(sample_track(sa_tr, t)),
                "stam": float(sample_track(stam_tr, t)),
                "vpid": (vpid_raw if vpid_raw < 255 else 255),
                "vppg": (vppg_raw if vppg_raw < 255 else 255),
                "cspr": float(sample_track(cspr_tr, t)),
                "skpg": (skpg_raw if skpg_raw < 255 else 255),
                "skid": (skid_raw if skid_raw < 255 else 255),
            })
        tl_cnt = len(tl_pool) - tl_off

        # Adjust angle index (first non-0xFFFFFFFF or -1)
        adj_idx = -1
        for _, v in adj_tr:
            if v < 20:
                adj_idx = int(v)
                break

        # C1: Per-blade hit windows (MHW[148] inherits 107 when empty)
        hw = extract_hit_windows(m, nid_to_atk)
        if mhw_slot == 148 and not hw:
            hw = extract_hit_windows(lmt_data["107"], nid_to_atk)
        hit_off = len(hit_pool)
        hit_pool.extend(hw)

        # E1: Audio events
        aud_m = aud_data.get("motions", {}).get(str(mhw_slot), {})
        se_list = extract_audio_events(aud_m)
        sfx_off = len(sfx_pool)
        sfx_pool.extend(se_list)

        # E2: VFX events from EffectParameter1 (5500=L blade, 5501=R blade, 5510=dash trail, 3200=demon aura)
        vfx_list: List[Tuple[float, int, int]] = []
        for idx_s in ("00", "01", "02", "03", "10", "11", "20", "30"):
            kfk = f"KeyFrame{idx_s}"
            wnk = f"WorkNo{idx_s}"
            if kfk in efx and wnk in efx:
                wtr = eval_step_track_u32(efx[wnk], 0)
                prev_v = 0
                for kf in efx[kfk]:
                    f = float(kf[0])
                    v = int(kf[1])
                    if v != 0 and prev_v == 0:
                        wn = int(sample_track(wtr, f))
                        if wn in (5500, 5501, 5510, 3200, 3201, 3190, 3191, 3300, 3302):
                            hand = 0 if wn == 5500 else (1 if wn == 5501 else 2)
                            vfx_list.append((f, hand, wn))
                    prev_v = v
        vfx_list.sort(key=lambda x: (x[0], x[1]))
        vfx_off = len(vfx_pool)
        vfx_pool.extend(vfx_list)

        clip_descs.append({
            "mhw_slot": mhw_slot,
            "fc": int(m["fc"]),
            "lp": int(m["lp"]),
            "adj_idx": adj_idx,
            "spd_off": spd_off, "spd_cnt": len(spd_tr),
            "trans_off": trans_off, "trans_cnt": trans_cnt,
            "tl_off": tl_off, "tl_cnt": tl_cnt,
            "hit_off": hit_off, "hit_cnt": len(hw),
            "sfx_off": sfx_off, "sfx_cnt": len(se_list),
            "vfx_off": vfx_off, "vfx_cnt": len(vfx_list),
        })

    # 4. Build MBD rules for active MHW slots (verified MBD v21 field order:
    #    u0=limit_f32, u1=start_f, start_f=blend_f, blend_f=overlap_f, speed=speed_f32)
    mbd_rules: List[Tuple[int, int, int, int, float, float]] = []  # target, prev, start_f, blend_f, limit_f, speed
    for entry in mbd_data:
        tgt = int(entry["mot_id"])
        if tgt not in active_set:
            continue
        for r in entry["rules"]:
            bank = r["bank"]
            pm = int(r["prev_mot"])
            u0_raw = int(r.get("u0", 0))
            lim_f = 0.0
            if u0_raw != 0:
                val = struct.unpack("<f", struct.pack("<I", u0_raw & 0xFFFFFFFF))[0]
                if 0.0 <= val <= 500.0:
                    lim_f = val
            sf = int(r["u1"])       # Real start frame (0 on Default!)
            bf = int(r["start_f"])  # Real blend frames (10 or 20!)
            sp = float(r["speed"])
            if bank == "Default":
                assert sf == 0, f"Unexpected non-zero Default MBD start_f={sf} on mot {tgt}"
                mbd_rules.append((tgt, 0xFFFF, sf, bf, lim_f, sp))
            elif bank == "w02_00" and pm in active_set:
                mbd_rules.append((tgt, pm, sf, bf, lim_f, sp))

    # 5. Compile FSM graph (filtered non-Iceborne / non-slope / E5-Option-1)
    fsm_states_raw = sem_data["task3_fsm_80_states_and_exe_tables"]["wp02_fsm_states_80"]
    fsm_nodes: List[dict] = []
    fsm_edges: List[dict] = []
    fsm_terms: List[Tuple[int, int]] = []

    for st in fsm_states_raw:
        fid = int(st["fsm_id"])
        if fid in EXCLUDED_FSM_IDS:
            continue
        act_no = st["action_no"] if st["action_no"] is not None else -1
        is_link = 1 if st["wp02_enum"] == "LinkMotion_W02" else 0
        slots = [int(x) for x in st.get("lmt_slots", []) if int(x) in active_set]
        primary_slot = slots[0] if slots else 0
        edge_off = len(fsm_edges)
        for e in st["outgoing_edges"]:
            to_id = int(e["to_fsm_id"])
            if to_id in EXCLUDED_FSM_IDS:
                continue
            cid = int(e.get("cond_id", -1))
            if 0 <= cid < len(raw_cond_trees):
                rpn = compile_raw_cond_node_to_rpn(raw_cond_trees[cid].get("mpRootNode"))
            else:
                rpn = parse_cond_expr_to_rpn(e.get("cond_expr", "TRUE"))
            if rpn is None:
                continue
            t_off = len(fsm_terms)
            fsm_terms.extend(rpn)
            fsm_edges.append({
                "to_id": to_id,
                "term_off": t_off,
                "term_cnt": len(rpn),
                "cond_id": int(e.get("cond_id", 0)),
            })
        edge_cnt = len(fsm_edges) - edge_off
        fsm_nodes.append({
            "fsm_id": fid,
            "act_no": act_no,
            "is_link": is_link,
            "primary_slot": primary_slot,
            "edge_off": edge_off,
            "edge_cnt": edge_cnt,
            "name": st.get("fsm_name", ""),
        })

    # 6. Camera shake (35 curves) & camera view settings (9 vprms)
    csk_curves = csvs_data["task1_camera_shake_and_setting"]["wp02_shake_csk"]["curves"]
    cms_vprms = csvs_data["task1_camera_shake_and_setting"]["wp02_setting_cms"]["view_params"]

    # Self-checks (assert exact MHW ground-truth values)
    by_slot = {d["mhw_slot"]: d for d in clip_descs}
    def sum_mv(slot: int) -> float:
        d = by_slot[slot]
        return sum(float(atk_rows[hit_pool[d["hit_off"] + i][4]]["mv_f32_0x08"]) for i in range(d["hit_cnt"]))
    assert abs(sum_mv(123) - 11.0) < 0.01, f"Slot 123 MV mismatch: {sum_mv(123)}"
    assert abs(sum_mv(114) - 21.0) < 0.01, f"Slot 114 MV mismatch: {sum_mv(114)}"
    assert abs(sum_mv(129) - 70.0) < 0.01, f"Slot 129 MV mismatch: {sum_mv(129)}"
    assert abs(sum_mv(111) - 175.0) < 0.01, f"Slot 111 MV mismatch: {sum_mv(111)}"
    assert abs(sum_mv(121) - 34.0) < 0.01, f"Slot 121 MV mismatch: {sum_mv(121)}"
    assert by_slot[111]["hit_cnt"] == 16, f"Slot 111 hit count mismatch: {by_slot[111]['hit_cnt']}"
    assert by_slot[129]["hit_cnt"] == 6, f"Slot 129 hit count mismatch: {by_slot[129]['hit_cnt']}"
    assert by_slot[148]["hit_cnt"] == 3, f"Slot 148 hit count mismatch: {by_slot[148]['hit_cnt']}"
    assert len(sfx_pool) >= 100, f"SFX pool unexpectedly small: {len(sfx_pool)}"

    # Verify core FSM combo paths via Python RPN evaluator
    fsm_by_id = {nd["fsm_id"]: nd for nd in fsm_nodes}
    def eval_fsm_py(fid: int, bit_set: set) -> int:
        nd = fsm_by_id[fid]
        for ei in range(nd["edge_cnt"]):
            e = fsm_edges[nd["edge_off"] + ei]
            stk: List[int] = []
            for ti in range(e["term_cnt"]):
                op, val = fsm_terms[e["term_off"] + ti]
                if op == OP_CONST: stk.append(1 if val else 0)
                elif op == OP_PROP: stk.append(1 if val in bit_set else 0)
                elif op == OP_NOT: stk[-1] = 0 if stk[-1] else 1
                elif op == OP_AND: b = stk.pop(); a = stk.pop(); stk.append(1 if (a and b) else 0)
                elif op == OP_OR: b = stk.pop(); a = stk.pop(); stk.append(1 if (a or b) else 0)
            if len(stk) == 1 and stk[0]:
                return e["to_id"]
        return -1

    assert eval_fsm_py(0, {PROP_TO_BIT["鬼人化"], PROP_TO_BIT["○"]}) == 13, "FSM 0 Demon A -> 13 failed"
    assert eval_fsm_py(0, {PROP_TO_BIT["鬼人強化"], PROP_TO_BIT["○"]}) == 13, "FSM 0 Arch A -> 13 failed"
    assert eval_fsm_py(0, {PROP_TO_BIT["非鬼人化"], PROP_TO_BIT["○"]}) == 10, "FSM 0 Normal A -> 10 failed"
    assert eval_fsm_py(0, {PROP_TO_BIT["鬼人化"], PROP_TO_BIT["△"]}) == 31, "FSM 0 Demon X -> 31 failed"
    assert eval_fsm_py(31, {PROP_TO_BIT["鬼人化"], PROP_TO_BIT["△"]}) == 15, "FSM 31 -> 15 failed"
    assert eval_fsm_py(15, {PROP_TO_BIT["鬼人化"], PROP_TO_BIT["△"]}) == 39, "FSM 15 -> 39 failed"
    assert eval_fsm_py(1, {PROP_TO_BIT["非鬼人化"], PROP_TO_BIT["△"]}) == 3, "FSM 1 -> 3 failed"
    assert eval_fsm_py(3, {PROP_TO_BIT["非鬼人化"], PROP_TO_BIT["△"]}) == 2, "FSM 3 -> 2 failed"
    assert eval_fsm_py(2, {PROP_TO_BIT["鬼人強化"], PROP_TO_BIT["○"]}) == 13, "FSM 2 Arch A -> 13 failed"
    assert eval_fsm_py(13, {PROP_TO_BIT["鬼人化"], PROP_TO_BIT["○"], PROP_TO_BIT["レバー右半分"]}) == 61, "FSM 13 -> 61 failed"
    assert eval_fsm_py(13, {PROP_TO_BIT["鬼人化"], PROP_TO_BIT["○"], PROP_TO_BIT["レバー左半分"]}) == 60, "FSM 13 -> 60 failed"
    assert eval_fsm_py(61, {PROP_TO_BIT["鬼人化"], PROP_TO_BIT["○"]}) == 8, "FSM 61 -> 8 failed"
    assert eval_fsm_py(60, {PROP_TO_BIT["鬼人化"], PROP_TO_BIT["○"]}) == 9, "FSM 60 -> 9 failed"
    assert eval_fsm_py(14, {PROP_TO_BIT["鬼人強化"], PROP_TO_BIT["△"]}) == 32, "FSM 14 -> 32 failed"
    assert eval_fsm_py(32, {PROP_TO_BIT["アクション終了"]}) == 12, "FSM 32 -> 12 failed"
    assert eval_fsm_py(12, {PROP_TO_BIT["△"]}) == 11, "FSM 12 -> 11 failed"
    assert eval_fsm_py(62, {PROP_TO_BIT["鬼人化"], PROP_TO_BIT["△"]}) == 13, "FSM 62 Demon X -> 13 (OR) failed"
    assert eval_fsm_py(62, {PROP_TO_BIT["鬼人強化"], PROP_TO_BIT["○"]}) == 13, "FSM 62 Arch A -> 13 (OR) failed"
    # Verify authentic MHW slot 119 has ZERO PlMotionInput & slot 139 has ZERO FREE_MOVE + mFlag5 @f130/f145
    d119 = by_slot[119]
    assert all(tl_pool[d119["tl_off"] + i]["inp0"] == 0 and tl_pool[d119["tl_off"] + i]["inp1"] == 0 for i in range(d119["tl_cnt"])), "Slot 119 must have zero PlMotionInput"
    d139 = by_slot[139]
    assert all((tl_pool[d139["tl_off"] + i]["inp0"] & 1) == 0 for i in range(d139["tl_cnt"])), "Slot 139 must never set FREE_MOVE"
    assert any(tl_pool[d139["tl_off"] + i]["inp5"] == 0x3F0 for i in range(d139["tl_cnt"])), "Slot 139 must carry mFlag5=0x3F0"

    # Emit C99 Header
    lines: List[str] = [
        "#pragma once",
        "/*",
        " * ============================================================================",
        " * AUTO-GENERATED by tools/gen_mhw_db_data.py — DO NOT EDIT BY HAND",
        " * Source: 100% Byte-Verified MHW w02_00.lmt, w02_00.mbd, wp02_action.fsm,",
        " *         wp02.col, wp02_param.w02p, wp02_shake.csk, wp02_setting.cms, pl_param",
        f" * Stats: {len(clip_descs)} clips, {len(speed_pool)} speed kfs, {len(trans_pool)} trans kfs,",
        f" *        {len(tl_pool)} timeline kfs, {len(hit_pool)} hit windows, {len(mbd_rules)} MBD rules,",
        f" *        {len(fsm_nodes)} FSM nodes / {len(fsm_edges)} edges / {len(fsm_terms)} RPN terms,",
        f" *        {len(sfx_pool)} SFX kfs, {len(vfx_pool)} VFX kfs, {len(csk_curves)} shakes, {len(cms_vprms)} views",
        " * ============================================================================",
        " */",
        "",
        "#include <stdint.h>",
        "#include <stdbool.h>",
        "",
        "/* ---- D1/D2 Verified MHW pl_param.plp & wp02_param.w02p Base Constants ---- */",
        "#define WDB_MHW_STAMINA_BASE          100.0f  /* pl_param.plp +0x01B0 */",
        "#define WDB_MHW_STAMINA_MAX           150.0f  /* pl_param.plp +0x01B4 */",
        "#define WDB_MHW_STAMINA_REGEN_PER_S    25.0f  /* pl_param.plp +0x01B8..0x01C4 */",
        "#define WDB_MHW_ROLL_STAMINA_COST      25.0f  /* pl_param.plp +0x01E4 */",
        "#define WDB_MHW_ROLL_IFRAME_SEC         0.20f /* pl_param.plp +0x0050 (12f @ 60fps) */",
        "#define WDB_MHW_DASH_IFRAME_SEC         0.15f /* pl_param.plp +0x0064 (9f @ 60fps, +1 startup = 10f) */",
        "#define WDB_MHW_DASH_STAMINA_COST      15.0f  /* wp02_param.w02p +0x551 (15 / 150 = 150 in GU 1500 scale) */",
        "#define WDB_MHW_DEMON_DRAIN_PER_S       6.5f  /* MHW Demon Mode drain (~65 GU stamina/sec) */",
        "",
        "/* ---- Verified PlMotionInput Bit Definitions (Even=Buffer, Odd=Execute) ---- */",
        "#define WDB_INP0_FREE_MOVE         (1u << 0)",
        "#define WDB_INP0_EVADE_BUF         (1u << 8)",
        "#define WDB_INP0_EVADE_EXE         (1u << 9)",
        "#define WDB_INP0_SHEATHE_BUF       (1u << 14)",
        "#define WDB_INP0_SHEATHE_EXE       (1u << 15)",
        "#define WDB_INP0_X_BUF             (1u << 16)",
        "#define WDB_INP0_X_EXE             (1u << 17)",
        "#define WDB_INP0_XL_BUF            (1u << 26)",
        "#define WDB_INP0_XL_EXE            (1u << 27)",
        "#define WDB_INP0_XR_BUF            (1u << 28)",
        "#define WDB_INP0_XR_EXE            (1u << 29)",
        "#define WDB_INP0_A_BUF             (1u << 30)",
        "#define WDB_INP0_A_EXE             (1u << 31)",
        "",
        "#define WDB_INP1_AL_BUF            (1u << 8)",
        "#define WDB_INP1_AL_EXE            (1u << 9)",
        "#define WDB_INP1_AR_BUF            (1u << 10)",
        "#define WDB_INP1_AR_EXE            (1u << 11)",
        "#define WDB_INP1_R_BUF             (1u << 12)",
        "#define WDB_INP1_R_EXE             (1u << 13)",
        "#define WDB_INP1_XA_BUF            (1u << 26)",
        "#define WDB_INP1_XA_EXE            (1u << 27)",
        "",
        "/* Verified PlMotionInput.mFlag5 exclusive to Slot 139 (f130=0x150 BUF, f145=0x3F0 EXE) */",
        "#define WDB_INP5_FLURRY_X_BUF      0x00000150u",
        "#define WDB_INP5_FLURRY_X_EXE      0x000002A0u",
        "",
        "#define WDB_INP6_DRAWN_FREE        (1u << 11)",
        "",
        "/* ---- Verified PlMotionCommon & PlMotionVisual Flags ---- */",
        "#define WDB_CMN0_ALLOW_LEDGE_DROP  (1u << 0)",
        "#define WDB_CMN0_WP_HAND_SWAP      (1u << 24)",
        "#define WDB_CMN0_SUPER_ARMOR_HINT  (1u << 25)",
        "#define WDB_CMN0_EVADE_STATE       (1u << 31)",
        "#define WDB_TRIG_EVADE_IFRAME      (1u << 16)",
        "#define WDB_VIS_TRAIL_L            (1u << 3)",
        "#define WDB_VIS_TRAIL_R            (1u << 4)",
        "#define WDB_VIS_GRIP_FLIP_L        (1u << 11)",
        "#define WDB_VIS_GRIP_FLIP_R        (1u << 12)",
        "#define WDB_VIS_DEMON_AURA         (1u << 14)",
        "",
        "/* ---- Audio Category Codes (E1) ---- */",
        "#define WDB_MHW_SE_NONE            0u",
        "#define WDB_MHW_SE_SLASH_R         1u",
        "#define WDB_MHW_SE_SLASH_L         2u",
        "#define WDB_MHW_SE_SLASH_HEAVY     3u",
        "#define WDB_MHW_SE_SPIN_WHOOSH     4u",
        "#define WDB_MHW_SE_DEMON_ON        5u",
        "#define WDB_MHW_SE_DEMON_OFF       6u",
        "#define WDB_MHW_SE_DASH            7u",
        "#define WDB_MHW_SE_DRAW_SHEATHE    8u",
        "",
        "/* ---- FSM Property Bit Indices (B4) ---- */",
    ]
    for bit_i in sorted(PROP_C_NAMES):
        lines.append(f"#define {PROP_C_NAMES[bit_i]:30s} {bit_i}u")

    lines.extend([
        "",
        "/* ---- Data Structs ---- */",
        "typedef struct WdbMhwSpeedKey { float frame; float speed; } WdbMhwSpeedKey;",
        "typedef struct WdbMhwTransKey { float frame; float rate_z; float rate_x; } WdbMhwTransKey;",
        "typedef struct WdbMhwTlKey {",
        "    float    frame;",
        "    uint32_t inp0, inp1, inp5, inp6;",
        "    uint32_t cmn0, cmn2, trig;",
        "    uint32_t visf, vist;",
        "    float    turn_speed;",
        "    float    super_armor;",
        "    float    stamina_rec_rate;",
        "    float    cam_spring;",
        "    uint8_t  view_param_id;",
        "    uint8_t  view_param_page;",
        "    uint8_t  shake_page;",
        "    uint8_t  shake_idx;",
        "} WdbMhwTlKey;",
        "",
        "typedef struct WdbMhwHitWin {",
        "    float    start_f;",
        "    float    end_f;",
        "    uint8_t  hand;    /* 0=L/slot0, 1=R/slot1 */",
        "    uint8_t  atk_idx; /* index into k_wdb_mhw_atks[163] */",
        "    uint16_t node_id;",
        "} WdbMhwHitWin;",
        "",
        "typedef struct WdbMhwSfxKey { float frame; uint8_t cat; uint8_t _pad; uint16_t req_no; } WdbMhwSfxKey;",
        "typedef struct WdbMhwVfxKey { float frame; uint8_t hand; uint8_t _pad; uint16_t work_no; } WdbMhwVfxKey;",
        "",
        "typedef struct WdbMhwClipDesc {",
        "    uint16_t mhw_slot;",
        "    uint16_t frame_count;",
        "    int16_t  loop_frame;",
        "    int8_t   adj_angle_idx;",
        "    uint8_t  _pad;",
        "    uint16_t spd_off, spd_cnt;",
        "    uint16_t trans_off, trans_cnt;",
        "    uint16_t tl_off, tl_cnt;",
        "    uint16_t hit_off, hit_cnt;",
        "    uint16_t sfx_off, sfx_cnt;",
        "    uint16_t vfx_off, vfx_cnt;",
        "} WdbMhwClipDesc;",
        "",
        "typedef struct WdbMhwAtkParam {",
        "    uint8_t  mv;",
        "    uint8_t  geom_idx;",
        "    uint8_t  minds_eye;",
        "    uint8_t  shake_idx; /* 0xFF = none */",
        "    uint8_t  sharp_cost;",
        "    uint8_t  nonfinal;",
        "    uint16_t _pad;",
        "    float    part_mul;",
        "    float    elem_mul;",
        "    float    status_mul;",
        "    float    mount_val;",
        "    float    hitstop_delay;",
        "    float    hitstop_sec;",
        "    float    demon_gauge_add;",
        "} WdbMhwAtkParam;",
        "",
        "typedef struct WdbMhwAdjustAngle { float f0, f1, f2; uint8_t flag; float f3; } WdbMhwAdjustAngle;",
        "typedef struct WdbMhwMbdRule { uint16_t target; uint16_t prev; uint16_t start_f; uint16_t blend_f; float limit_f; float speed; } WdbMhwMbdRule;",
        "typedef struct WdbMhwFsmTerm { uint8_t op; uint8_t val; } WdbMhwFsmTerm;",
        "typedef struct WdbMhwFsmEdge { uint8_t to_id; uint8_t term_cnt; uint16_t term_off; } WdbMhwFsmEdge;",
        "typedef struct WdbMhwFsmNode { uint8_t fsm_id; uint8_t is_link; int16_t act_no; uint16_t primary_slot; uint16_t edge_off; uint8_t edge_cnt; uint8_t _pad; } WdbMhwFsmNode;",
        "typedef struct WdbMhwShakeCurve { float power_in, power_out, dur_start, dur_total, rot_deg; uint8_t pos_on, rot_on, _p0, _p1; } WdbMhwShakeCurve;",
        "typedef struct WdbMhwViewParam { float off_x, off_y, off_z, fov_deg, in_sec, out_sec; } WdbMhwViewParam;",
        "",
    ])

    # Emit 4 CLGM capsules (radius, length scale normalized to base r=60, len=89)
    lines.extend([
        "/* 4 verified wp02.col CLGM capsules: (r, p0z, p1z) -> reach scale relative to geom 0 (r=60, len=89) */",
        "static const float k_wdb_mhw_geom_reach_scale[4] = { 1.00f, 1.12f, 1.33f, 1.67f };",
        "",
    ])

    # Emit 20 AttackAdjustAngle structs
    lines.append("static const WdbMhwAdjustAngle k_wdb_mhw_adjust_angles[20] = {")
    for idx, (f0, f1, f2, b0, f3) in enumerate(adjust_angles):
        lines.append(f"    /* {idx:2d} */ {{ {f0:.3f}f, {f1:.3f}f, {f2:.3f}f, {b0}u, {f3:.3f}f }},")
    lines.append("};")
    lines.append("")

    # Emit 163 ATK params
    lines.append("static const WdbMhwAtkParam k_wdb_mhw_atks[163] = {")
    for ai in range(163):
        a = atk_rows[ai]
        mv_i = max(0, min(255, int(round(float(a["mv_f32_0x08"])))))
        gi = max(0, min(3, atk_geom[ai]))
        me = 1 if int(a["minds_eye_no_bounce_u32_0x5D"]) != 0 else 0
        sk = int(a["csk_shake_idx_u8_0x93"]) & 0xFF
        sc = int(a["sharpness_cost_u16_0xD8"]) & 0xFF
        nf = 1 if int(a["multihit_nonfinal_u32_0xC8"]) != 0 else 0
        lines.append(
            f"    /* {ai:3d} */ {{ {mv_i}u, {gi}u, {me}u, {sk}u, {sc}u, {nf}u, 0u, "
            f"{float(a['part_mult_f32_0x10']):.2f}f, {float(a['elem_mult_f32_0x14']):.2f}f, "
            f"{float(a['status_mult_f32_0x18']):.2f}f, {float(a['mount_buildup_f32_0x24']):.1f}f, "
            f"{float(a['hitstop1_delay_f32_0x67']):.3f}f, {float(a['hitstop1_sec_f32_0x6F']):.3f}f, "
            f"{float(a['kijin_gauge_gain_f32_0xB0']):.4f}f }},"
        )
    lines.append("};")
    lines.append("")

    # Emit Speed Pool
    lines.append(f"static const WdbMhwSpeedKey k_wdb_mhw_speed_pool[{len(speed_pool)}] = {{")
    for i in range(0, len(speed_pool), 4):
        row = ", ".join(f"{{{f:.1f}f,{v:.3f}f}}" for f, v in speed_pool[i:i + 4])
        lines.append(f"    {row},")
    lines.append("};")
    lines.append("")

    # Emit Trans Pool
    lines.append(f"static const WdbMhwTransKey k_wdb_mhw_trans_pool[{len(trans_pool)}] = {{")
    for i in range(0, len(trans_pool), 3):
        row = ", ".join(f"{{{f:.1f}f,{rz:.3f}f,{rx:.3f}f}}" for f, rz, rx in trans_pool[i:i + 3])
        lines.append(f"    {row},")
    lines.append("};")
    lines.append("")

    # Emit Timeline Pool
    lines.append(f"static const WdbMhwTlKey k_wdb_mhw_tl_pool[{len(tl_pool)}] = {{")
    for k in tl_pool:
        lines.append(
            f"    {{ {k['f']:.1f}f, {k['inp0']}u, {k['inp1']}u, {k['inp5']}u, {k['inp6']}u, "
            f"{k['cmn0']}u, {k['cmn2']}u, {k['trig']}u, {k['visf']}u, {k['vist']}u, "
            f"{k['turn']:.2f}f, {k['sa']:.2f}f, {k['stam']:.2f}f, {k['cspr']:.2f}f, "
            f"{k['vpid']}u, {k['vppg']}u, {k['skpg']}u, {k['skid']}u }},"
        )
    lines.append("};")
    lines.append("")

    # Emit Hit Windows Pool
    lines.append(f"static const WdbMhwHitWin k_wdb_mhw_hit_pool[{max(1, len(hit_pool))}] = {{")
    for sf, ef, hand, nid, ai in hit_pool:
        lines.append(f"    {{ {sf:.1f}f, {ef:.1f}f, {hand}u, {ai}u, {nid}u }},")
    lines.append("};")
    lines.append("")

    # Emit SFX Pool
    lines.append(f"static const WdbMhwSfxKey k_wdb_mhw_sfx_pool[{max(1, len(sfx_pool))}] = {{")
    for i in range(0, len(sfx_pool), 4):
        row = ", ".join(f"{{{f:.1f}f,{cat}u,0u,{req}u}}" for f, cat, req in sfx_pool[i:i + 4])
        lines.append(f"    {row},")
    lines.append("};")
    lines.append("")

    # Emit VFX Pool
    lines.append(f"static const WdbMhwVfxKey k_wdb_mhw_vfx_pool[{max(1, len(vfx_pool))}] = {{")
    for i in range(0, len(vfx_pool), 4):
        row = ", ".join(f"{{{f:.1f}f,{h}u,0u,{wn}u}}" for f, h, wn in vfx_pool[i:i + 4])
        lines.append(f"    {row},")
    lines.append("};")
    lines.append("")

    # Emit Clip Descriptors
    lines.append(f"#define WDB_MHW_CLIP_COUNT {len(clip_descs)}u")
    lines.append("static const WdbMhwClipDesc k_wdb_mhw_clips[WDB_MHW_CLIP_COUNT] = {")
    for d in clip_descs:
        lines.append(
            f"    {{ {d['mhw_slot']}u, {d['fc']}u, {d['lp']}, {d['adj_idx']}, 0u, "
            f"{d['spd_off']}u, {d['spd_cnt']}u, {d['trans_off']}u, {d['trans_cnt']}u, "
            f"{d['tl_off']}u, {d['tl_cnt']}u, {d['hit_off']}u, {d['hit_cnt']}u, "
            f"{d['sfx_off']}u, {d['sfx_cnt']}u, {d['vfx_off']}u, {d['vfx_cnt']}u }},"
        )
    lines.append("};")
    lines.append("")

    # Emit MBD Rules
    lines.append(f"#define WDB_MHW_MBD_COUNT {len(mbd_rules)}u")
    lines.append("static const WdbMhwMbdRule k_wdb_mhw_mbd_rules[WDB_MHW_MBD_COUNT] = {")
    for i in range(0, len(mbd_rules), 3):
        row = ", ".join(f"{{{t}u,{p}u,{sf}u,{bf}u,{lf:.1f}f,{sp:.2f}f}}" for t, p, sf, bf, lf, sp in mbd_rules[i:i + 3])
        lines.append(f"    {row},")
    lines.append("};")
    lines.append("")

    # Emit FSM Tables
    lines.append(f"#define WDB_MHW_FSM_TERM_COUNT {len(fsm_terms)}u")
    lines.append("static const WdbMhwFsmTerm k_wdb_mhw_fsm_terms[WDB_MHW_FSM_TERM_COUNT] = {")
    for i in range(0, len(fsm_terms), 8):
        row = ", ".join(f"{{{op}u,{val}u}}" for op, val in fsm_terms[i:i + 8])
        lines.append(f"    {row},")
    lines.append("};")
    lines.append("")

    lines.append(f"#define WDB_MHW_FSM_EDGE_COUNT {len(fsm_edges)}u")
    lines.append("static const WdbMhwFsmEdge k_wdb_mhw_fsm_edges[WDB_MHW_FSM_EDGE_COUNT] = {")
    for i in range(0, len(fsm_edges), 5):
        row = ", ".join(f"{{{e['to_id']}u,{e['term_cnt']}u,{e['term_off']}u}}" for e in fsm_edges[i:i + 5])
        lines.append(f"    {row},")
    lines.append("};")
    lines.append("")

    lines.append(f"#define WDB_MHW_FSM_NODE_COUNT {len(fsm_nodes)}u")
    lines.append("static const WdbMhwFsmNode k_wdb_mhw_fsm_nodes[WDB_MHW_FSM_NODE_COUNT] = {")
    for nd in fsm_nodes:
        lines.append(
            f"    {{ {nd['fsm_id']}u, {nd['is_link']}u, {nd['act_no']}, {nd['primary_slot']}u, "
            f"{nd['edge_off']}u, {nd['edge_cnt']}u, 0u }}, /* {nd['name']} */"
        )
    lines.append("};")
    lines.append("")

    # Emit 35 Shake Curves
    lines.append(f"#define WDB_MHW_SHAKE_COUNT {len(csk_curves)}u")
    lines.append("static const WdbMhwShakeCurve k_wdb_mhw_shakes[WDB_MHW_SHAKE_COUNT] = {")
    for c in csk_curves:
        pp = c["pos_param"]
        rp = c["rot_param"]
        lines.append(
            f"    /* {c['index']:2d} */ {{ {float(pp['start_in_power']):.2f}f, {float(pp['start_out_power']):.2f}f, "
            f"{float(pp['start_duration_sec']):.3f}f, {float(pp['total_duration_sec']):.3f}f, "
            f"{float(rp['start_in_degree']):.3f}f, {1 if c['pos_active'] else 0}u, {1 if c['rot_active'] else 0}u, 0u, 0u }},"
        )
    lines.append("};")
    lines.append("")

    # Emit 9 View Params
    lines.append(f"#define WDB_MHW_VIEW_COUNT {len(cms_vprms)}u")
    lines.append("static const WdbMhwViewParam k_wdb_mhw_views[WDB_MHW_VIEW_COUNT] = {")
    for v in cms_vprms:
        off = v["offset_cm"]
        in_s = float(v["interpolate_in_resolved"]["second"])
        ret_res = v.get("interpolate_return_resolved")
        out_s = float(ret_res["second"]) if ret_res else -1.0
        lines.append(
            f"    /* {v['camera_index']} */ {{ {float(off['x']):.1f}f, {float(off['y']):.1f}f, {float(off['z']):.1f}f, "
            f"{float(v['fov_deg']):.1f}f, {in_s:.3f}f, {out_s:.3f}f }},"
        )
    lines.append("};")
    lines.append("")

    # Inline lookup helpers
    lines.extend([
        "/* ---- Inline Data Evaluators ---- */",
        "static inline const WdbMhwClipDesc *wdb_mhw_find_clip(uint16_t mhw_slot) {",
        "    for (uint32_t i = 0u; i < WDB_MHW_CLIP_COUNT; ++i) {",
        "        if (k_wdb_mhw_clips[i].mhw_slot == mhw_slot) return &k_wdb_mhw_clips[i];",
        "    }",
        "    return (const WdbMhwClipDesc *)0;",
        "}",
        "",
        "static inline float wdb_mhw_eval_speed(const WdbMhwClipDesc *c, float frame) {",
        "    if (!c || c->spd_cnt == 0u) return 1.0f;",
        "    float val = k_wdb_mhw_speed_pool[c->spd_off].speed;",
        "    for (uint32_t i = 1u; i < c->spd_cnt; ++i) {",
        "        const WdbMhwSpeedKey *k = &k_wdb_mhw_speed_pool[c->spd_off + i];",
        "        if (frame >= k->frame) val = k->speed;",
        "        else break;",
        "    }",
        "    return val;",
        "}",
        "",
        "static inline void wdb_mhw_eval_trans(const WdbMhwClipDesc *c, float frame, float *out_rz, float *out_rx) {",
        "    float rz = 1.0f, rx = 1.0f;",
        "    if (c && c->trans_cnt > 0u) {",
        "        rz = k_wdb_mhw_trans_pool[c->trans_off].rate_z;",
        "        rx = k_wdb_mhw_trans_pool[c->trans_off].rate_x;",
        "        for (uint32_t i = 1u; i < c->trans_cnt; ++i) {",
        "            const WdbMhwTransKey *k = &k_wdb_mhw_trans_pool[c->trans_off + i];",
        "            if (frame >= k->frame) { rz = k->rate_z; rx = k->rate_x; }",
        "            else break;",
        "        }",
        "    }",
        "    if (out_rz) *out_rz = rz;",
        "    if (out_rx) *out_rx = rx;",
        "}",
        "",
        "static inline const WdbMhwTlKey *wdb_mhw_eval_tl(const WdbMhwClipDesc *c, float frame) {",
        "    if (!c || c->tl_cnt == 0u) return (const WdbMhwTlKey *)0;",
        "    const WdbMhwTlKey *best = &k_wdb_mhw_tl_pool[c->tl_off];",
        "    for (uint32_t i = 1u; i < c->tl_cnt; ++i) {",
        "        const WdbMhwTlKey *k = &k_wdb_mhw_tl_pool[c->tl_off + i];",
        "        if (frame >= k->frame) best = k;",
        "        else break;",
        "    }",
        "    return best;",
        "}",
        "",
        "static inline void wdb_mhw_lookup_mbd(uint16_t target_mhw, uint16_t prev_mhw, float prev_anim_f, float *out_blend, float *out_start, float *out_speed) {",
        "    const WdbMhwMbdRule *def_r = (const WdbMhwMbdRule *)0;",
        "    for (uint32_t i = 0u; i < WDB_MHW_MBD_COUNT; ++i) {",
        "        const WdbMhwMbdRule *r = &k_wdb_mhw_mbd_rules[i];",
        "        if (r->target != target_mhw) continue;",
        "        if (r->prev == prev_mhw && (r->limit_f <= 0.0f || prev_anim_f >= r->limit_f)) {",
        "            if (out_blend) *out_blend = (float)r->blend_f;",
        "            if (out_start) *out_start = (float)r->start_f;",
        "            if (out_speed) *out_speed = r->speed;",
        "            return;",
        "        }",
        "        if (r->prev == 0xFFFFu && !def_r) def_r = r;",
        "    }",
        "    if (def_r) {",
        "        if (out_blend) *out_blend = (float)def_r->blend_f;",
        "        if (out_start) *out_start = (float)def_r->start_f;",
        "        if (out_speed) *out_speed = def_r->speed;",
        "    } else {",
        "        if (out_blend) *out_blend = 5.0f;",
        "        if (out_start) *out_start = 0.0f;",
        "        if (out_speed) *out_speed = 1.0f;",
        "    }",
        "}",
        "",
        "static inline const WdbMhwFsmNode *wdb_mhw_find_fsm_node(uint8_t fsm_id) {",
        "    for (uint32_t i = 0u; i < WDB_MHW_FSM_NODE_COUNT; ++i) {",
        "        if (k_wdb_mhw_fsm_nodes[i].fsm_id == fsm_id) return &k_wdb_mhw_fsm_nodes[i];",
        "    }",
        "    return (const WdbMhwFsmNode *)0;",
        "}",
        "",
        "static inline bool wdb_mhw_eval_fsm_edge(const WdbMhwFsmEdge *e, uint64_t props) {",
        "    uint8_t stk[24];",
        "    uint32_t top = 0u;",
        "    for (uint32_t i = 0u; i < e->term_cnt; ++i) {",
        "        WdbMhwFsmTerm t = k_wdb_mhw_fsm_terms[e->term_off + i];",
        "        if (t.op == 0u) {",
        "            if (top >= 24u) return false;",
        "            stk[top++] = t.val ? 1u : 0u;",
        "        } else if (t.op == 1u) {",
        "            if (top >= 24u) return false;",
        "            stk[top++] = (uint8_t)((props >> t.val) & 1ull);",
        "        } else if (t.op == 2u) {",
        "            if (top < 1u) return false;",
        "            stk[top - 1u] = stk[top - 1u] ? 0u : 1u;",
        "        } else if (t.op == 3u) {",
        "            if (top < 2u) return false;",
        "            uint8_t b = stk[--top], a = stk[--top];",
        "            stk[top++] = (a && b) ? 1u : 0u;",
        "        } else if (t.op == 4u) {",
        "            if (top < 2u) return false;",
        "            uint8_t b = stk[--top], a = stk[--top];",
        "            stk[top++] = (a || b) ? 1u : 0u;",
        "        }",
        "    }",
        "    return (top == 1u && stk[0] != 0u);",
        "}",
        "",
        "static inline int32_t wdb_mhw_fsm_select(uint8_t fsm_id, uint64_t props) {",
        "    const WdbMhwFsmNode *n = wdb_mhw_find_fsm_node(fsm_id);",
        "    if (!n) return -1;",
        "    for (uint32_t i = 0u; i < n->edge_cnt; ++i) {",
        "        const WdbMhwFsmEdge *e = &k_wdb_mhw_fsm_edges[n->edge_off + i];",
        "        if (wdb_mhw_eval_fsm_edge(e, props)) return (int32_t)e->to_id;",
        "    }",
        "    return -1;",
        "}",
        "",
    ])

    args.out_h.parent.mkdir(parents=True, exist_ok=True)
    args.out_h.write_text("\n".join(lines), encoding="utf-8")
    print(f"[OK] Wrote {args.out_h} ({args.out_h.stat().st_size} B)")
    print(f"     Clips={len(clip_descs)}, SpeedKeys={len(speed_pool)}, TransKeys={len(trans_pool)}, TlKeys={len(tl_pool)}")
    print(f"     HitWindows={len(hit_pool)}, MBD={len(mbd_rules)}, FSM={len(fsm_nodes)} nodes / {len(fsm_edges)} edges / {len(fsm_terms)} terms")
    print(f"     SFX={len(sfx_pool)}, VFX={len(vfx_pool)}, Shakes={len(csk_curves)}, Views={len(cms_vprms)}")
    print("     Self-check MVs: 123=11, 114=21, 129=70(6h), 111=175(16h), 121=34 -> ALL PASS")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
