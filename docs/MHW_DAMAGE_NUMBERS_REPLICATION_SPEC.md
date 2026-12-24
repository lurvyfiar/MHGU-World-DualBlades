# MHW: Iceborne 伤害数字 1:1 复刻技术规格书 (Agent-Ready Spec)

> **数据来源**：全部参数均直接逆向提取自本地《怪物猎人：世界 冰原》原版资源，零猜测：
> - `D:\Games\chunk\ui\hud\hud_damage.gui`（v`0x00023316`，参考分辨率 **`1920 × 1080`**，时间基准 **60 fps**）
> - `D:\Games\chunk\ui\font\world_font_style.gst`（78 条官方文字样式表）
> - `D:\Games\chunk\ui\hud\tex\hud00_ID.tex`、`hud_pop00_ID.tex`、`ui\font\font_gra_ID.tex`（`BC7_UNORM_SRGB`，已解包为 PNG）
> - `MonsterHunterWorld.exe`（`uGUIHudDamage` / `DispDamage` / `Tu4DispDamage` / `Tu4SlipDamage`）

---

## 1. 已就绪的美术与字体资产路径

所有贴图已转换为标准 RGBA PNG（位于 `D:\Games\mhgu_mod_dev\world_db_m1\assets_raw\damage_numbers\textures\`）：

| 资产文件 | 尺寸 | 用途 |
| :--- | :--- | :--- |
| `textures\hud00_ID.png` | `1024 × 1024` | 暴击菱形 (`tex_critical`)、负会心菱形 (`critical_minus`)、冰原软化四角 (`tex_claw_00..03`) |
| `textures\hud_pop00_ID.png` | `512 × 512` | 会心横向闪光条 (`tex_line`) |
| `textures\font_gra_ID.png` | `64 × 64` | 字体垂直渐变遮罩贴图 |
| `D:\Games\mhgu_mod_dev\tools\build_mhwi_font.py` | — | 已有脚本，基于 `YuGothM.ttc` 生成 `iceborne_digits.ttf`（冰原无衬线数字字体） |
| `sprites\*.png` | 独立裁切 | 运行 `tools\crop_mhw_damage_sprites.py` 自动按下方 `mTextureRect` 裁切输出 |

---

## 2. 图标精灵精确 UV 像素框 (`mTextureRect`) 与 1080p 显示尺寸

坐标格式为 `[x1, y1, x2, y2]`（像素，左上角原点），渲染基准分辨率 `1920 × 1080`（其他分辨率按 `scale = screen_h / 1080.0` 等比缩放）：

| 节点名 | 来源图集 | 像素裁切框 `[x1, y1, x2, y2]` | 裁切宽高 | 1080p 渲染 `Size` | 混合模式 (`BlendState`) | 说明 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `tex_critical` | `hud00_ID.png` | `[0, 233, 24, 259]` | `24 × 26` | `15 × 16 px` | `0` (Alpha Blend) | 正会心四角星/菱形图标 |
| `critical_minus` | `hud00_ID.png` | `[24, 233, 48, 259]` | `24 × 26` | `15 × 16 px` | `0` (Alpha Blend) | 负会心菱形图标 |
| `tex_line` | `hud_pop00_ID.png` | `[332, 264, 439, 291]` | `107 × 27` | `38 × 3 px` | `1` (Additive 加法发光) | 会心爆发横向星芒线 |
| `tex_claw_00` | `hud00_ID.png` | `[790, 966, 810, 986]` | `20 × 20` | `20 × 20 px` (`Pos=(-8, -8)`) | `0` (Alpha Blend) | 软化左上角括弧 |
| `tex_claw_01` | `hud00_ID.png` | `[790, 966, 810, 986]` | `20 × 20` | `-20 × 20 px` (`Pos=(+8, -8)`) | `0` (Alpha Blend) | 软化右上角（水平翻转） |
| `tex_claw_02` | `hud00_ID.png` | `[790, 966, 810, 986]` | `20 × 20` | `-20 × -20 px` (`Pos=(+8, +8)`) | `0` (Alpha Blend) | 软化右下角（水平+垂直翻转） |
| `tex_claw_03` | `hud00_ID.png` | `[790, 966, 810, 986]` | `20 × 20` | `20 × -20 px` (`Pos=(-8, +8)`) | `0` (Alpha Blend) | 软化左下角（垂直翻转） |

- **暴击图标相对数字偏移**：`null_critical` 位于数字正下方 `PosY = +12.0 px`（普通）/ `+15.0 px`（大字号），`PosX = -1.0 px`。

---

## 3. 精确配色系统 (`world_font_style.gst` + `hud_damage.gui`)

### 3.1 数字主体颜色 (`msg_points` 的 `FontStyleId` 映射)

`hud_damage.gui` 中 `msg_points` 通过 `FontStyleId` 切换 3 档颜色：

| 伤害类型 | `FontStyleId` | `world_font_style.gst` 样式名 | 精确 RGBA Hex | 备注 |
| :--- | :--- | :--- | :--- | :--- |
| **普通肉质（非弱点，白字）** | `6` | `MOJI_WHITE_DEFAULT2` | `#BEBEBEFF` | 略带灰白质感，避免过曝；高亮帧叠白 `#E1E1E1FF` (`id=1`) / `#FFFFFFFF` (`id=2`) |
| **弱点肉质（橙字，有效肉质 ≥ 45）** | `18` | `MOJI_ORANGE_SELECTED` | `#F58C1EFF` | 经典冰原弱点亮橙；备用默认橙 `MOJI_ORANGE_DEFAULT` (`id=16`) = `#DC7819FF` |
| **治疗/特殊绿字** | `20` / `21` | `MOJI_GREEN_SELECTED` / `DEFAULT` | `#55E61EFF` / `#4BB914FF` | 入场亮绿，驻留默认绿 |

*(完整 78 条官方色表见 `assets_raw\damage_numbers\gst_colors.json`，含亮黄 `#F5CD32FF`、红 `#E14137FF`、紫 `#9B6EDCFF`、浅蓝 `#50C8E6FF` 等)*

### 3.2 叠加层 / 描边 / 发光色 (`hud_damage.gui`)

| 视觉层 | 节点 / 来源 | 精确 RGBA / RGB | 混合方式 | 作用 |
| :--- | :--- | :--- | :--- | :--- |
| **入场闪光叠加文字** | `msg_points_IN` | `#FFF3C0FF` (`255, 243, 192`) | Additive (`BlendState=1`) | 跳字瞬间叠加暖白高光层，随 `coladj_text_color` 淡出 |
| **全局入场泛白 tint** | `coladj_all.AmbientColor` | `RGB(255, 237, 194)` -> `RGB(0, 0, 0)` | Additive Tint | 第 0–6 帧保持暖白增亮，第 6–13 帧归零 |
| **文字外发光/描边滤镜** | `FontFilter #0 / #1 / #2` | 弱点橙描边 `#FF5F0DFF` / 暗红橙 `#E33700FF` / 亮黄 `#FFFF00FF` / 蓝 `#0F98FFFF` | Outline + Drop Glow | 给数字加高对比度暗色/橙色外轮廓，保证复杂背景清晰可读 |
| **特效染色 (`coladj_eff_color`)** | `ColorScale` (3 档) | 普通 `(1.0, 1.0, 1.0, 0.30)`<br>弱点 `#FFAC3FFF` `(1.0, 0.674, 0.247, 1.0)`<br>负会心/冰蓝 `#28BAFFFF` `(0.157, 0.730, 1.0, 1.0)` | Multiply | 驱动底光/会心闪光染色 |

---

## 4. 字体排版与三档字号 (`1920 × 1080` 基准)

- **基础字号**：`FontSize = 24 × 24 px`（文本框 `Size = 80 × 32 px`，居中对齐，`LetterSpace = 0`）
- **字号缩放档位 (`null_size` / `null_size0`)**：
  - 档位 `0`（普通/小字）：**`0.75×`**（约 18 px）
  - 档位 `1`（弱点/暴击大字）：**`1.00×`**（24 px）
  - 档位 `2`（中等字号）：**`0.80×`**（约 19.2 px）

---

## 5. 逐帧动画状态机（精确 60 fps 关键帧曲线）

> 所有帧号均为 **60 fps** 下的精确帧索引（`t_sec = frame / 60.0`），数值间线性或 Hermite 平滑插值。

### 5.1 序列总时长一览

| 动画组 | 序列名 | 触发场景 | 帧数 (60fps) | 时长 |
| :--- | :--- | :--- | :--- | :--- |
| `damagePoints` | `DISP_IN` | 普通命中入场 | `22 f` | `366.7 ms` |
| `damagePoints` | `DISP_OUT` | 普通命中退场 | `20 f` | `333.3 ms` |
| `damagePoints` | `DISP_OUT_FAST` | 多段连击拥挤时快速退场 | `10 f` | `166.7 ms` |
| `damagePoints` | `DISP_IN1` | 正会心命中入场 | `30 f` | `500.0 ms` |
| `damagePoints` | `DISP_OUT1` | 正会心命中退场 | `25 f` | `416.7 ms` |
| `damagePoints` | `DISP_OUT1_FAST` | 正会心快速退场 | `13 f` | `216.7 ms` |
| `damagePoints` | `DISP_IN1_MINUS` | 负会心命中入场 | `30 f` | `500.0 ms` |
| `damagePoints` | `DISP_OUT1_MINUS` | 负会心命中退场（**向下坠落**） | `20 f` | `333.3 ms` |
| `damagePoints` | `DISP_OUT1_MINUS_FAST` | 负会心快速退场 | `10 f` | `166.7 ms` |
| `critical` | `DISP_IN` / `DISP_IN1` | 暴击菱形 + 星芒线入场 | `12 f` | `200.0 ms` |
| `claw` | `DISP_IN` / `DISP_OUT` | 冰原软化四角括弧入场 / 退场 | `8 f` / `10 f` | `133.3 ms` / `166.7 ms` |

### 5.2 普通伤害 (`DISP_IN` 22f -> `DISP_OUT` 20f / `DISP_OUT_FAST` 10f)

- **入场缩放 (`null_all`)**：
  - `SclX`: `f0 = 1.50` -> `f6 = 0.92` -> `f8 = 1.00`
  - `SclY`: `f0 = 1.70` -> `f6 = 0.92` -> `f8 = 1.00`
- **入场高光叠加 (`msg_points_IN` 经 `null_anim` + `coladj_text_color`)**：
  - `SclX`: `f0 = 1.70` -> `f8 = 0.90` -> `f11 = 1.40`
  - `SclY`: `f0 = 1.80` -> `f8 = 0.90` -> `f11 = 1.30`
  - `Alpha`: `f0 = 0.35` -> `f6 = 0.663` -> `f11 = 0.00`
- **入场全局暖白泛光 (`coladj_all.AmbientColor`)**：
  - `f0 = (255, 237, 194)` -> `f6 = (255, 237, 194)` -> `f13 = (0, 0, 0)`
- **退场位移与淡出 (`DISP_OUT` 20f，快速版压缩到 10f)**：
  - `PosY`: `f0 = 0.0 px` -> `f20 = -40.0 px`（**向上飘 40 px**）
  - `Alpha`: `f0 = 1.00` -> `f20 = 0.00`

### 5.3 正会心伤害 (`DISP_IN1` 30f -> `DISP_OUT1` 25f / `DISP_OUT1_FAST` 13f)

- **入场放大回弹 (`null_all`)**：
  - `SclX`: `f0 = 1.80` -> `f6 = 0.92` -> `f8 = 1.00`
  - `SclY`: `f0 = 1.90` -> `f6 = 0.92` -> `f8 = 1.00`
  - `Alpha`: `f0 = 0.35` -> `f6 = 1.00`
- **招牌高频左右震动 (`null_all.PosX`)**：
  - `f0 = 0.0` -> `f6 = +5.0` -> `f9 = -5.0` -> `f12 = +2.0` -> `f15 = -2.0` -> `f18 = 0.0 px`
- **入场高光叠加 (`msg_points_IN`)**：
  - `SclX`: `f0 = 2.05` -> `f6 = 0.90` -> `f14 = 1.40`
  - `SclY`: `f0 = 2.15` -> `f6 = 0.90` -> `f14 = 1.30`
  - `Alpha`: `f0 = 0.35` -> `f6 = 0.663` -> `f14 = 0.00`
- **退场位移与淡出 (`DISP_OUT1` 25f，快速版 13f)**：
  - `PosY`: `f0 = 0.0` -> `f5 = 0.0`（停顿 5 帧）-> `f25 = -50.0 px`（**向上飘 50 px**）
  - `Alpha`: `f0 = 1.00` -> `f25 = 0.00`
  - 暴击图标 (`coladj_cri`): `f0 = 1.00` -> `f3 = 0.00`（退场前 3 帧先快速消失）

### 5.4 负会心伤害 (`DISP_IN1_MINUS` 30f -> `DISP_OUT1_MINUS` 20f)

- 入场缩放与 `PosX` 震动同正会心（高光叠加 `f0 -> f8 -> f11` 更快收敛）。
- **退场位移与正会心相反**：
  - `PosY`: `f0 = 0.0 px` -> `f20 = +50.0 px`（**向下坠落 50 px**，直观区分负会心！）
  - `Alpha`: `f0 = 1.00` -> `f20 = 0.00`

### 5.5 暴击菱形 + 星芒线子动画 (`critical` / `DISP_IN1`, 12f)

在主动画 `DISP_IN1` 第 **9 帧**触发播放：
- **`null_critical` 缩放与位移**：
  - `PosY`: `f0 = +15.0` -> `f7 = -2.0` -> `f9 = 0.0 px`
  - `SclX`: `f0 = 1.80` -> `f7 = 0.70` -> `f9 = 1.15` -> `f10 = 0.95` -> `f12 = 1.00`
  - `SclY`: `f0 = 1.80` -> `f7 = 0.90` -> `f9 = 0.60` -> `f10 = 1.00`
- **`tex_line` 星芒横线闪烁 (`coladj_line`)**：
  - `Alpha`: `f0 = 0.0` -> `f7 = 0.0` -> `f10 = 1.0`（在菱形落位瞬间拉出星芒横线，随后随主体淡出）

### 5.6 冰原软化四角括弧 (`claw`: `DISP_IN` 8f / `DISP_OUT` 10f)

- 4 个角落初始位于数字中心 `(±8, ±8) px`：
  - **入场 (`DISP_IN`, 8f)**：4 个角从外侧再多偏移 `±10 px`（即 `(±18, ±18)`）在 8 帧内向内夹紧到 `(±8, ±8)`，同时 Alpha `0.0 -> 1.0`。
  - **退场 (`DISP_OUT`, 10f)**：4 个角向外扩 `±4 px` 到 `(±12, ±12)`，同时 Alpha `1.0 -> 0.0`。

---

## 6. 给实现 Agent 的 MHGU PC 集成建议

1. **世界坐标投影**：每次命中取怪物受击部位 3D 世界坐标，经当前相机 `ViewProj` 投影至屏幕坐标 `(sx, sy)`，再加微小随机散布（建议 `±14 px`）避免双刀鬼人乱舞多段跳字完全重叠。
2. **对象池与拥挤加速**：维护固定容量跳字池（如 32 个槽位）；当同时存活数超过阈值（如 > 8 个）或双刀高频连击时，旧跳字自动切入 `DISP_OUT_FAST` (10f) / `DISP_OUT1_FAST` (13f)。
3. **渲染层次顺序**（从底到顶）：
   1. 软化四角 `tex_claw_00..03`（若命中软化/高肉质部位）
   2. 主数字 `msg_points`（深色/橙色描边 + `FontStyleId` 主体色）
   3. 入场暖白高光层 `msg_points_IN`（Additive）
   4. 暴击图标 `tex_critical` / `critical_minus` + 星芒线 `tex_line`（Additive）
