#!/usr/bin/env python3
"""
build_world_db_fx.py — Reproducible builder for MHGU World-Style Dual Blades
native red-black Demon Mode VFX archive (`arc/forge/world_db_fx.arc`).

Source master archive (vanilla MHGU 1.4.0, zero third-party mod dependency):
  d:/Games/V0.20.0/runtime/data/romfs/nativeNX/arc/player/quest/w11.arc

Design guarantees:
  1. 100% self-contained private namespace (`effect/pel/pl/world_db_fx` and
     `effect/world_db/*`) — zero path collision with vanilla `w11.arc`,
     `1-frontier-weapons/db.arc`, or any quest/monster ARC.
  2. Empirical binary recoloring with full offset + before/after audit log:
     - EFL\0 v0x20120306 emitter draw blocks: `drawOff + 0x48` & `drawOff + 0x4C`
       (little-endian uint32 RGBA `0xAABBGGRR`, verified identical to SetRGB1).
     - MRL\0 v34 material CBO slot `0x6C801214`: diffuse RGB (`+0x00..+0x08`)
       and emissive/rim RGB (`+0x10..+0x18`, verified at main_text+0x53B054).
  3. All PEL entries live in Section 2 (`sec2`) with `boneId = 0xFFFF` so
     `uPlayer::vt[0x138](player, pel_handle, 2, uid, req, group)` can emit any
     event at arbitrary world coordinates & yaw/pitch orientation.
"""

from __future__ import annotations

import argparse
import hashlib
import struct
import zlib
from pathlib import Path
from typing import Dict, List, Tuple

# MT Framework ARC v17 resource type hashes (MHGU 1.4.0)
KIND_TEX = 0x241F5DEB
KIND_MRL = 0x2749C8A8
KIND_EAN = 0x4E397417
KIND_MOD = 0x58A15856
KIND_PEL = 0x5A525C16
KIND_EFL = 0x6D5AE854

EFL_HEADER_SIZE = 0x30
EFL_VERSION = 0x20120306
PEL_VERSION = 15
MRL_CBO_SLOT_RGB1 = 0x6C801214

PRIVATE_PEL_PATH = "effect/pel/pl/world_db_fx"
PRIVATE_PREFIX = "effect/world_db/"
TENDER_PREFIX = "effect/wdb_td/"
VANILLA_BASE_PREFIX = "effect/base/"

DEFAULT_W11_ARC = Path(
    r"d:\Games\V0.20.0\runtime\data\romfs\nativeNX\arc\player\quest\w11.arc"
)
DEFAULT_OUT_ARC = (
    Path(__file__).resolve().parent.parent
    / "release"
    / "MHGU_World_DualBlades"
    / "romfs"
    / "nativeNX"
    / "arc"
    / "forge"
    / "world_db_fx.arc"
)


def rgba_u32(r: int, g: int, b: int, a: int) -> int:
    return (a << 24) | (b << 16) | (g << 8) | r


def unpack_rgba(v: int) -> Tuple[int, int, int, int]:
    return (v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF, (v >> 24) & 0xFF)


def fmt_rgba(v: int) -> str:
    r, g, b, a = unpack_rgba(v)
    return f"0x{v:08X} (R={r:3d},G={g:3d},B={b:3d},A={a:3d})"


def read_arc(path: Path) -> Dict[Tuple[str, int], Tuple[int, bytes]]:
    raw = path.read_bytes()
    if raw[:4] != b"ARC\0":
        raise ValueError(f"{path}: invalid ARC magic {raw[:4]!r}")
    ver, count = struct.unpack_from("<HH", raw, 4)
    if ver != 17:
        raise ValueError(f"{path}: unexpected ARC version {ver} (expected 17)")
    entries: Dict[Tuple[str, int], Tuple[int, bytes]] = {}
    for i in range(count):
        a = 12 + 80 * i
        name = raw[a : a + 64].split(b"\0")[0].decode("ascii").replace("\\", "/")
        kind, csize, flags, off = struct.unpack_from("<4I", raw, a + 64)
        usize = flags & 0x1FFFFFFF
        data = zlib.decompress(raw[off : off + csize])
        if len(data) != usize:
            raise ValueError(f"{name}: decompressed {len(data)} != expected {usize}")
        key = (name, kind)
        if key in entries:
            raise ValueError(f"Duplicate entry in source ARC: {key}")
        entries[key] = (flags, data)
    return entries


def pack_arc(entries: List[Tuple[str, int, bytes]]) -> bytes:
    """Pack ARC v17 with 16-byte aligned zlib streams and Windows backslash paths."""
    count = len(entries)
    header = bytearray(struct.pack("<4sHHI", b"ARC\0", 17, count, 0))
    table = bytearray(80 * count)
    body = bytearray()
    base_data_off = len(header) + len(table)

    for idx, (norm_name, kind, raw_data) in enumerate(entries):
        win_name = norm_name.replace("/", "\\").encode("ascii")
        if len(win_name) >= 64:
            raise ValueError(f"ARC entry name too long ({len(win_name)} >= 64): {norm_name}")
        cur_abs = base_data_off + len(body)
        pad = (-cur_abs) % 16
        if pad:
            body.extend(b"\0" * pad)
        data_off = base_data_off + len(body)
        comp = zlib.compress(raw_data, 9)
        body.extend(comp)
        flags = 0x40000000 | len(raw_data)
        at = 80 * idx
        table[at : at + len(win_name)] = win_name
        struct.pack_into("<4I", table, at + 64, kind, len(comp), flags, data_off)

    return bytes(header + table + body)


def parse_pel(raw: bytes) -> List[List[dict]]:
    if raw[:4] != b"PEL\0":
        raise ValueError("Invalid PEL magic")
    ver = struct.unpack_from("<I", raw, 4)[0]
    if ver != PEL_VERSION:
        raise ValueError(f"Unsupported PEL version {ver}")
    p = 8
    sections: List[List[dict]] = []
    for _ in range(3):
        cnt = struct.unpack_from("<I", raw, p)[0]
        p += 4
        rows = []
        for _ in range(cnt):
            l1 = raw[p]
            p += 1
            efl = raw[p : p + l1].decode("ascii")
            p += l1
            l2 = raw[p]
            p += 1
            col = raw[p : p + l2].decode("ascii")
            p += l2
            payload = bytearray(raw[p : p + 160])
            p += 160
            uid = struct.unpack_from("<H", payload, 0x30)[0]
            rows.append(dict(efl=efl, col=col, payload=payload, uid=uid))
        sections.append(rows)
    if p != len(raw):
        raise ValueError(f"PEL trailing bytes: {len(raw) - p}")
    return sections


def build_pel(sec0: List[dict], sec1: List[dict], sec2: List[dict]) -> bytes:
    out = bytearray(struct.pack("<4sI", b"PEL\0", PEL_VERSION))
    for rows in (sec0, sec1, sec2):
        out.extend(struct.pack("<I", len(rows)))
        for row in rows:
            efl_b = row["efl"].replace("/", "\\").encode("ascii")
            col_b = row["col"].replace("/", "\\").encode("ascii")
            assert len(efl_b) < 255 and len(col_b) < 255
            assert len(row["payload"]) == 160
            out.append(len(efl_b))
            out.extend(efl_b)
            out.append(len(col_b))
            out.extend(col_b)
            out.extend(row["payload"])
    return bytes(out)


def rewrite_efl_paths_and_recolor(
    src_data: bytes,
    dst_name: str,
    palette_fn,
    audit_log: List[str],
    dst_prefix_win: str = "effect\\world_db\\",
) -> Tuple[bytes, List[str]]:
    """
    1. Validate EFL\0 v0x20120306 header & payload length.
    2. Rewrite every `effect\\base\\*` fixed 64-byte string slot in-place to
       `dst_prefix_win` so dependencies never collide with vanilla ARC cache.
    3. Recolor every emitter's `drawOff + 0x48` and `drawOff + 0x4C` uint32 RGBA
       (`0xAABBGGRR`) via `palette_fn(emitter_idx, draw_type, grp_mask, old_c0, old_c1)`.
    """
    if src_data[:4] != b"EFL\0":
        raise ValueError(f"{dst_name}: invalid EFL magic")
    ver, pay_len = struct.unpack_from("<II", src_data, 4)
    if ver != EFL_VERSION or len(src_data) != EFL_HEADER_SIZE + pay_len:
        raise ValueError(f"{dst_name}: EFL header/size mismatch")

    buf = bytearray(src_data)
    em_count = struct.unpack_from("<H", buf, 0x10)[0]

    # Step A: Rewrite embedded `effect\base\...` strings in-place (64-byte slots verified)
    base_refs: List[str] = []
    pos = EFL_HEADER_SIZE
    needle = b"effect\\base\\"
    while True:
        idx = buf.find(needle, pos)
        if idx == -1:
            break
        end = buf.find(b"\0", idx)
        if end == -1 or end - idx >= 64:
            raise ValueError(f"{dst_name}: unterminated or oversized string at 0x{idx:x}")
        old_s = buf[idx:end].decode("ascii")
        rel_leaf = old_s[len("effect\\base\\") :]
        new_s = dst_prefix_win + rel_leaf
        new_b = new_s.encode("ascii")
        # Verify target zero-padded capacity without touching non-zero bytes
        avail = end - idx
        while idx + avail < len(buf) and avail < 64 and buf[idx + avail] == 0:
            avail += 1
        if len(new_b) >= avail:
            raise ValueError(
                f"{dst_name}: rewritten path {new_s!r} ({len(new_b)}B) >= slot {avail}B at 0x{idx:x}"
            )
        buf[idx : idx + len(new_b)] = new_b
        buf[idx + len(new_b) : idx + avail] = b"\0" * (avail - len(new_b))
        base_refs.append(VANILLA_BASE_PREFIX + rel_leaf.replace("\\", "/"))
        pos = idx + avail

    # Step B: Recolor emitter draw blocks at drawOff + 0x48 and drawOff + 0x4C
    # Note: Multiple emitters in an EFL can share the same drawOff (e.g. w11_510 em[0]&em[1],
    # w11_501 em[0]&em[1]); track written drawOffs so each shared block is patched once deterministically.
    patched_draw_offs: Dict[int, Tuple[int, int]] = {}
    for ei in range(em_count):
        desc_off = EFL_HEADER_SIZE + ei * 16
        w0, w1, _w2, _w3 = struct.unpack_from("<4I", buf, desc_off)
        core_off = w0 >> 8
        draw_off = w1 >> 8
        draw_type = w1 & 0xFF
        grp_mask = struct.unpack_from("<I", buf, EFL_HEADER_SIZE + core_off)[0] if core_off else 0
        if not draw_off:
            continue
        abs_c0 = EFL_HEADER_SIZE + draw_off + 0x48
        abs_c1 = EFL_HEADER_SIZE + draw_off + 0x4C
        if draw_off in patched_draw_offs:
            prev_ei, prev_c0 = patched_draw_offs[draw_off]
            audit_log.append(
                f"  [EFL] {dst_name:32s} em[{ei:2d}] dt={draw_type:2d} grp=0x{grp_mask:08X} "
                f"file+0x{abs_c0:04X}/+0x{abs_c1:04X}: (shared drawOff with em[{prev_ei}], kept {fmt_rgba(prev_c0)})"
            )
            continue
        old_c0, old_c1 = struct.unpack_from("<II", buf, abs_c0)
        new_c0, new_c1 = palette_fn(ei, draw_type, grp_mask, old_c0, old_c1)
        struct.pack_into("<II", buf, abs_c0, new_c0, new_c1)
        patched_draw_offs[draw_off] = (ei, new_c0)
        audit_log.append(
            f"  [EFL] {dst_name:32s} em[{ei:2d}] dt={draw_type:2d} grp=0x{grp_mask:08X} "
            f"file+0x{abs_c0:04X}/+0x{abs_c1:04X}: {fmt_rgba(old_c0)} -> {fmt_rgba(new_c0)}"
        )

    return bytes(buf), sorted(set(base_refs))


def rewrite_mrl_paths_and_tint(
    src_data: bytes,
    norm_dst_name: str,
    tint_diffuse: Tuple[float, float, float] | None,
    tint_emissive: Tuple[float, float, float] | None,
    audit_log: List[str],
    dst_prefix_win: str = "effect\\world_db\\",
) -> Tuple[bytes, List[str]]:
    """
    1. Validate MRL\0 v34 header.
    2. Rewrite texTable entries `effect\\base\\*` -> `dst_prefix_win` (64-byte slots).
    3. Optionally apply tint to CBO slot `0x6C801214`:
       - +0x00..+0x08 (`f[0..2]` diffuse RGB, preserving `f[3]` alpha)
       - +0x10..+0x18 (`f[4..6]` emissive/rim RGB, verified at SetRGB1 +0x53B054)
    """
    if src_data[:4] != b"MRL\0":
        raise ValueError(f"{norm_dst_name}: invalid MRL magic")
    ver, mat_cnt, tex_cnt, _, tex_off, mat_off = struct.unpack_from("<6I", src_data, 4)
    if ver != 34:
        raise ValueError(f"{norm_dst_name}: unexpected MRL version {ver}")

    buf = bytearray(src_data)
    tex_refs: List[str] = []

    for ti in range(tex_cnt):
        path_off = tex_off + ti * 76 + 12
        old_s = buf[path_off : path_off + 64].split(b"\0")[0].decode("ascii")
        if old_s.startswith("effect\\base\\"):
            leaf = old_s[len("effect\\base\\") :]
            new_s = dst_prefix_win + leaf
            new_b = new_s.encode("ascii")
            if len(new_b) >= 64:
                raise ValueError(f"{norm_dst_name}: MRL tex path >= 64B: {new_s}")
            buf[path_off : path_off + 64] = new_b + b"\0" * (64 - len(new_b))
            tex_refs.append(VANILLA_BASE_PREFIX + leaf.replace("\\", "/"))
        elif old_s:
            tex_refs.append(old_s.replace("\\", "/"))

    if tint_diffuse is not None or tint_emissive is not None:
        for mi in range(mat_cnt):
            mbase = mat_off + mi * 60
            rcnt = struct.unpack_from("<I", buf, mbase + 24)[0] & 0xFFF
            bstart = struct.unpack_from("<I", buf, mbase + 52)[0]
            for ri in range(rcnt):
                eb = bstart + ri * 12
                if (buf[eb] & 0xF) != 1:
                    continue
                val, slot = struct.unpack_from("<II", buf, eb + 4)
                if slot != MRL_CBO_SLOT_RGB1:
                    continue
                cbo_abs = bstart + val
                old_d = struct.unpack_from("<4f", buf, cbo_abs)
                old_e = struct.unpack_from("<4f", buf, cbo_abs + 16)
                new_d = (
                    (tint_diffuse[0], tint_diffuse[1], tint_diffuse[2], old_d[3])
                    if tint_diffuse is not None
                    else old_d
                )
                new_e = (
                    (tint_emissive[0], tint_emissive[1], tint_emissive[2], old_e[3])
                    if tint_emissive is not None
                    else old_e
                )
                struct.pack_into("<4f", buf, cbo_abs, *new_d)
                struct.pack_into("<4f", buf, cbo_abs + 16, *new_e)
                audit_log.append(
                    f"  [MRL] {norm_dst_name:32s} mat[{mi}] slot=0x{slot:08X} "
                    f"file+0x{cbo_abs:04X}: diff={[round(x,2) for x in old_d[:3]]}->{[round(x,2) for x in new_d[:3]]} "
                    f"file+0x{cbo_abs+16:04X}: emis={[round(x,2) for x in old_e[:3]]}->{[round(x,2) for x in new_e[:3]]}"
                )

    return bytes(buf), sorted(set(tex_refs))


# ---------------------------------------------------------------------------
# Restrained MHW-Aligned Color Palettes (Translucent Silver-Rose & Subtle Mist)
# Aligned to 20fps MHW video observations: thin translucent silver-white arcs
# with faint rose/crimson rim, slim dash wind streaks, zero heavy black-red smoke.
# ---------------------------------------------------------------------------

def pal_demon_burst(ei: int, _dt: int, grp: int, old0: int, _old1: int) -> Tuple[int, int]:
    """w11_500 -> wdb_demon_burst: subtle close-body coral-pink Fresnel glow + fine embers, no heavy smoke."""
    _, _, _, a = unpack_rgba(old0)
    if grp == 1:
        # em[0], em[5]: outer mist -> very faint dark-rose wisp (almost invisible, no dark fog)
        if ei in (0, 5):
            c = rgba_u32(145, 42, 54, min(a, 28))
        # em[3]: center flash -> soft coral-pink body sheen (low alpha, no screen flash)
        elif ei == 3:
            c = rgba_u32(255, 168, 178, 95)
        # em[1], em[2], em[4]: fine rising warm orange-red pinprick embers
        elif ei == 1:
            c = rgba_u32(235, 92, 98, min(a, 85))
        elif ei == 2:
            c = rgba_u32(215, 72, 82, min(a, 70))
        else:
            c = rgba_u32(180, 52, 64, min(a, 50))
    else:
        # grp == 2 (unused flame pillar; kept ultra-faint if ever emitted)
        c = rgba_u32(210, 70, 82, min(a, 45))
    return c, c


def pal_demon_dash(ei: int, _dt: int, _grp: int, old0: int, _old1: int) -> Tuple[int, int]:
    """w11_510 -> wdb_demon_dash: 3-5 thin translucent crimson airflow streaks, near-zero smoke."""
    _, _, _, a = unpack_rgba(old0)
    if ei in (0, 1):
        c = rgba_u32(225, 72, 86, min(a, 82))   # slim translucent crimson wind lines
    elif ei == 2:
        c = rgba_u32(195, 58, 70, min(a, 52))   # faint trailing wisps
    else:
        c = rgba_u32(95, 22, 30, min(a, 22))    # ultra-thin shoulder mist only (was opaque 185!)
    return c, c


def pal_demon_slash(ei: int, _dt: int, _grp: int, old0: int, _old1: int) -> Tuple[int, int]:
    """w11_000 -> wdb_demon_slash: MHW thin translucent silver-white blade arc with faint rose edge."""
    # em[0,1,3,4,5]: main curved blade trail -> crisp translucent silver-white + faint rose tint (~22% opacity)
    # em[2,6,7,8]: secondary cm120_005 ring/sweep -> silenced (alpha=0) to eliminate bulky rings/smoke
    if ei in (0, 1, 3, 4, 5):
        c = rgba_u32(235, 178, 188, 62)
    else:
        c = rgba_u32(180, 72, 86, 0)
    return c, c


def pal_flurry_slash(ei: int, _dt: int, _grp: int, old0: int, _old1: int) -> Tuple[int, int]:
    """w11_000 -> wdb_flurry_slash: clean MHW Blade Dance / Sixfold translucent silver-rose arc (~28% opacity)."""
    if ei in (0, 1, 3, 4, 5):
        c = rgba_u32(242, 168, 180, 72)         # 0x00100000 / 0x00200000 flurry arcs
    elif ei in (6, 8):
        c = rgba_u32(245, 158, 170, 78)         # 0x40000000 finisher & 0x80000000 heavy/sixfold arc
    else:
        c = rgba_u32(190, 64, 78, 0)            # silence em[2] cross ring & em[7] duplicate shadow layer
    return c, c


def pal_spin_impact(ei: int, _dt: int, _grp: int, old0: int, _old1: int) -> Tuple[int, int]:
    """w11_501 -> wdb_spin_impact: light translucent silver-rose whirlwind streak, zero dark smoke."""
    _, _, _, a = unpack_rgba(old0)
    if ei in (0, 1, 2):
        c = rgba_u32(232, 148, 160, min(a, 64))
    elif ei in (3, 4, 12):
        c = rgba_u32(120, 32, 42, 0)            # strip heavy shadow haze
    else:
        c = rgba_u32(220, 118, 130, min(a, 42)) # subtle fine sparks
    return c, c


def pal_parry_flash(ei: int, _dt: int, _grp: int, old0: int, _old1: int) -> Tuple[int, int]:
    """cm001_520 -> wdb_parry_flash: heavily toned down (unused in MHW restrained profile)."""
    _, _, _, a = unpack_rgba(old0)
    c = rgba_u32(245, 165, 175, min(a, 48))
    return c, c


# ---------------------------------------------------------------------------
# Tenderized Part Palettes (Luminous Amber-Gold Mist + Bright White-Gold Sparks)
# Zero black smoke so tenderized parts stay unmistakable even on Hyper monsters.
# ---------------------------------------------------------------------------

def pal_tender_aura(ei: int, _dt: int, grp: int, _old0: int, _old1: int) -> Tuple[int, int]:
    """w11_500 -> wdb_tender_aura: single clean translucent white glow only (zero sparks/swirl/smoke)."""
    if grp == 1 and ei == 3:
        # Keep ONLY em[3] soft circular center glow in pure translucent white
        c = rgba_u32(255, 255, 255, 76)
    else:
        # Silence all dynamic sparks, embers, mist swirls, and grp=2 bursts
        c = rgba_u32(255, 255, 255, 0)
    return c, c


def pal_tender_burst(_ei: int, _dt: int, _grp: int, _old0: int, _old1: int) -> Tuple[int, int]:
    """w11_501 -> wdb_tender_burst: silenced (no dynamic burst)."""
    c = rgba_u32(255, 255, 255, 0)
    return c, c


def pal_tender_flash(_ei: int, _dt: int, _grp: int, _old0: int, _old1: int) -> Tuple[int, int]:
    """cm001_520 -> wdb_tender_flash: silenced (no dynamic flash)."""
    c = rgba_u32(255, 255, 255, 0)
    return c, c


def make_pel_row(
    template_row: dict,
    efl_path: str,
    uid: int,
    p48_mask: int,
    scale: Tuple[float, float, float],
    offset: Tuple[float, float, float] = (0.0, 0.0, 0.0),
    rate: float = 1.0,
    alpha_scale: float = 1.0,
    bone_id: int = 0xFFFF,
    f34: int | None = None,
    f38: int | None = None,
) -> dict:
    st = bytearray(template_row["payload"])
    struct.pack_into("<3f", st, 0x00, *offset)
    struct.pack_into("<3f", st, 0x20, *scale)
    struct.pack_into("<HH", st, 0x30, uid, bone_id)
    if f34 is not None:
        struct.pack_into("<I", st, 0x34, f34)
    if f38 is not None:
        struct.pack_into("<I", st, 0x38, f38)
    struct.pack_into("<I", st, 0x48, p48_mask)
    struct.pack_into("<f", st, 0x78, rate)
    struct.pack_into("<f", st, 0x9C, alpha_scale)
    return dict(efl=efl_path, col="", payload=st, uid=uid)


def build_archive(w11_path: Path, out_path: Path) -> None:
    print(f"[build_world_db_fx] Reading master archive: {w11_path}")
    w11 = read_arc(w11_path)

    # Parse vanilla w11_000 PEL to extract verified 160B row templates
    w11_pel_secs = parse_pel(w11[("effect/pel/pl/w11_000", KIND_PEL)][1])
    sec1_by_uid = {r["uid"]: r for r in w11_pel_secs[1]}
    sec2_by_uid = {r["uid"]: r for r in w11_pel_secs[2]}

    audit_log: List[str] = []
    private_efls: List[Tuple[str, bytes]] = []
    needed_vanilla_base: set[str] = set()
    needed_tender_base: set[str] = set()

    efl_specs = [
        ("effect/world_db/wdb_demon_burst", "effect/pl/w11/w11_500", pal_demon_burst),
        ("effect/world_db/wdb_demon_dash", "effect/pl/w11/w11_510", pal_demon_dash),
        ("effect/world_db/wdb_demon_slash", "effect/pl/w11/w11_000", pal_demon_slash),
        ("effect/world_db/wdb_flurry_slash", "effect/pl/w11/w11_000", pal_flurry_slash),
        ("effect/world_db/wdb_spin_impact", "effect/pl/w11/w11_501", pal_spin_impact),
        ("effect/world_db/wdb_parry_flash", "effect/cm/cm001_520", pal_parry_flash),
    ]

    for dst_efl, src_efl, pal_fn in efl_specs:
        raw_efl = w11[(src_efl, KIND_EFL)][1]
        patched_efl, refs = rewrite_efl_paths_and_recolor(
            raw_efl, dst_efl, pal_fn, audit_log, dst_prefix_win="effect\\world_db\\"
        )
        private_efls.append((dst_efl, patched_efl))
        needed_vanilla_base.update(refs)

    tender_efl_specs = [
        ("effect/wdb_td/wdb_tender_aura", "effect/pl/w11/w11_500", pal_tender_aura),
        ("effect/wdb_td/wdb_tender_burst", "effect/pl/w11/w11_501", pal_tender_burst),
        ("effect/wdb_td/wdb_tender_flash", "effect/cm/cm001_520", pal_tender_flash),
    ]

    for dst_efl, src_efl, pal_fn in tender_efl_specs:
        raw_efl = w11[(src_efl, KIND_EFL)][1]
        patched_efl, refs = rewrite_efl_paths_and_recolor(
            raw_efl, dst_efl, pal_fn, audit_log, dst_prefix_win="effect\\wdb_td\\"
        )
        private_efls.append((dst_efl, patched_efl))
        needed_tender_base.update(refs)

    # MRLs: soft translucent silver-rose tint (matching MHW clean blade trails, no heavy neon bloom)
    mrl_tint_map = {
        "effect/base/cm011_000": ((0.95, 0.72, 0.76), (0.65, 0.32, 0.38)),
        "effect/base/cm120_005": ((0.75, 0.45, 0.50), (0.35, 0.14, 0.18)),
        "effect/base/cm150_002": ((0.92, 0.58, 0.64), (0.55, 0.24, 0.28)),
        "effect/base/cm150_001": ((0.90, 0.58, 0.64), (0.50, 0.22, 0.26)),
    }

    # Tenderized MRLs: pure neutral translucent white
    tender_mrl_tint_map = {
        "effect/base/cm150_002": ((1.00, 1.00, 1.00), (0.85, 0.85, 0.85)),
        "effect/base/cm150_001": ((1.00, 1.00, 1.00), (0.85, 0.85, 0.85)),
    }

    # Transitively resolve all MOD/MRL/EAN/TEX dependencies from w11.arc into private namespaces
    dep_entries: Dict[Tuple[str, int], bytes] = {}

    def resolve_namespace(seed_refs: set[str], dst_prefix: str, dst_prefix_win: str, tint_map: dict) -> None:
        queue = sorted(seed_refs)
        seen: set[str] = set()
        while queue:
            src_norm = queue.pop(0)
            if src_norm in seen:
                continue
            seen.add(src_norm)
            if not src_norm.startswith(VANILLA_BASE_PREFIX):
                raise ValueError(f"Unexpected non-base dependency path: {src_norm}")
            dst_norm = dst_prefix + src_norm[len(VANILLA_BASE_PREFIX) :]

            matched_any = False
            for (n, kind), (_flags, data) in w11.items():
                if n != src_norm:
                    continue
                matched_any = True
                if kind == KIND_MRL:
                    t_diff, t_emis = tint_map.get(src_norm, (None, None))
                    patched_mrl, tex_refs = rewrite_mrl_paths_and_tint(
                        data, dst_norm, t_diff, t_emis, audit_log, dst_prefix_win=dst_prefix_win
                    )
                    dep_entries[(dst_norm, kind)] = patched_mrl
                    for tr in tex_refs:
                        if tr not in seen:
                            queue.append(tr)
                else:
                    dep_entries[(dst_norm, kind)] = data

            if not matched_any:
                raise FileNotFoundError(f"Dependency {src_norm} missing from {w11_path}")

    resolve_namespace(needed_vanilla_base, PRIVATE_PREFIX, "effect\\world_db\\", mrl_tint_map)
    resolve_namespace(needed_tender_base, TENDER_PREFIX, "effect\\wdb_td\\", tender_mrl_tint_map)

    # Build private PEL `effect/pel/pl/world_db_fx` (all entries in sec2, boneId = 0xFFFF)
    tpl_burst = sec2_by_uid[500]
    tpl_dash = sec2_by_uid[551]
    tpl_spin = sec2_by_uid[510]
    tpl_flash = sec2_by_uid[520]
    tpl_slash = sec1_by_uid[2]

    pel_sec2 = [
        # Demon Mode Activation (subtle close-body mist + fine embers, radius < 0.5 body width)
        make_pel_row(tpl_burst, "effect/world_db/wdb_demon_burst", 0x3D00, 0x00000001, (0.42, 0.42, 0.42), rate=1.15, alpha_scale=0.55, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_burst, "effect/world_db/wdb_demon_burst", 0x3D01, 0x00000002, (0.35, 0.35, 0.35), rate=1.10, alpha_scale=0.35, f34=0x04000001, f38=0x00000000),
        # Demon / Archdemon Aura Pulse (kept minimal; disabled at runtime to match MHW)
        make_pel_row(tpl_dash,  "effect/world_db/wdb_demon_dash",  0x3D02, 0x00000002, (0.35, 0.35, 0.35), rate=1.00, alpha_scale=0.35, f34=0x04000001, f38=0x00000000),
        # Demon Dash (thin translucent crimson slipstream lines, no cross flash)
        make_pel_row(tpl_dash,  "effect/world_db/wdb_demon_dash",  0x3D03, 0x00000002, (0.48, 0.48, 0.48), rate=1.25, alpha_scale=0.50, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_flash, "effect/world_db/wdb_parry_flash", 0x3D04, 0x00000001, (0.25, 0.25, 0.25), rate=1.25, alpha_scale=0.25, f34=0x00010001, f38=0x00000000),
        # Spin Rush (clean thin translucent wind swirl)
        make_pel_row(tpl_spin,  "effect/world_db/wdb_spin_impact", 0x3D05, 0x00000002, (0.45, 0.45, 0.45), rate=1.20, alpha_scale=0.45, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_spin,  "effect/world_db/wdb_spin_impact", 0x3D06, 0x00000001, (0.35, 0.35, 0.35), rate=1.15, alpha_scale=0.35, f34=0x04000001, f38=0x00000000),
        # Demon Slash Arcs (thin translucent silver-rose blade trails)
        make_pel_row(tpl_slash, "effect/world_db/wdb_demon_slash", 0x3D07, 0x00000001, (0.55, 0.55, 0.55), rate=1.15, alpha_scale=0.40, f34=0x00000001, f38=0x00000000),
        make_pel_row(tpl_slash, "effect/world_db/wdb_demon_slash", 0x3D08, 0x00000002, (0.55, 0.55, 0.55), rate=1.15, alpha_scale=0.40, f34=0x00000001, f38=0x00000000),
        make_pel_row(tpl_slash, "effect/world_db/wdb_demon_slash", 0x3D09, 0x00000400, (0.45, 0.45, 0.45), rate=1.15, alpha_scale=0.30, f34=0x00000001, f38=0x00000000),
        # Blade Dance (clean thin translucent arcs, zero screen clutter)
        make_pel_row(tpl_slash, "effect/world_db/wdb_flurry_slash", 0x3D0A, 0x00100000, (0.55, 0.55, 0.55), rate=1.20, alpha_scale=0.42, f34=0x00000001, f38=0x00000000),
        make_pel_row(tpl_slash, "effect/world_db/wdb_flurry_slash", 0x3D0B, 0x00200000, (0.55, 0.55, 0.55), rate=1.20, alpha_scale=0.42, f34=0x00000001, f38=0x00000000),
        make_pel_row(tpl_slash, "effect/world_db/wdb_flurry_slash", 0x3D0C, 0x40000000, (0.65, 0.65, 0.65), rate=1.10, alpha_scale=0.48, f34=0x00000001, f38=0x00000000),
        # Heavy / Sixfold Slash (thin translucent silver-rose arc)
        make_pel_row(tpl_slash, "effect/world_db/wdb_flurry_slash", 0x3D0D, 0x80000000, (0.60, 0.60, 0.60), rate=1.15, alpha_scale=0.45, f34=0x00000001, f38=0x00000000),
        make_pel_row(tpl_flash, "effect/world_db/wdb_parry_flash",  0x3D0E, 0x00000001, (0.30, 0.30, 0.30), rate=1.15, alpha_scale=0.25, f34=0x00010001, f38=0x00000000),
        # Tenderized Monster Part VFX (Clean Static Translucent White Glow, 3 Scale Tiers)
        make_pel_row(tpl_spin,  "effect/wdb_td/wdb_tender_burst",   0x3D0F, 0x00000002, (0.40, 0.40, 0.40), rate=1.00, alpha_scale=0.00, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_spin,  "effect/wdb_td/wdb_tender_burst",   0x3D10, 0x00000002, (0.56, 0.56, 0.56), rate=1.00, alpha_scale=0.00, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_spin,  "effect/wdb_td/wdb_tender_burst",   0x3D11, 0x00000002, (0.78, 0.78, 0.78), rate=1.00, alpha_scale=0.00, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_burst, "effect/wdb_td/wdb_tender_aura",    0x3D12, 0x00000001, (0.46, 0.46, 0.46), rate=0.65, alpha_scale=0.42, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_burst, "effect/wdb_td/wdb_tender_aura",    0x3D13, 0x00000001, (0.68, 0.68, 0.68), rate=0.65, alpha_scale=0.46, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_burst, "effect/wdb_td/wdb_tender_aura",    0x3D14, 0x00000001, (0.96, 0.96, 0.96), rate=0.65, alpha_scale=0.50, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_burst, "effect/wdb_td/wdb_tender_aura",    0x3D15, 0x00000002, (0.46, 0.46, 0.46), rate=0.65, alpha_scale=0.00, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_burst, "effect/wdb_td/wdb_tender_aura",    0x3D16, 0x00000002, (0.68, 0.68, 0.68), rate=0.65, alpha_scale=0.00, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_burst, "effect/wdb_td/wdb_tender_aura",    0x3D17, 0x00000002, (0.96, 0.96, 0.96), rate=0.65, alpha_scale=0.00, f34=0x04000001, f38=0x00000000),
        make_pel_row(tpl_flash, "effect/wdb_td/wdb_tender_flash",   0x3D18, 0x00000001, (0.44, 0.44, 0.44), rate=1.00, alpha_scale=0.00, f34=0x00010001, f38=0x00000000),
    ]
    pel_bytes = build_pel([], [], pel_sec2)

    # Order entries cleanly: TEX -> MRL -> MOD -> EAN -> EFL -> PEL (load dependencies before consumers)
    kind_order = {
        KIND_TEX: 0,
        KIND_MRL: 1,
        KIND_MOD: 2,
        KIND_EAN: 3,
        KIND_EFL: 4,
        KIND_PEL: 5,
    }
    arc_entries: List[Tuple[str, int, bytes]] = []
    for (name, kind), data in sorted(
        dep_entries.items(), key=lambda kv: (kind_order.get(kv[0][1], 9), kv[0][0])
    ):
        arc_entries.append((name, kind, data))
    for name, data in private_efls:
        arc_entries.append((name, KIND_EFL, data))
    arc_entries.append((PRIVATE_PEL_PATH, KIND_PEL, pel_bytes))

    # Zero-collision guard against vanilla w11.arc
    vanilla_keys = set(w11.keys())
    for name, kind, _ in arc_entries:
        if (name, kind) in vanilla_keys:
            raise RuntimeError(f"COLLISION with vanilla w11.arc: {(name, hex(kind))}")

    arc_bytes = pack_arc(arc_entries)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(arc_bytes)

    sha = hashlib.sha256(arc_bytes).hexdigest()
    print(f"\n=== Recolor Audit Log ({len(audit_log)} channel writes) ===")
    for line in audit_log:
        print(line)
    print("\n=== Archive Build Summary ===")
    print(f"  Output ARC       : {out_path}")
    print(f"  Total entries    : {len(arc_entries)} (deps={len(dep_entries)}, EFL={len(private_efls)}, PEL=1)")
    print(f"  PEL sec2 UIDs    : {len(pel_sec2)} (0x3D00..0x{0x3D00 + len(pel_sec2) - 1:04X})")
    print(f"  Compressed size  : {len(arc_bytes):,} bytes ({len(arc_bytes)/1024:.1f} KB)")
    print(f"  SHA-256          : {sha}")
    print("  Vanilla collision: 0 (verified against all 202 entries of w11.arc)")


def main() -> None:
    ap = argparse.ArgumentParser(description="Build MHGU World Dual Blades native VFX ARC")
    ap.add_argument("--w11", type=Path, default=DEFAULT_W11_ARC, help="Path to vanilla w11.arc")
    ap.add_argument("--out", type=Path, default=DEFAULT_OUT_ARC, help="Output world_db_fx.arc path")
    args = ap.parse_args()
    build_archive(args.w11, args.out)


if __name__ == "__main__":
    main()
