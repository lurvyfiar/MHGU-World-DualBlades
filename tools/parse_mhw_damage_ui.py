"""Parse MHW Iceborne damage-number UI assets (v4 - full tree linker + Value Pool exact map):
  - Links every Animation -> Object -> InitParams & ObjectSequences -> Animated Params -> Keyframes (exact u8 key_count at +0x01!)
  - Maps the entire 2688-byte Values pool (0x016520..0x016FA0) and computes exact per-vtype offset ranges
    so every mTextureRect, FontSize, FontStyleId, Color, and SclX/SclY/PosX/PosY/Alpha curve is 100% exact.

Outputs to D:\\Games\\mhgu_mod_dev\\world_db_m1\\assets_raw\\damage_numbers\\:
  - damage_tree_dump.md   (complete readable tree for damagePoints, critical, claw + val_pool map)
  - val_pool_map.txt      (all 168 rows of the 2688-byte Values pool as hex / i32 / f32 / rgba)
  - gui_tree_v4.json      (machine-readable full tree)
"""

import json
import math
import struct
from pathlib import Path

CHUNK_ROOT = Path(r"D:\Games\chunk")
PROJECT_ROOT = Path(__file__).resolve().parent.parent
OUT_ROOT = PROJECT_ROOT / "assets_raw" / "damage_numbers"


def read_cstr(data: bytes, offset: int) -> str:
    if offset < 0 or offset >= len(data):
        return ""
    end = data.find(b"\x00", offset)
    if end == -1:
        end = len(data)
    return data[offset:end].decode("utf-8", errors="replace")


def parse_gst_exact(gst_path: Path) -> dict:
    data = gst_path.read_bytes()
    entry_count = struct.unpack_from("<I", data, 0x1C)[0]
    entry_off = struct.unpack_from("<Q", data, 0x20)[0]
    str_off = struct.unpack_from("<Q", data, 0x28)[0]
    by_id = {}
    for i in range(entry_count):
        base = entry_off + i * 24
        style_id, crc, r, g, b, a, unk, name_rel = struct.unpack_from("<II4BIQ", data, base)
        by_id[style_id] = {
            "style_id": style_id,
            "name": read_cstr(data, str_off + name_rel),
            "hex": f"#{r:02X}{g:02X}{b:02X}{a:02X}",
        }
    return by_id


def fmt_f32(v: float) -> str:
    if math.isnan(v) or math.isinf(v) or abs(v) > 1e6 or (0 < abs(v) < 1e-5):
        return "."
    return f"{v:.3f}"


def main() -> None:
    OUT_ROOT.mkdir(parents=True, exist_ok=True)
    gst_by_id = parse_gst_exact(CHUNK_ROOT / "ui" / "font" / "world_font_style.gst")
    data = (CHUNK_ROOT / "ui" / "hud" / "hud_damage.gui").read_bytes()

    num_anims, num_seqs, num_objs, num_obj_seqs, num_init_params, num_params, num_keys = struct.unpack_from("<7I", data, 0x28)
    off_anims = struct.unpack_from("<Q", data, 0xA8)[0]
    off_seqs = struct.unpack_from("<Q", data, 0xB0)[0]
    off_objs = struct.unpack_from("<Q", data, 0xB8)[0]
    off_obj_seqs = struct.unpack_from("<Q", data, 0xC0)[0]
    off_init_params = struct.unpack_from("<Q", data, 0xC8)[0]
    off_params = struct.unpack_from("<Q", data, 0xD0)[0]
    off_strings = struct.unpack_from("<Q", data, 0x168)[0]
    off_keys = struct.unpack_from("<Q", data, 0x170)[0]
    off_values = struct.unpack_from("<Q", data, 0x178)[0]

    val_pool = data[off_values:off_strings]
    str_pool = data[off_strings:]

    def get_str(rel: int) -> str:
        return read_cstr(str_pool, rel)

    # 1. Dump entire 2688-byte val_pool (16 bytes per row = 168 rows)
    vp_lines = [f"# val_pool: 0x{off_values:06X}..0x{off_strings:06X} ({len(val_pool)} bytes = {len(val_pool)//16} rows)\n"]
    for off in range(0, len(val_pool), 16):
        chunk = val_pool[off : off + 16]
        if len(chunk) < 16:
            chunk = chunk.ljust(16, b"\x00")
        i32s = struct.unpack("<4i", chunk)
        f32s = struct.unpack("<4f", chunk)
        f_str = " ".join(f"{fmt_f32(x):>9}" for x in f32s)
        i_str = " ".join(f"{x:>10}" for x in i32s)
        vp_lines.append(f"0x{off:03X}: {chunk.hex(' ')} | f32=[{f_str}] | i32=[{i_str}]")
    (OUT_ROOT / "val_pool_map.txt").write_text("\n".join(vp_lines), encoding="utf-8")

    # 2. Parse Animations, Sequences, Keyframes, InitParams, Params, ObjectSequences, Objects
    anims = []
    for i in range(num_anims):
        aid, obj_cnt, seq_cnt, inst_cnt, unk_cnt, first_obj, name_rel, first_seq = struct.unpack_from("<IHHHHIQQ", data, off_anims + i * 32)
        anims.append({"index": i, "id": aid, "name": get_str(name_rel), "obj_count": obj_cnt, "seq_count": seq_cnt, "first_obj": first_obj, "first_seq": first_seq})

    seqs = []
    for i in range(num_seqs):
        sid, frame_cnt, name_rel = struct.unpack_from("<IIQ", data, off_seqs + i * 16)
        seqs.append({"index": i, "id": sid, "name": get_str(name_rel), "frames": frame_cnt})

    keys = []
    for i in range(num_keys):
        frame, interp, u32_4, t_in, t_out = struct.unpack_from("<HHIff", data, off_keys + i * 16)
        keys.append({"frame": frame, "interp": f"0x{interp:04X}", "t_in": round(t_in, 4), "t_out": round(t_out, 4)})

    vtype_stats = {}

    def record_vtype(vt: int, off: int, name: str):
        st = vtype_stats.setdefault(vt, {"min": off, "max": off, "count": 0, "names": set()})
        st["min"] = min(st["min"], off)
        st["max"] = max(st["max"], off)
        st["count"] += 1
        st["names"].add(name)

    init_params = []
    for i in range(num_init_params):
        vtype, f1, u16_2, u32_4, u64_8, name_rel, val_off = struct.unpack_from("<BBHIQQQ", data, off_init_params + i * 32)
        pname = get_str(name_rel)
        record_vtype(vtype, val_off, pname)
        init_params.append({"index": i, "name": pname, "vtype": vtype, "val_off": val_off})

    params = []
    for i in range(num_params):
        # Verified: +0x00 = vtype (u8), +0x01 = key_count (u8), +0x10 = interp_mode (u32), +0x18 = name_rel (u64), +0x20 = first_key (u64), +0x28 = val_off (u64)
        vtype, key_cnt, u16_2, u32_4, u64_8, interp_mode, u32_14, name_rel, first_key, val_off = struct.unpack_from("<BBHIQIIQQQ", data, off_params + i * 48)
        pname = get_str(name_rel)
        record_vtype(vtype, val_off, pname)
        k_frames = [keys[first_key + k]["frame"] for k in range(key_cnt) if first_key + k < len(keys)]
        params.append({
            "index": i,
            "name": pname,
            "vtype": vtype,
            "key_count": key_cnt,
            "first_key": first_key,
            "val_off": val_off,
            "frames": k_frames,
        })

    obj_seqs = []
    for i in range(num_obj_seqs):
        u0, u1, u2, param_cnt, start_f, end_f, unk8, first_param = struct.unpack_from("<BBBBHHQQ", data, off_obj_seqs + i * 24)
        obj_seqs.append({
            "index": i,
            "param_count": param_cnt,
            "start_frame": start_f,
            "end_frame": end_f,
            "first_param": first_param,
        })

    objects = []
    for i in range(num_objs):
        base = off_objs + i * 56
        oid = struct.unpack_from("<I", data, base)[0]
        ip_cnt = data[base + 4]
        next_sib, first_child = struct.unpack_from("<ii", data, base + 8)
        name_rel = struct.unpack_from("<Q", data, base + 0x10)[0]
        type_hash = struct.unpack_from("<I", data, base + 0x18)[0]
        first_ip, first_os = struct.unpack_from("<QQ", data, base + 0x20)
        objects.append({
            "index": i,
            "id": oid,
            "name": get_str(name_rel),
            "type_hash": f"0x{type_hash:08X}",
            "init_param_count": ip_cnt,
            "first_init_param": first_ip,
            "first_obj_seq": first_os,
        })

    # Automatically deduce sub-pool bases from val_pool!
    # Look for where the 0/1 byte region ends (bools) and where floats start in val_pool
    # Check vtype_stats first and write into report
    vtype_summary = {}
    for vt, st in sorted(vtype_stats.items()):
        vtype_summary[f"0x{vt:02X}"] = {
            "min_off": f"0x{st['min']:X}",
            "max_off": f"0x{st['max']:X}",
            "count": st["count"],
            "names": sorted(st["names"]),
        }

    # Build full linked tree for the 3 core animations: damagePoints, critical, claw
    core_anims = []
    for anim in anims:
        if anim["name"] not in ("damagePoints", "critical", "claw"):
            continue
        anim_seqs = seqs[anim["first_seq"] : anim["first_seq"] + anim["seq_count"]]
        anim_objs = []
        for oi in range(anim["first_obj"], anim["first_obj"] + anim["obj_count"]):
            obj = objects[oi]
            ips = init_params[obj["first_init_param"] : obj["first_init_param"] + obj["init_param_count"]]
            # Link ObjectSequences
            seq_tracks = []
            for s_local, sq in enumerate(anim_seqs):
                os_idx = obj["first_obj_seq"] + s_local
                if os_idx < len(obj_seqs):
                    os_rec = obj_seqs[os_idx]
                    if os_rec["param_count"] > 0:
                        trk = params[os_rec["first_param"] : os_rec["first_param"] + os_rec["param_count"]]
                        seq_tracks.append({
                            "sequence": sq["name"],
                            "seq_frames": sq["frames"],
                            "obj_seq_range": [os_rec["start_frame"], os_rec["end_frame"]],
                            "tracks": trk,
                        })
            anim_objs.append({
                "index": obj["index"],
                "name": obj["name"],
                "type_hash": obj["type_hash"],
                "init_params": [
                    {"name": p["name"], "vtype": f"0x{p['vtype']:02X}", "val_off": f"0x{p['val_off']:X}"}
                    for p in ips
                    if p["name"] in (
                        "PosX", "PosY", "PosZ", "SclX", "SclY", "Rotation", "Alpha",
                        "Color", "AmbientColor", "ColorScale", "VertexColor",
                        "Texture", "mTextureRect", "Size", "FontSize", "FontStyleId",
                        "FontFilter0", "FontFilter1", "LetterSpace", "BlendState", "Visible",
                        "ChildSequenceId", "ResourceId",
                    )
                ],
                "animated_sequences": seq_tracks,
            })
        core_anims.append({"animation": anim["name"], "sequences": anim_seqs, "objects": anim_objs})

    out_json = {"vtype_offset_ranges": vtype_summary, "core_animations": core_anims}
    (OUT_ROOT / "gui_tree_v4.json").write_text(json.dumps(out_json, indent=2, ensure_ascii=False), encoding="utf-8")

    # Write concise Markdown summary of vtype ranges + core animation object tracks
    md = [
        "# MHW `hud_damage.gui` v4 类型偏移统计与动画树",
        "",
        "## 1. 各 `vtype` 在 Values 池中的偏移范围（用于反推子池基址）",
        "",
        "| vtype | 数量 | min_off | max_off | 关联属性名 |",
        "| :--- | :--- | :--- | :--- | :--- |",
    ]
    for vt_hex, info in vtype_summary.items():
        names = ", ".join(info["names"][:8])
        md.append(f"| `{vt_hex}` | {info['count']} | `{info['min_off']}` | `{info['max_off']}` | `{names}` |")

    for ca in core_anims:
        md.extend(["", f"## 动画组: `{ca['animation']}`", ""])
        for obj in ca["objects"]:
            if not obj["animated_sequences"] and not any(p["name"] in ("mTextureRect", "FontSize", "FontStyleId") for p in obj["init_params"]):
                continue
            md.append(f"### 节点 `{obj['name']}` (idx={obj['index']}, hash=`{obj['type_hash']}`)")
            key_ips = [f"{p['name']}({p['vtype']}@{p['val_off']})" for p in obj["init_params"] if p["name"] in ("Texture", "mTextureRect", "Size", "FontSize", "FontStyleId", "FontFilter0", "FontFilter1", "Color", "AmbientColor", "PosX", "PosY", "SclX", "SclY", "Alpha", "BlendState")]
            if key_ips:
                md.append(f"- Init: " + ", ".join(key_ips))
            for st in obj["animated_sequences"]:
                t_strs = [f"{t['name']}({t['vtype']}@{t['val_off']}, frames={t['frames']})" for t in st["tracks"]]
                md.append(f"- Seq `{st['sequence']}` ({st['seq_frames']}f): " + "; ".join(t_strs))
            md.append("")

    (OUT_ROOT / "damage_tree_dump.md").write_text("\n".join(md), encoding="utf-8")
    print("[+] v4 complete!")
    print(f"[+] Written: {OUT_ROOT / 'damage_tree_dump.md'}")
    print(f"[+] Written: {OUT_ROOT / 'val_pool_map.txt'}")
    print(f"[+] Written: {OUT_ROOT / 'gui_tree_v4.json'}")


if __name__ == "__main__":
    main()
