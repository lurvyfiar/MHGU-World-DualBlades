"""Auto-crop standalone MHW damage-number sprites from BC7-decoded HUD atlases
using the exact mTextureRect coordinates extracted from hud_damage.gui.

Outputs to:
  D:\\Games\\mhgu_mod_dev\\world_db_m1\\assets_raw\\damage_numbers\\sprites\\
    - tex_critical.png       (hud00_ID.png [0, 233, 24, 259])
    - critical_minus.png     (hud00_ID.png [24, 233, 48, 259])
    - tex_claw_corner.png    (hud00_ID.png [790, 966, 810, 986])
    - tex_line.png           (hud_pop00_ID.png [332, 264, 439, 291])
"""

from pathlib import Path
from PIL import Image

PROJECT_ROOT = Path(__file__).resolve().parent.parent
TEX_DIR = PROJECT_ROOT / "assets_raw" / "damage_numbers" / "textures"
SPRITE_DIR = PROJECT_ROOT / "assets_raw" / "damage_numbers" / "sprites"

SPRITES = [
    ("tex_critical.png",    "hud00_ID.png",     (0, 233, 24, 259)),
    ("critical_minus.png",  "hud00_ID.png",     (24, 233, 48, 259)),
    ("tex_claw_corner.png", "hud00_ID.png",     (790, 966, 810, 986)),
    ("tex_line.png",        "hud_pop00_ID.png", (332, 264, 439, 291)),
]


def main() -> None:
    SPRITE_DIR.mkdir(parents=True, exist_ok=True)
    for out_name, atlas_name, box in SPRITES:
        atlas_path = TEX_DIR / atlas_name
        if not atlas_path.exists():
            print(f"[!] Missing atlas: {atlas_path}")
            continue
        with Image.open(atlas_path) as im:
            crop = im.crop(box)
            out_path = SPRITE_DIR / out_name
            crop.save(out_path)
            print(f"[+] Cropped {out_name:<22} ({crop.width}x{crop.height}) from {atlas_name} {box}")
    print(f"\n[+] All sprites saved to: {SPRITE_DIR}")


if __name__ == "__main__":
    main()
