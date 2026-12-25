# MHGU 世界风格双刀（World Dual Blades）M1 → M3 技术规格书

## 1. 目标与架构总览
- **代码层**：32 位 ARM Forge 2.0.0 插件（`world_db_m1.nro`，M2 核心状态机 `WorldDualBladesM2`），基于 C + Zig/Clang 零依赖编译链（`-Wall -Wextra -Werror`）。
- **兼容性**：严格遵循 Forge 链式 Hook 规范（检测 `0xE51FF004` 链式挂载），支持按风格作用域（全部风格 / 仅工会独立世界风格 / 指定单风格）激活，与 `1-frontier-weapons`（极之型）、`GUModManager`、`WalkDrink`、`ValorEvadeGuard` 零冲突共存；导出 `wdb_shared_state`（v2.0 向后兼容前缀）。

---

## 2. 三阶段里程碑

### M1（已完成：安全骨架 + 滑步无敌帧 + 实机偏移探测器）
- [x] 建立独立 C → ARM32 `.nro` 工程与构建脚本。
- [x] 验证 `uPlayer` 武器/风格/动作/无敌帧实时读取（仅在装备双刀 `w11` 时激活）。
- [x] 实现世界双刀滑步无敌帧增强 Hook（`setEvadeInvincible`，可调 6~18 帧）。
- [x] 实现 6 帧输入缓冲与 `GU (R)` / `World (ZR)` 键位方案框架。
- [x] 内置零风险只读 `uPlayer` 内存差分探测器与动作切换历史记录器。

### M2（当前已完成代码与实证机制层）
- [x] 通过反汇编 `ref/main_image.bin` 与 `dual_blades_extreme.nro` 实证锁定全部双刀核心偏移与引擎入口：
  - `uPlayer + 0x13E0`（`float stamina`）
  - `uPlayer + 0x2749`（`uint8_t` bit0 鬼人化、bits1..2 鬼人强化状态）
  - `uPlayer + 0x2780`（`int32_t demon_gauge` 鬼人槽 `0..100`）
  - `uPlayer + 0x3334`（`uint8_t` 鬼人视觉/姿态标志）
  - `uPlayer + 0x3350`（`float` 鬼人强化槽衰减计时器）
  - `VA 0x004831E0`（`setAction`）、`VA 0x004A2560`（`setDemonMode`）、`VA 0x004E9D54`（`execCmdTable`）、`VA 0x013C11D0`（`w11_updateDemon`）
- [x] 实现世界风格核心战斗机制：
  1. **收招瞬切鬼人化**：持刀攻击后摇按 `R`/`ZR` 无硬直快速开关鬼人化（优先调用 `vtable[0x738]`）。
  2. **收招自由滑步取消**：鬼人化/鬼人强化下攻击收招按 `B` 取消后摇派生鬼人滑步，配无敌帧强化与轻耐力返还。
  3. **随时派生小陀螺突进**：收招或滑步后按 `A` 衔接鬼人突进连斩，内置跨风格动作 ID 自动学习。
  4. **世界风格鬼人耐力与鬼人槽续航**：可调鬼人耐力消耗倍率、鬼人强化衰减倍率与鬼人槽获取倍率。
  5. **风格范围隔离**：支持全部风格生效，或仅将工会风格（`style 0`）作为独立「世界风格」而不影响其他风格。
  6. **升级版纯几何 HUD**：实时显示常态/鬼人化/鬼人强化状态、鬼人槽、耐力条与滑步无敌帧条。
- [x] 部署至 `D:\Games\V0.20.0\mods\MHGU_World_DualBlades` 并接入 `GUModManager`。
- [x] （可选扩展，已完成）编写 `tools/retarget_mhw_w02_lmt.py`，基于 MHW `f_body001_0000.mod3` 与 MHGU `f_body001.mod` 实测骨架 Rest-Pose 映射（折叠中间骨盆骨 `fn=13`、修正右腿偏置，同源基准平均误差 `0.138°`），将 `w02_00.lmt` 10 个核心双刀动作（鬼人反手俯身疾跑、低姿待机、三向滑步、进出鬼人、鬼人/强化小陀螺、269f 新版鬼人乱舞）重定向并重定时 `+0x34` 事件块，打包为 `arc/forge/world_db_mot.arc` 并经 `0-mhgu-sdk` `ARV1`/`SPL1` + 双向 `mapMotionId/unmapMotionId` 零冲突接入。

### M3（视听质感、伤害数字与拓展联调）
- [x] 基于 MHGU 原版 `w11.arc` 私有克隆并重着色为红黑鬼人风格（63 条目自包含零冲突），打包 `arc/forge/world_db_fx.arc`（`tools/build_world_db_fx.py`）并接入 `world_db_m1.nro` 战斗事件发射与 `SetRGB1/2` 绯红改色。
- [x] 从本地 MHW 原包 7 个有效 Wwise `.nbnk` 拆解转码 63 条 `.wav`，精选 10 条双刀战斗音效编码为 Switch DSPADPCM + 独立 `SBKR/SRQR`，打包 `arc/forge/world_db_audio.arc`（`tools/build_world_db_audio.py`）并接入 `world_db_m1.nro` 实时触发。
- [x] 扫描 `MonsterHunterWorld.exe` 伤害数字代码/RTTI（`tools/inspect_mhw_damage_code.py`）并提取 `ui/` 伤害数字美术贴图/布局（`.gui`/`.tex`/`.gfd`），产出规范 `docs/MHW_DAMAGE_NUMBERS_REPLICATION_SPEC.md` 并在独立插件 `src/frontend/damage_frontend.c` 完成冰原风格伤害数字移植。
- [ ] （暂缓）联调兵长斩（`Heavenly Blade Dance`）及 `wdb_shared_state` v2.0 跨插件联动。

> 详细提取清单、工具链与社区参考 Mod 见 `docs/MHW_ASSET_EXTRACTION_AND_REFS.md`。
