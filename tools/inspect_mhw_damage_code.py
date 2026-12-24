"""Scan MonsterHunterWorld.exe for damage-number UI/HUD code clues, RTTI class names,
and referenced .gui / .tex / .gfd / .efx asset paths.

Usage:
    python inspect_mhw_damage_code.py [mhw_exe_path] [out_report_path]
"""

import re
import sys
from pathlib import Path

PROJECT_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_MHW_EXE = Path(r"D:\SteamLibrary\steamapps\common\Monster Hunter World\MonsterHunterWorld.exe")
DEFAULT_OUT_REPORT = PROJECT_ROOT / "assets_raw" / "damage_numbers" / "exe_damage_code_report.txt"


def extract_ascii_strings(data: bytes, min_len: int = 6):
    pattern = re.compile(rb"[\x20-\x7E]{" + str(min_len).encode() + rb",}")
    for m in pattern.finditer(data):
        yield m.start(), m.group().decode("ascii", errors="ignore")


def main() -> None:
    mhw_exe = Path(sys.argv[1]) if len(sys.argv) > 1 else DEFAULT_MHW_EXE
    out_report = Path(sys.argv[2]) if len(sys.argv) > 2 else DEFAULT_OUT_REPORT

    if not mhw_exe.exists():
        raise FileNotFoundError(f"MonsterHunterWorld.exe not found at: {mhw_exe}")

    out_report.parent.mkdir(parents=True, exist_ok=True)
    print(f"[*] Reading {mhw_exe} ({mhw_exe.stat().st_size / (1024 * 1024):.1f} MB)...")
    data = mhw_exe.read_bytes()

    rtti_hits = []
    ui_path_hits = []
    dmg_keyword_hits = []
    db_keyword_hits = []

    rtti_re = re.compile(
        r"\.\?AV[A-Za-z0-9_@]*(?:Dmg|Damage|Num|Hud|Gui|Font|Pop|Float|Hit)[A-Za-z0-9_@]*@@",
        re.IGNORECASE,
    )
    ui_path_re = re.compile(r"(?:ui|font|vfx)[\\/][A-Za-z0-9_\\/\-\.]+", re.IGNORECASE)
    dmg_re = re.compile(
        r"(?:damage_?num|dmg_?num|num_?dmg|damage_?pop|damage_?hud|hud_?damage|critical_?num|weak_?point)",
        re.IGNORECASE,
    )
    db_re = re.compile(
        r"(?:wp02|hm[\\/]wp[\\/]wp02|vfx[\\/]efx[\\/]wp[\\/]wp02|wp[\\/]sou|epvsp|epv3)",
        re.IGNORECASE,
    )

    seen_rtti = set()
    seen_ui = set()
    seen_dmg = set()
    seen_db = set()

    for off, s in extract_ascii_strings(data, min_len=6):
        if ".?AV" in s and rtti_re.search(s):
            if s not in seen_rtti:
                seen_rtti.add(s)
                rtti_hits.append((off, s))
        if ui_path_re.search(s) and any(
            k in s.lower() for k in ("dmg", "damage", "num", "hud", "font", "crit", "icon", "gui")
        ):
            if s not in seen_ui:
                seen_ui.add(s)
                ui_path_hits.append((off, s))
        if dmg_re.search(s):
            if s not in seen_dmg:
                seen_dmg.add(s)
                dmg_keyword_hits.append((off, s))
        if db_re.search(s):
            if s not in seen_db:
                seen_db.add(s)
                db_keyword_hits.append((off, s))

    lines = [
        "# MonsterHunterWorld.exe 伤害数字与双刀资产代码线索报告",
        f"Source: {mhw_exe}",
        "",
        f"## 1. 伤害数字 / HUD / 字体相关 RTTI 类名 ({len(rtti_hits)})",
    ]
    for off, s in sorted(rtti_hits, key=lambda x: x[1]):
        lines.append(f"0x{off:08X}  {s}")

    lines.extend(["", f"## 2. 伤害数字关键词命中 ({len(dmg_keyword_hits)})"])
    for off, s in sorted(dmg_keyword_hits, key=lambda x: x[1])[:400]:
        lines.append(f"0x{off:08X}  {s}")

    lines.extend(["", f"## 3. UI / 字体 / HUD 资产路径 ({len(ui_path_hits)})"])
    for off, s in sorted(ui_path_hits, key=lambda x: x[1])[:500]:
        lines.append(f"0x{off:08X}  {s}")

    lines.extend(["", f"## 4. 双刀 (wp02 / sou) 相关路径线索 ({len(db_keyword_hits)})"])
    for off, s in sorted(db_keyword_hits, key=lambda x: x[1])[:300]:
        lines.append(f"0x{off:08X}  {s}")

    out_report.write_text("\n".join(lines), encoding="utf-8")
    print(f"[+] Report written to: {out_report}")
    print(
        f"    RTTI hits: {len(rtti_hits)}, Damage keywords: {len(dmg_keyword_hits)}, "
        f"UI paths: {len(ui_path_hits)}, DB paths: {len(db_keyword_hits)}"
    )


if __name__ == "__main__":
    main()
