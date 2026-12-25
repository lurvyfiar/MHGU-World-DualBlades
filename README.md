# MHGU 世界风格双剑 — 独立狩猎风格 Mod (`MHGU_World_DualBlades`)

本项目是《怪物猎人：世界》双刀核心机制移植至 MHGU（1.4.0 / MHGURecomp + Forge 2.0.0）的**独立狩猎风格 Mod**，通过 `0-mhgu-sdk` (`mhgu::StyleRegistryV4`) 与「极之形双剑」平级注册。

## 已实现功能
- **原生独立狩猎风格（Style ID `101`）**：通过 `0-mhgu-sdk` 注册为独立风格 **「世界风格双剑」**，直接出现在装备箱「切换风格」列表、个人状态与装备组合中，独立保存风格选择与狩技配置，并附带游戏内猎人笔记「武器操作指南」（`mhgu::StyleManualV1`）。与原版 6 种风格及 `1-frontier-weapons` 极之形双剑完全隔离、零冲突；未安装 `0-mhgu-sdk` 时自动退回 Forge 菜单兼容模式。
- **原生 3 狩技槽**：注册 `art_slots = 3` 并辅以 `getHunterArtSlotCount` (`VA 0x004778AC`) 链式钩子双重保障，在装备箱与任务战斗 HUD 中完整支持 3 个狩技槽。
- **360° 自由转向性能**：基于 `getStickWorldYaw` (`VA 0x0047F5D0`) 与 `uPlayer+0x14A0` 实现起手快速转向窗口（默认前 `6` 帧 `45°/f`）与连段持续转向（默认 `12°/f`），复现世界双刀灵动转向手感。
- **收招瞬切鬼人化**：持刀攻击后摇按 `R`（或世界方案 `ZR`）即可无僵直切换/解除鬼人化，流畅控耐力。
- **收招自由滑步取消**：鬼人化 / 鬼人强化状态下攻击收招按 `B` 即可取消硬直派生鬼人滑步，附带可调无敌帧（默认 `10f`）与轻量耐力返还。
- **随时派生小陀螺突进**：收招或滑步末期按 `A` 可直接衔接鬼人突进连斩，内置跨风格动作 ID 自动学习与一键重置。
- **世界风格鬼人耐力与鬼人槽续航**：支持在 Forge 菜单实时调节鬼人耐力消耗倍率（默认 `0.65x`）、鬼人强化槽衰减倍率（默认 `0.50x`）与鬼人槽命中获取倍率（默认 `1.25x`）。
- **纯几何实时战斗 HUD**：左下角实时显示常态 / 鬼人化 / 鬼人强化状态、鬼人槽、耐力条与滑步无敌帧条。
- **MHW 原包双刀音效（`arc/forge/world_db_audio.arc`）**：提取自 MHW 原包 7 个 Wwise `.nbnk`（63 条音轨），精选 10 条核心双刀战斗音效编码为 Switch DSPADPCM（独立 `SBKR/SRQR` 零冲突包），覆盖鬼人化进出、滑步、轻重斩、小陀螺与乱舞终结。
- **原生红黑鬼人粒子特效（`arc/forge/world_db_fx.arc`）**：基于 MHGU 原生 `PEL/EFL/MOD/MRL/TEX` 自包含构建（63 条目、零外部依赖），重着色为深红/绯红/黑红鬼人风格，覆盖鬼人爆发、鬼人常驻脉冲、滑步气浪、小陀螺旋风与乱舞刀光，并附勇气双刀表面光效绯红改色。
- **零冲突 MHW 动作重定向（`arc/forge/world_db_mot.arc`）**：通过 `0-mhgu-sdk` 实证 ABI（`ARV1` + `SPL1`）挂载独立 `LMT v67` 动作库至 `uPlayer` 自定义银行 `8..15`，并双向 Hook `mapMotionId`/`unmapMotionId`，落地经双骨架 Rest-Pose 校准（平均误差 `0.138°`）的 10 个核心《世界》双刀动作（鬼人反手俯身疾跑、鬼人低姿待机、三向鬼人滑步、鬼人进出、129 帧等长小陀螺，及可选体验的 269 帧新版鬼人乱舞）。

## 编译与部署

```powershell
# 仅构建到工程 release 目录
.\tools\build_world_db_m1.ps1

# 构建并部署 .nro 与全部 3 份 .arc 到 D:\Games\V0.20.0\mods\MHGU_World_DualBlades
.\tools\build_world_db_m1.ps1 -Deploy

# 构建、部署并打包 release\MHGU_World_DualBlades_Latest.zip
.\tools\build_world_db_m1.ps1 -Deploy -Package
```

## M3 资产重构建脚本

- 音频拆解与打包：`python tools/build_world_db_audio.py` → `release/MHGU_World_DualBlades/romfs/nativeNX/arc/forge/world_db_audio.arc`
- 红黑特效打包：`python tools/build_world_db_fx.py` → `release/MHGU_World_DualBlades/romfs/nativeNX/arc/forge/world_db_fx.arc`
- MHW `LMT95 → LMT67` 骨骼重定向与打包：`python tools/retarget_mhw_w02_lmt.py` → `release/MHGU_World_DualBlades/romfs/nativeNX/arc/forge/world_db_mot.arc`

## MHW 原包资产提取（M2 动作 / M3 视听 / 伤害数字）

直接双击工程根目录的 **`一键提取MHW双刀与伤害数字.bat`**（或在 PowerShell 运行 `.\tools\mhw_extract_helper.ps1`）即可一键走完全流程：
1. 自动扫描 `MonsterHunterWorld.exe` 生成伤害数字代码/RTTI 与 UI 路径报告（`assets_raw\damage_numbers\exe_damage_code_report.txt`）；
2. 自动拉取 `MHWNoChunk`、`wwiseutil`、`vgmstream-cli`，自动打开 `chunk` 目录并把输出路径复制到剪贴板；
3. 在弹出的 `MHWNoChunk` 窗口勾选目标目录提取完成后关闭窗口，脚本会自动继续把 `.nbnk`/`.npck` 拆解为 `.wem`、批量转成可试听的 `.wav`，并生成资产清单 `assets_raw\assets_manifest.md`。

若之后只重跑代码扫描、音频转码和清单生成，可运行 `.\tools\mhw_extract_helper.ps1 -SkipNoChunk`。详细目录清单与参考 Mod 见 `docs/MHW_ASSET_EXTRACTION_AND_REFS.md`。
