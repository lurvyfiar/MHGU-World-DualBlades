# MHGU 1.4.0 双刀（w11）与通用战斗 Hook 偏移实证表

> 基址说明：MHGURecomp / `ref/main_image.bin` 静态虚拟地址基址为 `MHGU_MAIN_BASE = 0x00200000`。  
> 换算公式：`VA = 0x00200000 + MainTextOffset`；运行时地址：`main_text + MainTextOffset`。

## 一、已二进制反汇编实证的双刀 M2 核心函数地址

| 符号 / 用途 | `MainTextOffset` | 静态 VA (`base 0x200000`) | 前两条指令码 (`op0` / `op1`) | 签名与用途 |
| :--- | :--- | :--- | :--- | :--- |
| `getHunterArtSlotCount` | `0x002778AC` | `0x004778AC` | `0xE3510005` / `0x83A00000` | `u32 (void *mgr, u32 style_id)` 查询全局表 `0x01828430` (`{2,3,1,1,3,1}`)，全游戏 8 处道具箱/HUD/任务统一调用 |
| `getStickWorldYaw` | `0x0027F5D0` | `0x0047F5D0` | `0xE92D4010` / `0xE1A04000` | `u32 (void *pl)` 返回结合相机朝向的左摇杆世界角 `0..65535` |
| `setAction` | `0x002831E0` | `0x004831E0` | `0xE92D4800` / `0xE3A0CC25` | `void (void *pl, u32 grp, u32 act, u32 flags)` 切换玩家动作 |
| `isDemonMode` | `0x002A2444` | `0x004A2444` | `0xE3021749` / `0xE7F01001` | 读取 `*(u8*)(pl + 0x2749) & 1` |
| `setDemonMode` | `0x002A2560` | `0x004A2560` | `0xE302274A` / `0xE7F0C002` | `void (void *pl, u32 on)` 切换鬼人化状态位 |
| `setArchdemonBits` | `0x002A25A8` | `0x004A25A8` | `0xE302274A` / `0xE7F0C002` | 设置 `pl + 0x2749` bits 1..2 |
| `clrArchdemonBits` | `0x002A25F0` | `0x004A25F0` | `0xE302274A` / `0xE1E01001` | 清除 `pl + 0x2749` bits 1..2 |
| `addStamina` | `0x002A5CE4` | `0x004A5CE4` | `0xE92D4830` / `0xED2D8B06` | `void (void *pl, float delta)`（硬浮点 `s0` 传参，softfp 插件勿直接调） |
| `setEvadeInvincible` | `0x002A6844` | `0x004A6844` | `0xE92D48F0` / `0xE1A04000` | `void (void *pl, u32 evade_type)` 设置回避/滑步无敌帧 |
| `execCmdTable` | `0x002E9D54` | `0x004E9D54` | `0xE92D4FF0` / `0xE28DB01C` | `void (void *pl)` 玩家每帧派生/命令表主入口（链式 Hook） |
| `hitCheck` | `0x002EE508` | `0x004EE508` | `0xE92D4FF0` / `0xE28DB01C` | 受击判定总入口 |
| `w11_updateDemon` | `0x011C11D0` | `0x013C11D0` | `0xE92D4830` / `0xE1A04000` | `void (void *pl)` 双刀每帧鬼人耐力扣除与鬼人槽衰减更新 |
| `w11_vtable[0x738]` | 运行时虚表 | — | — | `void (void *pl, u32 reason)` 双刀平滑退出鬼人化 |
| `sPlayerMgr` | `0x01885B58` | `0x01A85B58` | 全局指针 | 玩家管理器（`+0x1C + slot*4` 为 `uPlayer*`） |
| `sPadSingleton` | `0x0188C670` | `0x01A8C670` | 全局指针 | 原生手柄状态（`+0x6BF4` held, `+0x6BFC` trig） |
| `LocalSlotMgr` | `0x0188CA48` | `0x01A8CA48` | 全局指针 | 本地玩家槽位（`+0x30` 为 slot 0..3） |

## 二、已实证锁定的 `uPlayer` 双刀（w11）字段偏移

| 字段 | 偏移 | 类型 | 说明（实证来源） |
| :--- | :--- | :--- | :--- |
| `equip_info_ptr` | `+0x13C4` | `void*` | `+0x04D4` 武器类型（`11`=双刀）；`+0x04D9` 狩猎风格（`0..5`） |
| `weapon_flags` | `+0x13CC` | `uint32_t` | `& 1` 任务/武器初始化有效位（`0x0047BCD0`） |
| `hp` | `+0x13D6` | `int16_t` | 当前体力值 |
| `stamina` | `+0x13E0` | `float` | 当前耐力（上限 `150.0f`，实证自 `0x004A5CE4` / `0x013C1244`） |
| `stick_mag` | `+0x1410` | `uint16_t` | 左摇杆推力幅度（有效推杆阈值 `>= 0x32`，实证自 `0x0047FD94`） |
| `yaw_angle` | `+0x14A0` | `uint32_t` | 角色世界朝向角（`0..65535` = `360°`，实证自 `0x0047F70C`） |
| `airborne` | `+0x2505` | `uint8_t` | 滞空状态字节 |
| `action_group` | `+0x2506` | `uint16_t` | `0x01`=通用，`0x10`=武器攻击，`0x40`=受击/异常 |
| `action_id` | `+0x250A` | `uint16_t` | 当前动作编号（双刀 `0x00..0x5E` 见 `0x013BB104` 跳转表） |
| `action_flags` | `+0x2510` | `uint32_t` | 动作状态标志位 |
| `demon_state` | `+0x2749` | `uint8_t` | bit0=`isDemonMode`，bits1..2=鬼人强化状态位（`0x004A2444`/`0x004A2560`） |
| `demon_gauge` | `+0x2780` | `int32_t` | 鬼人槽当前值（`0..100`，实证自 `0x013C128C`） |
| `invincible_timer` | `+0x2B40` | `float` | 30fps 回避无敌帧倒计时 |
| `w11_demon_visual` | `+0x3334` | `uint8_t` | 双刀鬼人视觉/姿态标志（退出鬼人时清零，实证自 `0x013B9AB8`） |
| `w11_arch_decay_timer` | `+0x3350` | `float` | 鬼人强化衰减计时器（每 `120.0f` 扣 6 点鬼人槽，实证自 `0x013C1274`） |

## 三、原版双刀（w11）动作分发表关键索引（`grp = 0x10`，来源 `0x013BB104`）

| `action_id` | 对应处理函数 | 实证特征 |
| :--- | :--- | :--- |
| `0x1B`, `0x4A` | `0x013BECE8` | 调用 `vtable[0x474]` 鬼人槽联动突进/派生动作（小陀螺默认 ID） |
| `0x20`, `0x21`, `0x26`, `0x3E`, `0x43` | `0x013BCDC8` | 3 段 `playMotion` 连续调用 + `vtable[0x734]`（鬼人乱舞系） |
| `0x4D`, `0x4E`, `0x4F`, `0x50` | `0x013BE61C` | 调用 `addStamina` 消耗耐力（鬼人滑步系，默认滑步取消 ID=`0x4E`） |
| `0x38`, `0x53` | `0x013BDE84` / `0x013BE974` | 调用 `setArchdemonBits`（鬼人强化状态切换） |
| `0x52` | `0x013BEAE0` | 调用 `clrArchdemonBits` |
