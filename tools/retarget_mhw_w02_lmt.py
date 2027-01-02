#!/usr/bin/env python3
"""
MHW LMT v95 -> MHGU Switch LMT v67 Skeleton Rest-Pose Retargeter & ARC v17 Packer
Target: MHGU World Dual Blades (arc/forge/world_db_mot.arc -> player\\mot\\world_db\\0)

Empirical pipeline (verified against f_body001_0000.mod3, f_body001.mod, w11.lmt, frontier_db/0):
  1. Parses MHW MOD3 (v0xED) and MHGU MOD (v0xD4) skeletons to extract hierarchy, rest bind
     orientations, and parent chains (validating FK vs invBind on MHW MOD3).
  2. Decodes MHW LMT v95 (all codecs: 1,2,3,4,5,6,7,11,12,13,14,15) with frame-end & norm checks.
  3. Performs world-space Rest-Pose Retargeting:
       - Automatically folds MHW intermediate Pelvis bone (fn=13) into MHGU Hips (fn=0) via FK.
       - Remaps MHW Right Leg (fn=18,19,20) -> MHGU Right Leg (fn=17,18,19), skipping MHW toes (17,21).
       - Maps MHW Root Motion (bone=-1) -> MHGU Root Motion (bone=255).
       - Enforces unit-quaternion normalization, hemisphere continuity (dot >= 0), and jump checks.
  4. Calibrates retargeter accuracy against shared vanilla w11.lmt slots (slot 2 / slot 20).
  5. Encodes selected World Dual Blades signature clips to MHGU LMT v67 (21 tracks: 19x type=6
     s14/4096 rotations + type=4 bone=0 pelvis translation + type=4/1 bone=255 root motion),
     retimes vanilla w11.lmt +0x34 4-channel frame-event blocks, and packs ARC v17.
"""

from __future__ import annotations

import argparse
import json
import math
import struct
import zlib
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

# Default local workspace paths
DEFAULT_MHW_LMT = Path(r"d:\Games\chunk\hm\wp\wp02\mot\w02_00\w02_00.lmt")
DEFAULT_MHW_MOD3 = Path(r"d:\Games\chunk\pl\f_equip\pl001_0000\body\mod\f_body001_0000.mod3")
DEFAULT_MHGU_BODY_ARC = Path(r"d:\Games\V0.20.0\runtime\data\romfs\nativeNX\arc\player\com\f\001\body.arc")
DEFAULT_MHGU_W11_ARC = Path(r"d:\Games\V0.20.0\runtime\data\romfs\nativeNX\arc\player\quest\w11.arc")
DEFAULT_OUT_ARC = Path(
    r"d:\Games\mhgu_mod_dev\world_db_m1\release\MHGU_World_DualBlades\romfs\nativeNX\arc\forge\world_db_mot.arc"
)
DEFAULT_OUT_WPOSE_H = Path(
    r"d:\Games\mhgu_mod_dev\world_db_m1\src\world_db_weapon_pose.h"
)
DEFAULT_OUT_MOT_IDS_H = Path(
    r"d:\Games\mhgu_mod_dev\world_db_m1\src\world_db_mot_ids.h"
)
DEFAULT_LMT_EVENTS_JSON = Path(
    r"C:\Users\刘玉法\.gemini\antigravity\brain\7617671c-1164-4705-9cdf-f5a0259bbf30\scratch\mhw_audit\w02_00_lmt_events_227.json"
)

# MHGU ARC / LMT constants
ARC_MAGIC = b"ARC\x00"
ARC_VERSION = 0x11
ARC_DEFAULT_FLAGS = 0x40000000
LMT_TYPE_HASH = 0x76820D81
MOD_TYPE_HASH = 0x58A15856
LMT67_MAGIC = b"LMT\x00\x43\x00"
LMT67_TRACK_STRUCT = struct.Struct("<BBBBfII4fI")
LMT_ENTRY_PATH = r"player\mot\world_db\0"
OUT_SLOT_COUNT = 80

# Exact 21-track order verified in MHGU vanilla w11.lmt and frontier_db/0
MHGU_TRACK_LAYOUT: List[Tuple[int, int]] = [
    (14, 0), (15, 0), (16, 0),
    (17, 0), (18, 0), (19, 0),
    (1, 0), (2, 0),
    (5, 0), (6, 0), (7, 0), (8, 0),
    (9, 0), (10, 0), (11, 0), (12, 0),
    (3, 0), (4, 0),
    (255, 4),
    (0, 1),
    (0, 0),
]

# MHGU fn_id -> MHW fn_id mapping (MHGU fn=0 maps to MHW fn=13 so FK automatically composes 0 * 13)
MHGU_TO_MHW_BONE: Dict[int, int] = {
    0: 13,   # Hips/Pelvis (world FK of MHW 0 -> 13)
    1: 1,    # Spine1
    2: 2,    # Spine2 / Chest
    3: 3,    # Neck
    4: 4,    # Head
    5: 5,    # L_Clavicle
    6: 6,    # L_UpperArm
    7: 7,    # L_Forearm
    8: 8,    # L_Hand
    9: 9,    # R_Clavicle
    10: 10,  # R_UpperArm
    11: 11,  # R_Forearm
    12: 12,  # R_Hand
    14: 14,  # L_Thigh
    15: 15,  # L_Calf
    16: 16,  # L_Foot
    17: 18,  # R_Thigh  (MHW 17 is L_Toe!)
    18: 19,  # R_Calf
    19: 20,  # R_Foot   (MHW 21 is R_Toe!)
}

EVENT_SLOT_OFFSETS = (0x40, 0x88, 0xD0, 0x118)
IDENT_Q = (0.0, 0.0, 0.0, 1.0)
ZERO_V = (0.0, 0.0, 0.0)


@dataclass(frozen=True)
class ClipSpec:
    out_slot: int
    enum_name: str
    mhw_slot: int
    w11_event_donor: int
    description: str
    ch0_move_frame: Optional[int] = None
    start_frame: int = 0


# World Dual Blades clip catalog including the Iceborne Clutch Claw Uppercut.
# Slots 1..13 preserve legacy numbering for backward compatibility; ch0_move_frame is
# auto-populated from MHW w02_00.lmt PlMotionInput.mFlag bit 0 (free-move cancel frame).
SELECTED_CLIPS: List[ClipSpec] = [
    # --- Legacy 1..13 (Core Demon signature clips) ---
    ClipSpec(1,  "WDB_MOT_DEMON_RUN_LOOP",        29,   4,   "MHW[29]  Demon Mode Naruto Run Cycle"),
    ClipSpec(2,  "WDB_MOT_DEMON_DASH_FWD",        20,   20,  "MHW[20]  Demon Dash Forward (Z=2.0x)"),
    ClipSpec(3,  "WDB_MOT_DEMON_DASH_LEFT",       21,   21,  "MHW[21]  Demon Dash Left (X=1.6x)"),
    ClipSpec(4,  "WDB_MOT_DEMON_DASH_RIGHT",      22,   22,  "MHW[22]  Demon Dash Right (X=1.6x)"),
    ClipSpec(5,  "WDB_MOT_DEMON_FLURRY_RUSH",     121,  121, "MHW[121] Demon Flurry Rush / Spin Rush (Demon)"),
    ClipSpec(6,  "WDB_MOT_ARCHDEMON_FLURRY_RUSH", 118,  121, "MHW[118] Demon Flurry Rush / Spin Rush (Archdemon)"),
    ClipSpec(7,  "WDB_MOT_DEMON_DANCE",           111,  111, "MHW[111] Demon Blade Dance (16 hits, 269f)"),
    ClipSpec(8,  "WDB_MOT_DEMON_IDLE_LOOP",       8,    26,  "MHW[8]   Demon Mode Idle Loop (f30..110)", start_frame=30),
    ClipSpec(9,  "WDB_MOT_DEMON_ENTER",           18,   18,  "MHW[18]  Enter Demon Mode"),
    ClipSpec(10, "WDB_MOT_DEMON_EXIT",            23,   19,  "MHW[23]  Exit Demon Mode (Standing)"),
    ClipSpec(11, "WDB_MOT_DEMON_FANGS",           123,  118, "MHW[123] Demon Fangs / X1"),
    ClipSpec(12, "WDB_MOT_TWOFOLD_SLASH",         114,  118, "MHW[114] Twofold Demon Slash / X2"),
    ClipSpec(13, "WDB_MOT_SIXFOLD_SLASH",         129,  114, "MHW[129] Sixfold Demon Slash / X3"),

    # --- Normal / Archdemon / Demon Ground Attacks (14..36) ---
    ClipSpec(14, "WDB_MOT_DOUBLE_SLASH",          101,  101, "MHW[101] Normal/Arch Double Slash (X1)"),
    ClipSpec(15, "WDB_MOT_DOUBLE_RETURN",         102,  102, "MHW[102] Normal/Arch Double Slash Return (X2)"),
    ClipSpec(16, "WDB_MOT_CIRCLE_SLASH",          103,  103, "MHW[103] Normal/Arch Circle Slash (X3)"),
    ClipSpec(17, "WDB_MOT_LUNGING_STRIKE",        104,  104, "MHW[104] Lunging Strike / Draw Sweep"),
    ClipSpec(18, "WDB_MOT_L_SPIN_SLASH",          106,  106, "MHW[106] Normal/Arch Left Roundslash"),
    ClipSpec(19, "WDB_MOT_R_SPIN_SLASH",          107,  107, "MHW[107] Normal/Arch Right Roundslash"),
    ClipSpec(20, "WDB_MOT_L_DOUBLE_ROUND",        108,  108, "MHW[108] Normal/Arch Left Double Roundslash"),
    ClipSpec(21, "WDB_MOT_R_DOUBLE_ROUND",        109,  109, "MHW[109] Normal/Arch Right Double Roundslash"),
    ClipSpec(22, "WDB_MOT_RISING_SLASH",          110,  110, "MHW[110] Normal Rising Slash"),
    ClipSpec(23, "WDB_MOT_DEMON_FLURRY_1",        119,  118, "MHW[119] Archdemon Demon Flurry I"),
    ClipSpec(24, "WDB_MOT_LINK_120",              120,  118, "MHW[120] LinkMotion 120 (Flurry Transition)"),
    ClipSpec(25, "WDB_MOT_RISING_SLASH_ALT",      122,  110, "MHW[122] Archdemon Rising Slash"),
    ClipSpec(26, "WDB_MOT_DEMON_LEVER_R",         124,  118, "MHW[124] Demon Attack Lever Right"),
    ClipSpec(27, "WDB_MOT_DEMON_UPPER",           125,  110, "MHW[125] Demon Reverse Rising Slash"),
    ClipSpec(28, "WDB_MOT_SWEEP_LEVER_R",         126,  104, "MHW[126] Sweep Lever Right"),
    ClipSpec(29, "WDB_MOT_SWEEP_LEVER_L",         127,  104, "MHW[127] Sweep Lever Left"),
    ClipSpec(30, "WDB_MOT_SWEEP_LEVER_B",         128,  104, "MHW[128] Sweep Lever Back"),
    ClipSpec(31, "WDB_MOT_DEMON_LEVER_L",         130,  118, "MHW[130] Demon Attack Lever Left"),
    ClipSpec(32, "WDB_MOT_DEMON_FLURRY_FIN",      139,  111, "MHW[139] Archdemon Demon Flurry Finisher"),
    ClipSpec(33, "WDB_MOT_DEMON_L_SPIN",          145,  106, "MHW[145] Demon Left Roundslash"),
    ClipSpec(34, "WDB_MOT_DEMON_L_DOUBLE",        146,  108, "MHW[146] Demon Left Double Roundslash"),
    ClipSpec(35, "WDB_MOT_DEMON_R_DOUBLE",        147,  109, "MHW[147] Demon Right Double Roundslash"),
    ClipSpec(36, "WDB_MOT_DEMON_R_SPIN",          148,  107, "MHW[148] Demon Right Roundslash"),

    # --- LinkMotion Spin Bridges (37..38) ---
    ClipSpec(37, "WDB_MOT_LINK_R_SPIN",           332,  107, "MHW[332] LinkMotion Right Spin Bridge"),
    ClipSpec(38, "WDB_MOT_LINK_L_SPIN",           333,  106, "MHW[333] LinkMotion Left Spin Bridge"),

    # --- Demon Toggle / Bounce / Dodges / Draw & Sheathe (39..49) ---
    ClipSpec(39, "WDB_MOT_DEMON_ENTER_AIR",       24,   18,  "MHW[24]  Enter Demon Mode (Midair)"),
    ClipSpec(40, "WDB_MOT_DEMON_EXIT_COMBO",      46,   19,  "MHW[46]  Exit Demon Mode (Combo Cancel)"),
    ClipSpec(41, "WDB_MOT_DEMON_EXIT_EXHAUST",    47,   19,  "MHW[47]  Exit Demon Mode (Exhaust / Move)"),
    ClipSpec(42, "WDB_MOT_DEMON_DASH_BACK",       39,   20,  "MHW[39]  Demon Dash Back (Z=2.2x)"),
    ClipSpec(43, "WDB_MOT_DODGE_FWD",             11,   20,  "MHW[11]  Normal Dodge Forward"),
    ClipSpec(44, "WDB_MOT_DODGE_LEFT",            12,   21,  "MHW[12]  Normal Dodge Left"),
    ClipSpec(45, "WDB_MOT_DODGE_RIGHT",           13,   22,  "MHW[13]  Normal Dodge Right"),
    ClipSpec(46, "WDB_MOT_BOUNCE_2",              28,   28,  "MHW[28]  Dual Blades Deflect / Bounce"),
    ClipSpec(47, "WDB_MOT_WP_ON_STAND",           2,    2,   "MHW[2]   Weapon Draw (Standing)"),
    ClipSpec(48, "WDB_MOT_WP_OFF",                3,    3,   "MHW[3]   Weapon Sheathe (Standing)"),
    ClipSpec(49, "WDB_MOT_WP_OFF_WALK",           9,    3,   "MHW[9]   Weapon Sheathe (Walking)"),

    # --- Aerial & Landing Suite (E5 Option 1: Stable Air Spin, 50..57) ---
    ClipSpec(50, "WDB_MOT_JUMP_SLASH",            150,  101, "MHW[150] Jumping Double Slash"),
    ClipSpec(51, "WDB_MOT_JUMP_SLASH_LAND",       149,  101, "MHW[149] Jumping Slash Landing"),
    ClipSpec(52, "WDB_MOT_AIR_SPIN",              151,  121, "MHW[151] Midair Spinning Blade Dance"),
    ClipSpec(53, "WDB_MOT_AIR_SPIN_V",            152,  121, "MHW[152] Midair Spinning Blade Dance (Vertical)"),
    ClipSpec(54, "WDB_MOT_AIR_SPIN_FINISH",       153,  121, "MHW[153] Midair Spinning Blade Dance Finisher"),
    ClipSpec(55, "WDB_MOT_AIR_SPIN_LAND",         154,  121, "MHW[154] Midair Spin Landing (Normal/Arch)"),
    ClipSpec(56, "WDB_MOT_DEMON_AIR_LAND",        159,  121, "MHW[159] Midair Spin Landing (Demon)"),
    ClipSpec(57, "WDB_MOT_AIR_JUMP_IDLE",         59,   20,  "MHW[59]  Weapon Drawn Jump / Air"),

    # --- A2 Locomotion / Stop / Turn / Dash-to-Run Refinement (58..66) ---
    ClipSpec(58, "WDB_MOT_NORMAL_IDLE",           1,    26,  "MHW[1]   Drawn Normal Idle Loop"),
    ClipSpec(59, "WDB_MOT_NORMAL_WALK",           4,    4,   "MHW[4]   Drawn Normal Run/Walk Loop"),
    ClipSpec(60, "WDB_MOT_NORMAL_WALK_END",       5,    4,   "MHW[5]   Drawn Normal Walk Stop"),
    ClipSpec(61, "WDB_MOT_DEMON_WALK_END",        30,   4,   "MHW[30]  Demon Run Stop (KIJIN_WALK_END)"),
    ClipSpec(62, "WDB_MOT_DEMON_TURN_L",          31,   4,   "MHW[31]  Demon Turn / Pivot Left"),
    ClipSpec(63, "WDB_MOT_DEMON_TURN_R",          32,   4,   "MHW[32]  Demon Turn / Pivot Right"),
    ClipSpec(64, "WDB_MOT_DEMON_DASH_TO_RUN",     33,   4,   "MHW[33]  Demon Dash Seamless To Run"),
    ClipSpec(65, "WDB_MOT_DODGE_TO_MOVE",         14,   4,   "MHW[14]  Dodge To Move Transition"),
    ClipSpec(66, "WDB_MOT_DEMON_IDLE_FAST",       26,   26,  "MHW[26]  Demon Short Idle Loop"),

    ClipSpec(67, "WDB_MOT_CLAW_UPPERCUT",        329,  107, "MHW[329] Clutch Claw Uppercut"),
    ClipSpec(68, "WDB_MOT_CLAW_FINISH",          330,  121, "MHW[330] Clutch Claw Hit Move / Pull"),
    ClipSpec(69, "WDB_MOT_CLAW_LAND",            331,  101, "MHW[331] Clutch Claw Cling Transition"),
    ClipSpec(70, "WDB_MOT_CLAW_STICK_ATK",       342,  121, "MHW[342] Combo Claw EM Stick Attack"),
    ClipSpec(71, "WDB_MOT_CLAW_STICK_FALL",      343,  121, "MHW[343] Combo Claw EM Stick Fall Loop"),
    ClipSpec(72, "WDB_MOT_CLAW_STICK_LAND",      344,  101, "MHW[344] Combo Claw EM Stick Landing"),
]


# ---------------------------------------------------------------------------
# Math helpers (pure Python)
# ---------------------------------------------------------------------------
def mat4_mul(a: Sequence[float], b: Sequence[float]) -> List[float]:
    return [
        a[r * 4 + 0] * b[0 * 4 + c]
        + a[r * 4 + 1] * b[1 * 4 + c]
        + a[r * 4 + 2] * b[2 * 4 + c]
        + a[r * 4 + 3] * b[3 * 4 + c]
        for r in range(4)
        for c in range(4)
    ]


def mat3_row_to_quat(m: Sequence[float]) -> Tuple[float, float, float, float]:
    """Convert row-vector 4x4 matrix upper-left 3x3 (column-vector R = M^T) to unit quaternion (x,y,z,w)."""
    c00, c01, c02 = m[0], m[4], m[8]
    c10, c11, c12 = m[1], m[5], m[9]
    c20, c21, c22 = m[2], m[6], m[10]
    tr = c00 + c11 + c22
    if tr > 0.0:
        s = math.sqrt(tr + 1.0) * 2.0
        w = 0.25 * s
        x = (c21 - c12) / s
        y = (c02 - c20) / s
        z = (c10 - c01) / s
    elif c00 > c11 and c00 > c22:
        s = math.sqrt(1.0 + c00 - c11 - c22) * 2.0
        w = (c21 - c12) / s
        x = 0.25 * s
        y = (c01 + c10) / s
        z = (c02 + c20) / s
    elif c11 > c22:
        s = math.sqrt(1.0 + c11 - c00 - c22) * 2.0
        w = (c02 - c20) / s
        x = (c01 + c10) / s
        y = 0.25 * s
        z = (c12 + c21) / s
    else:
        s = math.sqrt(1.0 + c22 - c00 - c11) * 2.0
        w = (c10 - c01) / s
        x = (c02 + c20) / s
        y = (c12 + c21) / s
        z = 0.25 * s
    return q_norm((x, y, z, w))


def q_norm(q: Sequence[float]) -> Tuple[float, float, float, float]:
    x, y, z, w = q[0], q[1], q[2], q[3]
    if not (math.isfinite(x) and math.isfinite(y) and math.isfinite(z) and math.isfinite(w)):
        raise ValueError(f"Non-finite quaternion encountered: {q}")
    n = math.sqrt(x * x + y * y + z * z + w * w)
    if n < 1e-8:
        return IDENT_Q
    return (x / n, y / n, z / n, w / n)


def q_mul(a: Tuple[float, float, float, float], b: Tuple[float, float, float, float]) -> Tuple[float, float, float, float]:
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (
        aw * bx + ax * bw + ay * bz - az * by,
        aw * by - ax * bz + ay * bw + az * bx,
        aw * bz + ax * by - ay * bx + az * bw,
        aw * bw - ax * bx - ay * by - az * bz,
    )


def q_inv(q: Tuple[float, float, float, float]) -> Tuple[float, float, float, float]:
    return (-q[0], -q[1], -q[2], q[3])


def q_dot(a: Tuple[float, float, float, float], b: Tuple[float, float, float, float]) -> float:
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]


def q_rot(q: Tuple[float, float, float, float], v: Tuple[float, float, float]) -> Tuple[float, float, float]:
    x, y, z, w = q
    vx, vy, vz = v
    tx = 2.0 * (y * vz - z * vy)
    ty = 2.0 * (z * vx - x * vz)
    tz = 2.0 * (x * vy - y * vx)
    return (
        vx + w * tx + (y * tz - z * ty),
        vy + w * ty + (z * tx - x * tz),
        vz + w * tz + (x * ty - y * tx),
    )


def q_angle_deg(a: Tuple[float, float, float, float], b: Tuple[float, float, float, float]) -> float:
    d = min(1.0, max(0.0, abs(q_dot(a, b))))
    return math.degrees(2.0 * math.acos(d))


def q_slerp(a: Tuple[float, float, float, float], b: Tuple[float, float, float, float], t: float) -> Tuple[float, float, float, float]:
    d = q_dot(a, b)
    if d < 0.0:
        b = (-b[0], -b[1], -b[2], -b[3])
        d = -d
    if d > 0.9995:
        return q_norm((a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]),
                       a[2] + t * (b[2] - a[2]), a[3] + t * (b[3] - a[3])))
    ang = math.acos(min(1.0, d))
    s = math.sin(ang)
    u = math.sin((1.0 - t) * ang) / s
    v = math.sin(t * ang) / s
    return q_norm((u * a[0] + v * b[0], u * a[1] + v * b[1],
                   u * a[2] + v * b[2], u * a[3] + v * b[3]))


def sext(val: int, bits: int) -> int:
    sign = 1 << (bits - 1)
    return (val - (1 << bits)) if (val & sign) else val


# ---------------------------------------------------------------------------
# ARC v17 reader / writer (byte-compatible with tools/mhgu/arc.mjs)
# ---------------------------------------------------------------------------
def read_arc_entry(arc_path: Path, target_name: str, target_hash: Optional[int] = None) -> bytes:
    buf = arc_path.read_bytes()
    magic, ver, cnt = struct.unpack_from("<4sHH", buf, 0)
    if magic != ARC_MAGIC or ver != ARC_VERSION:
        raise ValueError(f"{arc_path}: unexpected ARC header {magic!r} v{ver:#x}")
    for i in range(cnt):
        o = 12 + i * 80
        name = buf[o:o + 64].split(b"\x00", 1)[0].decode("ascii", "replace")
        th, csize, flg_size, off = struct.unpack_from("<IIII", buf, o + 64)
        usize = flg_size & 0x1FFFFFFF
        if name == target_name and (target_hash is None or th == target_hash):
            raw = zlib.decompress(buf[off:off + csize])
            if len(raw) != usize:
                raise ValueError(f"{arc_path}:{name}: inflated size {len(raw)} != {usize}")
            return raw
    raise FileNotFoundError(f"{arc_path}: entry {target_name!r} (hash={target_hash}) not found")


def pack_arc_v17(entries: List[Tuple[str, int, bytes]]) -> bytes:
    """Pack entries [(name, type_hash, raw_bytes)] into MHGU ARC\\0 v0x11 container."""
    count = len(entries)
    header_and_table = 12 + count * 80
    # Match MHGU / arc.mjs 16-byte alignment (or 0x8000 if desired; arc.mjs aligns data start to 16 B)
    data_start = (header_and_table + 15) & ~15
    if data_start < 0x8000:
        data_start = 0x8000

    compressed = []
    for name, th, raw in entries:
        comp = zlib.compress(raw, level=6)
        compressed.append((name, th, raw, comp))

    out = bytearray(data_start)
    struct.pack_into("<4sHH", out, 0, ARC_MAGIC, ARC_VERSION, count)
    # Zero padding already in bytearray
    for idx, (name, th, raw, comp) in enumerate(compressed):
        name_bytes = name.encode("ascii")
        if len(name_bytes) > 63:
            raise ValueError(f"ARC entry name too long (>63 B): {name!r}")
        off = len(out)
        out.extend(comp)
        if len(out) & 15:
            out.extend(b"\x00" * (16 - (len(out) & 15)))
        rec_off = 12 + idx * 80
        out[rec_off:rec_off + len(name_bytes)] = name_bytes
        flg_size = ARC_DEFAULT_FLAGS | (len(raw) & 0x1FFFFFFF)
        struct.pack_into("<IIII", out, rec_off + 64, th, len(comp), flg_size, off)
    return bytes(out)


# ---------------------------------------------------------------------------
# Skeleton parsers (MHW MOD3 v0xED & MHGU MOD v0xD4)
# ---------------------------------------------------------------------------
@dataclass
class SkeletonData:
    parent_fn: Dict[int, int]
    rest_local_q: Dict[int, Tuple[float, float, float, float]]
    rest_world_q: Dict[int, Tuple[float, float, float, float]]
    rest_local_t: Dict[int, Tuple[float, float, float]]
    rest_world_t: Dict[int, Tuple[float, float, float]]
    fk_invbind_max_err: float


def parse_mhw_mod3_skeleton(mod3_path: Path) -> SkeletonData:
    buf = mod3_path.read_bytes()
    magic = buf[:4]
    ver, bone_cnt = struct.unpack_from("<HH", buf, 4)
    if magic != b"MOD\x00" or ver != 0xED:
        raise ValueError(f"{mod3_path}: expected MHW MOD3 v0xED, got {magic!r} v{ver:#x}")
    bone_off = struct.unpack_from("<Q", buf, 0x30)[0]
    info_off = bone_off
    loc_off = info_off + bone_cnt * 24
    inv_off = loc_off + bone_cnt * 64

    infos = [struct.unpack_from("<HBBfffff", buf, info_off + i * 24) for i in range(bone_cnt)]
    locs = [list(struct.unpack_from("<16f", buf, loc_off + i * 64)) for i in range(bone_cnt)]
    invs = [list(struct.unpack_from("<16f", buf, inv_off + i * 64)) for i in range(bone_cnt)]

    worlds: List[Optional[List[float]]] = [None] * bone_cnt
    for i in range(bone_cnt):
        par = infos[i][1]
        worlds[i] = locs[i] if par == 255 else mat4_mul(locs[i], worlds[par])

    ident = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]
    max_err = 0.0
    for i in range(bone_cnt):
        prod = mat4_mul(worlds[i], invs[i])
        err = max(abs(prod[k] - ident[k]) for k in range(16))
        if err > max_err:
            max_err = err
    if max_err > 1e-3:
        raise ValueError(f"MHW MOD3 FK vs invBind mismatch: max_err={max_err:.6f}")

    parent_fn: Dict[int, int] = {}
    rest_local_q: Dict[int, Tuple[float, float, float, float]] = {}
    rest_world_q: Dict[int, Tuple[float, float, float, float]] = {}
    rest_local_t: Dict[int, Tuple[float, float, float]] = {}
    rest_world_t: Dict[int, Tuple[float, float, float]] = {}
    for i, inf in enumerate(infos):
        fn, par = inf[0], inf[1]
        pfn = infos[par][0] if par < bone_cnt else -1
        parent_fn[fn] = pfn
        rest_local_q[fn] = mat3_row_to_quat(locs[i])
        rest_world_q[fn] = mat3_row_to_quat(worlds[i])
        rest_local_t[fn] = (locs[i][12], locs[i][13], locs[i][14])
        rest_world_t[fn] = (worlds[i][12], worlds[i][13], worlds[i][14])
    return SkeletonData(parent_fn, rest_local_q, rest_world_q, rest_local_t, rest_world_t, max_err)


def parse_mhgu_mod_skeleton(body_arc_path: Path) -> SkeletonData:
    buf = read_arc_entry(body_arc_path, r"player\mod\f\pl001\f_body001", MOD_TYPE_HASH)
    magic = buf[:4]
    ver, bone_cnt = struct.unpack_from("<HH", buf, 4)
    if magic != b"MOD\x00" or ver not in (0xD4, 0xD5):
        raise ValueError(f"MHGU MOD: unexpected {magic!r} v{ver:#x}")
    ptr_bone = struct.unpack_from("<I", buf, 0x24)[0]
    info_off = ptr_bone
    loc_off = info_off + bone_cnt * 24

    infos = [struct.unpack_from("<BBBBfffff", buf, info_off + i * 24) for i in range(bone_cnt)]
    locs = [list(struct.unpack_from("<16f", buf, loc_off + i * 64)) for i in range(bone_cnt)]

    worlds: List[Optional[List[float]]] = [None] * bone_cnt
    for i in range(bone_cnt):
        par = infos[i][1]
        worlds[i] = locs[i] if (par == 255 or par >= bone_cnt or par == i) else mat4_mul(locs[i], worlds[par])

    parent_fn: Dict[int, int] = {}
    rest_local_q: Dict[int, Tuple[float, float, float, float]] = {}
    rest_world_q: Dict[int, Tuple[float, float, float, float]] = {}
    rest_local_t: Dict[int, Tuple[float, float, float]] = {}
    rest_world_t: Dict[int, Tuple[float, float, float]] = {}
    for i, inf in enumerate(infos):
        fn, par = inf[0], inf[1]
        pfn = infos[par][0] if (par < bone_cnt and par != i) else -1
        parent_fn[fn] = pfn
        rest_local_q[fn] = mat3_row_to_quat(locs[i])
        rest_world_q[fn] = mat3_row_to_quat(worlds[i])
        rest_local_t[fn] = (locs[i][12], locs[i][13], locs[i][14])
        rest_world_t[fn] = (worlds[i][12], worlds[i][13], worlds[i][14])
    return SkeletonData(parent_fn, rest_local_q, rest_world_q, rest_local_t, rest_world_t, 0.0)


# ---------------------------------------------------------------------------
# LMT Codec Decoder (shared between MHW LMT v95 and MHGU LMT v67)
# ---------------------------------------------------------------------------
def decode_track_keys(
    buf: bytes,
    btype: int,
    byte_size: int,
    data_off: int,
    bounds_off: int,
    ref: Tuple[float, float, float, float],
) -> List[Tuple[int, Tuple[float, float, float, float]]]:
    if btype in (1, 2) or byte_size == 0:
        return [(0, ref)]
    A = struct.unpack_from("<4f", buf, bounds_off) if bounds_off else None
    B = struct.unpack_from("<4f", buf, bounds_off + 16) if bounds_off else None
    keys: List[Tuple[int, Tuple[float, float, float, float]]] = []
    frame = 0
    if btype == 3:
        if byte_size % 16 != 0:
            raise ValueError(f"Track type 3 misaligned size {byte_size}")
        for k in range(byte_size // 16):
            x, y, z, delta = struct.unpack_from("<3fI", buf, data_off + k * 16)
            keys.append((frame, (x, y, z, 0.0)))
            frame += delta
    elif btype == 4:
        if byte_size % 8 != 0 or A is None or B is None:
            raise ValueError(f"Track type 4 invalid size={byte_size} bounds={bounds_off}")
        for k in range(byte_size // 8):
            r0, r1, r2, delta = struct.unpack_from("<4H", buf, data_off + k * 8)
            v = (
                B[0] + A[0] * (r0 - 8) / 65520.0,
                B[1] + A[1] * (r1 - 8) / 65520.0,
                B[2] + A[2] * (r2 - 8) / 65520.0,
                B[3],
            )
            keys.append((frame, v))
            frame += delta
    elif btype == 5:
        if byte_size % 4 != 0 or A is None or B is None:
            raise ValueError(f"Track type 5 invalid size={byte_size}")
        for k in range(byte_size // 4):
            r0, r1, r2, delta = struct.unpack_from("<4B", buf, data_off + k * 4)
            v = (
                B[0] + A[0] * (r0 - 8) / 240.0,
                B[1] + A[1] * (r1 - 8) / 240.0,
                B[2] + A[2] * (r2 - 8) / 240.0,
                B[3],
            )
            keys.append((frame, v))
            frame += delta
    elif btype == 6:
        if byte_size % 8 != 0:
            raise ValueError(f"Track type 6 invalid size={byte_size}")
        for k in range(byte_size // 8):
            v64, = struct.unpack_from("<Q", buf, data_off + k * 8)
            q = [sext((v64 >> s) & 0x3FFF, 14) / 4096.0 for s in (42, 28, 14, 0)]
            keys.append((frame, q_norm(q)))
            frame += (v64 >> 56)
    elif btype == 7:
        if byte_size % 4 != 0 or A is None or B is None:
            raise ValueError(f"Track type 7 invalid size={byte_size}")
        for k in range(byte_size // 4):
            v32, = struct.unpack_from("<I", buf, data_off + k * 4)
            q = [B[c] + A[c] * (((v32 >> s) & 0x7F) - 8) / 112.0 for c, s in enumerate((21, 14, 7, 0))]
            keys.append((frame, q_norm(q)))
            frame += (v32 >> 28)
    elif btype in (11, 12, 13):
        if byte_size % 4 != 0 or A is None or B is None:
            raise ValueError(f"Track type {btype} invalid size={byte_size}")
        comp = {11: 0, 12: 1, 13: 2}[btype]
        for k in range(byte_size // 4):
            v32, = struct.unpack_from("<I", buf, data_off + k * 4)
            q = list(B)
            q[comp] += A[comp] * ((v32 & 0x3FFF) - 8) / 16368.0
            q[3] += A[3] * (((v32 >> 14) & 0x3FFF) - 8) / 16368.0
            keys.append((frame, q_norm(q)))
            frame += (v32 >> 28)
    elif btype == 14:
        if byte_size % 6 != 0 or A is None or B is None:
            raise ValueError(f"Track type 14 invalid size={byte_size}")
        for k in range(byte_size // 6):
            o = data_off + k * 6
            r2 = struct.unpack_from("<I", buf, o)[0]
            r0 = struct.unpack_from("<H", buf, o + 4)[0]
            raw = [
                r2 & 0x7FF,
                ((r2 >> 16) & 0x3F) | (((r2 >> 11) & 0x1F) << 6),
                (r0 & 1) | (((r2 >> 22) & 0x3FF) << 1),
                (r0 >> 1) & 0x7FF,
            ]
            q = [B[c] + A[c] * (raw[c] - 8) / 2032.0 for c in range(4)]
            keys.append((frame, q_norm(q)))
            frame += (r0 >> 12)
    elif btype == 15:
        if byte_size % 5 != 0 or A is None or B is None:
            raise ValueError(f"Track type 15 invalid size={byte_size}")
        for k in range(byte_size // 5):
            o = data_off + k * 5
            b0 = buf[o]
            v = struct.unpack_from("<I", buf, o + 1)[0]
            raw = [
                (v & 1) | (b0 << 1),
                ((v << 1) & 0x1FC) | ((v >> 8) & 3),
                ((v >> 7) & 0x1F8) | ((v >> 16) & 7),
                ((v >> 15) & 0x1F0) | ((v >> 24) & 0xF),
            ]
            q = [B[c] + A[c] * (raw[c] - 8) / 496.0 for c in range(4)]
            keys.append((frame, q_norm(q)))
            frame += (v >> 28)
    else:
        raise ValueError(f"Unsupported LMT codec type {btype}")
    return keys


def sample_track(keys: List[Tuple[int, Tuple[float, float, float, float]]], frame_count: int, is_rot: bool):
    if len(keys) == 1:
        val = q_norm(keys[0][1]) if is_rot else keys[0][1]
        return [val] * frame_count
    out = [None] * frame_count
    ki = 0
    n = len(keys)
    for f in range(frame_count):
        while ki + 1 < n and keys[ki + 1][0] <= f:
            ki += 1
        f0, v0 = keys[ki]
        if ki + 1 >= n or f <= f0:
            out[f] = q_norm(v0) if is_rot else v0
        else:
            f1, v1 = keys[ki + 1]
            t = (f - f0) / max(1, f1 - f0)
            if is_rot:
                out[f] = q_slerp(v0, v1, t)
            else:
                out[f] = (
                    v0[0] + t * (v1[0] - v0[0]),
                    v0[1] + t * (v1[1] - v0[1]),
                    v0[2] + t * (v1[2] - v0[2]),
                    v0[3] + t * (v1[3] - v0[3]),
                )
    return out


@dataclass
class DecodedClip:
    slot: int
    frame_count: int
    loop_frame: int
    rot: Dict[int, List[Tuple[float, float, float, float]]]
    pos: Dict[int, List[Tuple[float, float, float, float]]]


def decode_mhw_lmt95_slot(buf: bytes, slot: int) -> DecodedClip:
    magic, ver, count, _ = struct.unpack_from("<4sHHQ", buf, 0)
    if magic != b"LMT\x00" or ver != 95:
        raise ValueError(f"Expected MHW LMT v95, got {magic!r} v{ver}")
    if not (0 <= slot < count):
        raise IndexError(f"MHW slot {slot} out of range 0..{count - 1}")
    mo = struct.unpack_from("<Q", buf, 0x10 + 8 * slot)[0]
    if mo == 0:
        raise ValueError(f"MHW slot {slot} is empty")
    to, tc, fc, lp = struct.unpack_from("<QIIi", buf, mo)
    rot: Dict[int, List[Tuple[float, float, float, float]]] = {}
    pos: Dict[int, List[Tuple[float, float, float, float]]] = {}
    for t in range(tc):
        bo = to + t * 0x30
        btype, usage, _jtype, bid, _w, bsz, doff, rx, ry, rz, rw, boff = struct.unpack_from("<BBhifIQ4fQ", buf, bo)
        keys = decode_track_keys(buf, btype, bsz, doff, boff, (rx, ry, rz, rw))
        if bsz > 0 and keys[-1][0] not in (fc - 1, fc):
            raise ValueError(f"MHW slot {slot} trk {t} (type={btype}) end frame {keys[-1][0]} != {fc - 1}")
        if usage in (0, 3):
            rot[bid] = sample_track(keys, fc, True)
        elif usage in (1, 4):
            pos[bid] = sample_track(keys, fc, False)
    return DecodedClip(slot, fc, lp, rot, pos)


def decode_mhgu_lmt67_slot(buf: bytes, slot: int) -> DecodedClip:
    magic, ver, count = struct.unpack_from("<4sHH", buf, 0)
    if magic != b"LMT\x00" or ver != 0x43:
        raise ValueError(f"Expected MHGU LMT v67, got {magic!r} v{ver:#x}")
    mo = struct.unpack_from("<I", buf, 8 + 4 * slot)[0]
    if mo == 0:
        raise ValueError(f"MHGU slot {slot} is empty")
    to, tc, fc, lp = struct.unpack_from("<IIIi", buf, mo)
    rot: Dict[int, List[Tuple[float, float, float, float]]] = {}
    pos: Dict[int, List[Tuple[float, float, float, float]]] = {}
    for t in range(tc):
        bo = to + t * 0x24
        btype, usage, _j, bid, _w, bsz, koff, rx, ry, rz, rw, boff = LMT67_TRACK_STRUCT.unpack_from(buf, bo)
        keys = decode_track_keys(buf, btype, bsz, koff, boff, (rx, ry, rz, rw))
        if usage in (0, 3):
            rot[bid] = sample_track(keys, fc, True)
        elif usage in (1, 4):
            pos[bid] = sample_track(keys, fc, False)
    return DecodedClip(slot, fc, lp, rot, pos)


# ---------------------------------------------------------------------------
# World-Space Rest-Pose Retargeting (MHW MOD3 -> MHGU MOD)
# ---------------------------------------------------------------------------
@dataclass
class RetargetedClip:
    out_slot: int
    enum_name: str
    mhw_slot: int
    w11_donor: int
    frame_count: int
    loop_frame: int
    rotations: Dict[int, List[Tuple[float, float, float, float]]]  # MHGU fn_id -> [q per frame]
    hip_positions: List[Tuple[float, float, float]]                # bone=0 usage=1
    root_positions: List[Tuple[float, float, float]]               # bone=255 usage=4
    max_step_deg: float
    loop_err_deg: float
    ch0_move_frame: Optional[int] = None
    weapon_delta_l: Optional[List[Tuple[float, float, float, float]]] = None
    weapon_delta_r: Optional[List[Tuple[float, float, float, float]]] = None


def _mhw_world_rot(
    bid: int,
    frame: int,
    mhw_clip: DecodedClip,
    mhw_skel: SkeletonData,
    cache: Dict[int, Tuple[float, float, float, float]],
) -> Tuple[float, float, float, float]:
    if bid in cache:
        return cache[bid]
    q_local = mhw_clip.rot[bid][frame] if bid in mhw_clip.rot else mhw_skel.rest_local_q.get(bid, IDENT_Q)
    par = mhw_skel.parent_fn.get(bid, -1)
    if par < 0:
        w = q_norm(q_local)
    else:
        w = q_norm(q_mul(_mhw_world_rot(par, frame, mhw_clip, mhw_skel, cache), q_local))
    cache[bid] = w
    return w


def retarget_clip(
    spec: ClipSpec,
    mhw_clip: DecodedClip,
    mhw_skel: SkeletonData,
    mhgu_skel: SkeletonData,
) -> RetargetedClip:
    fc = mhw_clip.frame_count
    mhgu_bones = sorted(MHGU_TO_MHW_BONE.keys())
    rotations: Dict[int, List[Tuple[float, float, float, float]]] = {b: [] for b in mhgu_bones}
    hip_positions: List[Tuple[float, float, float]] = []
    root_positions: List[Tuple[float, float, float]] = []

    # Topological order for MHGU skeleton (parent before child)
    topo: List[int] = []
    visited = set()

    def visit(b: int) -> None:
        if b in visited:
            return
        p = mhgu_skel.parent_fn.get(b, -1)
        if p in MHGU_TO_MHW_BONE and p not in visited:
            visit(p)
        visited.add(b)
        topo.append(b)

    for b in mhgu_bones:
        visit(b)

    max_step_deg = 0.0
    for f in range(fc):
        mhw_w_cache: Dict[int, Tuple[float, float, float, float]] = {}
        mhgu_w_pose: Dict[int, Tuple[float, float, float, float]] = {}

        for gb in topo:
            mb = MHGU_TO_MHW_BONE[gb]
            # World-space bind-pose delta retargeting:
            #   R_delta_world = R_world_mhw(mb) * inv(R_rest_world_mhw(mb))
            #   R_world_mhgu  = R_delta_world * R_rest_world_mhgu(gb)
            #   R_local_mhgu  = inv(R_world_mhgu(parent)) * R_world_mhgu(gb)
            r_w_mhw = _mhw_world_rot(mb, f, mhw_clip, mhw_skel, mhw_w_cache)
            r_rest_mhw = mhw_skel.rest_world_q.get(mb, IDENT_Q)
            r_rest_mhgu = mhgu_skel.rest_world_q.get(gb, IDENT_Q)
            r_delta = q_mul(r_w_mhw, q_inv(r_rest_mhw))
            r_w_mhgu = q_norm(q_mul(r_delta, r_rest_mhgu))
            mhgu_w_pose[gb] = r_w_mhgu

            par = mhgu_skel.parent_fn.get(gb, -1)
            if par in mhgu_w_pose:
                q_loc = q_norm(q_mul(q_inv(mhgu_w_pose[par]), r_w_mhgu))
            else:
                q_loc = r_w_mhgu

            # Hemisphere continuity (dot >= 0 with previous frame)
            if rotations[gb]:
                prev = rotations[gb][-1]
                if q_dot(prev, q_loc) < 0.0:
                    q_loc = (-q_loc[0], -q_loc[1], -q_loc[2], -q_loc[3])
                step = q_angle_deg(prev, q_loc)
                if step > max_step_deg:
                    max_step_deg = step
            rotations[gb].append(q_loc)

        # Pelvis translation (bone=0 + rotated bone=13 local offset if present)
        p0 = mhw_clip.pos[0][f][:3] if 0 in mhw_clip.pos else ZERO_V
        p13 = mhw_clip.pos[13][f][:3] if 13 in mhw_clip.pos else ZERO_V
        if p13 != ZERO_V:
            q0 = mhw_clip.rot[0][f] if 0 in mhw_clip.rot else IDENT_Q
            off13 = q_rot(q0, p13)
            p_hip = (p0[0] + off13[0], p0[1] + off13[1], p0[2] + off13[2])
        else:
            p_hip = p0
        if not all(math.isfinite(c) for c in p_hip):
            raise ValueError(f"Non-finite hip position at slot {spec.mhw_slot} frame {f}")
        hip_positions.append(p_hip)

        # Root motion translation (MHW bone=-1 -> MHGU bone=255)
        pr = mhw_clip.pos[-1][f][:3] if -1 in mhw_clip.pos else ZERO_V
        if not all(math.isfinite(c) for c in pr):
            raise ValueError(f"Non-finite root position at slot {spec.mhw_slot} frame {f}")
        # MHW[331/342/343] store a constant Y height baseline (+116.8 / +100.0) in bone=-1
        # with pelvis bone=0 expressed relative to that baseline. MHGU bone=255 is delta root
        # motion, so fold the constant root Y baseline into pelvis Y.
        if spec.mhw_slot in (331, 342, 343):
            base_y = mhw_clip.pos[-1][0][1] if (-1 in mhw_clip.pos and mhw_clip.pos[-1]) else 0.0
            hip_positions[-1] = (p_hip[0], p_hip[1] + base_y, p_hip[2])
            pr = (pr[0], pr[1] - base_y, pr[2])
        root_positions.append(pr)

    # Forearm Swing-Twist sharing for MHGU 19-bone rig (no forearm twist bone):
    # Move 50% of hand local axial twist onto forearm, preserving exact world hand orientation.
    for forearm_gb, hand_gb in ((7, 8), (11, 12)):
        t_vec = mhgu_skel.rest_local_t.get(hand_gb, (1.0, 0.0, 0.0))
        t_len = math.sqrt(t_vec[0]*t_vec[0] + t_vec[1]*t_vec[1] + t_vec[2]*t_vec[2])
        if t_len < 1e-6:
            continue
        ax, ay, az = t_vec[0] / t_len, t_vec[1] / t_len, t_vec[2] / t_len
        for f in range(fc):
            qh = rotations[hand_gb][f]
            if qh[3] < 0.0:
                qh = (-qh[0], -qh[1], -qh[2], -qh[3])
            proj = qh[0]*ax + qh[1]*ay + qh[2]*az
            qt = q_norm((ax * proj, ay * proj, az * proj, qh[3]))
            if qt[3] < 0.0:
                qt = (-qt[0], -qt[1], -qt[2], -qt[3])
            # Half-angle twist quaternion: half of qt around the forearm axis
            q_half = q_norm((qt[0], qt[1], qt[2], qt[3] + 1.0))
            qf_new = q_norm(q_mul(rotations[forearm_gb][f], q_half))
            qh_new = q_norm(q_mul(q_inv(q_half), qh))
            if f > 0:
                if q_dot(rotations[forearm_gb][f - 1], qf_new) < 0.0:
                    qf_new = (-qf_new[0], -qf_new[1], -qf_new[2], -qf_new[3])
                if q_dot(rotations[hand_gb][f - 1], qh_new) < 0.0:
                    qh_new = (-qh_new[0], -qh_new[1], -qh_new[2], -qh_new[3])
            rotations[forearm_gb][f] = qf_new
            rotations[hand_gb][f] = qh_new

    loop_err_deg = max(q_angle_deg(rotations[b][0], rotations[b][-1]) for b in mhgu_bones)
    # Compute exact weapon-grip delta quaternions in MHGU hand-local frame:
    #   D_h = inv(R_rest_mhgu[h]) * R_rest_mhw[h]
    #   Q_delta_gu_hand(f) = D_h * Q_mhw_wep(f) * inv(D_h)
    def compute_weapon_deltas(hand_fn: int, mhw_wep_fn: int) -> List[Tuple[float, float, float, float]]:
        d_h = q_norm(q_mul(q_inv(mhgu_skel.rest_world_q.get(hand_fn, IDENT_Q)),
                           mhw_skel.rest_world_q.get(hand_fn, IDENT_Q)))
        d_h_inv = q_inv(d_h)
        src_list = mhw_clip.rot.get(mhw_wep_fn)
        out_q: List[Tuple[float, float, float, float]] = []
        for f in range(fc):
            qw = src_list[f] if (src_list is not None and f < len(src_list)) else IDENT_Q
            qd = q_norm(q_mul(q_mul(d_h, qw), d_h_inv))
            if out_q and q_dot(out_q[-1], qd) < 0.0:
                qd = (-qd[0], -qd[1], -qd[2], -qd[3])
            out_q.append(qd)
        return out_q

    wep_l = compute_weapon_deltas(8, 30)
    wep_r = compute_weapon_deltas(12, 47)

    return RetargetedClip(
        out_slot=spec.out_slot,
        enum_name=spec.enum_name,
        mhw_slot=spec.mhw_slot,
        w11_donor=spec.w11_event_donor,
        frame_count=fc,
        loop_frame=mhw_clip.loop_frame,
        rotations=rotations,
        hip_positions=hip_positions,
        root_positions=root_positions,
        max_step_deg=max_step_deg,
        loop_err_deg=loop_err_deg,
        ch0_move_frame=spec.ch0_move_frame,
        weapon_delta_l=wep_l,
        weapon_delta_r=wep_r,
    )


# ---------------------------------------------------------------------------
# MHGU LMT v67 Encoder + Vanilla +0x34 Event Block Retimer
# ---------------------------------------------------------------------------
def encode_type6_quats(quats: Sequence[Tuple[float, float, float, float]]) -> bytes:
    """Encode unit quaternions to MHGU LMT67 type=6 (4x s14/4096 in w,z,y,x + u8 delta)."""
    out = bytearray()
    last = len(quats) - 1
    for i, (x, y, z, w) in enumerate(quats):
        # Clamp strictly within s14 range [-8192, 8191] (4096 = 1.0)
        comps = (w, z, y, x)
        word = 0
        for j, val in enumerate(comps):
            q14 = max(-8192, min(8191, round(val * 4096.0)))
            word |= (q14 & 0x3FFF) << (14 * j)
        delta = 1 if i < last else 0
        out += struct.pack("<Q", word | (delta << 56))
    return bytes(out)


def encode_type4_vec3(points: Sequence[Tuple[float, float, float]]) -> Tuple[bytes, bytes, Tuple[float, float, float, float]]:
    """Encode 3D position stream to MHGU LMT67 type=4 (3x u16 + u16 delta) with 32B bounds."""
    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    zs = [p[2] for p in points]
    mins = (min(xs), min(ys), min(zs), 0.0)
    spans = (
        max(max(xs) - mins[0], 1e-4),
        max(max(ys) - mins[1], 1e-4),
        max(max(zs) - mins[2], 1e-4),
        0.0,
    )
    bounds = struct.pack("<8f", *spans, *mins)
    out = bytearray()
    last = len(points) - 1
    for i, (x, y, z) in enumerate(points):
        r0 = max(8, min(65528, round(8.0 + (x - mins[0]) * 65520.0 / spans[0])))
        r1 = max(8, min(65528, round(8.0 + (y - mins[1]) * 65520.0 / spans[1])))
        r2 = max(8, min(65528, round(8.0 + (z - mins[2]) * 65520.0 / spans[2])))
        delta = 1 if i < last else 0
        out += struct.pack("<4H", r0, r1, r2, delta)
    ref = (points[0][0], points[0][1], points[0][2], 0.0)
    return bytes(out), bounds, ref


def retime_event_entries(entries: List[Tuple[int, int]], src_fc: int, dst_fc: int) -> List[Tuple[int, int]]:
    """Proportionally retime a single LMT67 event channel so durations sum to dst_fc."""
    if not entries:
        return [(0, dst_fc)]
    if src_fc == dst_fc and sum(d for _, d in entries) == dst_fc:
        return list(entries)
    if len(entries) == 1:
        return [(entries[0][0], dst_fc)]
    # Preserve trailing zero-mask sentinel (duration == 1) verbatim; scaling (0, 1)
    # proportionally creates multi-frame mask=0 gaps at the end of idle loops where weapons disappear.
    has_tail_sentinel = (entries[-1][0] == 0)
    if has_tail_sentinel:
        head = entries[:-1]
        if entries[-1][1] == 1:
            tail_dur = 1
        else:
            tail_dur = max(1, round(entries[-1][1] * dst_fc / max(1, src_fc)))
        avail = max(len(head), dst_fc - tail_dur)
        tail_dur = max(1, dst_fc - avail)
    else:
        head = entries
        avail = dst_fc
        tail_dur = 0

    src_head_sum = max(1, sum(d for _, d in head))
    scaled: List[Tuple[int, int]] = []
    acc = 0
    for idx, (mask, dur) in enumerate(head):
        if idx == len(head) - 1:
            nd = max(1, avail - acc)
        else:
            remain_slots = len(head) - 1 - idx
            nd = max(1, round(dur * avail / src_head_sum))
            nd = min(nd, avail - acc - remain_slots)
        scaled.append((mask, nd))
        acc += nd
    if has_tail_sentinel:
        scaled.append((0, dst_fc - acc))
    # Final safety clamp
    diff = dst_fc - sum(d for _, d in scaled)
    if diff != 0:
        m_last, d_last = scaled[-1]
        scaled[-1] = (m_last, d_last + diff)
    assert sum(d for _, d in scaled) == dst_fc and all(d > 0 for _, d in scaled)
    return scaled


def extract_and_retime_event_block(
    w11_buf: bytes, donor_slot: int, dst_fc: int, ch0_move_frame: Optional[int] = None
) -> Tuple[bytes, List[List[Tuple[int, int]]]]:
    """Read +0x34 event block (0x120 B) and 4 channel entry arrays from vanilla w11.lmt and retime to dst_fc."""
    mo = struct.unpack_from("<I", w11_buf, 8 + 4 * donor_slot)[0]
    if mo == 0:
        raise ValueError(f"Donor w11 slot {donor_slot} is empty")
    _, _, src_fc = struct.unpack_from("<III", w11_buf, mo)
    ev_off = struct.unpack_from("<I", w11_buf, mo + 0x34)[0]
    if ev_off == 0 or ev_off + 0x120 > len(w11_buf):
        raise ValueError(f"Donor w11 slot {donor_slot} missing valid event block")
    ev_hdr = bytes(w11_buf[ev_off:ev_off + 0x120])
    channels: List[List[Tuple[int, int]]] = []
    for ch_idx, rel in enumerate(EVENT_SLOT_OFFSETS):
        cnt, arr_off = struct.unpack_from("<II", w11_buf, ev_off + rel)
        ents = [struct.unpack_from("<II", w11_buf, arr_off + k * 8) for k in range(cnt)] if cnt > 0 else []
        if ch_idx == 0 and ch0_move_frame is not None and dst_fc >= 4 and donor_slot not in (2, 3):
            mf = max(1, min(dst_fc - 2, ch0_move_frame))
            channels.append([(0x3, mf), (0x7, dst_fc - 1 - mf), (0x0, 1)])
        else:
            channels.append(retime_event_entries(ents, src_fc, dst_fc))
    return ev_hdr, channels


def build_mhgu_lmt67(clips: Sequence[RetargetedClip], w11_buf: bytes, slot_count: int = OUT_SLOT_COUNT) -> bytes:
    out = bytearray()
    out += LMT67_MAGIC
    out += struct.pack("<H", slot_count)
    out += b"\x00" * (4 * slot_count)

    def alloc(size: int, align: int = 16) -> int:
        rem = len(out) % align
        if rem:
            out.extend(b"\x00" * (align - rem))
        off = len(out)
        out.extend(b"\x00" * size)
        return off

    for clip in clips:
        if not (0 <= clip.out_slot < slot_count):
            raise ValueError(f"out_slot {clip.out_slot} >= slot_count {slot_count}")
        hdr_off = alloc(0x40, 16)
        struct.pack_into("<I", out, 8 + 4 * clip.out_slot, hdr_off)

        trk_table_off = alloc(len(MHGU_TRACK_LAYOUT) * LMT67_TRACK_STRUCT.size, 16)
        fc = clip.frame_count
        dx = clip.root_positions[-1][0] - clip.root_positions[0][0]
        dy = clip.root_positions[-1][1] - clip.root_positions[0][1]
        dz = clip.root_positions[-1][2] - clip.root_positions[0][2]

        # Encode all 21 tracks
        for idx, (bone, usage) in enumerate(MHGU_TRACK_LAYOUT):
            rec_off = trk_table_off + idx * LMT67_TRACK_STRUCT.size
            if bone == 255 and usage == 4:
                is_static = all(
                    abs(p[0]) < 1e-4 and abs(p[1]) < 1e-4 and abs(p[2]) < 1e-4
                    for p in clip.root_positions
                )
                if is_static:
                    LMT67_TRACK_STRUCT.pack_into(
                        out, rec_off, 1, 4, 0, 255, 1.0, 0, 0, 0.0, 0.0, 0.0, 1.0, 0
                    )
                else:
                    raw, bounds, ref = encode_type4_vec3(clip.root_positions)
                    key_off = alloc(len(raw), 16)
                    out[key_off:key_off + len(raw)] = raw
                    bnd_off = alloc(len(bounds), 16)
                    out[bnd_off:bnd_off + len(bounds)] = bounds
                    LMT67_TRACK_STRUCT.pack_into(
                        out, rec_off, 4, 4, 0, 255, 1.0, len(raw), key_off, *ref, bnd_off
                    )
            elif bone == 0 and usage == 1:
                raw, bounds, ref = encode_type4_vec3(clip.hip_positions)
                key_off = alloc(len(raw), 16)
                out[key_off:key_off + len(raw)] = raw
                bnd_off = alloc(len(bounds), 16)
                out[bnd_off:bnd_off + len(bounds)] = bounds
                LMT67_TRACK_STRUCT.pack_into(
                    out, rec_off, 4, 1, 0, 0, 1.0, len(raw), key_off, *ref, bnd_off
                )
            elif usage == 0:
                quats = clip.rotations[bone]
                raw = encode_type6_quats(quats)
                key_off = alloc(len(raw), 16)
                out[key_off:key_off + len(raw)] = raw
                ref = quats[0]
                LMT67_TRACK_STRUCT.pack_into(
                    out, rec_off, 6, 0, 0, bone, 1.0, len(raw), key_off, *ref, 0
                )
            else:
                raise ValueError(f"Unexpected track layout entry {(bone, usage)}")

        # Copy and retime +0x34 4-channel frame event block
        ev_hdr, channels = extract_and_retime_event_block(w11_buf, clip.w11_donor, fc, clip.ch0_move_frame)
        ev_off = alloc(0x120, 16)
        out[ev_off:ev_off + 0x120] = ev_hdr
        for rel, ents in zip(EVENT_SLOT_OFFSETS, channels):
            arr_off = alloc(len(ents) * 8, 8)
            for k, (mask, dur) in enumerate(ents):
                struct.pack_into("<II", out, arr_off + k * 8, mask, dur)
            struct.pack_into("<II", out, ev_off + rel, len(ents), arr_off)

        # Write 0x40-byte motion entry header
        struct.pack_into("<IIIi", out, hdr_off + 0x00, trk_table_off, len(MHGU_TRACK_LAYOUT), fc, clip.loop_frame)
        struct.pack_into("<4f", out, hdr_off + 0x10, dx, dy, dz, 0.0)
        struct.pack_into("<4f", out, hdr_off + 0x20, 0.0, 0.0, 0.0, 1.0)
        struct.pack_into("<IIII", out, hdr_off + 0x30, 0x00800000, ev_off, 0, 0)

    return bytes(out)


# ---------------------------------------------------------------------------
# Self-Verification & Ground-Truth Calibration
# ---------------------------------------------------------------------------
def run_calibration_check(
    mhw_buf: bytes, w11_buf: bytes, mhw_skel: SkeletonData, mhgu_skel: SkeletonData
) -> Dict[str, float]:
    """Compare retargeted MHW slot 2 (shared identically with MHGU w11 slot 2) for ground-truth accuracy."""
    spec = ClipSpec(0, "CALIB_SLOT2", 2, 2, "Calibration shared clip")
    mhw_c = decode_mhw_lmt95_slot(mhw_buf, 2)
    gu_c = decode_mhgu_lmt67_slot(w11_buf, 2)
    ret = retarget_clip(spec, mhw_c, mhw_skel, mhgu_skel)

    rot_errs = []
    hip_errs = []
    root_errs = []
    fc = min(ret.frame_count, gu_c.frame_count)
    for f in range(fc):
        for gb in MHGU_TO_MHW_BONE:
            rot_errs.append(q_angle_deg(ret.rotations[gb][f], gu_c.rot[gb][f]))
        hip_errs.append(math.dist(ret.hip_positions[f], gu_c.pos[0][f][:3]))
        root_errs.append(math.dist(ret.root_positions[f], gu_c.pos[255][f][:3]))
    return {
        "slot2_rot_mean_deg": sum(rot_errs) / len(rot_errs),
        "slot2_rot_max_deg": max(rot_errs),
        "slot2_hip_max_cm": max(hip_errs),
        "slot2_root_max_cm": max(root_errs),
    }


def verify_roundtrip_lmt67(lmt_bytes: bytes, clips: Sequence[RetargetedClip]) -> Dict[str, float]:
    """Decode generated LMT67 back and measure max quantization roundtrip error across all clips."""
    max_q_err = 0.0
    max_hip_err = 0.0
    max_root_err = 0.0
    for clip in clips:
        dec = decode_mhgu_lmt67_slot(lmt_bytes, clip.out_slot)
        if dec.frame_count != clip.frame_count or dec.loop_frame != clip.loop_frame:
            raise ValueError(f"Roundtrip header mismatch on slot {clip.out_slot}")
        for f in range(clip.frame_count):
            for gb in MHGU_TO_MHW_BONE:
                err = q_angle_deg(clip.rotations[gb][f], dec.rot[gb][f])
                if err > max_q_err:
                    max_q_err = err
            he = math.dist(clip.hip_positions[f], dec.pos[0][f][:3])
            re = math.dist(clip.root_positions[f], dec.pos[255][f][:3])
            if he > max_hip_err:
                max_hip_err = he
            if re > max_root_err:
                max_root_err = re
    return {
        "roundtrip_rot_max_deg": max_q_err,
        "roundtrip_hip_max_cm": max_hip_err,
        "roundtrip_root_max_cm": max_root_err,
    }


def _quant_q_i16(q: Tuple[float, float, float, float]) -> Tuple[int, int, int, int]:
    return tuple(max(-32767, min(32767, int(round(c * 32767.0)))) for c in q)  # type: ignore


def generate_weapon_pose_header(
    clips: Sequence[RetargetedClip],
    mhw_skel: SkeletonData,
    mhgu_skel: SkeletonData,
    out_path: Path,
    slot_count: int = OUT_SLOT_COUNT,
) -> None:
    """Export compact int16-quantized hand-local weapon orientation deltas (MHW bone 30/47 -> MHGU 8/12)."""
    d_l = q_norm(q_mul(q_inv(mhgu_skel.rest_world_q.get(8, IDENT_Q)), mhw_skel.rest_world_q.get(8, IDENT_Q)))
    d_r = q_norm(q_mul(q_inv(mhgu_skel.rest_world_q.get(12, IDENT_Q)), mhw_skel.rest_world_q.get(12, IDENT_Q)))

    anim_pool: List[Tuple[int, int, int, int]] = []
    table: List[List[Tuple[int, int, int, Tuple[int, int, int, int]]]] = [
        [(0, 0, 0, (0, 0, 0, 32767)), (0, 0, 0, (0, 0, 0, 32767))] for _ in range(slot_count)
    ]

    summary_lines: List[str] = []
    for clip in clips:
        for hand_idx, qlist in enumerate((clip.weapon_delta_l, clip.weapon_delta_r)):
            if not qlist:
                continue
            max_from_id = max(q_angle_deg(q, IDENT_Q) for q in qlist)
            max_from_q0 = max(q_angle_deg(q, qlist[0]) for q in qlist)
            if max_from_id < 1.0:
                table[clip.out_slot][hand_idx] = (0, 0, 0, (0, 0, 0, 32767))
                mode_s = "NONE"
            elif max_from_q0 < 1.5:
                qi = _quant_q_i16(qlist[0])
                table[clip.out_slot][hand_idx] = (1, 0, 1, qi)
                mode_s = f"CONST({qlist[0][0]:+.3f},{qlist[0][1]:+.3f},{qlist[0][2]:+.3f},{qlist[0][3]:+.3f})"
            else:
                off = len(anim_pool)
                anim_pool.extend(_quant_q_i16(q) for q in qlist)
                table[clip.out_slot][hand_idx] = (2, off, len(qlist), _quant_q_i16(qlist[0]))
                mode_s = f"ANIM(off={off},n={len(qlist)},maxId={max_from_id:.1f}deg)"
            side = "L" if hand_idx == 0 else "R"
            summary_lines.append(f" *   slot {clip.out_slot:2d} {clip.enum_name:28s} {side}: {mode_s}")

    lines: List[str] = [
        "#pragma once",
        "/*",
        " * ============================================================================",
        " * AUTO-GENERATED by tools/retarget_mhw_w02_lmt.py — DO NOT EDIT BY HAND",
        " * MHW bone 30 (L_Weapon) & bone 47 (R_Weapon) -> MHGU Hand-Local Grip Deltas",
        " * Storage: int16_t quantized unit quaternions (1/32767)",
        f" *   D_left(bone 8)   = ({d_l[0]:+.6f}, {d_l[1]:+.6f}, {d_l[2]:+.6f}, {d_l[3]:+.6f})",
        f" *   D_right(bone 12) = ({d_r[0]:+.6f}, {d_r[1]:+.6f}, {d_r[2]:+.6f}, {d_r[3]:+.6f})",
        f" *   Total ANIM keyframes: {len(anim_pool)} ({len(anim_pool)*8} bytes)",
        " * ============================================================================",
        " */",
        "",
        "#include <stdint.h>",
        "#include <stdbool.h>",
        "",
        "#define WDB_WPOSE_NONE   0u",
        "#define WDB_WPOSE_CONST  1u",
        "#define WDB_WPOSE_ANIM   2u",
        f"#define WDB_WPOSE_SLOTS  {slot_count}u",
        "",
        "typedef struct WdbWeaponPoseTrack {",
        "    uint8_t  mode;",
        "    uint8_t  _pad;",
        "    uint16_t count;",
        "    uint32_t offset;",
        "    int16_t  const_q[4];   /* quantized (x, y, z, w) * 32767 */",
        "} WdbWeaponPoseTrack;",
        "",
    ]

    if anim_pool:
        lines.append(f"static const int16_t k_wdb_wpose_pool[{len(anim_pool)}][4] = {{")
        for i in range(0, len(anim_pool), 4):
            chunk = anim_pool[i:i + 4]
            row = ", ".join(f"{{{q[0]},{q[1]},{q[2]},{q[3]}}}" for q in chunk)
            lines.append(f"    {row},")
        lines.append("};")
    else:
        lines.append("static const int16_t k_wdb_wpose_pool[1][4] = { {0,0,0,32767} };")
    lines.append("")
    lines.append("static const WdbWeaponPoseTrack k_wdb_wpose_table[WDB_WPOSE_SLOTS][2] = {")
    for s in range(slot_count):
        e0 = table[s][0]
        e1 = table[s][1]
        lines.append(
            f"    {{ /* slot {s:2d} */ "
            f"{{ {e0[0]}u, 0u, {e0[2]}u, {e0[1]}u, {{ {e0[3][0]}, {e0[3][1]}, {e0[3][2]}, {e0[3][3]} }} }}, "
            f"{{ {e1[0]}u, 0u, {e1[2]}u, {e1[1]}u, {{ {e1[3][0]}, {e1[3][1]}, {e1[3][2]}, {e1[3][3]} }} }} }},"
        )
    lines.extend([
        "};",
        "",
        "/* Freestanding inverse sqrt (Newton-Raphson) */",
        "static inline float wdb_q_inv_sqrt(float x) {",
        "    if (!(x > 1e-12f)) return 1.0f;",
        "    union { float f; uint32_t u; } v;",
        "    v.f = x;",
        "    v.u = 0x5F3759DFu - (v.u >> 1);",
        "    float y = v.f;",
        "    y = y * (1.5f - 0.5f * x * y * y);",
        "    y = y * (1.5f - 0.5f * x * y * y);",
        "    return y;",
        "}",
        "",
        "static inline void wdb_q_mul_norm(const float a[4], const float b[4], float out[4]) {",
        "    float rx = a[3]*b[0] + a[0]*b[3] + a[1]*b[2] - a[2]*b[1];",
        "    float ry = a[3]*b[1] - a[0]*b[2] + a[1]*b[3] + a[2]*b[0];",
        "    float rz = a[3]*b[2] + a[0]*b[1] - a[1]*b[0] + a[2]*b[3];",
        "    float rw = a[3]*b[3] - a[0]*b[0] - a[1]*b[1] - a[2]*b[2];",
        "    float inv = wdb_q_inv_sqrt(rx*rx + ry*ry + rz*rz + rw*rw);",
        "    out[0] = rx * inv;",
        "    out[1] = ry * inv;",
        "    out[2] = rz * inv;",
        "    out[3] = rw * inv;",
        "}",
        "",
        "/* Returns true if a non-identity grip rotation delta applies. */",
        "static inline bool wdb_sample_weapon_pose_delta(uint32_t slot, uint32_t is_right, float anim_frame, float out_q[4]) {",
        "    out_q[0] = 0.0f; out_q[1] = 0.0f; out_q[2] = 0.0f; out_q[3] = 1.0f;",
        "    if (slot >= WDB_WPOSE_SLOTS || is_right > 1u) return false;",
        "    const WdbWeaponPoseTrack *tr = &k_wdb_wpose_table[slot][is_right];",
        "    if (tr->mode == WDB_WPOSE_NONE) return false;",
        "    const float k_inv = 1.0f / 32767.0f;",
        "    if (tr->mode == WDB_WPOSE_CONST) {",
        "        out_q[0] = (float)tr->const_q[0] * k_inv; out_q[1] = (float)tr->const_q[1] * k_inv;",
        "        out_q[2] = (float)tr->const_q[2] * k_inv; out_q[3] = (float)tr->const_q[3] * k_inv;",
        "        return true;",
        "    }",
        "    if (tr->count == 0u) return false;",
        "    float f = (anim_frame < 0.0f) ? 0.0f : anim_frame;",
        "    uint32_t last = (uint32_t)tr->count - 1u;",
        "    uint32_t i0 = (uint32_t)f;",
        "    if (i0 >= last) {",
        "        const int16_t *q = k_wdb_wpose_pool[tr->offset + last];",
        "        out_q[0] = (float)q[0] * k_inv; out_q[1] = (float)q[1] * k_inv;",
        "        out_q[2] = (float)q[2] * k_inv; out_q[3] = (float)q[3] * k_inv;",
        "        return true;",
        "    }",
        "    float t = f - (float)i0;",
        "    const int16_t *p0 = k_wdb_wpose_pool[tr->offset + i0];",
        "    const int16_t *p1 = k_wdb_wpose_pool[tr->offset + i0 + 1u];",
        "    float q0x = (float)p0[0] * k_inv, q0y = (float)p0[1] * k_inv, q0z = (float)p0[2] * k_inv, q0w = (float)p0[3] * k_inv;",
        "    float q1x = (float)p1[0] * k_inv, q1y = (float)p1[1] * k_inv, q1z = (float)p1[2] * k_inv, q1w = (float)p1[3] * k_inv;",
        "    float dot = q0x*q1x + q0y*q1y + q0z*q1z + q0w*q1w;",
        "    float s1 = (dot < 0.0f) ? -t : t;",
        "    float s0 = 1.0f - t;",
        "    float x = q0x*s0 + q1x*s1, y = q0y*s0 + q1y*s1, z = q0z*s0 + q1z*s1, w = q0w*s0 + q1w*s1;",
        "    float inv = wdb_q_inv_sqrt(x*x + y*y + z*z + w*w);",
        "    out_q[0] = x * inv; out_q[1] = y * inv; out_q[2] = z * inv; out_q[3] = w * inv;",
        "    return true;",
        "}",
        "",
    ])

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text("\n".join(lines), encoding="utf-8")


def generate_mot_ids_header(
    clips: Sequence[RetargetedClip],
    out_path: Path,
    slot_count: int = OUT_SLOT_COUNT,
) -> None:
    """Update src/world_db_mot_ids.h preserving SDK ABI sections 1..4 and regenerating enum/meta/lookup."""
    existing = out_path.read_text(encoding="utf-8")
    marker = "#define WDB_LMT_SLOT_COUNT"
    idx = existing.find(marker)
    if idx < 0:
        raise RuntimeError(f"Could not find '{marker}' in {out_path}")
    prefix = existing[:idx]

    lines: List[str] = [
        f"#define WDB_LMT_SLOT_COUNT           {slot_count}u",
        "",
        "#define WDB_ARV1_DESC_INIT { \\",
        "    WDB_ARC_NAMESPACE, (uint32_t)sizeof(WDB_ARC_NAMESPACE), \\",
        "    WDB_ARC_PATH,      (uint32_t)sizeof(WDB_ARC_PATH), \\",
        "    NULL,              0u \\",
        "}",
        "",
        "/* --------------------------------------------------------------------------",
        " * 5. Retargeted MHW w02_00.lmt -> MHGU LMT67 Motion Slot Catalog",
        f" *    AUTO-GENERATED by tools/retarget_mhw_w02_lmt.py ({len(clips)} clips)",
        " * -------------------------------------------------------------------------- */",
        "typedef enum WdbMotSlot {",
        "    WDB_MOT_NONE                  = 0,",
    ]
    for c in clips:
        dx = c.root_positions[-1][0] - c.root_positions[0][0]
        dz = c.root_positions[-1][2] - c.root_positions[0][2]
        lines.append(
            f"    {c.enum_name:30s}= {c.out_slot:2d}, /* MHW[{c.mhw_slot:3d}] {c.frame_count:3d}f lp={c.loop_frame:2d} root=({dx:+.1f},{dz:+.1f})cm */"
        )
    max_slot = max(c.out_slot for c in clips)
    lines.extend([
        f"    WDB_MOT_COUNT                 = {max_slot + 1}",
        "} WdbMotSlot;",
        "",
        "typedef struct WdbMotMeta {",
        "    uint8_t  slot;",
        "    uint16_t mhw_src_slot;",
        "    uint16_t w11_event_donor;",
        "    uint16_t frame_count;",
        "    int16_t  loop_frame;",
        "    float    root_dx;",
        "    float    root_dz;",
        "    float    hip_y0;",
        "    float    hip_y_end;",
        "} WdbMotMeta;",
        "",
        "static const WdbMotMeta k_wdb_mot_meta[WDB_MOT_COUNT] __attribute__((unused)) = {",
        "    { WDB_MOT_NONE, 0u, 0u, 0u, -1, 0.0f, 0.0f, 0.0f, 0.0f },",
    ])
    by_slot = {c.out_slot: c for c in clips}
    for s in range(1, max_slot + 1):
        c = by_slot.get(s)
        if c is None:
            lines.append(f"    {{ {s}u, 0u, 0u, 0u, -1, 0.0f, 0.0f, 0.0f, 0.0f }},")
        else:
            dx = c.root_positions[-1][0] - c.root_positions[0][0]
            dz = c.root_positions[-1][2] - c.root_positions[0][2]
            hy0 = c.hip_positions[0][1]
            hye = c.hip_positions[-1][1]
            lines.append(
                f"    {{ {c.enum_name}, {c.mhw_slot}u, {c.w11_donor}u, {c.frame_count}u, {c.loop_frame}, "
                f"{dx:.1f}f, {dz:.1f}f, {hy0:.1f}f, {hye:.1f}f }},"
            )
    lines.extend([
        "};",
        "",
        "/* O(1)-like lookup from MHW w02_00.lmt slot (0..383) to local WdbMotSlot (0 if absent) */",
        "static inline uint8_t wdb_slot_from_mhw(uint16_t mhw_slot) {",
        "    switch (mhw_slot) {",
    ])
    for c in clips:
        lines.append(f"        case {c.mhw_slot}u: return (uint8_t){c.enum_name};")
    lines.extend([
        "        default: return (uint8_t)WDB_MOT_NONE;",
        "    }",
        "}",
        "",
        "static inline uint16_t wdb_mhw_from_slot(uint8_t slot) {",
        "    if (slot == 0u || slot >= (uint8_t)WDB_MOT_COUNT) return 0u;",
        "    return k_wdb_mot_meta[slot].mhw_src_slot;",
        "}",
        "",
        "#ifdef __cplusplus",
        "}",
        "#endif",
        "",
    ])
    out_path.write_text(prefix + "\n".join(lines), encoding="utf-8")


def load_mhw_free_move_frames(events_json_path: Path) -> Dict[int, int]:
    """Read exact MHW PlMotionInput.mFlag bit 0 (free-move cancel frame) from parsed w02_00_lmt_events_227.json."""
    out: Dict[int, int] = {}
    if not events_json_path.exists():
        return out
    data = json.loads(events_json_path.read_text(encoding="utf-8"))
    for k, m in data.items():
        if not k.isdigit():
            continue
        slot = int(k)
        inp = m.get("events", {}).get("nTimelineParam::PlMotionInput", {})
        mf = inp.get("mFlag", [])
        for kf in mf:
            if len(kf) >= 2 and (int(kf[1]) & 0x1) != 0:
                f = int(round(float(kf[0])))
                if f > 0:
                    out[slot] = f
                    break
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description="Retarget MHW w02_00.lmt (v95) to MHGU LMT67 and pack world_db_mot.arc")
    ap.add_argument("--mhw-lmt", type=Path, default=DEFAULT_MHW_LMT)
    ap.add_argument("--mhw-mod3", type=Path, default=DEFAULT_MHW_MOD3)
    ap.add_argument("--mhgu-body-arc", type=Path, default=DEFAULT_MHGU_BODY_ARC)
    ap.add_argument("--mhgu-w11-arc", type=Path, default=DEFAULT_MHGU_W11_ARC)
    ap.add_argument("--out-arc", type=Path, default=DEFAULT_OUT_ARC)
    ap.add_argument("--out-wpose-h", type=Path, default=DEFAULT_OUT_WPOSE_H)
    ap.add_argument("--out-mot-ids-h", type=Path, default=DEFAULT_OUT_MOT_IDS_H)
    ap.add_argument("--events-json", type=Path, default=DEFAULT_LMT_EVENTS_JSON)
    ap.add_argument("--dump-lmt", type=Path, default=None, help="Optional raw LMT67 output path for lmt.mjs inspection")
    ap.add_argument("--json-report", type=Path, default=None, help="Optional JSON metrics report path")
    args = ap.parse_args()

    print("[1/5] Parsing MHW MOD3 & MHGU MOD skeletons...")
    mhw_skel = parse_mhw_mod3_skeleton(args.mhw_mod3)
    mhgu_skel = parse_mhgu_mod_skeleton(args.mhgu_body_arc)
    print(f"      MHW MOD3 bones={len(mhw_skel.parent_fn)} (FK vs invBind max_err={mhw_skel.fk_invbind_max_err:.6f})")
    print(f"      MHGU MOD bones={len(mhgu_skel.parent_fn)} (fn_ids={sorted(mhgu_skel.parent_fn)})")

    print("[2/5] Loading MHW w02_00.lmt (v95), vanilla MHGU w11.lmt (v67), and MHW freeMove frames...")
    mhw_buf = args.mhw_lmt.read_bytes()
    w11_buf = read_arc_entry(args.mhgu_w11_arc, r"player\mot\w11\w11", LMT_TYPE_HASH)
    free_move_map = load_mhw_free_move_frames(args.events_json)
    print(f"      Loaded {len(free_move_map)} exact MHW PlMotionInput.mFlag bit0 freeMove frames")

    calib = run_calibration_check(mhw_buf, w11_buf, mhw_skel, mhgu_skel)
    print(
        f"      Ground-truth calibration (shared slot 2): "
        f"rot mean={calib['slot2_rot_mean_deg']:.3f} deg, max={calib['slot2_rot_max_deg']:.3f} deg, "
        f"hip max={calib['slot2_hip_max_cm']:.3f} cm, root max={calib['slot2_root_max_cm']:.3f} cm"
    )

    print(f"[3/5] Retargeting {len(SELECTED_CLIPS)} World Dual Blades clips...")
    retargeted: List[RetargetedClip] = []
    for spec in SELECTED_CLIPS:
        eff_spec = spec
        if eff_spec.ch0_move_frame is None and spec.mhw_slot in free_move_map:
            eff_spec = ClipSpec(
                spec.out_slot, spec.enum_name, spec.mhw_slot,
                spec.w11_event_donor, spec.description, free_move_map[spec.mhw_slot],
                spec.start_frame,
            )
        mhw_clip = decode_mhw_lmt95_slot(mhw_buf, eff_spec.mhw_slot)
        if eff_spec.start_frame > 0:
            sf = eff_spec.start_frame
            mhw_clip.frame_count -= sf
            if mhw_clip.loop_frame >= 0:
                mhw_clip.loop_frame = max(0, mhw_clip.loop_frame - sf)
            mhw_clip.rot = {b: frames[sf:] for b, frames in mhw_clip.rot.items()}
            mhw_clip.pos = {b: frames[sf:] for b, frames in mhw_clip.pos.items()}
            if -1 in mhw_clip.pos and mhw_clip.pos[-1]:
                r0 = mhw_clip.pos[-1][0]
                mhw_clip.pos[-1] = [
                    (p[0] - r0[0], p[1] - r0[1], p[2] - r0[2], p[3])
                    for p in mhw_clip.pos[-1]
                ]
            if hasattr(mhw_clip, "scl") and mhw_clip.scl:
                mhw_clip.scl = {b: frames[sf:] for b, frames in mhw_clip.scl.items()}
        rc = retarget_clip(eff_spec, mhw_clip, mhw_skel, mhgu_skel)
        retargeted.append(rc)
        dx = rc.root_positions[-1][0] - rc.root_positions[0][0]
        dz = rc.root_positions[-1][2] - rc.root_positions[0][2]
        print(
            f"      out[{rc.out_slot:2d}] {rc.enum_name:29s} <- MHW[{rc.mhw_slot:3d}] "
            f"fc={rc.frame_count:3d} lp={rc.loop_frame:2d} root=({dx:+6.1f},{dz:+6.1f})cm "
            f"freeMv={str(rc.ch0_move_frame):>4s} maxStep={rc.max_step_deg:5.1f}deg/f"
        )

    print("[4/5] Encoding MHGU LMT67 & verifying roundtrip...")
    lmt67_bytes = build_mhgu_lmt67(retargeted, w11_buf, OUT_SLOT_COUNT)
    rt = verify_roundtrip_lmt67(lmt67_bytes, retargeted)
    print(
        f"      LMT67 size={len(lmt67_bytes)} B | roundtrip max err: "
        f"rot={rt['roundtrip_rot_max_deg']:.4f} deg, "
        f"hip={rt['roundtrip_hip_max_cm']:.4f} cm, "
        f"root={rt['roundtrip_root_max_cm']:.4f} cm"
    )

    if args.dump_lmt:
        args.dump_lmt.parent.mkdir(parents=True, exist_ok=True)
        args.dump_lmt.write_bytes(lmt67_bytes)
        print(f"      Dumped raw LMT67 -> {args.dump_lmt}")

    print(f"[5/5] Packing ARC v17 & exporting headers ...")
    arc_bytes = pack_arc_v17([(LMT_ENTRY_PATH, LMT_TYPE_HASH, lmt67_bytes)])
    args.out_arc.parent.mkdir(parents=True, exist_ok=True)
    args.out_arc.write_bytes(arc_bytes)
    back = read_arc_entry(args.out_arc, LMT_ENTRY_PATH, LMT_TYPE_HASH)
    if back != lmt67_bytes:
        raise RuntimeError("ARC self-check failed: inflated payload mismatch")
    print(f"      Wrote {args.out_arc} ({len(arc_bytes)} B, entry='{LMT_ENTRY_PATH}', hash={LMT_TYPE_HASH:#010x})")

    generate_weapon_pose_header(retargeted, mhw_skel, mhgu_skel, args.out_wpose_h, OUT_SLOT_COUNT)
    print(f"      Wrote {args.out_wpose_h} ({args.out_wpose_h.stat().st_size} B)")

    generate_mot_ids_header(retargeted, args.out_mot_ids_h, OUT_SLOT_COUNT)
    print(f"      Wrote {args.out_mot_ids_h} ({args.out_mot_ids_h.stat().st_size} B)")

    if args.json_report:
        report = {
            "mhw_lmt": str(args.mhw_lmt),
            "out_arc": str(args.out_arc),
            "lmt_entry": LMT_ENTRY_PATH,
            "lmt_size": len(lmt67_bytes),
            "arc_size": len(arc_bytes),
            "calibration": calib,
            "roundtrip": rt,
            "clips": [
                {
                    "out_slot": c.out_slot,
                    "enum_name": c.enum_name,
                    "mhw_slot": c.mhw_slot,
                    "w11_event_donor": c.w11_donor,
                    "frame_count": c.frame_count,
                    "loop_frame": c.loop_frame,
                    "root_dx": round(c.root_positions[-1][0] - c.root_positions[0][0], 2),
                    "root_dz": round(c.root_positions[-1][2] - c.root_positions[0][2], 2),
                    "hip_y0": round(c.hip_positions[0][1], 2),
                    "hip_y_end": round(c.hip_positions[-1][1], 2),
                    "max_step_deg": round(c.max_step_deg, 2),
                    "loop_err_deg": round(c.loop_err_deg, 2),
                }
                for c in retargeted
            ],
        }
        args.json_report.parent.mkdir(parents=True, exist_ok=True)
        args.json_report.write_text(json.dumps(report, indent=2, ensure_ascii=False), encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
