# MHW 原包资产提取方案与外部参考清单

本文档记录 `MHGU_World_DualBlades` 工程的 **M2 动作重定向**、**M3 视听质感（红黑鬼人刀光 + 音效 + 兵长斩）** 以及 **MHW 伤害数字代码与美术资产** 的本地提取管线与外部工具/参考 Mod 清单。

---

## 1. 推荐策略：优先拆 MHW 原包，第三方 Mod 仅作结构地图与调参参考

- **本地 MHW（冰原）路径**：`D:\SteamLibrary\steamapps\common\Monster Hunter World`（含 `chunk\chunkG0.bin`–`chunkG11.bin`、`chunkG60.bin` 与 `MonsterHunterWorld.exe`）。
- **工程原始资产落盘目录**：`D:\Games\mhgu_mod_dev\world_db_m1\assets_raw\`。
- **为什么优先拆原包**：
  1. 原包 `LMT95` 双刀动作集（反手俯身疾跑、新版鬼人乱舞、小陀螺、鬼人滑步、兵长斩）骨骼与 RootMotion 最规范；
  2. 原包 `vfx/efx/wp/wp02` 与 `wp/sou` 粒子预算经过官方调优，做红黑鬼人刀光不易撑爆 MHGU 同屏粒子上限；
  3. 原包 Wwise 音库包含正统拔刀、鬼人开启/解除、滑步与高频斩击音效，转 WAV → `.mca` 契合度最高。

---

## 2. 一键提取与伤害数字代码扫描流程

在工程根目录（`D:\Games\mhgu_mod_dev\world_db_m1`）执行：

```powershell
# 第一步：扫描 MonsterHunterWorld.exe 伤害数字代码/RTTI/UI 路径，并自动下载启动 MHWNoChunk
.\tools\mhw_extract_helper.ps1
```

在弹出的 `MHWNoChunk` 窗口中：
1. 若提示缺少 `oo2core_8_win64.dll`，使用工具内置自动下载功能补齐。
2. 先勾选右侧 **`Combine all chunks`**，再将 `D:\SteamLibrary\steamapps\common\Monster Hunter World\chunk\chunkG0.bin` 拖入窗口。
3. **只勾选以下最小资产集**并解包至 `D:\Games\mhgu_mod_dev\world_db_m1\assets_raw`：
   - **双刀动作**：`hm\wp\wp02`（含 `.lmt` 与武器动作参数）
   - **双刀特效/刀光**：`vfx\efx\wp\wp02`、`wp\sou`（`.efx` / `.epv3` / `.epvsp` / `.evwp` / `.tex`）
   - **双刀音效**：`sound\wwise\Windows` 下文件名含 `wp02`、`sou` 的 `.nbnk` / `.npck`
   - **基础猎人骨架**：`hm\f_body` 下任选一套基础 `.mod3`（用于 Blender 导入 `.lmt` 挂骨架）
   - **伤害数字美术与 UI 布局**：`ui\` 下按 `dmg` / `damage` / `num` / `font` / `hud` 筛选的 `.gui` / `.tex` / `.gfd`（可对照第一步生成的 `assets_raw\damage_numbers\exe_damage_code_report.txt` 精准勾选）

```powershell
# 第二步：将解出的 Wwise .nbnk / .npck 批量解包为 .wem（输出至 assets_raw\extracted_wem）
.\tools\mhw_extract_helper.ps1 -UnpackAudio
```

---

## 3. 核心提取与转换工具链

> **Blender 版本隔离建议**：本地已有 Blender 3.0.1 + MT Framework Tools 负责 MHGU 侧导出；建议并行放置一个便携版 **Blender 4.5 LTS** 专门运行下方 MHW 插件做解包、粒子预览与中间格式烘焙，避免插件版本冲突。

| 工具 / 教程 | 来源 | 核心用途 | 备注 |
| :--- | :--- | :--- | :--- |
| [MHWNoChunk](https://github.com/JodoZT/MHWNoChunk)（[Nexus #411](https://www.nexusmods.com/monsterhunterworld/mods/411)） | GitHub / Nexus | 冰原 `chunkG*.bin` 分目录解密解包 | 内置冰原密钥与 `oo2core_8_win64.dll` 自动下载 |
| [MHW Audio Modding Tool (`wwiseutil`)](https://www.nexusmods.com/monsterhunterworld/mods/317)（[GitHub](https://github.com/hpxro7/wwiseutil/releases)） | Nexus / GitHub | `.nbnk` / `.npck` 解包出 `.wem` | 配合 `ww2ogg` / `vgmstream` 转 WAV 再编码 `.mca` |
| [Blender MHW EFX Editor](https://www.nexusmods.com/monsterhunterworld/mods/8796)（Dimcirui） | Nexus | `.efx` / `.epv3` / `.uvs` / `.timl` 预览、调色与序列帧导出 | GPL-3.0；需 Blender 3.6–4.3+ |
| [Blender MHW Anim Tools](https://www.nexusmods.com/monsterhunterworld/mods/8652)（wowodot） | Nexus | `.lmt` / `.timl` 与 `MHW_RootMotion` 导入烘焙 | 需 Blender 4.5 LTS + Model Editor |
| [mhw-lmt-engine](https://www.nexusmods.com/monsterhunterworld/mods/8808)（HalcyonAlcedo） | Nexus | `LMT95` 离线 CLI 无损 JSON 解析与帧数/槽位审计 | 审计动作帧数与事件树哈希 |
| [Blender MHW Model Editor](https://www.nexusmods.com/monsterhunterworld/mods/8390)（korone） | Nexus | `.mod3` / `.mrl3` / `.ctc` / `.ccl` 导入导出 | Anim/EFX 插件的骨架前置依赖 |
| [【LMT 010editor 脚本】移植lmt骨骼和判定时修改指针偏移的脚本](https://www.caimogu.cc/post/13896.html)（O__x） | 踩蘑菇 | 010 Editor LMT 模板与指针偏移修正脚本 | 手动追加 `w11.lmt` 动作块排错必备 |
| [【教程】唯的lmt教学：第二期 定义、参数和lmt的内部修改](https://www.caimogu.cc/post/15315.html)（爱尔斯蒂亚） | 踩蘑菇 | `.lmt` 动画区 48 字节 / 判定区 24 字节与特效触发结构 | 配合 `13896` 模板对照使用 |

---

## 4. 社区双刀 Mod 结构与手感参考清单

- **特效/刀光路径与配色参考**：
  - [Dual Blades Color Shift](https://www.nexusmods.com/monsterhunterworld/mods/4126)：12 套全局 `.epv3` 配色（含龙属红、左右手 `_left`/`_right` 分色），揭示 `.evwp` 字节 `0x6C` 全局 EFX 机制。
  - [【MHWI 轻量mod】简易白刀光](https://www.caimogu.cc/post/52805.html)：干净的 `wp02` 白刀光结构样本。
  - [Dual Blades Effect Replace Compatible IceBorne](https://www.nexusmods.com/monsterhunterworld/mods/256) & [Dual Blades of thunder](https://www.nexusmods.com/monsterhunterworld/mods/2983)：鬼人化与满槽特效层次参考（注意高频多段命中易触发粒子预算掉特效）。
  - [Frostbound Twin Edge EFX-Commission](https://www.nexusmods.com/monsterhunterworld/mods/6325) & [银刃&吸血鬼之牙「月时计之恩典」](https://www.caimogu.cc/post/1695299.html)：`evwp` + `epv3` + `epvsp` 绑定结构与左右手独立刀光参考。
  - [蓝色水纹路刀光拖尾](https://www.caimogu.cc/post/2128468.html)：刀光拖尾纹理参考。
- **动作、派生与兵长斩手感参考**：
  - [Levi Dual Blades](https://www.nexusmods.com/monsterhunterworld/mods/4580)：兵长风格高机动滑步与低卡肉标杆。
  - [[LUAE]重构双刀 鬼人化兽 螺旋穿斩](https://www.caimogu.cc/post/2427263.html) & [[luae]派生扩展mod:重构系列3.66](https://www.caimogu.cc/post/2433521.html)：鬼人解除斩、乱舞微移、螺旋穿斩与 `.lmt` 兼容派生逻辑。
  - [空舞双刀（双刀派生mod）](https://www.caimogu.cc/post/2309136.html)：霸体空舞派生与鬼人衰减控制。
  - [Dual Blades Demon mode Buff](https://www.nexusmods.com/monsterhunterworld/mods/7118) & [Multi-Hit for DUAL BLADES](https://www.nexusmods.com/monsterhunterworld/mods/8780)：鬼人倍速/无敌帧表与多段零卡肉手感参数。
- **音效节点与模型参考**：
  - [对魔忍不知火双刀音效](https://www.caimogu.cc/post/1762499.html) & [Gammamon Dual Blades Sound](https://www.nexusmods.com/monsterhunterworld/mods/7691)（注意后者 N 网有可疑文件警报）：验证双刀鬼人化开启/关闭与钩爪音效挂载节点。
  - [Light Saber Sound for Dual Blades](https://www.nexusmods.com/monsterhunterworld/mods/6456)：单武器音库 `bs_sou001` 分层替换参考。
  - [Attack on Titan - Dual Blades Pack](https://www.nexusmods.com/monsterhunterworld/mods/5074)：允许署名跨游戏移植的双刀模型包（注意原模型素材来自《进击的巨人 2》）。
